#include "DelayEngine.h"
#include <cmath>

//==============================================================================
// Layer4Safety
//==============================================================================
void Layer4Safety::prepare (double sampleRate, int maxBlock)
{
    const double sr = sampleRate > 0.0 ? sampleRate : 44100.0;
    currentSampleRate = sr;
    const int safeMaxBlock = juce::jmax (64, maxBlock);

    for (size_t ch = 0; ch < 2; ++ch)
    {
        dcBlockFb[ch].prepare (sr, 20.0);
        dcBlockOut[ch].prepare (sr, 20.0);
    }

    limEnv = 0.0f;
    limRelCoeff = static_cast<float> (std::exp (-1.0 / (0.050 * sr)));

    wetSweepFilter.prepare (sr);
    wetSweepFilter.setParams (1000.0f, 2.3f);
    fbSweepFilter.prepare (sr);
    fbSweepFilter.setParams (1000.0f, 2.3f);

    cachedFbCompAtt    = static_cast<float> (std::exp (-1.0 / (0.00138 * sr)));
    cachedFbCompRel    = static_cast<float> (std::exp (-1.0 / (0.0347 * sr)));
    cachedHpCrossCoeff = static_cast<float> (1.0 - std::exp (-juce::MathConstants<double>::twoPi * 280.0 / sr));
    cachedDuckAtt      = static_cast<float> (std::exp (-1.0 / (0.00082 * sr)));
    cachedDuckRel      = static_cast<float> (std::exp (-1.0 / (0.0208 * sr)));
    cachedExpAtt       = static_cast<float> (std::exp (-1.0 / (0.004 * sr)));
    cachedExpRel       = static_cast<float> (std::exp (-1.0 / (0.075 * sr)));
    cachedDynFlangeAtt = static_cast<float> (std::exp (-1.0 / (0.006 * sr)));
    cachedDynFlangeRel = static_cast<float> (std::exp (-1.0 / (0.140 * sr)));

    octWindowSamples = juce::jmax (512, static_cast<int> (std::round (sr * (1600.0 / 48000.0))));
    octBufLen = nextPowerOfTwo (octWindowSamples * 6 + 1024);
    octBufMask = octBufLen - 1;
    octWasActive = false;
    octGrainBuf.setSize (2, octBufLen, false, true, false);
    octUp1Buf.setSize (2, octBufLen, false, true, false);
    octUp2Buf.setSize (2, octBufLen, false, true, false);
    octAaUp1.prepare (sr);
    octAaUp1.setParams (static_cast<float> (juce::jmin (sr * 0.44, sr * 0.22)), 0.70710678f);
    octAaUp2.prepare (sr);
    octAaUp2.setParams (static_cast<float> (juce::jmin (sr * 0.44, sr * 0.105)), 0.70710678f);

    slurmBufLen = juce::jmax (2048, static_cast<int> (std::ceil (sr * 0.045)));
    slurmBuffer.setSize (2, slurmBufLen, false, true, false);

    dimBufLen = juce::jmax (2048, static_cast<int> (std::ceil (sr * 0.020)));
    dimBuffer.setSize (2, dimBufLen, false, true, false);

    flangeBufLen = juce::jmax (2048, static_cast<int> (std::ceil (sr * 0.032)));
    flangeBuffer.setSize (2, flangeBufLen, false, true, false);

    // Precompute 257-entry Barberpole allpass coefficient LUT (zero per-block pow/tan in audio thread)
    for (size_t idx = 0; idx < barberApLut.size(); ++idx)
    {
        const double p = static_cast<double> (idx) / 256.0;
        const double fc = juce::jlimit (60.0, sr * 0.36, 130.0 * std::pow (5800.0 / 130.0, p));
        const double t = std::tan (juce::MathConstants<double>::pi * fc / sr);
        barberApLut[idx] = static_cast<float> ((t - 1.0) / (t + 1.0));
    }

    magicBufLen = juce::jmax (4096, static_cast<int> (std::ceil (sr * 0.085)));
    magicBuffer.setSize (2, magicBufLen, false, true, false);

    // Pre-allocate 2-stage stereo input diffuser + 8-line Hadamard FDN EchoVerb at 2.15x for diffSize (0.25..2.0)
    static constexpr std::array<std::array<int, kNumDiffStages>, 2> kDiffBasePrimes {{
        {{ 137, 251 }},
        {{ 163, 283 }}
    }};
    const double srScale = juce::jlimit (0.5, 4.0, sr / 48000.0);
    int maxDiffSamples = 64;
    for (size_t ch = 0; ch < 2; ++ch)
    {
        int totalCh = 0;
        for (size_t st = 0; st < kNumDiffStages; ++st)
        {
            echoDiffOffset[ch][st] = totalCh;
            const int baseLen = juce::jmax (24, static_cast<int> (std::round (static_cast<double> (kDiffBasePrimes[ch][st]) * srScale)));
            const int allocLen = nextPowerOfTwo (juce::jmax (64, static_cast<int> (std::ceil (static_cast<double> (baseLen) * 2.15)) + 32));
            echoDiffBaseLen[ch][st] = baseLen;
            echoDiffAllocLen[ch][st] = allocLen;
            echoDiffAllocMask[ch][st] = allocLen - 1;
            echoDiffWriteIdx[ch][st] = 0;
            totalCh += allocLen;
        }
        maxDiffSamples = juce::jmax (maxDiffSamples, totalCh);
    }
    echoDiffBuffer.setSize (2, maxDiffSamples, false, true, false);

    static constexpr std::array<int, kNumFdnLines> kFdnPrimes { 541, 677, 823, 997, 1181, 1381, 1609, 1871 };
    int maxFdnAlloc = 256;
    for (size_t ln = 0; ln < kNumFdnLines; ++ln)
    {
        const int baseLen = juce::jmax (64, static_cast<int> (std::round (static_cast<double> (kFdnPrimes[ln]) * srScale)));
        const int allocLen = nextPowerOfTwo (juce::jmax (128, static_cast<int> (std::ceil (static_cast<double> (baseLen) * 2.15)) + 48));
        fdnBaseLen[ln] = baseLen;
        fdnAllocLen[ln] = allocLen;
        fdnAllocMask[ln] = allocLen - 1;
        fdnWriteIdx[ln] = 0;
        maxFdnAlloc = juce::jmax (maxFdnAlloc, allocLen);
    }
    fdnBuffer.setSize (kNumFdnLines, maxFdnAlloc, false, true, false);
    cachedFdnDampLp = static_cast<float> (1.0 - std::exp (-juce::MathConstants<double>::twoPi * 6800.0 / sr));
    cachedFdnDampHp = static_cast<float> (1.0 - std::exp (-juce::MathConstants<double>::twoPi * 75.0 / sr));

    const size_t osMaxBlock = static_cast<size_t> (juce::jmax (kMaxInternalChunk, safeMaxBlock));
    fbOversampler.initProcessing (osMaxBlock);
    fuzzOversampler.initProcessing (osMaxBlock);
    duckMidBp.setBandpass (sr, 1100.0f, 0.55f);

    brickwallCeiling = juce::Decibels::decibelsToGain (-0.3f);

    smoothEqFreq.reset (sr, 0.025);
    smoothEqQ.reset (sr, 0.025);
    smoothEqGain.reset (sr, 0.025);
    smoothTiltDb.reset (sr, 0.025);
    smoothFbEqFreq.reset (sr, 0.025);
    smoothFbEqQ.reset (sr, 0.025);
    smoothFbEqGain.reset (sr, 0.025);
    smoothFbTiltDb.reset (sr, 0.025);
    smoothDiffSize.reset (sr, 0.04);
    smoothDiffSize.setCurrentAndTargetValue (1.0f);

    smoothFeedback.reset (sr, 0.02);
    smoothFbPolarity.reset (sr, 0.02);
    smoothCrossFb.reset (sr, 0.02);
    smoothMix.reset (sr, 0.02);
    smoothDryGain.reset (sr, 0.02);
    smoothStereoWidth.reset (sr, 0.02);
    smoothOutTrimGain.reset (sr, 0.015);
    smoothOutTrimGain.setCurrentAndTargetValue (1.0f);

    reset();
}

void Layer4Safety::reset()
{
    for (size_t ch = 0; ch < 2; ++ch)
    {
        dcBlockFb[ch].reset();
        dcBlockOut[ch].reset();
        echoDiffWriteIdx[ch].fill (0);
    }
    limEnv = 0.0f;
    wetPeakEq.reset(); wetTiltLo.reset(); wetTiltHi.reset();
    fbPeakEq.reset();  fbTiltLo.reset();  fbTiltHi.reset();
    wetSweepFilter.reset();
    fbSweepFilter.reset();
    wetSweepPhase = 0.0;
    fbSweepPhase = 0.0;
    needsToneSnap = true;
    needsFbToneSnap = true;
    cachedWetEqFreq = -1.0f; cachedWetEqQ = -1.0f; cachedWetEqGain = 0.0f; cachedWetTilt = 0.0f;
    cachedFbEqFreq = -1.0f;  cachedFbEqQ = -1.0f;  cachedFbEqGain = 0.0f;  cachedFbTilt = 0.0f;

    octGrainValid = 0;
    octUp1Valid = 0;
    octUp2Valid = 0;
    octAaUp1.reset();
    octAaUp2.reset();
    octWritePos = 0;
    octPhaseSub = 0.0;
    octPhaseUp1 = 0.31;
    octPhaseUp2 = 0.67;
    octSubDA = octSubDB = static_cast<double> (octWindowSamples);
    octUp1DA = octUp1DB = static_cast<double> (octWindowSamples) * 1.5;
    octUp2DA = octUp2DB = static_cast<double> (octWindowSamples) * 3.5;
    octWsolaInit = false;
    octWasActive = false;

    slurmBuffer.clear();
    slurmWritePos = 0;
    slurmPhaseA = 0.0;
    slurmPhaseB = 0.37;

    dimBuffer.clear();
    echoDiffBuffer.clear();
    fdnBuffer.clear();
    fdnWriteIdx.fill (0);
    fdnLpState.fill (0.0f);
    fdnHpState.fill (0.0f);
    echoDiffModPhase = 0.0;
    smoothDiffSize.setCurrentAndTargetValue (1.0f);
    for (size_t c = 0; c < 2; ++c)
    {
        fbAdaa[c].reset();
        fuzzAdaaMain[c].reset();
        fuzzAdaaHarm[c].reset();
    }
    fbOversampler.reset();
    fuzzOversampler.reset();
    fuzzDryAlignL.fill (0.0f);
    fuzzDryAlignR.fill (0.0f);
    fuzzDryAlignWp = 0;
    lastHqFbActive = false;
    lastHqFuzzActive = false;
    fbSideHp.reset();
    wetSideHp.reset();
    cachedFbBassMonoHz = -1.0f;
    cachedWetBassMonoHz = -1.0f;
    duckMidBp.reset();
    lastDuckMidFocus = false;
    dimWritePos = 0;
    dimPhaseA = 0.0;
    dimPhaseB = 0.25;
    dimCrossLp = { 0.0f, 0.0f };
    autopanPhase = 0.0;
    companderOutEnv = 0.0f;
    fbCompEnv = 0.0f;
    duckEnv = 0.0f;
    wetHilbert.reset();
    fbHilbert.reset();
    ghostHilbert.reset();
    barberX1 = {};
    barberY1 = {};
    barberFbPrev = { 0.0f, 0.0f };
    spectralModPhase = 0.0;
    dynFlangeEnv = 0.0f;
    flangeBuffer.clear();
    flangeWritePos = 0;
    flangeFbPrev = { 0.0f, 0.0f };
    magicBuffer.clear();
    magicWritePos = 0;
    magicPhaseA = 0.0;
    magicPhaseB = 0.5;
    magicFbPrev = { 0.0f, 0.0f };
    needsFeedbackSnap = true;
    needsOutputSnap = true;
    panicFlag.store (false, std::memory_order_release);
    outputPeakLinearL.store (0.0f, std::memory_order_release);
    outputPeakLinearR.store (0.0f, std::memory_order_release);
    outputPeakLinear.store (0.0f, std::memory_order_release);
    gainReductionDb.store (0.0f, std::memory_order_release);
    duckGainReductionDb.store (0.0f, std::memory_order_release);
}

