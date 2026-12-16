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

    auto dcCoeffs = juce::dsp::IIR::Coefficients<float>::makeHighPass (sr, 20.0);
    juce::dsp::ProcessSpec monoSpec { sr, static_cast<juce::uint32> (safeMaxBlock), 1 };
    for (size_t ch = 0; ch < 2; ++ch)
    {
        dcBlockFb[ch].coefficients = dcCoeffs;
        dcBlockFb[ch].prepare (monoSpec);
        dcBlockOut[ch].coefficients = dcCoeffs;
        dcBlockOut[ch].prepare (monoSpec);
    }

    juce::dsp::ProcessSpec stereoSpec { sr, static_cast<juce::uint32> (safeMaxBlock), 2 };
    limiter.prepare (stereoSpec);
    limiter.setThreshold (-0.3f);
    limiter.setRelease (50.0f);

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

    octWindowSamples = juce::jmax (512, static_cast<int> (std::round (sr * (2048.0 / 48000.0))));
    octBufLen = octWindowSamples * 2 + 128;
    octGrainBuf.setSize (2, octBufLen, false, true, false);

    slurmBufLen = juce::jmax (2048, static_cast<int> (std::ceil (sr * 0.045)));
    slurmBuffer.setSize (2, slurmBufLen, false, true, false);

    dimBufLen = juce::jmax (2048, static_cast<int> (std::ceil (sr * 0.020)));
    dimBuffer.setSize (2, dimBufLen, false, true, false);

    flangeBufLen = juce::jmax (2048, static_cast<int> (std::ceil (sr * 0.032)));
    flangeBuffer.setSize (2, flangeBufLen, false, true, false);

    magicBufLen = juce::jmax (4096, static_cast<int> (std::ceil (sr * 0.085)));
    magicBuffer.setSize (2, magicBufLen, false, true, false);

    // Pre-allocate EchoVerb prime all-pass buffers at 2.1x base length so diffSize (0.25..2.0) needs zero audio-thread allocs
    static constexpr std::array<std::array<int, kNumDiffStages>, 2> kDiffBasePrimes {{
        {{ 137, 251, 431, 677 }},
        {{ 163, 283, 463, 719 }}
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
            const int allocLen = juce::jmax (64, static_cast<int> (std::ceil (static_cast<double> (baseLen) * 2.15)) + 32);
            echoDiffBaseLen[ch][st] = baseLen;
            echoDiffAllocLen[ch][st] = allocLen;
            echoDiffWriteIdx[ch][st] = 0;
            totalCh += allocLen;
        }
        maxDiffSamples = juce::jmax (maxDiffSamples, totalCh);
    }
    echoDiffBuffer.setSize (2, maxDiffSamples, false, true, false);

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

    reset();
}