void Layer4Safety::processWetToneAndOctaves (juce::AudioBuffer<float>& wetBuffer,
                                             int numSamples,
                                             float eqFreqHz,
                                             float eqQ,
                                             float eqGainDb,
                                             float tiltDb,
                                             float sweepRateHz,
                                             float sweepDepth,
                                             float octSubMix,
                                             float octUp1Mix,
                                             float octUp2Mix,
                                             float slurmAmount) noexcept
{
    if (numSamples <= 0)
        return;

    const double sr = currentSampleRate > 0.0 ? currentSampleRate : 44100.0;
    float* wL = wetBuffer.getWritePointer (0);
    float* wR = wetBuffer.getWritePointer (1);

    // 1. Multi-Octave Voice Blend (-1 anti-shimmer, +1 shimmer, +2 Ice/Helix)
    //    Bandlimited pre-shift anti-aliasing + 4-grain quadrature Hann overlap + 4-point cubic Lagrange reads
    const float subM = juce::jlimit (0.0f, 1.0f, octSubMix);
    const float up1M = juce::jlimit (0.0f, 1.0f, octUp1Mix);
    const float up2M = juce::jlimit (0.0f, 1.0f, octUp2Mix);
    if (octGrainBuf.getNumSamples() >= octBufLen && octUp1Buf.getNumSamples() >= octBufLen
        && octUp2Buf.getNumSamples() >= octBufLen && octBufLen > 16)
    {
        float* gL  = octGrainBuf.getWritePointer (0);
        float* gR  = octGrainBuf.getWritePointer (1);
        float* u1L = octUp1Buf.getWritePointer (0);
        float* u1R = octUp1Buf.getWritePointer (1);
        float* u2L = octUp2Buf.getWritePointer (0);
        float* u2R = octUp2Buf.getWritePointer (1);
        const bool anyOct = (subM > 0.001f || up1M > 0.001f || up2M > 0.001f);

        if (! anyOct)
        {
            const int wp = octWritePos;
            const int first = juce::jmin (numSamples, octBufLen - wp);
            std::memcpy (gL + wp, wL, static_cast<size_t> (first) * sizeof (float));
            std::memcpy (gR + wp, wR, static_cast<size_t> (first) * sizeof (float));
            const int rem = numSamples - first;
            if (rem > 0)
            {
                std::memcpy (gL, wL + first, static_cast<size_t> (rem) * sizeof (float));
                std::memcpy (gR, wR + first, static_cast<size_t> (rem) * sizeof (float));
            }
            octWritePos = (wp + numSamples) & octBufMask;
            octGrainValid = juce::jmin (octBufLen, octGrainValid + numSamples);
            octUp1Valid = 0;
            octUp2Valid = 0;
            octWsolaInit = false;
            octWasActive = false;
        }
        else
        {
            if (! octWasActive)
            {
                // O(1) ring invalidation (zero synchronous 1 MB memset on audio thread).
                octUp1Valid = 0;
                octUp2Valid = 0;
                octAaUp1.reset();
                octAaUp2.reset();
                octWasActive = true;
            }
            const int bLen = octBufLen;
            const int bMask = octBufMask;
            const double wSamp = static_cast<double> (octWindowSamples);
            const double invW = 1.0 / wSamp;
            const double searchRad = juce::jmax (192.0, sr * (720.0 / 48000.0));
            constexpr int kProbeLen = 64;
            const double minD = 48.0;
            const double maxD = static_cast<double> (bLen - kProbeLen - 32);

            auto readCubicStereo = [bMask, maxD] (const float* ringL, const float* ringR, int wp, double delaySamp,
                                                  int validSamp, float& outL, float& outR) noexcept
            {
                const double clamped = juce::jlimit (2.0, maxD, delaySamp);
                const int dInt = static_cast<int> (clamped);
                if (dInt + 2 >= validSamp)
                {
                    outL = 0.0f;
                    outR = 0.0f;
                    return;
                }
                const float f = 1.0f - static_cast<float> (clamped - static_cast<double> (dInt));
                const int i0  = (wp - dInt - 1) & bMask;
                float lm1, l0, l1, l2, rm1, r0, r1, r2;
                if (i0 >= 1 && i0 + 2 <= bMask)
                {
                    const float* pL = ringL + (i0 - 1);
                    const float* pR = ringR + (i0 - 1);
                    lm1 = pL[0]; l0 = pL[1]; l1 = pL[2]; l2 = pL[3];
                    rm1 = pR[0]; r0 = pR[1]; r1 = pR[2]; r2 = pR[3];
                }
                else
                {
                    const int im1 = (i0 - 1) & bMask;
                    const int i1  = (i0 + 1) & bMask;
                    const int i2  = (i0 + 2) & bMask;
                    lm1 = ringL[im1]; l0 = ringL[i0]; l1 = ringL[i1]; l2 = ringL[i2];
                    rm1 = ringR[im1]; r0 = ringR[i0]; r1 = ringR[i1]; r2 = ringR[i2];
                }
               #if MEGADELAY_NEON
                const float32x2_t vm1 = { lm1, rm1 }, v0 = { l0, r0 }, v1 = { l1, r1 }, v2 = { l2, r2 };
                const float32x2_t vc1 = vsub_f32 (v1, vfma_n_f32 (vfma_n_f32 (vmul_n_f32 (vm1, 1.0f / 3.0f), v0, 0.5f), v2, 1.0f / 6.0f));
                const float32x2_t vc2 = vsub_f32 (vmul_n_f32 (vadd_f32 (vm1, v1), 0.5f), v0);
                const float32x2_t vc3 = vfma_n_f32 (vmul_n_f32 (vsub_f32 (v2, vm1), 1.0f / 6.0f), vsub_f32 (v0, v1), 0.5f);
                const float32x2_t vRes = vfma_n_f32 (v0, vfma_n_f32 (vc1, vfma_n_f32 (vc2, vc3, f), f), f);
                outL = vget_lane_f32 (vRes, 0);
                outR = vget_lane_f32 (vRes, 1);
               #else
                const float c1L = l1 - (1.0f / 3.0f) * lm1 - 0.5f * l0 - (1.0f / 6.0f) * l2;
                const float c2L = 0.5f * (lm1 + l1) - l0;
                const float c3L = (1.0f / 6.0f) * (l2 - lm1) + 0.5f * (l0 - l1);
                outL = ((c3L * f + c2L) * f + c1L) * f + l0;
                const float c1R = r1 - (1.0f / 3.0f) * rm1 - 0.5f * r0 - (1.0f / 6.0f) * r2;
                const float c2R = 0.5f * (rm1 + r1) - r0;
                const float c3R = (1.0f / 6.0f) * (r2 - rm1) + 0.5f * (r0 - r1);
                outR = ((c3R * f + c2R) * f + c1R) * f + r0;
               #endif
            };

            // Precompute block-constant WSOLA search bounds per octave voice
            struct OctVoiceSpec
            {
                double step, loBase, hiBase, baseTarget;
                int loI, hiI;
            };
            auto makeOctSpec = [&] (double mult) noexcept -> OctVoiceSpec
            {
                OctVoiceSpec sp {};
                sp.step = 1.0 - mult;
                const double span = std::abs (sp.step) * wSamp;
                sp.loBase = minD + (sp.step < 0.0 ? span : 0.0);
                sp.hiBase = juce::jmax (sp.loBase, maxD - (sp.step > 0.0 ? span : 0.0));
                sp.baseTarget = (sp.step > 0.0)
                                    ? juce::jlimit (sp.loBase, sp.hiBase, minD + searchRad + 64.0)
                                    : juce::jlimit (sp.loBase, sp.hiBase, minD + span + searchRad + 64.0);
                sp.loI = static_cast<int> (std::ceil (juce::jmax (sp.loBase, sp.baseTarget - searchRad)));
                sp.hiI = static_cast<int> (std::floor (juce::jmin (sp.hiBase, sp.baseTarget + searchRad)));
                return sp;
            };
            const OctVoiceSpec specSub = makeOctSpec (0.5);
            const OctVoiceSpec specUp1 = makeOctSpec (2.0);
            const OctVoiceSpec specUp2 = makeOctSpec (4.0);

            // Contiguous 4-wide NEON/SSE2 SAD match search over 32-sample window (8 contiguous SIMD loads, zero lane inserts)
            auto findOctMatch = [bLen, bMask] (const float* ringL, const float* ringR, int wp,
                                               int refInt, int loI, int hiI, int defaultI) noexcept -> int
            {
                if (hiI <= loI)
                    return defaultI;

                alignas (16) float refL[32], refR[32];
                const int refStart = (wp - refInt - 31) & bMask;
                if (refStart + 32 <= bLen)
                {
                    std::memcpy (refL, ringL + refStart, 32 * sizeof (float));
                    std::memcpy (refR, ringR + refStart, 32 * sizeof (float));
                }
                else
                {
                    for (int k = 0; k < 32; ++k)
                    {
                        const int ir = (refStart + k) & bMask;
                        refL[k] = ringL[ir];
                        refR[k] = ringR[ir];
                    }
                }

                auto evalSad = [&] (int cand) noexcept -> float
                {
                    const int start = (wp - cand - 31) & bMask;
                    if (start + 32 <= bLen)
                    {
                       #if MEGADELAY_NEON
                        float32x4_t acc = vdupq_n_f32 (0.0f);
                        const float* pL = ringL + start;
                        const float* pR = ringR + start;
                        for (int k = 0; k < 32; k += 4)
                        {
                            acc = vaddq_f32 (acc, vabdq_f32 (vld1q_f32 (pL + k), vld1q_f32 (refL + k)));
                            acc = vaddq_f32 (acc, vabdq_f32 (vld1q_f32 (pR + k), vld1q_f32 (refR + k)));
                        }
                        return vaddvq_f32 (acc);
                       #elif MEGADELAY_SSE2
                        const __m128 signMask = _mm_set1_ps (-0.0f);
                        __m128 acc = _mm_setzero_ps();
                        const float* pL = ringL + start;
                        const float* pR = ringR + start;
                        for (int k = 0; k < 32; k += 4)
                        {
                            acc = _mm_add_ps (acc, _mm_andnot_ps (signMask, _mm_sub_ps (_mm_loadu_ps (pL + k), _mm_load_ps (refL + k))));
                            acc = _mm_add_ps (acc, _mm_andnot_ps (signMask, _mm_sub_ps (_mm_loadu_ps (pR + k), _mm_load_ps (refR + k))));
                        }
                        const __m128 s1 = _mm_add_ps (acc, _mm_movehl_ps (acc, acc));
                        return _mm_cvtss_f32 (_mm_add_ss (s1, _mm_shuffle_ps (s1, s1, 1)));
                       #endif
                    }
                    float e = 0.0f;
                    for (int k = 0; k < 32; k += 2)
                    {
                        const int ic = (start + k) & bMask;
                        e += std::abs (ringL[ic] - refL[k]) + std::abs (ringR[ic] - refR[k]);
                    }
                    return e;
                };

                int bestI = juce::jlimit (loI, hiI, defaultI);
                float bestE = 1.0e18f;
                for (int cand = loI; cand <= hiI; cand += 8)
                {
                    const float e = evalSad (cand);
                    if (e < bestE)
                    {
                        bestE = e;
                        bestI = cand;
                    }
                }
                const int rLo = juce::jmax (loI, bestI - 6);
                const int rHi = juce::jmin (hiI, bestI + 6);
                for (int cand = rLo; cand <= rHi; ++cand)
                {
                    const float e = evalSad (cand);
                    if (e < bestE)
                    {
                        bestE = e;
                        bestI = cand;
                    }
                }
                return bestI;
            };

            // Phase-aligned 2-grain Hann WSOLA octave shifter (zero AM ripple, zero comb cancellation across frequencies)
            auto stepOctWsola = [&] (const float* ringL, const float* ringR, int wp, int validSamp,
                                     double& phase, double& dA, double& dB, const OctVoiceSpec& sp,
                                     float& outL, float& outR) noexcept
            {
                if (! octWsolaInit || dA < minD || dA > maxD || dB < minD || dB > maxD)
                {
                    dA = sp.baseTarget;
                    dB = sp.baseTarget;
                }

                const double prevP = phase;
                phase += invW;
                const bool wrapA = (phase >= 1.0);
                if (wrapA) phase -= std::floor (phase);
                const bool wrapB = (prevP < 0.5 && phase >= 0.5);

                dA = juce::jlimit (minD, maxD, dA + sp.step);
                dB = juce::jlimit (minD, maxD, dB + sp.step);

                if ((wrapA || wrapB) && validSamp >= sp.hiI + kProbeLen + 4)
                {
                    const double refD = wrapA ? dB : dA;
                    const int refInt = juce::jlimit (0, bLen - kProbeLen - 2, static_cast<int> (refD));
                    const int bestI = findOctMatch (ringL, ringR, wp, refInt, sp.loI, sp.hiI, static_cast<int> (sp.baseTarget));
                    if (wrapA) dA = static_cast<double> (bestI);
                    if (wrapB) dB = static_cast<double> (bestI);
                }

                const float wA = fastHannSq01 (phase);
                const float wB = 1.0f - wA;
                float aL = 0.0f, aR = 0.0f, bL = 0.0f, bR = 0.0f;
                readCubicStereo (ringL, ringR, wp, dA, validSamp, aL, aR);
                readCubicStereo (ringL, ringR, wp, dB, validSamp, bL, bR);
                outL = aL * wA + bL * wB;
                outR = aR * wA + bR * wB;
            };

            const float normGain = 1.0f / (1.0f + 0.45f * (subM + up1M + up2M));

            const bool needUp1 = (up1M > 0.001f);
            const bool needUp2 = (up2M > 0.001f);
            if (! needUp1) octUp1Valid = 0;
            if (! needUp2) octUp2Valid = 0;
            int off = 0;
            float aa1L[kMaxInternalChunk], aa1R[kMaxInternalChunk];
            float aa2L[kMaxInternalChunk], aa2R[kMaxInternalChunk];
            while (off < numSamples)
            {
                const int chunk = juce::jmin (kMaxInternalChunk, numSamples - off);
                sanitizeBlockIfNeeded (wL + off, wR + off, chunk);
                if (needUp1)
                {
                    std::memcpy (aa1L, wL + off, static_cast<size_t> (chunk) * sizeof (float));
                    std::memcpy (aa1R, wR + off, static_cast<size_t> (chunk) * sizeof (float));
                    octAaUp1.processLowpass (aa1L, aa1R, chunk, true);
                }
                if (needUp2)
                {
                    std::memcpy (aa2L, wL + off, static_cast<size_t> (chunk) * sizeof (float));
                    std::memcpy (aa2R, wR + off, static_cast<size_t> (chunk) * sizeof (float));
                    octAaUp2.processLowpass (aa2L, aa2R, chunk, true);
                }

                for (int k = 0; k < chunk; ++k)
                {
                    const int i = off + k;
                    const float inL = wL[i];
                    const float inR = wR[i];
                    gL[octWritePos] = inL; gR[octWritePos] = inR;
                    if (octGrainValid < bLen) ++octGrainValid;
                    if (needUp1) { u1L[octWritePos] = aa1L[k]; u1R[octWritePos] = aa1R[k]; if (octUp1Valid < bLen) ++octUp1Valid; }
                    if (needUp2) { u2L[octWritePos] = aa2L[k]; u2R[octWritePos] = aa2R[k]; if (octUp2Valid < bLen) ++octUp2Valid; }

                    float addL = 0.0f;
                    float addR = 0.0f;
                    if (subM > 0.001f)
                    {
                        float sL, sR;
                        stepOctWsola (gL, gR, octWritePos, octGrainValid, octPhaseSub, octSubDA, octSubDB, specSub, sL, sR);
                        addL += sL * subM;
                        addR += sR * subM;
                    }
                    if (needUp1)
                    {
                        float sL, sR;
                        stepOctWsola (u1L, u1R, octWritePos, octUp1Valid, octPhaseUp1, octUp1DA, octUp1DB, specUp1, sL, sR);
                        addL += sL * up1M;
                        addR += sR * up1M;
                    }
                    if (needUp2)
                    {
                        float sL, sR;
                        stepOctWsola (u2L, u2R, octWritePos, octUp2Valid, octPhaseUp2, octUp2DA, octUp2DB, specUp2, sL, sR);
                        const float g2 = up2M * 0.85f;
                        addL += sL * g2;
                        addR += sR * g2;
                    }
                    octWsolaInit = true;

                    wL[i] = sanitizeSample ((inL + addL) * normGain);
                    wR[i] = sanitizeSample ((inR + addR) * normGain);

                    octWritePos = (octWritePos + 1) & bMask;
                }
                off += chunk;
            }
        }
    }

    // 2. Smooth EQ parameters and update inline biquads (zero allocations, cached coeff updates)
    const float tgtF = juce::jlimit (20.0f, 18000.0f, std::isfinite (eqFreqHz) ? eqFreqHz : 1000.0f);
    const float tgtQ = juce::jlimit (0.27f, 34.6f, std::isfinite (eqQ) ? eqQ : 1.0f);
    const float tgtG = juce::jlimit (-15.0f, 15.0f, std::isfinite (eqGainDb) ? eqGainDb : 0.0f);
    const float tgtT = juce::jlimit (-12.0f, 12.0f, std::isfinite (tiltDb) ? tiltDb : 0.0f);

    if (needsToneSnap)
    {
        smoothEqFreq.setCurrentAndTargetValue (tgtF);
        smoothEqQ.setCurrentAndTargetValue (tgtQ);
        smoothEqGain.setCurrentAndTargetValue (tgtG);
        smoothTiltDb.setCurrentAndTargetValue (tgtT);
        needsToneSnap = false;
    }
    else
    {
        smoothEqFreq.setTargetValue (tgtF);
        smoothEqQ.setTargetValue (tgtQ);
        smoothEqGain.setTargetValue (tgtG);
        smoothTiltDb.setTargetValue (tgtT);
    }

    const float curF = smoothEqFreq.skip (numSamples);
    const float curQ = smoothEqQ.skip (numSamples);
    const float curG = smoothEqGain.skip (numSamples);
    const float curT = smoothTiltDb.skip (numSamples);

    if (std::abs (curG) >= 0.02f)
    {
        if (std::abs (curF - cachedWetEqFreq) > 0.1f || std::abs (curQ - cachedWetEqQ) > 0.002f || std::abs (curG - cachedWetEqGain) > 0.005f)
        {
            wetPeakEq.setPeaking (sr, curF, curQ, curG);
            cachedWetEqFreq = curF;
            cachedWetEqQ = curQ;
            cachedWetEqGain = curG;
        }
        for (int i = 0; i < numSamples; ++i)
        {
            wL[i] = sanitizeSample (wetPeakEq.processSample (0, sanitizeSample (wL[i])));
            wR[i] = sanitizeSample (wetPeakEq.processSample (1, sanitizeSample (wR[i])));
        }
        wetPeakEq.flushDenormals();
    }
    else if (cachedWetEqGain != 0.0f)
    {
        wetPeakEq.reset();
        cachedWetEqGain = 0.0f;
    }

    if (std::abs (curT) >= 0.02f)
    {
        if (std::abs (curT - cachedWetTilt) > 0.005f)
        {
            wetTiltLo.setLowShelf (sr, 1000.0f, 0.55f, -curT * 0.5f);
            wetTiltHi.setHighShelf (sr, 1000.0f, 0.55f,  curT * 0.5f);
            cachedWetTilt = curT;
        }
        for (int i = 0; i < numSamples; ++i)
        {
            const float sL = wetTiltLo.processSample (0, sanitizeSample (wL[i]));
            const float sR = wetTiltLo.processSample (1, sanitizeSample (wR[i]));
            wL[i] = sanitizeSample (wetTiltHi.processSample (0, sL));
            wR[i] = sanitizeSample (wetTiltHi.processSample (1, sR));
        }
        wetTiltLo.flushDenormals();
        wetTiltHi.flushDenormals();
    }
    else if (cachedWetTilt != 0.0f)
    {
        wetTiltLo.reset();
        wetTiltHi.reset();
        cachedWetTilt = 0.0f;
    }

    // 3. Resonant LFO Sweep Filter (Line 6 Sweep Echo / Korg SDD-3000)
    const float swDepth = juce::jlimit (0.0f, 1.0f, sweepDepth);
    if (swDepth > 0.001f)
    {
        const double rate = juce::jlimit (0.05, 8.0, static_cast<double> (sweepRateHz));
        wetSweepPhase += juce::MathConstants<double>::twoPi * rate * static_cast<double> (numSamples) / sr;
        wetSweepPhase = std::fmod (wetSweepPhase, juce::MathConstants<double>::twoPi);
        const float lfo01 = 0.5f + 0.5f * static_cast<float> (std::sin (wetSweepPhase));
        const float cutHz = juce::jlimit (120.0f, static_cast<float> (sr * 0.42),
                                          220.0f * std::pow (7200.0f / 220.0f, lfo01));
        wetSweepFilter.setParams (cutHz, 1.2f + swDepth * 2.8f);
        wetSweepFilter.processLowpassMix (wL, wR, numSamples, swDepth);
    }

    // 4. Eventide Slurm / Keeley Halo multi-tap chorus smear
    const float slurm = juce::jlimit (0.0f, 1.0f, slurmAmount);
    if (slurm > 0.001f && slurmBuffer.getNumSamples() >= slurmBufLen && slurmBufLen > 16)
    {
        float* sBufL = slurmBuffer.getWritePointer (0);
        float* sBufR = slurmBuffer.getWritePointer (1);
        const int sLen = slurmBufLen;
        const double incA = juce::MathConstants<double>::twoPi * 0.83 / sr;
        const double incB = juce::MathConstants<double>::twoPi * 1.47 / sr;
        const float baseA = static_cast<float> (sr * 0.0115);
        const float baseB = static_cast<float> (sr * 0.0235);
        const float depthA = static_cast<float> (sr * 0.0038 * slurm);
        const float depthB = static_cast<float> (sr * 0.0052 * slurm);

        auto readLin = [sLen] (const float* ring, int wp, float d) noexcept -> float
        {
            const float c = juce::jlimit (1.0f, static_cast<float> (sLen - 4), d);
            const int d0 = static_cast<int> (std::floor (c));
            const float f = c - static_cast<float> (d0);
            int i0 = wp - d0;
            while (i0 < 0) i0 += sLen;
            int i1 = (i0 == 0) ? (sLen - 1) : (i0 - 1);
            return ring[i0] * (1.0f - f) + ring[i1] * f;
        };

        float sA = static_cast<float> (std::sin (slurmPhaseA));
        float cA = static_cast<float> (std::cos (slurmPhaseA));
        const float incSA = static_cast<float> (std::sin (incA));
        const float incCA = static_cast<float> (std::cos (incA));
        float sB = static_cast<float> (std::sin (slurmPhaseB));
        float cB = static_cast<float> (std::cos (slurmPhaseB));
        const float incSB = static_cast<float> (std::sin (incB));
        const float incCB = static_cast<float> (std::cos (incB));
        slurmPhaseA += incA * static_cast<double> (numSamples);
        slurmPhaseA -= std::floor (slurmPhaseA / juce::MathConstants<double>::twoPi) * juce::MathConstants<double>::twoPi;
        slurmPhaseB += incB * static_cast<double> (numSamples);
        slurmPhaseB -= std::floor (slurmPhaseB / juce::MathConstants<double>::twoPi) * juce::MathConstants<double>::twoPi;

        sanitizeBlockIfNeeded (wL, wR, numSamples);
        for (int i = 0; i < numSamples; ++i)
        {
            const float nSA = sA * incCA + cA * incSA;
            const float nCA = cA * incCA - sA * incSA;
            sA = nSA; cA = nCA;
            const float nSB = sB * incCB + cB * incSB;
            const float nCB = cB * incCB - sB * incSB;
            sB = nSB; cB = nCB;

            const float inL = wL[i];
            const float inR = wR[i];

            sBufL[slurmWritePos] = inL;
            sBufR[slurmWritePos] = inR;

            const float smL = 0.55f * readLin (sBufL, slurmWritePos, baseA + depthA * sA)
                            + 0.45f * readLin (sBufR, slurmWritePos, baseB - depthB * sB);
            const float smR = 0.55f * readLin (sBufR, slurmWritePos, baseA - depthA * sA)
                            + 0.45f * readLin (sBufL, slurmWritePos, baseB + depthB * sB);

            wL[i] = inL * (1.0f - 0.55f * slurm) + smL * (0.72f * slurm);
            wR[i] = inR * (1.0f - 0.55f * slurm) + smR * (0.72f * slurm);

            if (++slurmWritePos >= sLen)
                slurmWritePos = 0;
        }
        sanitizeBlockIfNeeded (wL, wR, numSamples);
    }
}

void Layer4Safety::processFeedbackTone (juce::AudioBuffer<float>& fbBuffer,
                                        int numSamples,
                                        float eqFreqHz,
                                        float eqQ,
                                        float eqGainDb,
                                        float tiltDb,
                                        float sweepRateHz,
                                        float sweepDepth) noexcept
{
    if (numSamples <= 0)
        return;

    const double sr = currentSampleRate > 0.0 ? currentSampleRate : 44100.0;
    float* l = fbBuffer.getWritePointer (0);
    float* r = fbBuffer.getWritePointer (1);

    const float tgtF = juce::jlimit (20.0f, 18000.0f, std::isfinite (eqFreqHz) ? eqFreqHz : 1000.0f);
    const float tgtQ = juce::jlimit (0.27f, 34.6f, std::isfinite (eqQ) ? eqQ : 1.0f);
    const float tgtG = juce::jlimit (-15.0f, 15.0f, std::isfinite (eqGainDb) ? eqGainDb : 0.0f);
    const float tgtT = juce::jlimit (-12.0f, 12.0f, std::isfinite (tiltDb) ? tiltDb : 0.0f);

    if (needsFbToneSnap)
    {
        smoothFbEqFreq.setCurrentAndTargetValue (tgtF);
        smoothFbEqQ.setCurrentAndTargetValue (tgtQ);
        smoothFbEqGain.setCurrentAndTargetValue (tgtG);
        smoothFbTiltDb.setCurrentAndTargetValue (tgtT);
        needsFbToneSnap = false;
    }
    else
    {
        smoothFbEqFreq.setTargetValue (tgtF);
        smoothFbEqQ.setTargetValue (tgtQ);
        smoothFbEqGain.setTargetValue (tgtG);
        smoothFbTiltDb.setTargetValue (tgtT);
    }

    const float curF = smoothFbEqFreq.skip (numSamples);
    const float curQ = smoothFbEqQ.skip (numSamples);
    const float curG = smoothFbEqGain.skip (numSamples);
    const float curT = smoothFbTiltDb.skip (numSamples);

    if (std::abs (curG) >= 0.02f)
    {
        if (std::abs (curF - cachedFbEqFreq) > 0.1f || std::abs (curQ - cachedFbEqQ) > 0.002f || std::abs (curG - cachedFbEqGain) > 0.005f)
        {
            fbPeakEq.setPeaking (sr, curF, curQ, curG);
            cachedFbEqFreq = curF;
            cachedFbEqQ = curQ;
            cachedFbEqGain = curG;
        }
        for (int i = 0; i < numSamples; ++i)
        {
            l[i] = sanitizeSample (fbPeakEq.processSample (0, sanitizeSample (l[i])));
            r[i] = sanitizeSample (fbPeakEq.processSample (1, sanitizeSample (r[i])));
        }
        fbPeakEq.flushDenormals();
    }
    else if (cachedFbEqGain != 0.0f)
    {
        fbPeakEq.reset();
        cachedFbEqGain = 0.0f;
    }

    if (std::abs (curT) >= 0.02f)
    {
        if (std::abs (curT - cachedFbTilt) > 0.005f)
        {
            fbTiltLo.setLowShelf (sr, 1000.0f, 0.55f, -curT * 0.5f);
            fbTiltHi.setHighShelf (sr, 1000.0f, 0.55f,  curT * 0.5f);
            cachedFbTilt = curT;
        }
        for (int i = 0; i < numSamples; ++i)
        {
            l[i] = sanitizeSample (fbTiltHi.processSample (0, fbTiltLo.processSample (0, sanitizeSample (l[i]))));
            r[i] = sanitizeSample (fbTiltHi.processSample (1, fbTiltLo.processSample (1, sanitizeSample (r[i]))));
        }
        fbTiltLo.flushDenormals();
        fbTiltHi.flushDenormals();
    }
    else if (cachedFbTilt != 0.0f)
    {
        fbTiltLo.reset();
        fbTiltHi.reset();
        cachedFbTilt = 0.0f;
    }

    const float swDepth = juce::jlimit (0.0f, 1.0f, sweepDepth);
    if (swDepth > 0.001f)
    {
        const double rate = juce::jlimit (0.05, 8.0, static_cast<double> (sweepRateHz));
        fbSweepPhase += juce::MathConstants<double>::twoPi * rate * static_cast<double> (numSamples) / sr;
        fbSweepPhase = std::fmod (fbSweepPhase, juce::MathConstants<double>::twoPi);
        const float lfo01 = 0.5f + 0.5f * static_cast<float> (std::sin (fbSweepPhase));
        const float cutHz = juce::jlimit (120.0f, static_cast<float> (sr * 0.42),
                                          220.0f * std::pow (7200.0f / 220.0f, lfo01));
        fbSweepFilter.setParams (cutHz, 1.2f + swDepth * 2.8f);
        fbSweepFilter.processLowpassMix (l, r, numSamples, swDepth);
    }
}