void Layer4Safety::reset()
{
    for (size_t ch = 0; ch < 2; ++ch)
    {
        dcBlockFb[ch].reset();
        dcBlockOut[ch].reset();
        echoDiffWriteIdx[ch] = { 0, 0, 0, 0 };
    }
    limiter.reset();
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

    octGrainBuf.clear();
    octWritePos = 0;
    octPhaseSub = 0.0;
    octPhaseUp1 = 0.0;
    octPhaseUp2 = 0.0;

    slurmBuffer.clear();
    slurmWritePos = 0;
    slurmPhaseA = 0.0;
    slurmPhaseB = 0.37;

    dimBuffer.clear();
    echoDiffBuffer.clear();
    echoDiffModPhase = 0.0;
    smoothDiffSize.setCurrentAndTargetValue (1.0f);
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
    const float subM = juce::jlimit (0.0f, 1.0f, octSubMix);
    const float up1M = juce::jlimit (0.0f, 1.0f, octUp1Mix);
    const float up2M = juce::jlimit (0.0f, 1.0f, octUp2Mix);
    if (octGrainBuf.getNumSamples() >= octBufLen && octBufLen > 8)
    {
        float* gL = octGrainBuf.getWritePointer (0);
        float* gR = octGrainBuf.getWritePointer (1);
        const bool anyOct = (subM > 0.001f || up1M > 0.001f || up2M > 0.001f);

        if (! anyOct)
        {
            for (int i = 0; i < numSamples; ++i)
            {
                gL[octWritePos] = sanitizeSample (wL[i]);
                gR[octWritePos] = sanitizeSample (wR[i]);
                if (++octWritePos >= octBufLen)
                    octWritePos = 0;
            }
        }
        else
        {
            const int bLen = octBufLen;
            const double wSamp = static_cast<double> (octWindowSamples);
            const double wUp2  = wSamp * 2.0; // Longer grain span keeps +2 oct (4x) AM sidebands smooth
            auto readOctStereo = [bLen] (const float* ringL, const float* ringR, int wp, double phase, double winLen,
                                         float& outL, float& outR) noexcept
            {
                const double pB = (phase >= 0.5) ? (phase - 0.5) : (phase + 0.5);
                const float wA = fastHannSq (phase);
                const float wB = 1.0f - wA;

                const double dA = juce::jlimit (1.0, static_cast<double> (bLen - 4), 24.0 + phase * winLen);
                const int d0A = static_cast<int> (dA);
                const float fA = static_cast<float> (dA - static_cast<double> (d0A));
                int i0A = wp - d0A;
                if (i0A < 0) i0A += bLen;
                const int i1A = (i0A == 0) ? (bLen - 1) : (i0A - 1);

                const double dB = juce::jlimit (1.0, static_cast<double> (bLen - 4), 24.0 + pB * winLen);
                const int d0B = static_cast<int> (dB);
                const float fB = static_cast<float> (dB - static_cast<double> (d0B));
                int i0B = wp - d0B;
                if (i0B < 0) i0B += bLen;
                const int i1B = (i0B == 0) ? (bLen - 1) : (i0B - 1);

                const float invFA = 1.0f - fA;
                const float invFB = 1.0f - fB;
                outL = (ringL[i0A] * invFA + ringL[i1A] * fA) * wA + (ringL[i0B] * invFB + ringL[i1B] * fB) * wB;
                outR = (ringR[i0A] * invFA + ringR[i1A] * fA) * wA + (ringR[i0B] * invFB + ringR[i1B] * fB) * wB;
            };

            const double incSub = (1.0 - 0.5) / wSamp;
            const double incUp1 = (1.0 - 2.0) / wSamp;
            const double incUp2 = (1.0 - 4.0) / wUp2;
            const float normGain = 1.0f / (1.0f + 0.45f * (subM + up1M + up2M));

            for (int i = 0; i < numSamples; ++i)
            {
                const float inL = sanitizeSample (wL[i]);
                const float inR = sanitizeSample (wR[i]);
                gL[octWritePos] = inL;
                gR[octWritePos] = inR;

                octPhaseSub += incSub; octPhaseSub -= std::floor (octPhaseSub);
                octPhaseUp1 += incUp1; octPhaseUp1 -= std::floor (octPhaseUp1);
                octPhaseUp2 += incUp2; octPhaseUp2 -= std::floor (octPhaseUp2);

                float addL = 0.0f;
                float addR = 0.0f;
                if (subM > 0.001f)
                {
                    float sL, sR;
                    readOctStereo (gL, gR, octWritePos, octPhaseSub, wSamp, sL, sR);
                    addL += sL * subM;
                    addR += sR * subM;
                }
                if (up1M > 0.001f)
                {
                    float sL, sR;
                    readOctStereo (gL, gR, octWritePos, octPhaseUp1, wSamp, sL, sR);
                    addL += sL * up1M;
                    addR += sR * up1M;
                }
                if (up2M > 0.001f)
                {
                    float sL, sR;
                    readOctStereo (gL, gR, octWritePos, octPhaseUp2, wUp2, sL, sR);
                    const float g2 = up2M * 0.85f;
                    addL += sL * g2;
                    addR += sR * g2;
                }

                wL[i] = sanitizeSample ((inL + addL) * normGain);
                wR[i] = sanitizeSample ((inR + addR) * normGain);

                if (++octWritePos >= octBufLen)
                    octWritePos = 0;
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

        for (int i = 0; i < numSamples; ++i)
        {
            slurmPhaseA += incA;
            if (slurmPhaseA >= juce::MathConstants<double>::twoPi) slurmPhaseA -= juce::MathConstants<double>::twoPi;
            slurmPhaseB += incB;
            if (slurmPhaseB >= juce::MathConstants<double>::twoPi) slurmPhaseB -= juce::MathConstants<double>::twoPi;

            const float mA = static_cast<float> (std::sin (slurmPhaseA));
            const float mB = static_cast<float> (std::sin (slurmPhaseB));
            const float inL = sanitizeSample (wL[i]);
            const float inR = sanitizeSample (wR[i]);

            sBufL[slurmWritePos] = inL;
            sBufR[slurmWritePos] = inR;

            const float smL = 0.55f * readLin (sBufL, slurmWritePos, baseA + depthA * mA)
                            + 0.45f * readLin (sBufR, slurmWritePos, baseB - depthB * mB);
            const float smR = 0.55f * readLin (sBufR, slurmWritePos, baseA - depthA * mA)
                            + 0.45f * readLin (sBufL, slurmWritePos, baseB + depthB * mB);

            wL[i] = sanitizeSample (inL * (1.0f - 0.55f * slurm) + smL * (0.72f * slurm));
            wR[i] = sanitizeSample (inR * (1.0f - 0.55f * slurm) + smR * (0.72f * slurm));

            if (++slurmWritePos >= sLen)
                slurmWritePos = 0;
        }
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

    if (dens <= 0.001f || echoDiffBuffer.getNumSamples() <= 0)
    {
        smoothDiffSize.skip (numSamples);
        return;
    }

    float* wL = wetBuffer.getWritePointer (0);
    float* wR = wetBuffer.getWritePointer (1);
    float* bufL = echoDiffBuffer.getWritePointer (0);
    float* bufR = echoDiffBuffer.getWritePointer (1);

    const float gCoeff = 0.67f * std::sqrt (dens);
    const float rotAng = dens * 0.54f;
    const float cRot = std::cos (rotAng);
    const float sRot = std::sin (rotAng);
    const float dryKeep = 1.0f - 0.72f * dens;
    const float diffGain = 0.88f * std::sqrt (dens);
    const double sr = currentSampleRate > 0.0 ? currentSampleRate : 48000.0;
    const double safeModRate = juce::jlimit (0.05, 5.0, static_cast<double> (diffModRateHz));
    const float safeModDepth = juce::jlimit (0.0f, 1.0f, diffModDepth);
    const double modInc = juce::MathConstants<double>::twoPi * safeModRate / sr;

    auto runStageInterp = [] (float inSig, float* base, int offset, int allocLen, int& wIdx, float delaySamp, float g) noexcept -> float
    {
        float* line = base + offset;
        const float clamped = juce::jlimit (4.0f, static_cast<float> (allocLen - 4), delaySamp);
        const int d0 = static_cast<int> (std::floor (clamped));
        const float frac = clamped - static_cast<float> (d0);
        int i0 = wIdx - d0;
        while (i0 < 0) i0 += allocLen;
        const int i1 = (i0 == 0) ? (allocLen - 1) : (i0 - 1);
        const float delayed = line[i0] * (1.0f - frac) + line[i1] * frac;
        const float v = sanitizeSample (inSig - g * delayed);
        line[wIdx] = v;
        if (++wIdx >= allocLen)
            wIdx = 0;
        return sanitizeSample (delayed + g * v);
    };

    for (int i = 0; i < numSamples; ++i)
    {
        echoDiffModPhase += modInc;
        if (echoDiffModPhase >= juce::MathConstants<double>::twoPi)
            echoDiffModPhase -= juce::MathConstants<double>::twoPi;

        const float sinM = static_cast<float> (std::sin (echoDiffModPhase));
        const float sz = smoothDiffSize.getNextValue();
        const float delayMod = sinM * safeModDepth * 14.0f;
        const float modGL = juce::jlimit (-0.72f, 0.72f, gCoeff + 0.06f * safeModDepth * sinM);
        const float modGR = juce::jlimit (-0.72f, 0.72f, gCoeff - 0.06f * safeModDepth * sinM);

        const float inL = sanitizeSample (wL[i]);
        const float inR = sanitizeSample (wR[i]);

        float sL = runStageInterp (inL, bufL, echoDiffOffset[0][0], echoDiffAllocLen[0][0], echoDiffWriteIdx[0][0],
                                   static_cast<float> (echoDiffBaseLen[0][0]) * sz, gCoeff);
        float sR = runStageInterp (inR, bufR, echoDiffOffset[1][0], echoDiffAllocLen[1][0], echoDiffWriteIdx[1][0],
                                   static_cast<float> (echoDiffBaseLen[1][0]) * sz, gCoeff);

        sL = runStageInterp (sL, bufL, echoDiffOffset[0][1], echoDiffAllocLen[0][1], echoDiffWriteIdx[0][1],
                             static_cast<float> (echoDiffBaseLen[0][1]) * sz + delayMod, modGL);
        sR = runStageInterp (sR, bufR, echoDiffOffset[1][1], echoDiffAllocLen[1][1], echoDiffWriteIdx[1][1],
                             static_cast<float> (echoDiffBaseLen[1][1]) * sz - delayMod, modGR);

        // Cross-coupled stereo rotation (Supermassive-style FDN cross-feed)
        const float xL = cRot * sL + sRot * sR;
        const float xR = -sRot * sL + cRot * sR;

        sL = runStageInterp (xL, bufL, echoDiffOffset[0][2], echoDiffAllocLen[0][2], echoDiffWriteIdx[0][2],
                             static_cast<float> (echoDiffBaseLen[0][2]) * sz - delayMod * 0.6f, gCoeff);
        sR = runStageInterp (xR, bufR, echoDiffOffset[1][2], echoDiffAllocLen[1][2], echoDiffWriteIdx[1][2],
                             static_cast<float> (echoDiffBaseLen[1][2]) * sz + delayMod * 0.6f, gCoeff);

        sL = runStageInterp (sL, bufL, echoDiffOffset[0][3], echoDiffAllocLen[0][3], echoDiffWriteIdx[0][3],
                             static_cast<float> (echoDiffBaseLen[0][3]) * sz + delayMod * 0.8f, modGR);
        sR = runStageInterp (sR, bufR, echoDiffOffset[1][3], echoDiffAllocLen[1][3], echoDiffWriteIdx[1][3],
                             static_cast<float> (echoDiffBaseLen[1][3]) * sz - delayMod * 0.8f, modGL);

        wL[i] = sanitizeSample (inL * dryKeep + sL * diffGain);
        wR[i] = sanitizeSample (inR * dryKeep + sR * diffGain);
    }
}

void Layer4Safety::processFeedbackReturn (juce::AudioBuffer<float>& fbBuffer,
                                          int numSamples,
                                          float feedbackAmount,
                                          bool fbCompressorEnabled,
                                          int stereoMode,
                                          float fbPolarity,
                                          float crossFeedback,
                                          float recursivePan)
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

        l[i] = fastTanh (dcBlockFb[0].processSample (inL));
        r[i] = fastTanh (dcBlockFb[1].processSample (inR));
    }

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
                                        const juce::AudioBuffer<float>* duckKeyBuffer)
{
    if (numSamples <= 0)
        return;

    const float targetMix   = juce::jlimit (0.0f, 1.0f, mixAmount);
    const float targetDry   = killDry ? 0.0f : 1.0f;
    const float safeDuck    = juce::jlimit (0.0f, 1.0f, duckAmount);
    const float targetWidth = juce::jlimit (-1.0f, 2.0f, stereoWidth);
    const float safePanDepth = juce::jlimit (0.0f, 1.0f, autopanDepth);

    if (needsOutputSnap)
    {
        smoothMix.setCurrentAndTargetValue (targetMix);
        smoothDryGain.setCurrentAndTargetValue (targetDry);
        smoothStereoWidth.setCurrentAndTargetValue (targetWidth);
        needsOutputSnap = false;
    }
    else
    {
        smoothMix.setTargetValue (targetMix);
        smoothDryGain.setTargetValue (targetDry);
        smoothStereoWidth.setTargetValue (targetWidth);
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
    const float fuzzBiasRef = fastTanh (0.14f) - 0.14f * fastTanh (0.14f * 2.4f);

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

        const float wetG = smoothMix.getNextValue() * duckGain;
        const float dryG = smoothDryGain.getNextValue();
        const float widthG = smoothStereoWidth.getNextValue();

        float wL = sanitizeSample (wetL[i]);
        float wR = sanitizeSample (wetR[i]);

        if (companderOn)
        {
            // Matched 1:2 wet return expander (reduces idle hiss & adds classic analog compander bloom)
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
            autopanPhase += apInc;
            if (autopanPhase >= juce::MathConstants<double>::twoPi)
                autopanPhase -= juce::MathConstants<double>::twoPi;
            const float p = safePanDepth * static_cast<float> (std::sin (autopanPhase));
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

        float mixedL = dL * dryG + wL * wetG * wetSignL;
        float mixedR = dR * dryG + wR * wetG * wetSignR;

        // Zone C (#10): DBA Echo Dream 2 Post-Sum Master Fuzz (DC-compensated asymmetric clipping)
        if (useMasterFuzz)
        {
            auto clipFuzz = [fuzzDrive, fuzzComp, fuzzBiasRef] (float x) noexcept -> float
            {
                const float d = x * fuzzDrive + 0.14f;
                const float clipped = (fastTanh (d) - 0.14f * fastTanh (d * 2.4f)) - fuzzBiasRef;
                return juce::jlimit (-1.15f, 1.15f, clipped * 0.90f * fuzzComp);
            };
            mixedL = mixedL * (1.0f - fuzzAmt) + clipFuzz (mixedL) * fuzzAmt;
            mixedR = mixedR * (1.0f - fuzzAmt) + clipFuzz (mixedR) * fuzzAmt;
        }

        const float dcL = sanitizeSample (dcBlockOut[0].processSample (sanitizeSample (mixedL)));
        const float dcR = sanitizeSample (dcBlockOut[1].processSample (sanitizeSample (mixedR)));
        prePeak = juce::jmax (prePeak, std::abs (dcL), std::abs (dcR));

        outL[i] = softKneeLimit (dcL);
        outR[i] = softKneeLimit (dcR);
    }

    const float maxDuckGrDb = (minDuckGain < 0.999f)
                                  ? juce::jlimit (0.0f, 24.0f, -20.0f * std::log10 (juce::jmax (1.0e-4f, minDuckGain)))
                                  : 0.0f;

    dcBlockOut[0].snapToZero();
    dcBlockOut[1].snapToZero();

    juce::dsp::AudioBlock<float> block (outBuffer.getArrayOfWritePointers(), 2, static_cast<size_t> (numSamples));
    juce::dsp::ProcessContextReplacing<float> ctx (block);
    limiter.process (ctx);

    float postPeak = 0.0f;
    for (int i = 0; i < numSamples; ++i)
    {
        outL[i] = juce::jlimit (-brickwallCeiling, brickwallCeiling, sanitizeSample (outL[i]));
        outR[i] = juce::jlimit (-brickwallCeiling, brickwallCeiling, sanitizeSample (outR[i]));
        postPeak = juce::jmax (postPeak, std::abs (outL[i]), std::abs (outR[i]));
    }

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
    {
        for (int i = 0; i < numSamples; ++i)
        {
            const float inL = sanitizeSample (wL[i]);
            const float inR = sanitizeSample (wR[i]);
            const float shL = wetHilbert.processSample (0, inL, shiftHz, sr);
            const float shR = wetHilbert.processSample (1, inR, shiftHz, sr);
            wL[i] = sanitizeSample (inL * (1.0f - shiftMix) + shL * shiftMix);
            wR[i] = sanitizeSample (inR * (1.0f - shiftMix) + shR * shiftMix);
        }
    }

    // 2. Valhalla Ghost Diffusion: opposite-sign L/R linear Hz detune blended with wet path
    const float ghostAmt = juce::jlimit (0.0f, 1.0f, cfg.ghostAmt);
    const double ghostHz = juce::jlimit (0.1, 40.0, static_cast<double> (cfg.ghostDetuneHz));
    if (ghostAmt > 0.0005f)
    {
        for (int i = 0; i < numSamples; ++i)
        {
            const float inL = sanitizeSample (wL[i]);
            const float inR = sanitizeSample (wR[i]);
            const float gL = ghostHilbert.processSample (0, inL, +ghostHz, sr);
            const float gR = ghostHilbert.processSample (1, inR, -ghostHz, sr);
            const float mixG = ghostAmt * 0.65f;
            wL[i] = sanitizeSample (inL * (1.0f - mixG * 0.45f) + gL * mixG);
            wR[i] = sanitizeSample (inR * (1.0f - mixG * 0.45f) + gR * mixG);
        }
    }

    // 3. Barberpole Phaser / Dynamic Flanger / Through-Zero Flanger / Dynacord Vertical BBD Flange
    const int mode = juce::jlimit (0, 4, cfg.modMode);
    const float depth = juce::jlimit (0.0f, 1.0f, cfg.modDepth);
    const double rate = juce::jlimit (-5.0, 5.0, static_cast<double> (cfg.modRateHz));
    const float fb = juce::jlimit (-0.90f, 0.90f, cfg.modFeedback);

    if (mode == 1 && depth > 0.0005f) // Endless dual-bank 6-stage Barberpole Phaser (Meris Polymoon)
    {
        const double inc = rate / sr;
        const float safeFb = fb * 0.78f;
        for (int i = 0; i < numSamples; ++i)
        {
            spectralModPhase += inc;
            spectralModPhase -= std::floor (spectralModPhase);
            const double pA = spectralModPhase;
            const double pB = std::fmod (spectralModPhase + 0.5, 1.0);

            auto calcAp = [sr] (double p) noexcept -> float
            {
                const double fc = juce::jlimit (60.0, sr * 0.36, 130.0 * std::pow (5800.0 / 130.0, p));
                const double t = std::tan (juce::MathConstants<double>::pi * fc / sr);
                return static_cast<float> ((t - 1.0) / (t + 1.0));
            };
            const float aA = calcAp (pA);
            const float aB = calcAp (pB);
            const float wA = fastHannSq (pA);
            const float wB = 1.0f - wA;

            for (size_t ch = 0; ch < 2; ++ch)
            {
                const float inS = sanitizeSample (ch == 0 ? wL[i] : wR[i]);
                const float drive = fastTanh (inS + barberFbPrev[ch] * safeFb);
                float yA = drive;
                float yB = drive;
                for (size_t st = 0; st < kNumBarberStages; ++st)
                {
                    const float nA = aA * (yA - barberY1[0][ch][st]) + barberX1[0][ch][st];
                    barberX1[0][ch][st] = yA; barberY1[0][ch][st] = (std::abs (nA) < 1.0e-18f ? 0.0f : nA);
                    yA = nA;

                    const float nB = aB * (yB - barberY1[1][ch][st]) + barberX1[1][ch][st];
                    barberX1[1][ch][st] = yB; barberY1[1][ch][st] = (std::abs (nB) < 1.0e-18f ? 0.0f : nB);
                    yB = nB;
                }
                const float phased = yA * wA + yB * wB;
                barberFbPrev[ch] = sanitizeSample (phased);
                const float wet = 0.5f * (inS + phased);
                const float out = inS * (1.0f - depth) + wet * depth;
                if (ch == 0) wL[i] = sanitizeSample (out);
                else         wR[i] = sanitizeSample (out);
            }
        }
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

        for (int i = 0; i < numSamples; ++i)
        {
            const float inL = sanitizeSample (wL[i]);
            const float inR = sanitizeSample (wR[i]);
            spectralModPhase += inc;
            spectralModPhase -= std::floor (spectralModPhase);
            const float lfoL = static_cast<float> (std::sin (twoPi * spectralModPhase));

            if (mode == 2) // Envelope-Triggered Dynamic Flanger
            {
                const float lfoR = static_cast<float> (std::sin (twoPi * (spectralModPhase + 0.25)));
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
                wL[i] = sanitizeSample (inL * (1.0f - 0.45f * depth) + rL * 0.55f * depth);
                wR[i] = sanitizeSample (inR * (1.0f - 0.45f * depth) + rR * 0.55f * depth);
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
                wL[i] = sanitizeSample (inL * (1.0f - depth) + tzL * depth);
                wR[i] = sanitizeSample (inR * (1.0f - depth) + tzR * depth);
            }
            else // mode == 4: Dynacord VRS23 / TAM21 Vertical Matrix BBD Short-Delay Resonance
            {
                const float lfoR = static_cast<float> (std::sin (twoPi * (spectralModPhase + 0.25)));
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
                wL[i] = sanitizeSample (inL * (1.0f - 0.45f * depth) + rL * 0.58f * depth);
                wR[i] = sanitizeSample (inR * (1.0f - 0.45f * depth) + rR * 0.58f * depth);
            }

            if (++flangeWritePos >= bLen)
                flangeWritePos = 0;
        }
    }

    // 4. EQD Rainbow Machine "Magic" micro-pitch oscillating feedback halo
    const float magic = juce::jlimit (0.0f, 1.0f, cfg.magicAmt);
    if (magic > 0.0005f && magicBuffer.getNumSamples() >= magicBufLen && magicBufLen > 64)
    {
        float* mL = magicBuffer.getWritePointer (0);
        float* mR = magicBuffer.getWritePointer (1);
        const int bLen = magicBufLen;
        const double win = static_cast<double> (juce::jmin (1536, bLen / 3));
        const double incUp = (1.0 - 1.189207) / win;   // +3 semitone shimmer cascade
        const double incDn = (1.0 - 0.943874) / win;   // -1 semitone choral tension
        const float mFb = 0.25f + 0.62f * magic;

        auto readGrainStereo = [bLen, win] (const float* bufL, const float* bufR, int wp, double ph,
                                            float& outL, float& outR) noexcept
        {
            const double pB = (ph >= 0.5) ? (ph - 0.5) : (ph + 0.5);
            const float wA = fastHannSq (ph);
            const float wB = 1.0f - wA;

            const double dA = juce::jlimit (2.0, static_cast<double> (bLen - 4), 16.0 + ph * win);
            const int d0A = static_cast<int> (dA);
            const float fA = static_cast<float> (dA - static_cast<double> (d0A));
            int i0A = wp - d0A; if (i0A < 0) i0A += bLen;
            const int i1A = (i0A == 0) ? (bLen - 1) : (i0A - 1);

            const double dB = juce::jlimit (2.0, static_cast<double> (bLen - 4), 16.0 + pB * win);
            const int d0B = static_cast<int> (dB);
            const float fB = static_cast<float> (dB - static_cast<double> (d0B));
            int i0B = wp - d0B; if (i0B < 0) i0B += bLen;
            const int i1B = (i0B == 0) ? (bLen - 1) : (i0B - 1);

            const float invFA = 1.0f - fA;
            const float invFB = 1.0f - fB;
            outL = (bufL[i0A] * invFA + bufL[i1A] * fA) * wA + (bufL[i0B] * invFB + bufL[i1B] * fB) * wB;
            outR = (bufR[i0A] * invFA + bufR[i1A] * fA) * wA + (bufR[i0B] * invFB + bufR[i1B] * fB) * wB;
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
    for (int i = 0; i < numSamples; ++i)
    {
        const float inL = sanitizeSample (fL[i]);
        const float inR = sanitizeSample (fR[i]);
        const float shL = fbHilbert.processSample (0, inL, shiftHz, sr);
        const float shR = fbHilbert.processSample (1, inR, shiftHz, sr);
        fL[i] = sanitizeSample (inL * (1.0f - shiftMix) + shL * shiftMix);
        fR[i] = sanitizeSample (inR * (1.0f - shiftMix) + shR * shiftMix);
    }
}