void Layer4Safety::processEchoVerbDiffusion (juce::AudioBuffer<float>& wetBuffer,
                                             int numSamples,
                                             float densityAmount,
                                             float diffSize,
                                             float diffModRateHz,
                                             float diffModDepth)
{
    if (numSamples <= 0)
        return;

    const float dens = juce::jlimit (0.0f, 1.0f, densityAmount);
    const float targetSize = juce::jlimit (0.25f, 2.0f, diffSize);
    smoothDiffSize.setTargetValue (targetSize);

    if (dens <= 0.001f || echoDiffBuffer.getNumSamples() <= 0 || fdnBuffer.getNumChannels() < kNumFdnLines)
    {
        smoothDiffSize.skip (numSamples);
        return;
    }

    float* wL = wetBuffer.getWritePointer (0);
    float* wR = wetBuffer.getWritePointer (1);
    float* bufL = echoDiffBuffer.getWritePointer (0);
    float* bufR = echoDiffBuffer.getWritePointer (1);

    const float sqrtDens = std::sqrt (dens);
    const float inApG = 0.56f * sqrtDens;
    const float fdnFb = 0.24f + 0.54f * sqrtDens; // strictly passive (< 0.78) across all settings
    const float dryKeep = 1.0f - 0.70f * dens;
    const float diffGain = 0.86f * sqrtDens;
    const double sr = currentSampleRate > 0.0 ? currentSampleRate : 48000.0;
    const double safeModRate = juce::jlimit (0.05, 5.0, static_cast<double> (diffModRateHz));
    const float safeModDepth = juce::jlimit (0.0f, 1.0f, diffModDepth);
    const double modInc = juce::MathConstants<double>::twoPi * safeModRate / sr;
    const float dampLpC = cachedFdnDampLp;
    const float dampHpC = cachedFdnDampHp;

    // Zero-branch power-of-2 masked 4-point cubic Lagrange reader (Horner's form — fastest for single-line scalar reads)
    auto readCubic = [] (const float* line, int allocMask, int wIdx, float delaySamp) noexcept -> float
    {
        const float clamped = juce::jlimit (2.0f, static_cast<float> (allocMask - 4), delaySamp);
        const int dInt = static_cast<int> (clamped);
        const float f = 1.0f - (clamped - static_cast<float> (dInt));
        const int i0  = (wIdx - dInt - 1) & allocMask;
        float xm1, x0, x1, x2;
        if (i0 >= 1 && i0 + 2 <= allocMask)
        {
            const float* p = line + (i0 - 1);
            xm1 = p[0]; x0 = p[1]; x1 = p[2]; x2 = p[3];
        }
        else
        {
            xm1 = line[(i0 - 1) & allocMask];
            x0  = line[i0];
            x1  = line[(i0 + 1) & allocMask];
            x2  = line[(i0 + 2) & allocMask];
        }
        const float c1 = x1 - (1.0f / 3.0f) * xm1 - 0.5f * x0 - (1.0f / 6.0f) * x2;
        const float c2 = 0.5f * (xm1 + x1) - x0;
        const float c3 = (1.0f / 6.0f) * (x2 - xm1) + 0.5f * (x0 - x1);
        return ((c3 * f + c2) * f + c1) * f + x0;
    };

    struct ConstCubicSpec { int dOff = 2; float w0 = 0.0f, w1 = 1.0f, w2 = 0.0f, w3 = 0.0f; };
    auto makeConstCubic = [] (int allocMask, float delaySamp) noexcept -> ConstCubicSpec
    {
        const float clamped = juce::jlimit (2.0f, static_cast<float> (allocMask - 4), delaySamp);
        const int dInt = static_cast<int> (clamped);
        const float f = 1.0f - (clamped - static_cast<float> (dInt));
        const float f2 = f * f;
        const float f3 = f2 * f;
        ConstCubicSpec sp;
        sp.dOff = dInt + 1;
        sp.w0 = (-1.0f / 3.0f) * f + 0.5f * f2 - (1.0f / 6.0f) * f3;
        sp.w1 = 1.0f - 0.5f * f - f2 + 0.5f * f3;
        sp.w2 = f + 0.5f * f2 - 0.5f * f3;
        sp.w3 = (-1.0f / 6.0f) * f + (1.0f / 6.0f) * f3;
        return sp;
    };
    auto readConstCubic = [] (const float* line, int allocMask, int wIdx, const ConstCubicSpec& sp) noexcept -> float
    {
        const int i0 = (wIdx - sp.dOff) & allocMask;
        if (i0 >= 1 && i0 + 2 <= allocMask)
        {
            const float* p = line + (i0 - 1);
            return p[0] * sp.w0 + p[1] * sp.w1 + p[2] * sp.w2 + p[3] * sp.w3;
        }
        return line[(i0 - 1) & allocMask] * sp.w0
             + line[i0] * sp.w1
             + line[(i0 + 1) & allocMask] * sp.w2
             + line[(i0 + 2) & allocMask] * sp.w3;
    };

    auto runInputAp = [&readCubic] (float inSig, float* base, int offset, int allocMask, int& wIdx, float delaySamp, float g) noexcept -> float
    {
        float* line = base + offset;
        const float delayed = readCubic (line, allocMask, wIdx, delaySamp);
        const float v = inSig - g * delayed;
        line[wIdx] = v;
        wIdx = (wIdx + 1) & allocMask;
        return delayed + g * v;
    };

    float* fdnLines[kNumFdnLines];
    for (int ln = 0; ln < kNumFdnLines; ++ln)
        fdnLines[ln] = fdnBuffer.getWritePointer (ln);

    constexpr float kInvSqrt8 = 0.35355339059f;
    const bool isStaticFdn = (safeModDepth <= 0.001f) && ! smoothDiffSize.isSmoothing();
    float oscSin = isStaticFdn ? 0.0f : static_cast<float> (std::sin (echoDiffModPhase));
    float oscCos = isStaticFdn ? 1.0f : static_cast<float> (std::cos (echoDiffModPhase));
    const float incSin = isStaticFdn ? 0.0f : static_cast<float> (std::sin (modInc));
    const float incCos = isStaticFdn ? 1.0f : static_cast<float> (std::cos (modInc));
    if (! isStaticFdn)
    {
        echoDiffModPhase += modInc * static_cast<double> (numSamples);
        echoDiffModPhase -= std::floor (echoDiffModPhase / juce::MathConstants<double>::twoPi) * juce::MathConstants<double>::twoPi;
    }

    ConstCubicSpec staticApSpec[2][2];
    ConstCubicSpec staticFdnSpec[kNumFdnLines];
    if (isStaticFdn)
    {
        const float szConst = smoothDiffSize.getCurrentValue();
        smoothDiffSize.skip (numSamples);
        for (int ch = 0; ch < 2; ++ch)
            for (int st = 0; st < 2; ++st)
                staticApSpec[ch][st] = makeConstCubic (echoDiffAllocMask[static_cast<size_t> (ch)][static_cast<size_t> (st)],
                                                       static_cast<float> (echoDiffBaseLen[static_cast<size_t> (ch)][static_cast<size_t> (st)]) * szConst);
        for (int ln = 0; ln < kNumFdnLines; ++ln)
            staticFdnSpec[ln] = makeConstCubic (fdnAllocMask[static_cast<size_t> (ln)],
                                                static_cast<float> (fdnBaseLen[static_cast<size_t> (ln)]) * szConst);
    }

    sanitizeBlockIfNeeded (wL, wR, numSamples);

   #if MEGADELAY_NEON
    float32x4_t vLp0 = vld1q_f32 (fdnLpState.data());
    float32x4_t vLp1 = vld1q_f32 (fdnLpState.data() + 4);
    float32x4_t vHp0 = vld1q_f32 (fdnHpState.data());
    float32x4_t vHp1 = vld1q_f32 (fdnHpState.data() + 4);
    const float32x4_t vDampLp = vdupq_n_f32 (dampLpC);
    const float32x4_t vDampHp = vdupq_n_f32 (dampHpC);
    const float32x4_t vFdnScale = vdupq_n_f32 (kInvSqrt8 * fdnFb);
    const float32x4_t vBase0 = { static_cast<float> (fdnBaseLen[0]), static_cast<float> (fdnBaseLen[1]),
                                 static_cast<float> (fdnBaseLen[2]), static_cast<float> (fdnBaseLen[3]) };
    const float32x4_t vBase1 = { static_cast<float> (fdnBaseLen[4]), static_cast<float> (fdnBaseLen[5]),
                                 static_cast<float> (fdnBaseLen[6]), static_cast<float> (fdnBaseLen[7]) };
   #elif MEGADELAY_SSE2
    __m128 vLp0 = _mm_loadu_ps (fdnLpState.data());
    __m128 vLp1 = _mm_loadu_ps (fdnLpState.data() + 4);
    __m128 vHp0 = _mm_loadu_ps (fdnHpState.data());
    __m128 vHp1 = _mm_loadu_ps (fdnHpState.data() + 4);
    const __m128 vDampLp = _mm_set1_ps (dampLpC);
    const __m128 vDampHp = _mm_set1_ps (dampHpC);
    const __m128 vFdnScale = _mm_set1_ps (kInvSqrt8 * fdnFb);
    const __m128 vBase0 = _mm_setr_ps (static_cast<float> (fdnBaseLen[0]), static_cast<float> (fdnBaseLen[1]),
                                       static_cast<float> (fdnBaseLen[2]), static_cast<float> (fdnBaseLen[3]));
    const __m128 vBase1 = _mm_setr_ps (static_cast<float> (fdnBaseLen[4]), static_cast<float> (fdnBaseLen[5]),
                                       static_cast<float> (fdnBaseLen[6]), static_cast<float> (fdnBaseLen[7]));
    const __m128 vSignOdd = _mm_setr_ps (1.0f, -1.0f, 1.0f, -1.0f);
    const __m128 vSignHi  = _mm_setr_ps (1.0f, 1.0f, -1.0f, -1.0f);
    const __m128 vOutMaskL  = _mm_setr_ps (0.50f, 0.0f, -0.50f, 0.0f);
    const __m128 vOutMaskR0 = _mm_setr_ps (0.0f, 0.50f, 0.0f, -0.50f);
    const __m128 vOutMaskR1 = _mm_setr_ps (0.0f, -0.50f, 0.0f, 0.50f);
   #endif

    for (int i = 0; i < numSamples; ++i)
    {
        float sz = 1.0f, sin0 = 0.0f, cos0 = 1.0f, modSpan = 0.0f;
        const float inL = wL[i];
        const float inR = wR[i];

        float dL, dR;
        if (isStaticFdn)
        {
            auto runStaticAp = [&readConstCubic] (float inSig, float* base, int offset, int allocMask, int& wIdx, const ConstCubicSpec& sp, float g) noexcept -> float
            {
                float* line = base + offset;
                const float delayed = readConstCubic (line, allocMask, wIdx, sp);
                const float v = inSig - g * delayed;
                line[wIdx] = v;
                wIdx = (wIdx + 1) & allocMask;
                return delayed + g * v;
            };
            dL = runStaticAp (inL, bufL, echoDiffOffset[0][0], echoDiffAllocMask[0][0], echoDiffWriteIdx[0][0], staticApSpec[0][0], inApG);
            dR = runStaticAp (inR, bufR, echoDiffOffset[1][0], echoDiffAllocMask[1][0], echoDiffWriteIdx[1][0], staticApSpec[1][0], inApG);
            dL = runStaticAp (dL,  bufL, echoDiffOffset[0][1], echoDiffAllocMask[0][1], echoDiffWriteIdx[0][1], staticApSpec[0][1], inApG);
            dR = runStaticAp (dR,  bufR, echoDiffOffset[1][1], echoDiffAllocMask[1][1], echoDiffWriteIdx[1][1], staticApSpec[1][1], inApG);
        }
        else
        {
            const float nextSin = oscSin * incCos + oscCos * incSin;
            const float nextCos = oscCos * incCos - oscSin * incSin;
            oscSin = nextSin;
            oscCos = nextCos;
            sz = smoothDiffSize.getNextValue();
            sin0 = oscSin;
            cos0 = oscCos;
            modSpan = safeModDepth * static_cast<float> (currentSampleRate * 0.000292);

            // Stage 1: 2-stage stereo input all-pass smear (breaks up sharp click transients)
            dL = runInputAp (inL, bufL, echoDiffOffset[0][0], echoDiffAllocMask[0][0], echoDiffWriteIdx[0][0],
                             static_cast<float> (echoDiffBaseLen[0][0]) * sz, inApG);
            dR = runInputAp (inR, bufR, echoDiffOffset[1][0], echoDiffAllocMask[1][0], echoDiffWriteIdx[1][0],
                             static_cast<float> (echoDiffBaseLen[1][0]) * sz, inApG);
            dL = runInputAp (dL, bufL, echoDiffOffset[0][1], echoDiffAllocMask[0][1], echoDiffWriteIdx[0][1],
                             static_cast<float> (echoDiffBaseLen[0][1]) * sz + sin0 * modSpan * 0.45f, inApG);
            dR = runInputAp (dR, bufR, echoDiffOffset[1][1], echoDiffAllocMask[1][1], echoDiffWriteIdx[1][1],
                             static_cast<float> (echoDiffBaseLen[1][1]) * sz - sin0 * modSpan * 0.45f, inApG);
        }

        // Stage 2: 8-Line Modulated Hadamard FDN with per-line HF/LF damping shelves
       #if MEGADELAY_NEON
        alignas (16) float yArr[8];
        if (isStaticFdn)
        {
            for (int ln = 0; ln < 8; ++ln)
            {
                const auto lnu = static_cast<size_t> (ln);
                yArr[ln] = readConstCubic (fdnLines[ln], fdnAllocMask[lnu], fdnWriteIdx[lnu], staticFdnSpec[ln]);
            }
        }
        else
        {
            const float diagA = 0.70710678f * (sin0 + cos0);
            const float diagB = 0.70710678f * (sin0 - cos0);
            const float32x4_t vMod0 = { sin0, cos0, -sin0, -cos0 };
            const float32x4_t vMod1 = { diagA, diagB, diagA, diagB };
            const float32x4_t vDel0 = vfmaq_n_f32 (vmulq_n_f32 (vBase0, sz), vMod0, modSpan);
            const float32x4_t vDel1 = vfmaq_n_f32 (vmulq_n_f32 (vBase1, sz), vMod1, modSpan);
            alignas (16) float delArr[8];
            vst1q_f32 (delArr,     vDel0);
            vst1q_f32 (delArr + 4, vDel1);
            for (int ln = 0; ln < 8; ++ln)
            {
                const auto lnu = static_cast<size_t> (ln);
                yArr[ln] = readCubic (fdnLines[ln], fdnAllocMask[lnu], fdnWriteIdx[lnu], delArr[ln]);
            }
        }

        const float32x4_t vY0 = vld1q_f32 (yArr);
        const float32x4_t vY1 = vld1q_f32 (yArr + 4);
        vLp0 = vfmaq_f32 (vLp0, vDampLp, vsubq_f32 (vY0, vLp0));
        vLp1 = vfmaq_f32 (vLp1, vDampLp, vsubq_f32 (vY1, vLp1));
        vHp0 = vfmaq_f32 (vHp0, vDampHp, vsubq_f32 (vLp0, vHp0));
        vHp1 = vfmaq_f32 (vHp1, vDampHp, vsubq_f32 (vLp1, vHp1));
        const float32x4_t vTap0 = vsubq_f32 (vLp0, vHp0);
        const float32x4_t vTap1 = vsubq_f32 (vLp1, vHp1);

        // Unitary 8x8 Walsh-Hadamard butterfly in 4-wide NEON
        // Stage A: (0+1, 0-1, 2+3, 2-3) and (4+5, 4-5, 6+7, 6-7)
        const float32x4_t vSignOdd = { 1.0f, -1.0f, 1.0f, -1.0f };
        const float32x4_t vTap0Swap = vrev64q_f32 (vTap0);
        const float32x4_t vTap1Swap = vrev64q_f32 (vTap1);
        const float32x4_t vA0 = vaddq_f32 (vmulq_f32 (vTap0, vSignOdd), vTap0Swap); // [t0+t1, t0-t1, t2+t3, t2-t3]
        const float32x4_t vA1 = vaddq_f32 (vmulq_f32 (vTap1, vSignOdd), vTap1Swap); // [t4+t5, t4-t5, t6+t7, t6-t7]
        // Stage B: (a0+a2, a1+a3, a0-a2, a1-a3) via 64-bit half-swap
        const float32x4_t vA0HiLo = vcombine_f32 (vget_high_f32 (vA0), vget_low_f32 (vA0));
        const float32x4_t vA1HiLo = vcombine_f32 (vget_high_f32 (vA1), vget_low_f32 (vA1));
        const float32x4_t vSignHi = { 1.0f, 1.0f, -1.0f, -1.0f };
        const float32x4_t vB0 = vaddq_f32 (vA0HiLo, vmulq_f32 (vA0, vSignHi)); // [a2+a0, a3+a1, a0-a2, a1-a3]
        const float32x4_t vB1 = vaddq_f32 (vA1HiLo, vmulq_f32 (vA1, vSignHi));
        // Stage C: (b0+b4, b1+b5, b2+b6, b3+b7) and (b0-b4, b1-b5, b2-b6, b3-b7) * (kInvSqrt8 * fdnFb)
        const float injL = dL * 0.5f;
        const float injR = dR * 0.5f;
        const float32x4_t vIn0 = { +injL, +injR, -injL, -injR };
        const float32x4_t vIn1 = { +injL, -injR, -injL, +injR };
        const float32x4_t vWr0 = vfmaq_f32 (vIn0, vaddq_f32 (vB0, vB1), vFdnScale);
        const float32x4_t vWr1 = vfmaq_f32 (vIn1, vsubq_f32 (vB0, vB1), vFdnScale);

        alignas (16) float wrArr[8];
        vst1q_f32 (wrArr,     vWr0);
        vst1q_f32 (wrArr + 4, vWr1);
        for (int ln = 0; ln < 8; ++ln)
        {
            const auto lnu = static_cast<size_t> (ln);
            fdnLines[ln][fdnWriteIdx[lnu]] = wrArr[ln];
            fdnWriteIdx[lnu] = (fdnWriteIdx[lnu] + 1) & fdnAllocMask[lnu];
        }

        // Decorrelated stereo tapout from orthogonal even/odd FDN channels
        const float32x4_t vOutMaskL = { 0.50f, 0.0f, -0.50f, 0.0f };
        const float32x4_t vOutMaskR0 = { 0.0f, 0.50f, 0.0f, -0.50f };
        const float32x4_t vOutMaskR1 = { 0.0f, -0.50f, 0.0f, 0.50f };
        const float outFdnL = vaddvq_f32 (vmulq_f32 (vaddq_f32 (vTap0, vTap1), vOutMaskL));
        const float outFdnR = vaddvq_f32 (vaddq_f32 (vmulq_f32 (vTap0, vOutMaskR0), vmulq_f32 (vTap1, vOutMaskR1)));
       #elif MEGADELAY_SSE2
        alignas (16) float yArr[8];
        if (isStaticFdn)
        {
            for (int ln = 0; ln < 8; ++ln)
            {
                const auto lnu = static_cast<size_t> (ln);
                yArr[ln] = readConstCubic (fdnLines[ln], fdnAllocMask[lnu], fdnWriteIdx[lnu], staticFdnSpec[ln]);
            }
        }
        else
        {
            const float diagA = 0.70710678f * (sin0 + cos0);
            const float diagB = 0.70710678f * (sin0 - cos0);
            const __m128 vSz = _mm_set1_ps (sz);
            const __m128 vModSpan = _mm_set1_ps (modSpan);
            const __m128 vMod0 = _mm_setr_ps (sin0, cos0, -sin0, -cos0);
            const __m128 vMod1 = _mm_setr_ps (diagA, diagB, diagA, diagB);
            const __m128 vDel0 = _mm_add_ps (_mm_mul_ps (vBase0, vSz), _mm_mul_ps (vMod0, vModSpan));
            const __m128 vDel1 = _mm_add_ps (_mm_mul_ps (vBase1, vSz), _mm_mul_ps (vMod1, vModSpan));
            alignas (16) float delArr[8];
            _mm_store_ps (delArr,     vDel0);
            _mm_store_ps (delArr + 4, vDel1);
            for (int ln = 0; ln < 8; ++ln)
            {
                const auto lnu = static_cast<size_t> (ln);
                yArr[ln] = readCubic (fdnLines[ln], fdnAllocMask[lnu], fdnWriteIdx[lnu], delArr[ln]);
            }
        }

        const __m128 vY0 = _mm_load_ps (yArr);
        const __m128 vY1 = _mm_load_ps (yArr + 4);
        vLp0 = _mm_add_ps (vLp0, _mm_mul_ps (vDampLp, _mm_sub_ps (vY0, vLp0)));
        vLp1 = _mm_add_ps (vLp1, _mm_mul_ps (vDampLp, _mm_sub_ps (vY1, vLp1)));
        vHp0 = _mm_add_ps (vHp0, _mm_mul_ps (vDampHp, _mm_sub_ps (vLp0, vHp0)));
        vHp1 = _mm_add_ps (vHp1, _mm_mul_ps (vDampHp, _mm_sub_ps (vLp1, vHp1)));
        const __m128 vTap0 = _mm_sub_ps (vLp0, vHp0);
        const __m128 vTap1 = _mm_sub_ps (vLp1, vHp1);

        // Unitary 8x8 Walsh-Hadamard butterfly in 4-wide SSE2
        const __m128 vTap0Swap = _mm_shuffle_ps (vTap0, vTap0, _MM_SHUFFLE (2, 3, 0, 1));
        const __m128 vTap1Swap = _mm_shuffle_ps (vTap1, vTap1, _MM_SHUFFLE (2, 3, 0, 1));
        const __m128 vA0 = _mm_add_ps (_mm_mul_ps (vTap0, vSignOdd), vTap0Swap);
        const __m128 vA1 = _mm_add_ps (_mm_mul_ps (vTap1, vSignOdd), vTap1Swap);
        const __m128 vA0HiLo = _mm_shuffle_ps (vA0, vA0, _MM_SHUFFLE (1, 0, 3, 2));
        const __m128 vA1HiLo = _mm_shuffle_ps (vA1, vA1, _MM_SHUFFLE (1, 0, 3, 2));
        const __m128 vB0 = _mm_add_ps (vA0HiLo, _mm_mul_ps (vA0, vSignHi));
        const __m128 vB1 = _mm_add_ps (vA1HiLo, _mm_mul_ps (vA1, vSignHi));

        const float injL = dL * 0.5f;
        const float injR = dR * 0.5f;
        const __m128 vIn0 = _mm_setr_ps (+injL, +injR, -injL, -injR);
        const __m128 vIn1 = _mm_setr_ps (+injL, -injR, -injL, +injR);
        const __m128 vWr0 = _mm_add_ps (vIn0, _mm_mul_ps (_mm_add_ps (vB0, vB1), vFdnScale));
        const __m128 vWr1 = _mm_add_ps (vIn1, _mm_mul_ps (_mm_sub_ps (vB0, vB1), vFdnScale));

        alignas (16) float wrArr[8];
        _mm_store_ps (wrArr,     vWr0);
        _mm_store_ps (wrArr + 4, vWr1);
        for (int ln = 0; ln < 8; ++ln)
        {
            const auto lnu = static_cast<size_t> (ln);
            fdnLines[ln][fdnWriteIdx[lnu]] = wrArr[ln];
            fdnWriteIdx[lnu] = (fdnWriteIdx[lnu] + 1) & fdnAllocMask[lnu];
        }

        const __m128 vOutL = _mm_mul_ps (_mm_add_ps (vTap0, vTap1), vOutMaskL);
        const __m128 vOutR = _mm_add_ps (_mm_mul_ps (vTap0, vOutMaskR0), _mm_mul_ps (vTap1, vOutMaskR1));
        __m128 sL = _mm_add_ps (vOutL, _mm_movehl_ps (vOutL, vOutL));
        sL = _mm_add_ss (sL, _mm_shuffle_ps (sL, sL, 1));
        __m128 sR = _mm_add_ps (vOutR, _mm_movehl_ps (vOutR, vOutR));
        sR = _mm_add_ss (sR, _mm_shuffle_ps (sR, sR, 1));
        const float outFdnL = _mm_cvtss_f32 (sL);
        const float outFdnR = _mm_cvtss_f32 (sR);
       #else
        float tap[kNumFdnLines];
        for (int ln = 0; ln < kNumFdnLines; ++ln)
        {
            const auto lnu = static_cast<size_t> (ln);
            const float lfo = (ln & 1) ? ((ln & 2) ? -cos0 : cos0) : ((ln & 2) ? -sin0 : sin0);
            const float lfo2 = (ln >= 4) ? (0.70710678f * (sin0 + ((ln & 1) ? -cos0 : cos0))) : lfo;
            const float delaySamp = static_cast<float> (fdnBaseLen[lnu]) * sz + lfo2 * modSpan;
            const float y = readCubic (fdnLines[ln], fdnAllocMask[lnu], fdnWriteIdx[lnu], delaySamp);
            // Frequency-dependent decay damping: 6.8 kHz HF LP + 75 Hz LF HP
            fdnLpState[lnu] += dampLpC * (y - fdnLpState[lnu]);
            const float lpY = fdnLpState[lnu];
            fdnHpState[lnu] += dampHpC * (lpY - fdnHpState[lnu]);
            tap[ln] = lpY - fdnHpState[lnu];
        }

        // Unitary 8x8 Walsh-Hadamard butterfly (energy-preserving maximal diffusion)
        float m[kNumFdnLines];
        const float a0 = tap[0] + tap[1], a1 = tap[0] - tap[1];
        const float a2 = tap[2] + tap[3], a3 = tap[2] - tap[3];
        const float a4 = tap[4] + tap[5], a5 = tap[4] - tap[5];
        const float a6 = tap[6] + tap[7], a7 = tap[6] - tap[7];
        const float b0 = a0 + a2, b1 = a1 + a3, b2 = a0 - a2, b3 = a1 - a3;
        const float b4 = a4 + a6, b5 = a5 + a7, b6 = a4 - a6, b7 = a5 - a7;
        m[0] = (b0 + b4) * kInvSqrt8; m[4] = (b0 - b4) * kInvSqrt8;
        m[1] = (b1 + b5) * kInvSqrt8; m[5] = (b1 - b5) * kInvSqrt8;
        m[2] = (b2 + b6) * kInvSqrt8; m[6] = (b2 - b6) * kInvSqrt8;
        m[3] = (b3 + b7) * kInvSqrt8; m[7] = (b3 - b7) * kInvSqrt8;

        const float injL = dL * 0.5f;
        const float injR = dR * 0.5f;
        const float inVec[kNumFdnLines] = { +injL, +injR, -injL, -injR, +injL, -injR, -injL, +injR };
        for (int ln = 0; ln < kNumFdnLines; ++ln)
        {
            const auto lnu = static_cast<size_t> (ln);
            fdnLines[ln][fdnWriteIdx[lnu]] = inVec[ln] + m[ln] * fdnFb;
            fdnWriteIdx[lnu] = (fdnWriteIdx[lnu] + 1) & fdnAllocMask[lnu];
        }

        // Decorrelated stereo tapout from orthogonal even/odd FDN channels
        const float outFdnL = 0.50f * (tap[0] - tap[2] + tap[4] - tap[6]);
        const float outFdnR = 0.50f * (tap[1] - tap[3] - tap[5] + tap[7]);
       #endif

        wL[i] = inL * dryKeep + outFdnL * diffGain;
        wR[i] = inR * dryKeep + outFdnR * diffGain;
    }
   #if MEGADELAY_NEON
    vst1q_f32 (fdnLpState.data(),     vLp0);
    vst1q_f32 (fdnLpState.data() + 4, vLp1);
    vst1q_f32 (fdnHpState.data(),     vHp0);
    vst1q_f32 (fdnHpState.data() + 4, vHp1);
   #elif MEGADELAY_SSE2
    _mm_storeu_ps (fdnLpState.data(),     vLp0);
    _mm_storeu_ps (fdnLpState.data() + 4, vLp1);
    _mm_storeu_ps (fdnHpState.data(),     vHp0);
    _mm_storeu_ps (fdnHpState.data() + 4, vHp1);
   #endif
    sanitizeBlockIfNeeded (wL, wR, numSamples);
}

void Layer4Safety::processFeedbackReturn (juce::AudioBuffer<float>& fbBuffer,
                                          int numSamples,
                                          float feedbackAmount,
                                          bool fbCompressorEnabled,
                                          int stereoMode,
                                          float fbPolarity,
                                          float crossFeedback,
                                          float recursivePan,
                                          bool hqOversample,
                                          float bassMonoHz)
{
    if (numSamples <= 0)
        return;

    const float targetFb    = juce::jlimit (0.0f, 1.2f, feedbackAmount);
    const float targetPol   = juce::jlimit (-1.0f, 1.0f, fbPolarity);
    const float targetCross = juce::jlimit (0.0f, 1.0f, crossFeedback);

    if (needsFeedbackSnap)
    {
        smoothFeedback.setCurrentAndTargetValue (targetFb);
        smoothFbPolarity.setCurrentAndTargetValue (targetPol);
        smoothCrossFb.setCurrentAndTargetValue (targetCross);
        needsFeedbackSnap = false;
    }
    else
    {
        smoothFeedback.setTargetValue (targetFb);
        smoothFbPolarity.setTargetValue (targetPol);
        smoothCrossFb.setTargetValue (targetCross);
    }

    float* l = fbBuffer.getWritePointer (0);
    float* r = fbBuffer.getWritePointer (1);

    if (! smoothFeedback.isSmoothing() && targetFb <= 1.0e-5f && smoothFeedback.getCurrentValue() <= 1.0e-5f)
    {
        std::fill (l, l + numSamples, 0.0f);
        std::fill (r, r + numSamples, 0.0f);
        smoothFbPolarity.skip (numSamples);
        smoothCrossFb.skip (numSamples);
        return;
    }

    const float fbCompAtt = cachedFbCompAtt;
    const float fbCompRel = cachedFbCompRel;

    const bool useRecPan = std::abs (recursivePan) > 0.001f;
    const float rp = juce::jlimit (-1.0f, 1.0f, recursivePan);
    const float rpCos = useRecPan ? std::cos (rp * 0.42f) : 1.0f;
    const float rpSin = useRecPan ? std::sin (rp * 0.42f) : 0.0f;
    const float tiltL = useRecPan ? juce::jlimit (0.55f, 1.25f, 1.0f - rp * 0.35f) : 1.0f;
    const float tiltR = useRecPan ? juce::jlimit (0.55f, 1.25f, 1.0f + rp * 0.35f) : 1.0f;
    const float rpNorm = useRecPan ? (1.0f / std::sqrt (0.5f * (tiltL * tiltL + tiltR * tiltR))) : 1.0f;

    const bool useBassMono = (bassMonoHz >= 15.0f);
    if (useBassMono)
    {
        const float clampedHz = juce::jlimit (15.0f, 300.0f, bassMonoHz);
        if (std::abs (clampedHz - cachedFbBassMonoHz) > 0.5f)
        {
            fbSideHp.setHighpass (currentSampleRate, clampedHz, 0.70710678f);
            cachedFbBassMonoHz = clampedHz;
        }
    }
    else if (cachedFbBassMonoHz > 0.0f)
    {
        fbSideHp.reset();
        cachedFbBassMonoHz = -1.0f;
    }

    const bool useHqFb = hqOversample && (numSamples <= kMaxInternalChunk);
    if (useHqFb != lastHqFbActive)
    {
        fbOversampler.reset();
        fbAdaa[0].reset();
        fbAdaa[1].reset();
        lastHqFbActive = useHqFb;
    }

    for (int i = 0; i < numSamples; ++i)
    {
        const float fb = smoothFeedback.getNextValue() * smoothFbPolarity.getNextValue();
        const float cFb = smoothCrossFb.getNextValue();
        float rawL = sanitizeSample (l[i]);
        float rawR = sanitizeSample (r[i]);

        if (stereoMode == 1) // PingPong: swap L <-> R on every recirculation pass
        {
            std::swap (rawL, rawR);
        }
        else if (stereoMode == 2) // CrissX: stereo cross-coupled ping-pong
        {
            const float nextL = 0.8f * rawR + 0.2f * rawL;
            const float nextR = 0.8f * rawL + 0.2f * rawR;
            rawL = nextL;
            rawR = nextR;
        }

        if (cFb > 0.0005f) // Eurorack stereo cross-feedback matrix (Venus Veno-Echo / WMD DPLR)
        {
            const float nextL = (1.0f - cFb) * rawL + cFb * rawR;
            const float nextR = (1.0f - cFb) * rawR + cFb * rawL;
            rawL = nextL;
            rawR = nextR;
        }

        if (useRecPan) // Lexicon PCM 70 recursive feedback panning (energy-normalized)
        {
            const float rotL = (rpCos * rawL - rpSin * rawR) * tiltL * rpNorm;
            const float rotR = (rpSin * rawL + rpCos * rawR) * tiltR * rpNorm;
            rawL = rotL;
            rawR = rotR;
        }

        if (useBassMono) // Collapse low-end Side energy to center so wide feedback stays tight in a mix
        {
            const float mid  = 0.5f * (rawL + rawR);
            const float side = fbSideHp.processSample (0, 0.5f * (rawL - rawR));
            rawL = mid + side;
            rawR = mid - side;
        }

        float inL = rawL * fb;
        float inR = rawR * fb;

        if (fbCompressorEnabled)
        {
            const float pk = juce::jmax (std::abs (inL), std::abs (inR));
            fbCompEnv = (pk > fbCompEnv) ? (fbCompAtt * fbCompEnv + (1.0f - fbCompAtt) * pk)
                                         : (fbCompRel * fbCompEnv + (1.0f - fbCompRel) * pk);
            constexpr float kThresh = 0.35f; // ~ -9 dBFS
            if (fbCompEnv > kThresh)
            {
                const float overRatio = kThresh / juce::jmax (kThresh, kThresh + (fbCompEnv - kThresh) * 0.78f);
                inL *= overRatio;
                inR *= overRatio;
            }
        }

        const float dcL = sanitizeSample (dcBlockFb[0].processSample (inL));
        const float dcR = sanitizeSample (dcBlockFb[1].processSample (inR));
        if (useHqFb)
        {
            l[i] = dcL;
            r[i] = dcR;
        }
        else
        {
            l[i] = fbAdaa[0].process (dcL);
            r[i] = fbAdaa[1].process (dcR);
        }
    }

    if (useHqFb)
    {
        juce::dsp::AudioBlock<float> fbBlk (fbBuffer.getArrayOfWritePointers(), 2, static_cast<size_t> (numSamples));
        auto upBlk = fbOversampler.processSamplesUp (fbBlk);
        const int upN = static_cast<int> (upBlk.getNumSamples());
        float* upL = upBlk.getChannelPointer (0);
        float* upR = upBlk.getChannelPointer (1);
        for (int k = 0; k < upN; ++k)
        {
            upL[k] = fbAdaa[0].process (upL[k]);
            upR[k] = fbAdaa[1].process (upR[k]);
        }
        fbOversampler.processSamplesDown (fbBlk);
    }

    if (useBassMono)
        fbSideHp.flushDenormals();
    dcBlockFb[0].snapToZero();
    dcBlockFb[1].snapToZero();
}

void Layer4Safety::processMasterOutput (juce::AudioBuffer<float>& outBuffer,
                                        const juce::AudioBuffer<float>& dryBuffer,
                                        const juce::AudioBuffer<float>& wetBuffer,
                                        int numSamples,
                                        float mixAmount,
                                        bool killDry,
                                        float duckAmount,
                                        int stereoMode,
                                        float stereoWidth,
                                        int wetPhaseMode,
                                        float autopanRateHz,
                                        float autopanDepth,
                                        bool companderOn,
                                        float masterFuzz,
                                        const juce::AudioBuffer<float>* duckKeyBuffer,
                                        bool hqOversample,
                                        float bassMonoHz,
                                        bool duckMidFocus,
                                        float outGainDb)
{
    if (numSamples <= 0)
        return;

    const float targetMix   = juce::jlimit (0.0f, 1.0f, mixAmount);
    const float targetDry   = killDry ? 0.0f : 1.0f;
    const float safeDuck    = juce::jlimit (0.0f, 1.0f, duckAmount);
    const float targetWidth = juce::jlimit (-1.0f, 2.0f, stereoWidth);
    const float safePanDepth = juce::jlimit (0.0f, 1.0f, autopanDepth);
    const float safeOutDb   = juce::jlimit (-24.0f, 12.0f, outGainDb);
    const float targetTrim  = (std::abs (safeOutDb) < 0.01f) ? 1.0f : juce::Decibels::decibelsToGain (safeOutDb);

    if (needsOutputSnap)
    {
        smoothMix.setCurrentAndTargetValue (targetMix);
        smoothDryGain.setCurrentAndTargetValue (targetDry);
        smoothStereoWidth.setCurrentAndTargetValue (targetWidth);
        smoothOutTrimGain.setCurrentAndTargetValue (targetTrim);
        needsOutputSnap = false;
    }
    else
    {
        smoothMix.setTargetValue (targetMix);
        smoothDryGain.setTargetValue (targetDry);
        smoothStereoWidth.setTargetValue (targetWidth);
        smoothOutTrimGain.setTargetValue (targetTrim);
    }

    float* outL = outBuffer.getWritePointer (0);
    float* outR = outBuffer.getWritePointer (1);
    const float* dryL = dryBuffer.getReadPointer (0);
    const float* dryR = dryBuffer.getReadPointer (1);
    const bool useDuckKey = (duckKeyBuffer != nullptr
                             && duckKeyBuffer->getNumChannels() >= 2
                             && duckKeyBuffer->getNumSamples() >= numSamples);
    const float* duckKeyL = useDuckKey ? duckKeyBuffer->getReadPointer (0) : dryL;
    const float* duckKeyR = useDuckKey ? duckKeyBuffer->getReadPointer (1) : dryR;
    const float* wetL = wetBuffer.getReadPointer (0);
    const float* wetR = wetBuffer.getReadPointer (1);

    const bool useDimWidener = (stereoMode == 5) && (dimBuffer.getNumSamples() >= dimBufLen) && (dimBufLen > 8);
    float* dimL = useDimWidener ? dimBuffer.getWritePointer (0) : nullptr;
    float* dimR = useDimWidener ? dimBuffer.getWritePointer (1) : nullptr;
    const double sr = currentSampleRate > 0.0 ? currentSampleRate : 44100.0;
    const double dimIncA = 0.43 / sr;
    const double dimIncB = 0.57 / sr;
    const float dimBaseSamp = static_cast<float> (sr * 0.0068);
    const float dimDepthSamp = static_cast<float> (sr * 0.0019);
    const float hpCrossCoeff = cachedHpCrossCoeff;
    const float duckAtt = cachedDuckAtt;
    const float duckRel = cachedDuckRel;
    const float expAtt  = cachedExpAtt;
    const float expRel  = cachedExpRel;
    const double apInc  = juce::MathConstants<double>::twoPi * juce::jlimit (0.05, 8.0, static_cast<double> (autopanRateHz)) / sr;

    const bool useMasterFuzz = (masterFuzz > 0.001f);
    const float fuzzAmt = useMasterFuzz ? juce::jlimit (0.0f, 1.0f, masterFuzz) : 0.0f;
    const float fuzzDrive = useMasterFuzz ? (1.0f + fuzzAmt * fuzzAmt * 18.0f) : 1.0f;
    const float fuzzComp = useMasterFuzz ? (1.0f / (1.0f + 0.34f * std::sqrt (fuzzDrive - 1.0f))) : 1.0f;
    // Compile-time constant = tanh(0.14) - 0.14 * tanh(0.14 * 2.4); avoids function-local static guard on audio thread.
    constexpr float fuzzBiasRef = 0.09379759f;

    const bool useHqFuzz = useMasterFuzz && hqOversample && (numSamples <= kMaxInternalChunk);
    if (useHqFuzz != lastHqFuzzActive)
    {
        fuzzOversampler.reset();
        fuzzDryAlignL.fill (0.0f);
        fuzzDryAlignR.fill (0.0f);
        fuzzDryAlignWp = 0;
        fuzzAdaaMain[0].reset(); fuzzAdaaMain[1].reset();
        fuzzAdaaHarm[0].reset(); fuzzAdaaHarm[1].reset();
        lastHqFuzzActive = useHqFuzz;
    }

    const bool useWetBassMono = (bassMonoHz >= 15.0f);
    if (useWetBassMono)
    {
        const float clampedHz = juce::jlimit (15.0f, 300.0f, bassMonoHz);
        if (std::abs (clampedHz - cachedWetBassMonoHz) > 0.5f)
        {
            wetSideHp.setHighpass (sr, clampedHz, 0.70710678f);
            cachedWetBassMonoHz = clampedHz;
        }
    }
    else if (cachedWetBassMonoHz > 0.0f)
    {
        wetSideHp.reset();
        cachedWetBassMonoHz = -1.0f;
    }

    const bool useMidDuck = duckMidFocus && (safeDuck > 0.001f);
    if (useMidDuck != lastDuckMidFocus)
    {
        duckMidBp.reset();
        lastDuckMidFocus = useMidDuck;
    }

    const float wetSignL = (wetPhaseMode == 1) ? -1.0f : 1.0f;
    const float wetSignR = (wetPhaseMode == 1 || wetPhaseMode == 2) ? -1.0f : 1.0f;

    const int dBufLen = dimBufLen;
    auto readDimInterp = [dBufLen] (const float* ring, int wPos, float dSamp) noexcept -> float
    {
        const float clamped = juce::jlimit (1.0f, static_cast<float> (dBufLen - 4), dSamp);
        const int d0 = static_cast<int> (clamped);
        const float frac = clamped - static_cast<float> (d0);
        int i0 = wPos - d0;
        if (i0 < 0) i0 += dBufLen;
        const int i1 = (i0 == 0) ? (dBufLen - 1) : (i0 - 1);
        return ring[i0] * (1.0f - frac) + ring[i1] * frac;
    };

    auto softKneeLimit = [] (float x) noexcept -> float
    {
        // Transparent unity gain up to -0.9 dBFS (0.90f), C1 smooth knee above 0.90f asymptoting to 1.05f before limiter
        const float ax = std::abs (x);
        if (ax <= 0.90f)
            return x;
        const float over = (ax - 0.90f) * (1.0f / 0.15f);
        const float shaped = 0.90f + 0.15f * fastTanh (over);
        return (x >= 0.0f) ? shaped : -shaped;
    };

    float prePeak = 0.0f;
    float minDuckGain = 1.0f;

    const bool isCleanMasterFastPath = (safeDuck <= 0.001f) && ! companderOn && ! useDimWidener
                                    && (safePanDepth <= 0.001f) && ! useWetBassMono && ! useMasterFuzz
                                    && ! smoothMix.isSmoothing() && ! smoothDryGain.isSmoothing()
                                    && ! smoothStereoWidth.isSmoothing() && ! smoothOutTrimGain.isSmoothing()
                                    && std::abs (smoothStereoWidth.getCurrentValue() - 1.0f) <= 1.0e-5f;

    if (isCleanMasterFastPath)
    {
        const float trimG = smoothOutTrimGain.getCurrentValue();
        const float dryG  = smoothDryGain.getCurrentValue() * trimG;
        const float wetGL = smoothMix.getCurrentValue() * wetSignL * trimG;
        const float wetGR = smoothMix.getCurrentValue() * wetSignR * trimG;
        const float dcR = dcBlockOut[0].r;
        float x1L = dcBlockOut[0].x1, y1L = dcBlockOut[0].y1;
        float x1R = dcBlockOut[1].x1, y1R = dcBlockOut[1].y1;

        for (int i = 0; i < numSamples; ++i)
        {
            const float dL = dryL[i];
            const float dR = dryR[i];
            const float wL = wetL[i];
            const float wR = wetR[i];
            float mL = dL * dryG + wL * wetGL;
            float mR = dR * dryG + wR * wetGR;
            // IEEE-754 branch: !(abs <= 16) catches NaN, Inf, and huge spikes without extra memory passes.
            if (! (std::abs (mL) <= 16.0f)) mL = sanitizeSample (dL) * dryG + sanitizeSample (wL) * wetGL;
            if (! (std::abs (mR) <= 16.0f)) mR = sanitizeSample (dR) * dryG + sanitizeSample (wR) * wetGR;
            const float dcL = mL - x1L + dcR * y1L;
            x1L = mL; y1L = dcL;
            const float dcRVal = mR - x1R + dcR * y1R;
            x1R = mR; y1R = dcRVal;
            prePeak = juce::jmax (prePeak, std::abs (dcL), std::abs (dcRVal));
            outL[i] = softKneeLimit (dcL);
            outR[i] = softKneeLimit (dcRVal);
        }
        dcBlockOut[0].x1 = x1L; dcBlockOut[0].y1 = y1L;
        dcBlockOut[1].x1 = x1R; dcBlockOut[1].y1 = y1R;
        dcBlockOut[0].snapToZero();
        dcBlockOut[1].snapToZero();
        sanitizeBlockIfNeeded (outL, outR, numSamples);
    }
    else
    {
        // Quadrature oscillator for autopan (eliminates per-sample libm std::sin)
        float apSin = (safePanDepth > 0.001f) ? static_cast<float> (std::sin (autopanPhase)) : 0.0f;
        float apCos = (safePanDepth > 0.001f) ? static_cast<float> (std::cos (autopanPhase)) : 1.0f;
        const float apIncS = (safePanDepth > 0.001f) ? static_cast<float> (std::sin (apInc)) : 0.0f;
        const float apIncC = (safePanDepth > 0.001f) ? static_cast<float> (std::cos (apInc)) : 1.0f;
        if (safePanDepth > 0.001f)
        {
            autopanPhase += apInc * static_cast<double> (numSamples);
            autopanPhase -= std::floor (autopanPhase / juce::MathConstants<double>::twoPi) * juce::MathConstants<double>::twoPi;
        }

        for (int i = 0; i < numSamples; ++i)
        {
            const float dL = sanitizeSample (dryL[i]);
            const float dR = sanitizeSample (dryR[i]);

            float duckGain = 1.0f;
            if (safeDuck > 0.001f)
            {
                const float keyL = sanitizeSample (duckKeyL[i]);
                const float keyR = sanitizeSample (duckKeyR[i]);
                const float dryPk = juce::jmax (std::abs (keyL), std::abs (keyR));
                duckEnv = (dryPk > duckEnv) ? (duckAtt * duckEnv + (1.0f - duckAtt) * dryPk)
                                            : (duckRel * duckEnv + (1.0f - duckRel) * dryPk);
                duckGain = 1.0f / (1.0f + safeDuck * duckEnv * 9.0f);
                if (duckGain < minDuckGain)
                    minDuckGain = duckGain;
            }

            const float baseMixG = smoothMix.getNextValue();
            const float wetG = useMidDuck ? baseMixG : (baseMixG * duckGain);
            const float dryG = smoothDryGain.getNextValue();
            const float widthG = smoothStereoWidth.getNextValue();

            float wL = sanitizeSample (wetL[i]);
            float wR = sanitizeSample (wetR[i]);

            if (useMidDuck)
            {
                const float midL = duckMidBp.processSample (0, wL);
                const float midR = duckMidBp.processSample (1, wR);
                const float outerL = wL - midL;
                const float outerR = wR - midR;
                const float outerDuck = 1.0f - 0.25f * (1.0f - duckGain);
                wL = outerL * outerDuck + midL * duckGain;
                wR = outerR * outerDuck + midR * duckGain;
            }

            if (companderOn)
            {
                const float pk = juce::jmax (std::abs (wL), std::abs (wR));
                companderOutEnv = (pk > companderOutEnv) ? (expAtt * companderOutEnv + (1.0f - expAtt) * pk)
                                                         : (expRel * companderOutEnv + (1.0f - expRel) * pk);
                const float eGain = juce::jlimit (0.18f, 1.65f, std::sqrt (juce::jmax (0.0324f, companderOutEnv * 2.8f)));
                wL *= eGain;
                wR *= eGain;
            }

            if (useDimWidener)
            {
                dimPhaseA += dimIncA;
                if (dimPhaseA >= 1.0) dimPhaseA -= 1.0;
                dimPhaseB += dimIncB;
                if (dimPhaseB >= 1.0) dimPhaseB -= 1.0;

                const float triA = static_cast<float> (4.0 * std::abs (dimPhaseA - 0.5) - 1.0);
                const float triB = static_cast<float> (4.0 * std::abs (dimPhaseB - 0.5) - 1.0);
                const float mod = 0.72f * triA + 0.28f * triB;

                dimL[dimWritePos] = wL;
                dimR[dimWritePos] = wR;

                const float modL = readDimInterp (dimL, dimWritePos, dimBaseSamp + dimDepthSamp * mod);
                const float modR = readDimInterp (dimR, dimWritePos, dimBaseSamp - dimDepthSamp * mod);

                dimCrossLp[0] += hpCrossCoeff * (modL - dimCrossLp[0]);
                dimCrossLp[1] += hpCrossCoeff * (modR - dimCrossLp[1]);
                const float hpL = modL - dimCrossLp[0];
                const float hpR = modR - dimCrossLp[1];

                wL = 0.72f * wL + 0.45f * modL - 0.24f * hpR;
                wR = 0.72f * wR + 0.45f * modR - 0.24f * hpL;

                if (++dimWritePos >= dimBufLen)
                    dimWritePos = 0;
            }

            if (safePanDepth > 0.001f)
            {
                const float nS = apSin * apIncC + apCos * apIncS;
                const float nC = apCos * apIncC - apSin * apIncS;
                apSin = nS; apCos = nC;
                const float p = safePanDepth * apSin;
                const float gL = std::sqrt (juce::jlimit (0.0f, 1.0f, 0.5f * (1.0f - p))) * 1.41421356f;
                const float gR = std::sqrt (juce::jlimit (0.0f, 1.0f, 0.5f * (1.0f + p))) * 1.41421356f;
                wL *= gL;
                wR *= gR;
            }

            if (std::abs (widthG - 1.0f) > 1.0e-5f)
            {
                const float mid  = 0.5f * (wL + wR);
                const float side = 0.5f * (wL - wR) * widthG;
                wL = mid + side;
                wR = mid - side;
            }

            if (useWetBassMono)
            {
                const float mid  = 0.5f * (wL + wR);
                const float side = wetSideHp.processSample (0, 0.5f * (wL - wR));
                wL = mid + side;
                wR = mid - side;
            }

            float mixedL = dL * dryG + wL * wetG * wetSignL;
            float mixedR = dR * dryG + wR * wetG * wetSignR;

            if (useMasterFuzz && ! useHqFuzz)
            {
                auto clipFuzzAdaa = [this, fuzzDrive, fuzzComp] (int ch, float x) noexcept -> float
                {
                    const size_t c = static_cast<size_t> (ch & 1);
                    const float d = x * fuzzDrive + 0.14f;
                    const float clipped = (fuzzAdaaMain[c].process (d) - 0.14f * fuzzAdaaHarm[c].process (d * 2.4f)) - fuzzBiasRef;
                    return juce::jlimit (-1.15f, 1.15f, clipped * 0.90f * fuzzComp);
                };
                mixedL = mixedL * (1.0f - fuzzAmt) + clipFuzzAdaa (0, mixedL) * fuzzAmt;
                mixedR = mixedR * (1.0f - fuzzAmt) + clipFuzzAdaa (1, mixedR) * fuzzAmt;
            }

            if (useHqFuzz)
            {
                outL[i] = mixedL;
                outR[i] = mixedR;
            }
            else
            {
                const float trimG = smoothOutTrimGain.getNextValue();
                const float dcL = sanitizeSample (dcBlockOut[0].processSample (sanitizeSample (mixedL * trimG)));
                const float dcR = sanitizeSample (dcBlockOut[1].processSample (sanitizeSample (mixedR * trimG)));
                prePeak = juce::jmax (prePeak, std::abs (dcL), std::abs (dcR));
                outL[i] = softKneeLimit (dcL);
                outR[i] = softKneeLimit (dcR);
            }
        }
    }

    if (useHqFuzz)
    {
        // Fractional-sample phase alignment of dry mix to match fuzzOversampler's exact polyphase IIR latency (eliminates comb filtering!)
        const float osLat = juce::jlimit (0.0f, static_cast<float> (kFuzzAlignRingSize - 4), fuzzOversampler.getLatencyInSamples());
        const int latInt = static_cast<int> (std::floor (osLat));
        const float latFrac = osLat - static_cast<float> (latInt);

        float dryMixCopyL[kMaxInternalChunk];
        float dryMixCopyR[kMaxInternalChunk];
        int wp = fuzzDryAlignWp;
        for (int i = 0; i < numSamples; ++i)
        {
            fuzzDryAlignL[static_cast<size_t> (wp)] = outL[i];
            fuzzDryAlignR[static_cast<size_t> (wp)] = outR[i];
            const int i0 = (wp - latInt) & kFuzzAlignRingMask;
            const int i1 = (wp - latInt - 1) & kFuzzAlignRingMask;
            if (latInt >= 1 && latFrac > 1.0e-5f)
            {
                const int im1 = (wp - latInt + 1) & kFuzzAlignRingMask;
                const int i2  = (wp - latInt - 2) & kFuzzAlignRingMask;
                auto lag4 = [latFrac] (float ym1, float y0, float y1, float y2) noexcept -> float
                {
                    const float c0 = y0;
                    const float c1 = y1 - (1.0f / 3.0f) * ym1 - 0.5f * y0 - (1.0f / 6.0f) * y2;
                    const float c2 = 0.5f * (ym1 + y1) - y0;
                    const float c3 = (1.0f / 6.0f) * (y2 - ym1) + 0.5f * (y0 - y1);
                    return ((c3 * latFrac + c2) * latFrac + c1) * latFrac + c0;
                };
                dryMixCopyL[i] = lag4 (fuzzDryAlignL[static_cast<size_t> (im1)], fuzzDryAlignL[static_cast<size_t> (i0)],
                                       fuzzDryAlignL[static_cast<size_t> (i1)],  fuzzDryAlignL[static_cast<size_t> (i2)]);
                dryMixCopyR[i] = lag4 (fuzzDryAlignR[static_cast<size_t> (im1)], fuzzDryAlignR[static_cast<size_t> (i0)],
                                       fuzzDryAlignR[static_cast<size_t> (i1)],  fuzzDryAlignR[static_cast<size_t> (i2)]);
            }
            else
            {
                dryMixCopyL[i] = fuzzDryAlignL[static_cast<size_t> (i0)] * (1.0f - latFrac) + fuzzDryAlignL[static_cast<size_t> (i1)] * latFrac;
                dryMixCopyR[i] = fuzzDryAlignR[static_cast<size_t> (i0)] * (1.0f - latFrac) + fuzzDryAlignR[static_cast<size_t> (i1)] * latFrac;
            }
            wp = (wp + 1) & kFuzzAlignRingMask;
        }
        fuzzDryAlignWp = wp;

        juce::dsp::AudioBlock<float> fzBlk (outBuffer.getArrayOfWritePointers(), 2, static_cast<size_t> (numSamples));
        auto upBlk = fuzzOversampler.processSamplesUp (fzBlk);
        const int upN = static_cast<int> (upBlk.getNumSamples());
        float* upL = upBlk.getChannelPointer (0);
        float* upR = upBlk.getChannelPointer (1);
        for (int k = 0; k < upN; ++k)
        {
            const float dL = upL[k] * fuzzDrive + 0.14f;
            const float dR = upR[k] * fuzzDrive + 0.14f;
            upL[k] = juce::jlimit (-1.15f, 1.15f, ((fuzzAdaaMain[0].process (dL) - 0.14f * fuzzAdaaHarm[0].process (dL * 2.4f)) - fuzzBiasRef) * 0.90f * fuzzComp);
            upR[k] = juce::jlimit (-1.15f, 1.15f, ((fuzzAdaaMain[1].process (dR) - 0.14f * fuzzAdaaHarm[1].process (dR * 2.4f)) - fuzzBiasRef) * 0.90f * fuzzComp);
        }
        fuzzOversampler.processSamplesDown (fzBlk);
        for (int i = 0; i < numSamples; ++i)
        {
            const float trimG = smoothOutTrimGain.getNextValue();
            const float blendedL = (dryMixCopyL[i] * (1.0f - fuzzAmt) + outL[i] * fuzzAmt) * trimG;
            const float blendedR = (dryMixCopyR[i] * (1.0f - fuzzAmt) + outR[i] * fuzzAmt) * trimG;
            const float dcL = sanitizeSample (dcBlockOut[0].processSample (sanitizeSample (blendedL)));
            const float dcR = sanitizeSample (dcBlockOut[1].processSample (sanitizeSample (blendedR)));
            prePeak = juce::jmax (prePeak, std::abs (dcL), std::abs (dcR));
            outL[i] = softKneeLimit (dcL);
            outR[i] = softKneeLimit (dcR);
        }
    }

    if (useWetBassMono)
        wetSideHp.flushDenormals();
    if (useMidDuck)
        duckMidBp.flushDenormals();

    const float maxDuckGrDb = (minDuckGain < 0.999f)
                                  ? juce::jlimit (0.0f, 24.0f, -20.0f * std::log10 (juce::jmax (1.0e-4f, minDuckGain)))
                                  : 0.0f;

    dcBlockOut[0].snapToZero();
    dcBlockOut[1].snapToZero();

    // Fast inline zero-latency stereo brickwall peak limiter (transparent unity below -0.3 dBFS, 50 ms release, zero log10/pow)
    float postPeakL = 0.0f;
    float postPeakR = 0.0f;
    const float ceilLim = brickwallCeiling;
    const float relC = limRelCoeff;
    float env = limEnv;
    if (prePeak <= ceilLim && env <= ceilLim + 1.0e-5f)
    {
        env = 0.0f;
        for (int i = 0; i < numSamples; ++i)
        {
            postPeakL = juce::jmax (postPeakL, std::abs (outL[i]));
            postPeakR = juce::jmax (postPeakR, std::abs (outR[i]));
        }
    }
    else
    {
        for (int i = 0; i < numSamples; ++i)
        {
            const float xL = outL[i];
            const float xR = outR[i];
            const float pk = juce::jmax (std::abs (xL), std::abs (xR));
            env = (pk > env) ? pk : (relC * env + (1.0f - relC) * pk);
            const float g = (env > ceilLim) ? (ceilLim / env) : 1.0f;
            const float yL = juce::jlimit (-ceilLim, ceilLim, xL * g);
            const float yR = juce::jlimit (-ceilLim, ceilLim, xR * g);
            outL[i] = yL;
            outR[i] = yR;
            postPeakL = juce::jmax (postPeakL, std::abs (yL));
            postPeakR = juce::jmax (postPeakR, std::abs (yR));
        }
        if (env < 1.0e-6f)
            env = 0.0f;
    }
    limEnv = env;
    const float postPeak = juce::jmax (postPeakL, postPeakR);

    auto atomicMax = [] (std::atomic<float>& target, float candidate) noexcept
    {
        if (! std::isfinite (candidate) || candidate <= 0.0f)
            return;
        float prev = target.load (std::memory_order_relaxed);
        while (candidate > prev
               && ! target.compare_exchange_weak (prev, candidate, std::memory_order_release, std::memory_order_relaxed))
        {}
    };

    atomicMax (outputPeakLinear, postPeak);
    atomicMax (outputPeakLinearL, postPeakL);
    atomicMax (outputPeakLinearR, postPeakR);
    if (prePeak > brickwallCeiling && prePeak > postPeak && postPeak > 1.0e-6f)
        atomicMax (gainReductionDb, juce::Decibels::gainToDecibels (prePeak / postPeak));
    if (maxDuckGrDb > 0.05f)
        atomicMax (duckGainReductionDb, maxDuckGrDb);
}

void Layer4Safety::processSpectralFx (juce::AudioBuffer<float>& wetBuffer,
                                      int numSamples,
                                      const SpectralFxConfig& cfg) noexcept
{
    if (numSamples <= 0)
        return;

    const double sr = currentSampleRate > 0.0 ? currentSampleRate : 48000.0;
    const double twoPi = juce::MathConstants<double>::twoPi;
    float* wL = wetBuffer.getWritePointer (0);
    float* wR = wetBuffer.getWritePointer (1);

    // 1. Bode / Raster 2 Linear Hz SSB Frequency Shifter (Shift-Once on wet output)
    const double shiftHz = juce::jlimit (-2000.0, 2000.0, static_cast<double> (cfg.freqShiftHz));
    const float shiftMix = juce::jlimit (0.0f, 1.0f, cfg.freqShiftMix);
    if (cfg.freqShiftMode == 0 && std::abs (shiftHz) > 0.01 && shiftMix > 0.0005f)
        wetHilbert.processStereoBlock (wL, wR, numSamples, shiftHz, shiftHz, sr, 1.0f - shiftMix, shiftMix);

    // 2. Valhalla Ghost Diffusion: opposite-sign L/R linear Hz detune blended with wet path
    const float ghostAmt = juce::jlimit (0.0f, 1.0f, cfg.ghostAmt);
    const double ghostHz = juce::jlimit (0.1, 40.0, static_cast<double> (cfg.ghostDetuneHz));
    if (ghostAmt > 0.0005f)
    {
        const float mixG = ghostAmt * 0.65f;
        ghostHilbert.processStereoBlock (wL, wR, numSamples, +ghostHz, -ghostHz, sr, 1.0f - mixG * 0.45f, mixG);
    }

    // 3. Barberpole Phaser / Dynamic Flanger / Through-Zero Flanger / Dynacord Vertical BBD Flange
    const int mode = juce::jlimit (0, 4, cfg.modMode);
    const float depth = juce::jlimit (0.0f, 1.0f, cfg.modDepth);
    const double rate = juce::jlimit (-5.0, 5.0, static_cast<double> (cfg.modRateHz));
    const float fb = juce::jlimit (-0.90f, 0.90f, cfg.modFeedback);

    if (mode == 1 && depth > 0.0005f) // Endless dual-bank 6-stage Barberpole Phaser (LUT + 4-wide SIMD)
    {
        sanitizeBlockIfNeeded (wL, wR, numSamples);
        const double inc = rate / sr;
        const float safeFb = fb * 0.78f;
        const float dryMix = 1.0f - depth;
        auto lookupAp = [this] (double p) noexcept -> float
        {
            const float pos = static_cast<float> (juce::jlimit (0.0, 1.0, p)) * 256.0f;
            const int i0 = juce::jlimit (0, 255, static_cast<int> (pos));
            const float frac = pos - static_cast<float> (i0);
            return barberApLut[static_cast<size_t> (i0)] * (1.0f - frac)
                 + barberApLut[static_cast<size_t> (i0 + 1)] * frac;
        };

       #if MEGADELAY_NEON
        float32x4_t x1Vec[kNumBarberStages], y1Vec[kNumBarberStages];
        for (size_t st = 0; st < kNumBarberStages; ++st)
        {
            x1Vec[st] = { barberX1[0][0][st], barberX1[0][1][st], barberX1[1][0][st], barberX1[1][1][st] };
            y1Vec[st] = { barberY1[0][0][st], barberY1[0][1][st], barberY1[1][0][st], barberY1[1][1][st] };
        }
        float fbL = barberFbPrev[0], fbR = barberFbPrev[1];
        float aA = 0.0f, aB = 0.0f;
        for (int i = 0; i < numSamples; ++i)
        {
            spectralModPhase += inc;
            spectralModPhase -= std::floor (spectralModPhase);
            const double pA = spectralModPhase;
            const double pB = pA + 0.5 - (pA >= 0.5 ? 1.0 : 0.0);
            if ((i & 7) == 0)
            {
                aA = lookupAp (pA);
                aB = lookupAp (pB);
            }
            const float wA = fastHannSq (pA);
            const float wB = 1.0f - wA;
            const float inL = wL[i], inR = wR[i];
            const float drvL = fastTanh (inL + fbL * safeFb);
            const float drvR = fastTanh (inR + fbR * safeFb);
            const float32x4_t vA = { aA, aA, aB, aB };
            float32x4_t vY = { drvL, drvR, drvL, drvR };
            for (size_t st = 0; st < kNumBarberStages; ++st)
            {
                const float32x4_t vN = vfmaq_f32 (x1Vec[st], vA, vsubq_f32 (vY, y1Vec[st]));
                x1Vec[st] = vY;
                y1Vec[st] = vN;
                vY = vN;
            }
            const float phL = vgetq_lane_f32 (vY, 0) * wA + vgetq_lane_f32 (vY, 2) * wB;
            const float phR = vgetq_lane_f32 (vY, 1) * wA + vgetq_lane_f32 (vY, 3) * wB;
            fbL = phL; fbR = phR;
            wL[i] = inL * dryMix + 0.5f * (inL + phL) * depth;
            wR[i] = inR * dryMix + 0.5f * (inR + phR) * depth;
        }
        barberFbPrev[0] = sanitizeSample (fbL);
        barberFbPrev[1] = sanitizeSample (fbR);
        for (size_t st = 0; st < kNumBarberStages; ++st)
        {
            auto flushS = [] (float v) noexcept { return (std::isfinite (v) && std::abs (v) >= 1.0e-18f) ? v : 0.0f; };
            barberX1[0][0][st] = flushS (vgetq_lane_f32 (x1Vec[st], 0));
            barberX1[0][1][st] = flushS (vgetq_lane_f32 (x1Vec[st], 1));
            barberX1[1][0][st] = flushS (vgetq_lane_f32 (x1Vec[st], 2));
            barberX1[1][1][st] = flushS (vgetq_lane_f32 (x1Vec[st], 3));
            barberY1[0][0][st] = flushS (vgetq_lane_f32 (y1Vec[st], 0));
            barberY1[0][1][st] = flushS (vgetq_lane_f32 (y1Vec[st], 1));
            barberY1[1][0][st] = flushS (vgetq_lane_f32 (y1Vec[st], 2));
            barberY1[1][1][st] = flushS (vgetq_lane_f32 (y1Vec[st], 3));
        }
       #elif MEGADELAY_SSE2
        __m128 x1Vec[kNumBarberStages], y1Vec[kNumBarberStages];
        for (size_t st = 0; st < kNumBarberStages; ++st)
        {
            x1Vec[st] = _mm_setr_ps (barberX1[0][0][st], barberX1[0][1][st], barberX1[1][0][st], barberX1[1][1][st]);
            y1Vec[st] = _mm_setr_ps (barberY1[0][0][st], barberY1[0][1][st], barberY1[1][0][st], barberY1[1][1][st]);
        }
        float fbL = barberFbPrev[0], fbR = barberFbPrev[1];
        float aA = 0.0f, aB = 0.0f;
        alignas (16) float tmp[4];
        for (int i = 0; i < numSamples; ++i)
        {
            spectralModPhase += inc;
            spectralModPhase -= std::floor (spectralModPhase);
            const double pA = spectralModPhase;
            const double pB = pA + 0.5 - (pA >= 0.5 ? 1.0 : 0.0);
            if ((i & 7) == 0)
            {
                aA = lookupAp (pA);
                aB = lookupAp (pB);
            }
            const float wA = fastHannSq (pA);
            const float wB = 1.0f - wA;
            const float inL = wL[i], inR = wR[i];
            const float drvL = fastTanh (inL + fbL * safeFb);
            const float drvR = fastTanh (inR + fbR * safeFb);
            const __m128 vA = _mm_setr_ps (aA, aA, aB, aB);
            __m128 vY = _mm_setr_ps (drvL, drvR, drvL, drvR);
            for (size_t st = 0; st < kNumBarberStages; ++st)
            {
                const __m128 vN = _mm_add_ps (_mm_mul_ps (vA, _mm_sub_ps (vY, y1Vec[st])), x1Vec[st]);
                x1Vec[st] = vY;
                y1Vec[st] = vN;
                vY = vN;
            }
            _mm_store_ps (tmp, vY);
            const float phL = tmp[0] * wA + tmp[2] * wB;
            const float phR = tmp[1] * wA + tmp[3] * wB;
            fbL = phL; fbR = phR;
            wL[i] = inL * dryMix + 0.5f * (inL + phL) * depth;
            wR[i] = inR * dryMix + 0.5f * (inR + phR) * depth;
        }
        barberFbPrev[0] = sanitizeSample (fbL);
        barberFbPrev[1] = sanitizeSample (fbR);
        for (size_t st = 0; st < kNumBarberStages; ++st)
        {
            auto flushS = [] (float v) noexcept { return (std::isfinite (v) && std::abs (v) >= 1.0e-18f) ? v : 0.0f; };
            _mm_store_ps (tmp, x1Vec[st]);
            barberX1[0][0][st] = flushS (tmp[0]); barberX1[0][1][st] = flushS (tmp[1]);
            barberX1[1][0][st] = flushS (tmp[2]); barberX1[1][1][st] = flushS (tmp[3]);
            _mm_store_ps (tmp, y1Vec[st]);
            barberY1[0][0][st] = flushS (tmp[0]); barberY1[0][1][st] = flushS (tmp[1]);
            barberY1[1][0][st] = flushS (tmp[2]); barberY1[1][1][st] = flushS (tmp[3]);
        }
       #else
        float aA = 0.0f, aB = 0.0f;
        for (int i = 0; i < numSamples; ++i)
        {
            spectralModPhase += inc;
            spectralModPhase -= std::floor (spectralModPhase);
            const double pA = spectralModPhase;
            const double pB = pA + 0.5 - (pA >= 0.5 ? 1.0 : 0.0);
            if ((i & 7) == 0)
            {
                aA = lookupAp (pA);
                aB = lookupAp (pB);
            }
            const float wA = fastHannSq (pA);
            const float wB = 1.0f - wA;
            for (size_t ch = 0; ch < 2; ++ch)
            {
                const float inS = ch == 0 ? wL[i] : wR[i];
                const float drive = fastTanh (inS + barberFbPrev[ch] * safeFb);
                float yA = drive, yB = drive;
                for (size_t st = 0; st < kNumBarberStages; ++st)
                {
                    const float nA = aA * (yA - barberY1[0][ch][st]) + barberX1[0][ch][st];
                    barberX1[0][ch][st] = yA; barberY1[0][ch][st] = nA; yA = nA;
                    const float nB = aB * (yB - barberY1[1][ch][st]) + barberX1[1][ch][st];
                    barberX1[1][ch][st] = yB; barberY1[1][ch][st] = nB; yB = nB;
                }
                const float phased = yA * wA + yB * wB;
                barberFbPrev[ch] = sanitizeSample (phased);
                const float out = inS * dryMix + 0.5f * (inS + phased) * depth;
                if (ch == 0) wL[i] = out; else wR[i] = out;
            }
        }
       #endif
    }
    else if (mode >= 2 && depth > 0.0005f && flangeBuffer.getNumSamples() >= flangeBufLen && flangeBufLen > 16)
    {
        float* fBufL = flangeBuffer.getWritePointer (0);
        float* fBufR = flangeBuffer.getWritePointer (1);
        const int bLen = flangeBufLen;
        const double absRate = std::abs (rate);
        const double inc = absRate / sr;
        const float envAtt = cachedDynFlangeAtt;
        const float envRel = cachedDynFlangeRel;
        const float refSamp = static_cast<float> (sr * 0.0032); // 3.2 ms TZ center

        auto readFrac = [bLen] (const float* buf, int wp, float dSamp) noexcept -> float
        {
            const float d = juce::jlimit (1.0f, static_cast<float> (bLen - 4), dSamp);
            const int d0 = static_cast<int> (d);
            const float frac = d - static_cast<float> (d0);
            int i0 = wp - d0;
            if (i0 < 0) i0 += bLen;
            const int i1 = (i0 == 0) ? (bLen - 1) : (i0 - 1);
            return buf[i0] * (1.0f - frac) + buf[i1] * frac;
        };

        const double radInc = twoPi * inc;
        float flSin = static_cast<float> (std::sin (twoPi * spectralModPhase));
        float flCos = static_cast<float> (std::cos (twoPi * spectralModPhase));
        const float flIncS = static_cast<float> (std::sin (radInc));
        const float flIncC = static_cast<float> (std::cos (radInc));
        spectralModPhase += inc * static_cast<double> (numSamples);
        spectralModPhase -= std::floor (spectralModPhase);
        sanitizeBlockIfNeeded (wL, wR, numSamples);

        for (int i = 0; i < numSamples; ++i)
        {
            const float inL = wL[i];
            const float inR = wR[i];
            const float nS = flSin * flIncC + flCos * flIncS;
            const float nC = flCos * flIncC - flSin * flIncS;
            flSin = nS; flCos = nC;
            const float lfoL = flSin;
            const float lfoR = flCos; // +90 deg quadrature!

            if (mode == 2) // Envelope-Triggered Dynamic Flanger
            {
                const float pk = juce::jmax (std::abs (inL), std::abs (inR));
                dynFlangeEnv = (pk > dynFlangeEnv) ? (envAtt * dynFlangeEnv + (1.0f - envAtt) * pk)
                                                   : (envRel * dynFlangeEnv + (1.0f - envRel) * pk);
                const float envMod = juce::jlimit (0.0f, 1.0f, dynFlangeEnv * 2.2f);
                const float dL = static_cast<float> (sr * (0.0005 + 0.0065 * depth * juce::jlimit (0.0f, 1.0f, 0.65f * envMod + 0.35f * (0.5f + 0.5f * lfoL))));
                const float dR = static_cast<float> (sr * (0.0005 + 0.0065 * depth * juce::jlimit (0.0f, 1.0f, 0.65f * envMod + 0.35f * (0.5f + 0.5f * lfoR))));
                fBufL[flangeWritePos] = fastTanh (inL + flangeFbPrev[0] * fb * 0.82f);
                fBufR[flangeWritePos] = fastTanh (inR + flangeFbPrev[1] * fb * 0.82f);
                const float rL = readFrac (fBufL, flangeWritePos, dL);
                const float rR = readFrac (fBufR, flangeWritePos, dR);
                flangeFbPrev = { rL, rR };
                wL[i] = inL * (1.0f - 0.45f * depth) + rL * 0.55f * depth;
                wR[i] = inR * (1.0f - 0.45f * depth) + rR * 0.55f * depth;
            }
            else if (mode == 3) // Marshall 5002 Through-Zero Flanger (genuine zero-crossing cancellation)
            {
                const float sweep = static_cast<float> (sr * 0.0028) * depth * lfoL;
                const float dVar = juce::jmax (2.0f, refSamp + sweep);
                fBufL[flangeWritePos] = fastTanh (inL + flangeFbPrev[0] * fb * 0.68f);
                fBufR[flangeWritePos] = fastTanh (inR + flangeFbPrev[1] * fb * 0.68f);
                const float refL = readFrac (fBufL, flangeWritePos, refSamp);
                const float refR = readFrac (fBufR, flangeWritePos, refSamp);
                const float varL = readFrac (fBufL, flangeWritePos, dVar);
                const float varR = readFrac (fBufR, flangeWritePos, dVar);
                const float pol = (fb < 0.0f) ? -1.0f : 1.0f;
                const float tzL = 0.5f * (refL + pol * varL);
                const float tzR = 0.5f * (refR + pol * varR);
                flangeFbPrev = { varL, varR };
                wL[i] = inL * (1.0f - depth) + tzL * depth;
                wR[i] = inR * (1.0f - depth) + tzR * depth;
            }
            else // mode == 4: Dynacord VRS23 / TAM21 Vertical Matrix BBD Short-Delay Resonance
            {
                const float dL = static_cast<float> (sr * (0.0014 + 0.0042 * depth * (0.5f + 0.5f * lfoL)));
                const float dR = static_cast<float> (sr * (0.0019 + 0.0042 * depth * (0.5f + 0.5f * lfoR)));
                // Cross-coupled vertical feedback matrix (L<->R resonant comb)
                const float fbL = (0.62f * flangeFbPrev[0] + 0.38f * flangeFbPrev[1]) * fb * 0.86f;
                const float fbR = (0.62f * flangeFbPrev[1] - 0.38f * flangeFbPrev[0]) * fb * 0.86f;
                fBufL[flangeWritePos] = fastTanh (inL + fbL);
                fBufR[flangeWritePos] = fastTanh (inR + fbR);
                const float rL = readFrac (fBufL, flangeWritePos, dL);
                const float rR = readFrac (fBufR, flangeWritePos, dR);
                flangeFbPrev = { rL, rR };
                wL[i] = inL * (1.0f - 0.45f * depth) + rL * 0.58f * depth;
                wR[i] = inR * (1.0f - 0.45f * depth) + rR * 0.58f * depth;
            }

            if (++flangeWritePos >= bLen)
                flangeWritePos = 0;
        }
        sanitizeBlockIfNeeded (wL, wR, numSamples);
    }

    // 4. EQD Rainbow Machine "Magic" micro-pitch oscillating feedback halo
    const float magic = juce::jlimit (0.0f, 1.0f, cfg.magicAmt);
    if (magic > 0.0005f && magicBuffer.getNumSamples() >= magicBufLen && magicBufLen > 64)
    {
        float* mL = magicBuffer.getWritePointer (0);
        float* mR = magicBuffer.getWritePointer (1);
        const int bLen = magicBufLen;
        const double win = static_cast<double> (juce::jlimit (64, bLen / 3, juce::roundToInt (currentSampleRate * 0.032)));
        const double incUp = (1.0 - 1.189207) / win;   // +3 semitone shimmer cascade
        const double incDn = (1.0 - 0.943874) / win;   // -1 semitone choral tension
        const float mFb = 0.25f + 0.62f * magic;

        auto readGrainStereo = [bLen, win] (const float* bufL, const float* bufR, int wp, double ph,
                                            float& outL, float& outR) noexcept
        {
            auto readCubic = [bLen] (const float* ringL, const float* ringR, int wPos, double dSamp,
                                     float& yL, float& yR) noexcept
            {
                const double clamped = juce::jlimit (2.0, static_cast<double> (bLen - 5), dSamp);
                const int dInt = static_cast<int> (clamped);
                const float f = 1.0f - static_cast<float> (clamped - static_cast<double> (dInt));
                int i0 = wPos - dInt - 1;
                if (i0 < 0) i0 += bLen;
                if (i0 < 0) i0 += bLen;
                const int im1 = (i0 == 0) ? (bLen - 1) : (i0 - 1);
                const int i1  = (i0 + 1 == bLen) ? 0 : (i0 + 1);
                const int i2  = (i1 + 1 == bLen) ? 0 : (i1 + 1);
                auto eval = [f] (float xm1, float x0, float x1, float x2) noexcept -> float
                {
                    const float c1 = x1 - (1.0f / 3.0f) * xm1 - 0.5f * x0 - (1.0f / 6.0f) * x2;
                    const float c2 = 0.5f * (xm1 + x1) - x0;
                    const float c3 = (1.0f / 6.0f) * (x2 - xm1) + 0.5f * (x0 - x1);
                    return ((c3 * f + c2) * f + c1) * f + x0;
                };
                yL = eval (ringL[im1], ringL[i0], ringL[i1], ringL[i2]);
                yR = eval (ringR[im1], ringR[i0], ringR[i1], ringR[i2]);
            };
            const double pB = (ph >= 0.5) ? (ph - 0.5) : (ph + 0.5);
            const float wA = fastHannSq (ph);
            const float wB = 1.0f - wA;
            float aL, aR, bL, bR;
            readCubic (bufL, bufR, wp, 16.0 + ph * win, aL, aR);
            readCubic (bufL, bufR, wp, 16.0 + pB * win, bL, bR);
            outL = aL * wA + bL * wB;
            outR = aR * wA + bR * wB;
        };

        for (int i = 0; i < numSamples; ++i)
        {
            const float inL = sanitizeSample (wL[i]);
            const float inR = sanitizeSample (wR[i]);
            mL[magicWritePos] = fastTanh (inL + magicFbPrev[1] * mFb);
            mR[magicWritePos] = fastTanh (inR + magicFbPrev[0] * mFb);
            magicPhaseA += incUp; magicPhaseA -= std::floor (magicPhaseA);
            magicPhaseB += incDn; magicPhaseB -= std::floor (magicPhaseB);
            float upL, upR, dnL, dnR;
            readGrainStereo (mL, mR, magicWritePos, magicPhaseA, upL, upR);
            readGrainStereo (mL, mR, magicWritePos, magicPhaseB, dnL, dnR);
            const float gL = 0.65f * upL + 0.35f * dnL;
            const float gR = 0.65f * upR + 0.35f * dnR;
            magicFbPrev = { gL, gR };
            const float blend = magic * 0.58f;
            wL[i] = sanitizeSample (inL * (1.0f - blend * 0.35f) + gL * blend);
            wR[i] = sanitizeSample (inR * (1.0f - blend * 0.35f) + gR * blend);
            if (++magicWritePos >= bLen)
                magicWritePos = 0;
        }
    }
}

void Layer4Safety::processFeedbackSpectralFx (juce::AudioBuffer<float>& fbBuffer,
                                              int numSamples,
                                              const SpectralFxConfig& cfg) noexcept
{
    if (numSamples <= 0 || cfg.freqShiftMode != 1)
        return;

    const double sr = currentSampleRate > 0.0 ? currentSampleRate : 48000.0;
    const double shiftHz = juce::jlimit (-2000.0, 2000.0, static_cast<double> (cfg.freqShiftHz));
    const float shiftMix = juce::jlimit (0.0f, 1.0f, cfg.freqShiftMix);
    if (std::abs (shiftHz) <= 0.01 || shiftMix <= 0.0005f)
        return;

    float* fL = fbBuffer.getWritePointer (0);
    float* fR = fbBuffer.getWritePointer (1);
    fbHilbert.processStereoBlock (fL, fR, numSamples, shiftHz, shiftHz, sr, 1.0f - shiftMix, shiftMix);
}
