#include "DelayEngine.h"
#include <cmath>

//==============================================================================
// StereoBiquad (inline RBJ Audio EQ Cookbook, zero heap allocations)
//==============================================================================
void StereoBiquad::setPeaking (double sampleRate, float freqHz, float q, float gainDb) noexcept
{
    if (sampleRate <= 0.0 || std::abs (gainDb) < 0.02f)
    {
        setBypass();
        return;
    }

    const double safeFreq = juce::jlimit (20.0, sampleRate * 0.45, static_cast<double> (freqHz));
    const double safeQ    = juce::jlimit (0.27, 34.6, static_cast<double> (q));
    const double safeGain = juce::jlimit (-18.0, 18.0, static_cast<double> (gainDb));

    const double A     = std::pow (10.0, safeGain / 40.0);
    const double omega = juce::MathConstants<double>::twoPi * safeFreq / sampleRate;
    const double sn    = std::sin (omega);
    const double cs    = std::cos (omega);
    const double alpha = sn / (2.0 * safeQ);

    const double a0 = 1.0 + alpha / A;
    if (std::abs (a0) < 1.0e-12)
    {
        setBypass();
        return;
    }

    const double invA0 = 1.0 / a0;
    b0 = static_cast<float> ((1.0 + alpha * A) * invA0);
    b1 = static_cast<float> ((-2.0 * cs) * invA0);
    b2 = static_cast<float> ((1.0 - alpha * A) * invA0);
    a1 = static_cast<float> ((-2.0 * cs) * invA0);
    a2 = static_cast<float> ((1.0 - alpha / A) * invA0);
}

void StereoBiquad::setLowShelf (double sampleRate, float freqHz, float q, float gainDb) noexcept
{
    if (sampleRate <= 0.0 || std::abs (gainDb) < 0.02f)
    {
        setBypass();
        return;
    }

    const double safeFreq = juce::jlimit (20.0, sampleRate * 0.45, static_cast<double> (freqHz));
    const double safeQ    = juce::jlimit (0.3, 4.0, static_cast<double> (q));
    const double safeGain = juce::jlimit (-18.0, 18.0, static_cast<double> (gainDb));

    const double A     = std::pow (10.0, safeGain / 40.0);
    const double omega = juce::MathConstants<double>::twoPi * safeFreq / sampleRate;
    const double sn    = std::sin (omega);
    const double cs    = std::cos (omega);
    const double alpha = sn / (2.0 * safeQ);
    const double twoSqrtAAlpha = 2.0 * std::sqrt (A) * alpha;

    const double a0 = (A + 1.0) + (A - 1.0) * cs + twoSqrtAAlpha;
    if (std::abs (a0) < 1.0e-12)
    {
        setBypass();
        return;
    }

    const double invA0 = 1.0 / a0;
    b0 = static_cast<float> ((A * ((A + 1.0) - (A - 1.0) * cs + twoSqrtAAlpha)) * invA0);
    b1 = static_cast<float> ((2.0 * A * ((A - 1.0) - (A + 1.0) * cs)) * invA0);
    b2 = static_cast<float> ((A * ((A + 1.0) - (A - 1.0) * cs - twoSqrtAAlpha)) * invA0);
    a1 = static_cast<float> ((-2.0 * ((A - 1.0) + (A + 1.0) * cs)) * invA0);
    a2 = static_cast<float> (((A + 1.0) + (A - 1.0) * cs - twoSqrtAAlpha) * invA0);
}

void StereoBiquad::setHighShelf (double sampleRate, float freqHz, float q, float gainDb) noexcept
{
    if (sampleRate <= 0.0 || std::abs (gainDb) < 0.02f)
    {
        setBypass();
        return;
    }

    const double safeFreq = juce::jlimit (20.0, sampleRate * 0.45, static_cast<double> (freqHz));
    const double safeQ    = juce::jlimit (0.3, 4.0, static_cast<double> (q));
    const double safeGain = juce::jlimit (-18.0, 18.0, static_cast<double> (gainDb));

    const double A     = std::pow (10.0, safeGain / 40.0);
    const double omega = juce::MathConstants<double>::twoPi * safeFreq / sampleRate;
    const double sn    = std::sin (omega);
    const double cs    = std::cos (omega);
    const double alpha = sn / (2.0 * safeQ);
    const double twoSqrtAAlpha = 2.0 * std::sqrt (A) * alpha;

    const double a0 = (A + 1.0) - (A - 1.0) * cs + twoSqrtAAlpha;
    if (std::abs (a0) < 1.0e-12)
    {
        setBypass();
        return;
    }

    const double invA0 = 1.0 / a0;
    b0 = static_cast<float> ((A * ((A + 1.0) + (A - 1.0) * cs + twoSqrtAAlpha)) * invA0);
    b1 = static_cast<float> ((-2.0 * A * ((A - 1.0) + (A + 1.0) * cs)) * invA0);
    b2 = static_cast<float> ((A * ((A + 1.0) + (A - 1.0) * cs - twoSqrtAAlpha)) * invA0);
    a1 = static_cast<float> ((2.0 * ((A - 1.0) - (A + 1.0) * cs)) * invA0);
    a2 = static_cast<float> (((A + 1.0) - (A - 1.0) * cs - twoSqrtAAlpha) * invA0);
}

//==============================================================================
// Layer1Clock
//==============================================================================
void Layer1Clock::prepare (double sr, int maxBlock)
{
    sampleRate = sr > 0.0 ? sr : 44100.0;
    const int safeMaxBlock = juce::jmax (64, maxBlock);
    const float maxSamp = static_cast<float> (sampleRate * kMaxDelaySec);
    maxDelaySamples.store (maxSamp, std::memory_order_relaxed);
    totalSize = static_cast<int> (std::ceil (maxSamp)) + safeMaxBlock + 16;

    dryBuffer.setSize (2, totalSize, false, true, false);
    fbBuffer.setSize (2, totalSize, false, true, false);
    freezeLoopBuf.setSize (2, totalSize, false, true, false);
    modLagPerSample.assign (static_cast<size_t> (safeMaxBlock) + 16u, 0.0f);
    modLagPerSampleR.assign (static_cast<size_t> (safeMaxBlock) + 16u, 0.0f);
    lastFeedbackMono.assign (static_cast<size_t> (safeMaxBlock) + 16u, 0.0f);
    liveJumpMixPerSample.assign (static_cast<size_t> (safeMaxBlock) + 16u, 1.0f);
    liveJumpOldLagPerSample.assign (static_cast<size_t> (safeMaxBlock) + 16u, 0.0f);
    liveJumpNewLagPerSample.assign (static_cast<size_t> (safeMaxBlock) + 16u, 0.0f);
    jumpFadeLen = juce::jmax (64, static_cast<int> (std::round (sampleRate * 0.008)));
    liveJumpFadeLen = jumpFadeLen;
    clear();
}

void Layer1Clock::clear()
{
    dryBuffer.clear();
    fbBuffer.clear();
    freezeLoopBuf.clear();
    writePos = 0;
    blockStartPos = 0;
    swellFastEnv = 0.0f;
    swellSlowEnv = 0.0f;
    swellGain = 1.0f;
    decimCounter = 0;
    heldSample = { 0.0f, 0.0f };
    clockLpState = { 0.0f, 0.0f };
    admIntegrator = { 0.0f, 0.0f };
    admStep = { 0.01f, 0.01f };
    ageLpState = { 0.0f, 0.0f };
    ageBumpState = { 0.0f, 0.0f };
    crinkleLagState = 0.0f;
    crinkleDropEnv = 0.0f;
    hissLp = { 0.0f, 0.0f };
    hissHp = { 0.0f, 0.0f };
    companderInEnv = 0.0f;
    wowPhase = 0.0;
    flutterPhase = 0.0;
    currentWowSamples = 0.0f;
    currentPerfTimeScale.store (1.0f, std::memory_order_relaxed);
    brakeSpeed = 1.0f;
    brakeFreezeLag = 0.0f;
    wasFrozen = false;
    wasFrozenPost = false;
    freezeLoopLen = 4096;
    freezeWriteIdx = 0;
    freezeReadPhase = 0.0;
    postHistoryWritePos = 0;
    shCapturing = false;
    shCapturePos = 0;
    shCooldownSamples = 0;
    shWasAbove = false;
    shCaptureCount.store (0, std::memory_order_relaxed);
    eraLpWarm = { 0.0f, 0.0f };
    eraLpSub  = { 0.0f, 0.0f };
    eraLpTilt = { 0.0f, 0.0f };
    oilCanHp  = { 0.0f, 0.0f };
    oilCanBp  = { 0.0f, 0.0f };
    extLfoPhaseA = 0.0;
    extLfoPhaseB = 0.23;
    lorenzX = 0.1; lorenzY = 0.0; lorenzZ = 20.0;
    randWalkState = 0.0f;
    randWalkStateR = 0.0f;
    randHoldTarget = 0.0f;
    randHoldTargetR = 0.0f;
    modGlideState = 0.0f;
    modGlideStateR = 0.0f;
    std::fill (lastFeedbackMono.begin(), lastFeedbackMono.end(), 0.0f);
    envWarpDet = 0.0f;
    envWarpLag = 0.0f;
    envWarpVel = 0.0f;
    envWarpLevel.store (0.0f, std::memory_order_relaxed);
    degradeAccum = 0.0f;
    degradeHeld = { 0.0f, 0.0f };
    vhsHpState = { 0.0f, 0.0f };
    vhsLpState = { 0.0f, 0.0f };
    burnEnv = 0.0f;
    burnDropEnv = 0.0f;
    revTremPhase = 0.0;
    revTremClickEnv = 0.0f;
    splicePhaseSamples = 0.0;
    spliceEnv = 0.0f;
    spliceClickCount.store (0, std::memory_order_relaxed);
    fsrSpeed = 1.0f;
    fsrLag = 0.0f;
    dustCrackleEnv = 0.0f;
    dropoutEnv = 0.0f;
    jumpClockPhase = 0.0;
    jumpFromPhase = 0.0;
    jumpFadePos = jumpFadeLen;
    jumpReverseActive = false;
    liveJumpFadePos = liveJumpFadeLen;
    liveJumpOldLag = 0.0f;
    liveJumpNewLag = 0.0f;
    std::fill (liveJumpMixPerSample.begin(), liveJumpMixPerSample.end(), 1.0f);
    std::fill (liveJumpOldLagPerSample.begin(), liveJumpOldLagPerSample.end(), 0.0f);
    std::fill (liveJumpNewLagPerSample.begin(), liveJumpNewLagPerSample.end(), 0.0f);
    bufJumpCount.store (0, std::memory_order_relaxed);
}

float Layer1Clock::nextWhiteNoise() noexcept
{
    uint32_t x = noiseRng;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    noiseRng = x != 0u ? x : 0x13579bdfu;
    return (static_cast<float> (noiseRng & 0x00ffffffu) / 8388608.0f) - 1.0f;
}

void Layer1Clock::applySeamCrossfade (float* flL, float* flR, int len, const float* preL, const float* preR, int preCount) noexcept
{
    if (flL == nullptr || flR == nullptr || len < 16)
        return;
    const int seam = juce::jmin (24, len / 6, preCount);
    for (int k = 0; k < seam; ++k)
    {
        const float a = static_cast<float> (k) / static_cast<float> (juce::jmax (1, seam));
        const int tailIdx = len - seam + k;
        flL[tailIdx] = flL[tailIdx] * (1.0f - a) + preL[k] * a;
        flR[tailIdx] = flR[tailIdx] * (1.0f - a) + preR[k] * a;
    }
}

float Layer1Clock::shapePreampSample (float x, int model, float driveGain) noexcept
{
    const float in = Layer4Safety::sanitizeSample (x);
    if (model <= 0 && driveGain <= 1.005f)
        return in;

    const float driven = in * driveGain;
    const float comp = 1.0f / std::sqrt (juce::jmax (1.0f, driveGain));

    switch (model)
    {
        case 1: // EP-3 FET (asymmetric warm even-order saturation)
        {
            const float asym = driven + 0.14f * driven * std::abs (driven) * 0.35f;
            return std::tanh (asym) * comp;
        }
        case 2: // DMM Analog BBD input drive
        {
            const float soft = driven / (1.0f + 0.72f * std::abs (driven));
            return juce::jlimit (-1.25f, 1.25f, soft * 1.32f * comp);
        }
        case 3: // Tube triode
        {
            const float shaped = (driven >= 0.0f) ? std::tanh (driven * 1.25f)
                                                  : (0.86f * std::tanh (driven * 0.92f));
            return shaped * comp;
        }
        case 4: // Studio Tape
        {
            const float s = std::tanh (driven * 0.95f);
            return (s - 0.08f * s * s * s) * 1.06f * comp;
        }
        default: // Clean + pure drive soft-clip
            return std::tanh (driven) * comp;
    }
}

float Layer1Clock::processDacSample (float x, int ch, int dacModel) noexcept
{
    const size_t c = static_cast<size_t> (ch & 1);
    float s = Layer4Safety::sanitizeSample (x);

    switch (dacModel)
    {
        case 1: // Tape (warm 7.5 kHz repro bandwidth + gentle saturation)
        {
            const float cutCoeff = static_cast<float> (1.0 - std::exp (-juce::MathConstants<double>::twoPi * 7500.0 / sampleRate));
            clockLpState[c] += cutCoeff * (std::tanh (s * 1.12f) - clockLpState[c]);
            return Layer4Safety::sanitizeSample (clockLpState[c]);
        }
        case 2: // BBD (dark 3.6 kHz bucket-brigade rolloff)
        {
            const float cutCoeff = static_cast<float> (1.0 - std::exp (-juce::MathConstants<double>::twoPi * 3600.0 / sampleRate));
            clockLpState[c] += cutCoeff * (std::tanh (s * 1.18f) - clockLpState[c]);
            return Layer4Safety::sanitizeSample (clockLpState[c]);
        }
        case 3: // 12-Bit Companded PCM
        {
            const float sign = (s >= 0.0f) ? 1.0f : -1.0f;
            const float companded = std::sqrt (juce::jlimit (0.0f, 4.0f, std::abs (s)));
            constexpr float kLevels12 = 2048.0f;
            const float q = std::round (companded * kLevels12) / kLevels12;
            return sign * q * q;
        }
        case 4: // 10-Bit Early Rack Crunch (reduced headroom + 11 kHz bandwidth)
        {
            constexpr float kLevels = 512.0f;
            const float q = std::round (s * kLevels) / kLevels;
            const float cutCoeff = static_cast<float> (1.0 - std::exp (-juce::MathConstants<double>::twoPi * 11000.0 / sampleRate));
            clockLpState[c] += cutCoeff * (q - clockLpState[c]);
            return Layer4Safety::sanitizeSample (clockLpState[c]);
        }
        case 5: // 1-Bit Adaptive Delta Modulation (DeltaLab style)
        {
            float integ = admIntegrator[c];
            float step  = admStep[c];
            const float diff = s - integ;
            const float dir = (diff >= 0.0f) ? 1.0f : -1.0f;
            integ = juce::jlimit (-2.0f, 2.0f, integ + dir * step);
            step = juce::jlimit (0.0008f, 0.18f, step * ((std::abs (diff) > step * 1.5f) ? 1.35f : 0.86f));
            admIntegrator[c] = integ * 0.9995f;
            admStep[c] = step;
            return Layer4Safety::sanitizeSample (admIntegrator[c]);
        }
        case 6: // 18-Bit Early Rack PCM with MSB zero-crossing crossover grit (Lexicon 224/480L style)
        {
            constexpr float kCrossZone = 0.009f;
            constexpr float kLevels18 = 131072.0f;
            const float absS = std::abs (s);
            const float sign = (s >= 0.0f) ? 1.0f : -1.0f;
            float shaped = s;
            if (absS < kCrossZone)
            {
                // Subtle sign-bit MSB transition kink & coarse deadband at quiet tail levels
                constexpr float kTailStep = 0.00065f;
                shaped = std::round ((s * 0.62f) / kTailStep) * kTailStep;
            }
            else
            {
                shaped = sign * (absS - kCrossZone * 0.38f);
                shaped = std::round (shaped * kLevels18) / kLevels18;
            }
            const float cutCoeff = static_cast<float> (1.0 - std::exp (-juce::MathConstants<double>::twoPi * 14500.0 / sampleRate));
            clockLpState[c] += cutCoeff * (shaped - clockLpState[c]);
            return Layer4Safety::sanitizeSample (clockLpState[c]);
        }
        case 7: // 8-Bit Lo-Fi Crush (Bastl MicroGranny / Line 6 Low-Res)
        {
            constexpr float kLevels8 = 128.0f;
            const float q = std::round (juce::jlimit (-1.5f, 1.5f, s) * kLevels8) / kLevels8;
            const float cutCoeff = static_cast<float> (1.0 - std::exp (-juce::MathConstants<double>::twoPi * 9500.0 / sampleRate));
            clockLpState[c] += cutCoeff * (q - clockLpState[c]);
            return Layer4Safety::sanitizeSample (clockLpState[c]);
        }
        case 8: // PT2399 Lo-Fi CMOS Echo (DBA Echo Dream 2 gritty saturation + dark 2.9 kHz noise)
        {
            const float sat = std::tanh (s * 1.48f) + 0.0022f * nextWhiteNoise();
            constexpr float kPtLevels = 320.0f;
            const float q = std::round (sat * kPtLevels) / kPtLevels;
            const float cutCoeff = static_cast<float> (1.0 - std::exp (-juce::MathConstants<double>::twoPi * 2900.0 / sampleRate));
            clockLpState[c] += cutCoeff * (q - clockLpState[c]);
            return Layer4Safety::sanitizeSample (clockLpState[c] * 1.05f);
        }
        case 9: // Tel-Ray / OBNE Black Fountain Oil Can (warm resonant bandpass + charge saturation)
        {
            const float hpC = static_cast<float> (1.0 - std::exp (-juce::MathConstants<double>::twoPi * 185.0 / sampleRate));
            const float lpC = static_cast<float> (1.0 - std::exp (-juce::MathConstants<double>::twoPi * 2550.0 / sampleRate));
            oilCanHp[c] += hpC * (s - oilCanHp[c]);
            const float hpOut = s - oilCanHp[c];
            const float driven = std::tanh ((hpOut - 0.18f * oilCanBp[c]) * 1.24f);
            oilCanBp[c] += lpC * (driven - oilCanBp[c]);
            clockLpState[c] += lpC * (oilCanBp[c] - clockLpState[c]);
            return Layer4Safety::sanitizeSample (clockLpState[c] * 1.18f);
        }
        default:
            return s;
    }
}

void Layer1Clock::beginBlock (const float* dryL,
                              const float* dryR,
                              int numSamples,
                              float inputSendGain,
                              int preampModel,
                              float preampDrive,
                              float inputSwell,
                              int dacModel,
                              int clockMultIdx,
                              bool freezeEnabled,
                              bool momentaryRubber,
                              bool momentaryBrake,
                              float freezeLoopSamples,
                              int stereoMode,
                              int freezeMode,
                              bool loopHalfSpeed,
                              bool loopReverse,
                              int eraMode,
                              float tapeAge,
                              float driveNoise,
                              bool companderOn,
                              float shThreshold,
                              float rubberSlewMs,
                              float mashAmount,
                              bool looperPostFx,
                              const ClockModConfig& clockMod,
                              const DegradeConfig& degrade,
                              const LoopMemoryConfig& loopMem)
{
    if (totalSize <= 0 || numSamples <= 0)
        return;

    blockStartPos = writePos;
    float* dL = dryBuffer.getWritePointer (0);
    float* dR = dryBuffer.getWritePointer (1);
    float* fL = fbBuffer.getWritePointer (0);
    float* fR = fbBuffer.getWritePointer (1);

    const bool preFreezeActive = freezeEnabled && ! looperPostFx;
    if (preFreezeActive && ! wasFrozen && freezeLoopBuf.getNumSamples() >= totalSize)
    {
        freezeLoopLen = juce::jlimit (64, totalSize - 8, juce::roundToInt (freezeLoopSamples));
        float* flL = freezeLoopBuf.getWritePointer (0);
        float* flR = freezeLoopBuf.getWritePointer (1);

        for (int k = 0; k < freezeLoopLen; ++k)
        {
            int srcIdx = writePos - freezeLoopLen + k;
            while (srcIdx < 0) srcIdx += totalSize;
            while (srcIdx >= totalSize) srcIdx -= totalSize;
            const float vL = Layer4Safety::sanitizeSample (dL[srcIdx] + fL[srcIdx]);
            const float vR = Layer4Safety::sanitizeSample (dR[srcIdx] + fR[srcIdx]);
            flL[k] = std::abs (vL) > 0.95f ? std::tanh (vL) : vL;
            flR[k] = std::abs (vR) > 0.95f ? std::tanh (vR) : vR;
        }

        const int seam = juce::jmin (24, freezeLoopLen / 6);
        std::array<float, 24> preL {};
        std::array<float, 24> preR {};
        for (int k = 0; k < seam; ++k)
        {
            int preIdx = writePos - freezeLoopLen - seam + k;
            while (preIdx < 0) preIdx += totalSize;
            while (preIdx >= totalSize) preIdx -= totalSize;
            preL[static_cast<size_t> (k)] = Layer4Safety::sanitizeSample (dL[preIdx] + fL[preIdx]);
            preR[static_cast<size_t> (k)] = Layer4Safety::sanitizeSample (dR[preIdx] + fR[preIdx]);
        }
        applySeamCrossfade (flL, flR, freezeLoopLen, preL.data(), preR.data(), seam);

        freezeWriteIdx = 0;
        freezeReadPhase = 0.0;
        shCapturing = false;
        shCapturePos = 0;
        shCooldownSamples = 0;
        shWasAbove = false;
        wasFrozen = true;
    }
    else if (! preFreezeActive)
    {
        wasFrozen = false;
        if (! freezeEnabled)
        {
            shCapturing = false;
            shCapturePos = 0;
            shCooldownSamples = 0;
            shWasAbove = false;
        }
    }

    float* flL = (freezeLoopBuf.getNumSamples() >= totalSize) ? freezeLoopBuf.getWritePointer (0) : nullptr;
    float* flR = (freezeLoopBuf.getNumSamples() >= totalSize) ? freezeLoopBuf.getWritePointer (1) : nullptr;
    const double midiRatio = juce::jlimit (0.125, 8.0, static_cast<double> (std::isfinite (loopMem.midiPitchRatio) ? loopMem.midiPitchRatio : 1.0f));
    const double baseLoopStep = (loopHalfSpeed ? 0.5 : 1.0) * (loopReverse ? -1.0 : 1.0) * midiRatio;
    const int safeJumpMode = juce::jlimit (0, 3, loopMem.bufJumpMode);
    const double jumpInc = juce::jlimit (0.25, 16.0, static_cast<double> (loopMem.bufJumpRate)) / sampleRate;
    const float safeJumpProb = juce::jlimit (0.0f, 1.0f, loopMem.bufJumpProb);
    const int trimStartSamp = juce::jlimit (0, juce::jmax (0, freezeLoopLen - 64),
                                            static_cast<int> (std::round (juce::jlimit (0.0f, 300.0f, loopMem.loopStartTrimMs) * 0.001 * sampleRate)));
    const int trimEndInward = juce::jlimit (0, juce::jmax (0, freezeLoopLen - trimStartSamp - 64),
                                            static_cast<int> (std::round (juce::jlimit (0.0f, 300.0f, loopMem.loopEndTrimMs) * 0.001 * sampleRate)));
    const int effLoopStart = trimStartSamp;
    const int effLoopLen = juce::jmax (64, freezeLoopLen - trimStartSamp - trimEndInward);
    const int editHalfSamp = juce::jmin (effLoopLen / 2, juce::jmax (32, static_cast<int> (std::round (0.150 * sampleRate))));
    const int editSpanSamp = juce::jmax (64, editHalfSamp * 2);
    const float safeDropouts = juce::jlimit (0.0f, 1.0f, degrade.tapeDropouts);
    const float safeDust = juce::jlimit (0.0f, 1.0f, degrade.tapeDust);
    const float dropDecay = static_cast<float> (std::exp (-1.0 / (0.026 * sampleRate)));
    const float dustDecay = static_cast<float> (std::exp (-1.0 / (0.0014 * sampleRate)));

    const float safeSend = Layer4Safety::sanitizeSample (inputSendGain);
    const float safeAge = juce::jlimit (0.0f, 1.0f, tapeAge);
    const float safeNoise = juce::jlimit (0.0f, 1.0f, driveNoise);
    const float safeMash = juce::jlimit (0.0f, 1.0f, mashAmount);
    const float safeShThresh = juce::jlimit (0.015f, 0.9f, shThreshold);
    const float driveGain = (preampDrive > 0.001f) ? std::pow (10.0f, (preampDrive * 16.0f) / 20.0f) : 1.0f;
    const int decimFactor = (clockMultIdx == 1) ? 2 : ((clockMultIdx == 2) ? 4 : ((clockMultIdx == 3) ? 8 : 1));
    const double aaCutoff = 18000.0 / static_cast<double> (decimFactor);
    const float aaCoeff = static_cast<float> (1.0 - std::exp (-juce::MathConstants<double>::twoPi * aaCutoff / sampleRate));

    // Era Voicing filter coefficients: Past (warm 3.2 kHz rolloff + 280 Hz body) vs Future (900 Hz clarity tilt)
    const float eraWarmCoeff = static_cast<float> (1.0 - std::exp (-juce::MathConstants<double>::twoPi * 3200.0 / sampleRate));
    const float eraSubCoeff  = static_cast<float> (1.0 - std::exp (-juce::MathConstants<double>::twoPi * 280.0 / sampleRate));
    const float eraTiltCoeff = static_cast<float> (1.0 - std::exp (-juce::MathConstants<double>::twoPi * 900.0 / sampleRate));

    // Tape Age / Crinkle & Drive Noise coefficients
    const double ageCutHz = 14500.0 * std::pow (3100.0 / 14500.0, static_cast<double> (safeAge));
    const float ageLpCoeff = static_cast<float> (1.0 - std::exp (-juce::MathConstants<double>::twoPi * ageCutHz / sampleRate));
    const float ageBumpCoeff = static_cast<float> (1.0 - std::exp (-juce::MathConstants<double>::twoPi * 115.0 / sampleRate));
    const float crinkleLpCoeff = static_cast<float> (1.0 - std::exp (-juce::MathConstants<double>::twoPi * 14.0 / sampleRate));
    const float crinkleDropDecay = static_cast<float> (std::exp (-1.0 / (0.032 * sampleRate)));
    const float hissLpCoeff = static_cast<float> (1.0 - std::exp (-juce::MathConstants<double>::twoPi * 4800.0 / sampleRate));
    const float hissHpCoeff = static_cast<float> (1.0 - std::exp (-juce::MathConstants<double>::twoPi * 190.0 / sampleRate));
    const float hissGain = safeNoise * safeNoise * 0.028f;

    // Vintage Compander input 2:1 compressor coefficients (NE570 style)
    const float compAtt = static_cast<float> (std::exp (-1.0 / (0.0032 * sampleRate)));
    const float compRel = static_cast<float> (std::exp (-1.0 / (0.068 * sampleRate)));

    // Envelope constants for Input Auto-Swell
    const float fastAtt = static_cast<float> (std::exp (-1.0 / (0.003 * sampleRate)));
    const float fastRel = static_cast<float> (std::exp (-1.0 / (0.080 * sampleRate)));
    const double swellRiseSec = 0.035 + static_cast<double> (juce::jlimit (0.0f, 1.0f, inputSwell)) * 0.62;
    const float swellRiseCoeff = static_cast<float> (1.0 - std::exp (-1.0 / (swellRiseSec * sampleRate)));

    // Momentary Rubberneck (tunable slew, 0.5x octave-up) + MASH + Zone C VCO clock sweep (x0.25..x1.25)
    const float mashScale = 1.0f - 0.12f * safeMash;
    const float safeVco = juce::jlimit (0.25f, 1.25f, std::isfinite (clockMod.vcoFactor) ? clockMod.vcoFactor : 1.0f);
    const float targetScale = (momentaryRubber ? 0.5f : 1.0f) * mashScale * safeVco;
    const double rubSec = juce::jlimit (0.020, 0.800, static_cast<double> (rubberSlewMs) * 0.001);
    const float scaleSlew = static_cast<float> (1.0 - std::exp (-static_cast<double> (numSamples) / (rubSec * sampleRate)));
    {
        const float cur = currentPerfTimeScale.load (std::memory_order_relaxed);
        currentPerfTimeScale.store (cur + scaleSlew * (targetScale - cur), std::memory_order_relaxed);
    }

    const float targetBrakeSpeed = momentaryBrake ? 0.0f : 1.0f;
    const float brakeSlew = static_cast<float> (1.0 - std::exp (-1.0 / (0.18 * sampleRate)));
    const float brakeReleaseDecay = static_cast<float> (std::exp (-1.0 / (0.0052 * sampleRate)));
    const float swellSlowDecay = static_cast<float> (std::exp (-1.0 / (0.0139 * sampleRate)));
    const float maxDelaySamp = maxDelaySamples.load (std::memory_order_relaxed);

    // Tape / BBD analog drift LFOs + Tape Age irregular crinkle
    const double twoPi = juce::MathConstants<double>::twoPi;
    const double wowInc = twoPi * 0.58 / sampleRate;
    const double flutInc = twoPi * 6.3 / sampleRate;
    const float baseModDepth = (dacModel == 1) ? static_cast<float> (sampleRate * 0.00085)
                             : ((dacModel == 2) ? static_cast<float> (sampleRate * 0.00045) : 0.0f);
    const float modDepthSamples = baseModDepth + safeAge * static_cast<float> (sampleRate * 0.00065);
    const float maxCrinkleLag = safeAge * static_cast<float> (sampleRate * 0.0014);
    const int shDebounceLen = juce::jmax (128, static_cast<int> (std::round (0.11 * sampleRate)));

    // Zone C (#6) clock modulation precompute
    static constexpr std::array<float, 5> kOverModMults { 1.0f, 4.0f, 8.0f, 16.0f, 32.0f };
    const int extWave = juce::jlimit (0, 5, clockMod.waveMode);
    const double extRate = juce::jlimit (0.05, 20.0, static_cast<double> (clockMod.rateHz));
    const float extDepth = juce::jlimit (0.0f, 1.0f, clockMod.depth);
    const float extShape = juce::jlimit (0.0f, 1.0f, clockMod.shape);
    const float extRandRatio = juce::jlimit (0.0f, 1.0f, clockMod.randRatio);
    const double extGlideSec = juce::jlimit (0.001, 0.400, static_cast<double> (clockMod.glideMs) * 0.001);
    const float extGlideCoeff = static_cast<float> (1.0 - std::exp (-1.0 / (extGlideSec * sampleRate)));
    const float overModMult = kOverModMults[static_cast<size_t> (juce::jlimit (0, 4, clockMod.overModIdx))];
    const float safeSelfFm = juce::jlimit (0.0f, 1.0f, clockMod.selfFmAmt);
    const double stereoPhaseRad = juce::jlimit (0.0, juce::MathConstants<double>::pi,
                                                static_cast<double> (clockMod.stereoPhaseDeg) * (juce::MathConstants<double>::pi / 180.0));
    const double stereoPhaseCycles = stereoPhaseRad / twoPi;
    const bool hasStereoModPhase = stereoPhaseRad > 1.0e-4;
    const float cosStereo = static_cast<float> (std::cos (stereoPhaseRad));
    const float sinStereo = static_cast<float> (std::sin (stereoPhaseRad));
    const float maxSafeModLag = maxDelaySamp * 0.48f;
    const float extMaxSamples = juce::jmin (maxSafeModLag * 0.65f,
                                            extDepth * overModMult * static_cast<float> (sampleRate * 0.0045));
    const float selfFmMaxSamples = juce::jmin (maxSafeModLag * 0.35f,
                                               safeSelfFm * (1.0f + 0.18f * (overModMult - 1.0f)) * static_cast<float> (sampleRate * 0.0065));
    const double lorenzDt = juce::jlimit (1.0e-5, 0.0075, (extRate * 1.55) / sampleRate);
    const float rwStep = static_cast<float> (std::sqrt (extRate / sampleRate)) * 0.55f;
    const float rwLeak = static_cast<float> (std::exp (-extRate * 0.25 / sampleRate));

    // Zone C (#7) envelope tape-eating warp, lo-fi degrade, VHS scrape, burned oxide, rev trem, splice clicks & FSR drop
    const float safeEnvWarp = juce::jlimit (0.0f, 1.0f, degrade.envWarpAmt);
    const float safeEnvThresh = juce::jlimit (0.02f, 0.90f, degrade.envWarpThresh);
    const float envWarpAtt = static_cast<float> (std::exp (-1.0 / (0.004 * sampleRate)));
    const float envWarpRel = static_cast<float> (std::exp (-1.0 / (0.110 * sampleRate)));
    const float envWarpMaxSamp = juce::jmin (maxSafeModLag * 0.40f,
                                             safeEnvWarp * (degrade.envWarpRunaway ? 1.85f : 1.0f) * static_cast<float> (sampleRate * 0.026));
    const float safeDegrade = juce::jlimit (0.0f, 1.0f, degrade.degradeAmt);
    const float degradeRatio = 1.0f + safeDegrade * safeDegrade * 27.0f; // 1x..28x ZOH downsampling
    const float safeBits = juce::jlimit (4.0f, 24.0f, degrade.bitCrushBits);
    const bool doBitCrush = safeBits < 23.5f;
    const float bitLevels = doBitCrush ? std::pow (2.0f, safeBits - 1.0f) : 0.0f;
    const float safeVhs = juce::jlimit (0.0f, 1.0f, degrade.vhsScrape);
    const double vhsHpHz = 28.0 + static_cast<double> (safeVhs * safeVhs) * 490.0;
    const double vhsLpHz = 18000.0 * std::pow (1900.0 / 18000.0, static_cast<double> (safeVhs));
    const float vhsHpCoeff = static_cast<float> (1.0 - std::exp (-twoPi * vhsHpHz / sampleRate));
    const float vhsLpCoeff = static_cast<float> (1.0 - std::exp (-twoPi * vhsLpHz / sampleRate));
    const float safeBurn = juce::jlimit (0.0f, 1.0f, degrade.burnTape);
    const float burnRel = static_cast<float> (std::exp (-1.0 / (0.045 * sampleRate)));
    const float burnDropDec = static_cast<float> (std::exp (-1.0 / (0.022 * sampleRate)));
    const float safeRevTrem = juce::jlimit (0.0f, 1.0f, degrade.revTremAmt);
    const double revTremInc = (1.6 + static_cast<double> (extRate) * 0.45) / sampleRate;
    const float revTremClickDec = static_cast<float> (std::exp (-1.0 / (0.0018 * sampleRate)));
    const float safeSplice = juce::jlimit (0.0f, 1.0f, degrade.spliceClick);
    const double splicePeriod = juce::jmax (256.0, static_cast<double> (degrade.loopPeriodSamples));
    const float spliceDec = static_cast<float> (std::exp (-1.0 / (0.0028 * sampleRate)));
    const float fsrSlew = static_cast<float> (1.0 - std::exp (-1.0 / (0.085 * sampleRate)));
    const float fsrRelDec = static_cast<float> (std::exp (-1.0 / (0.012 * sampleRate)));
    float blockPeakWarp = 0.0f;

    int pos = writePos;
    for (int i = 0; i < numSamples; ++i)
    {
        wowPhase += wowInc;
        if (wowPhase >= twoPi) wowPhase -= twoPi;
        flutterPhase += flutInc;
        if (flutterPhase >= twoPi) flutterPhase -= twoPi;

        float crinkleLag = 0.0f;
        float crinkleGain = 1.0f;
        if (safeAge > 0.001f)
        {
            const float nVal = nextWhiteNoise();
            if (std::abs (nVal) > (0.9965f - 0.008f * safeAge))
                crinkleDropEnv = juce::jmin (1.0f, crinkleDropEnv + 0.65f * safeAge);
            crinkleDropEnv *= crinkleDropDecay;
            crinkleLagState += crinkleLpCoeff * (nVal * maxCrinkleLag - crinkleLagState);
            crinkleLag = crinkleLagState + crinkleDropEnv * maxCrinkleLag * 0.6f;
            crinkleGain = 1.0f - 0.18f * safeAge * crinkleDropEnv;
        }
        else
        {
            crinkleLagState = 0.0f;
            crinkleDropEnv = 0.0f;
        }

        // Zone C (#6): Extended clock oscillator evaluation (with optional L/R stereo phase offset)
        float extLagL = 0.0f;
        float extLagR = 0.0f;
        float oilCanAmpGainL = 1.0f;
        float oilCanAmpGainR = 1.0f;
        if (extWave > 0 && extDepth > 0.0005f)
        {
            const double prevA = extLfoPhaseA;
            float periodicValL = 0.0f;
            float periodicValR = 0.0f;

            switch (extWave)
            {
                case 1: // Morphing Triangle -> Sine -> Square (EQD Space Spiral / T-120)
                {
                    extLfoPhaseA += extRate / sampleRate;
                    if (extLfoPhaseA >= 1.0) extLfoPhaseA -= std::floor (extLfoPhaseA);
                    const float triL = static_cast<float> (1.0 - 4.0 * std::abs (extLfoPhaseA - 0.5));
                    const float sqL  = (extLfoPhaseA < 0.5) ? 1.0f : -1.0f;
                    periodicValL = triL * (1.0f - extShape) + sqL * extShape;
                    if (hasStereoModPhase)
                    {
                        double phR = extLfoPhaseA + stereoPhaseCycles;
                        if (phR >= 1.0) phR -= 1.0;
                        const float triR = static_cast<float> (1.0 - 4.0 * std::abs (phR - 0.5));
                        const float sqR  = (phR < 0.5) ? 1.0f : -1.0f;
                        periodicValR = triR * (1.0f - extShape) + sqR * extShape;
                    }
                    else
                    {
                        periodicValR = periodicValL;
                    }
                    break;
                }
                case 2: // Smooth Brownian Random-Walk Drift (Fairfield Meet Maude)
                {
                    extLfoPhaseA += extRate / sampleRate;
                    if (extLfoPhaseA >= 1.0) extLfoPhaseA -= std::floor (extLfoPhaseA);
                    randWalkState = juce::jlimit (-1.0f, 1.0f, randWalkState * rwLeak + nextWhiteNoise() * rwStep);
                    periodicValL = randWalkState;
                    if (hasStereoModPhase)
                    {
                        randWalkStateR = juce::jlimit (-1.0f, 1.0f, randWalkStateR * rwLeak + nextWhiteNoise() * rwStep);
                        periodicValR = juce::jlimit (-1.0f, 1.0f, randWalkState * cosStereo + randWalkStateR * sinStereo);
                    }
                    else
                    {
                        periodicValR = periodicValL;
                    }
                    break;
                }
                case 3: // Lorenz Attractor Chaos (EAE Sending V2) — bounded RK2 midpoint
                {
                    extLfoPhaseA += extRate / sampleRate;
                    if (extLfoPhaseA >= 1.0) extLfoPhaseA -= std::floor (extLfoPhaseA);
                    constexpr double sigma = 10.0, rho = 28.0, beta = 8.0 / 3.0;
                    const double dx1 = sigma * (lorenzY - lorenzX);
                    const double dy1 = lorenzX * (rho - lorenzZ) - lorenzY;
                    const double dz1 = lorenzX * lorenzY - beta * lorenzZ;
                    const double mx = lorenzX + 0.5 * lorenzDt * dx1;
                    const double my = lorenzY + 0.5 * lorenzDt * dy1;
                    const double mz = lorenzZ + 0.5 * lorenzDt * dz1;
                    lorenzX += lorenzDt * (sigma * (my - mx));
                    lorenzY += lorenzDt * (mx * (rho - mz) - my);
                    lorenzZ += lorenzDt * (mx * my - beta * mz);
                    if (! std::isfinite (lorenzX) || ! std::isfinite (lorenzY) || ! std::isfinite (lorenzZ))
                    {
                        lorenzX = 0.1; lorenzY = 0.0; lorenzZ = 20.0;
                    }
                    lorenzX = juce::jlimit (-45.0, 45.0, lorenzX);
                    lorenzY = juce::jlimit (-45.0, 45.0, lorenzY);
                    lorenzZ = juce::jlimit (0.0, 65.0, lorenzZ);
                    periodicValL = juce::jlimit (-1.0f, 1.0f, static_cast<float> (lorenzX / 20.0));
                    if (hasStereoModPhase)
                    {
                        const float quadY = juce::jlimit (-1.0f, 1.0f, static_cast<float> (lorenzY / 26.0));
                        periodicValR = juce::jlimit (-1.0f, 1.0f, periodicValL * cosStereo + quadY * sinStereo);
                    }
                    else
                    {
                        periodicValR = periodicValL;
                    }
                    break;
                }
                case 4: // Cross-Modulating Dual Unstable LFOs (Ezhi & Aka / Flower Dahlia)
                {
                    const double sinB = std::sin (twoPi * extLfoPhaseB);
                    const double sinA = std::sin (twoPi * extLfoPhaseA);
                    const double fmIdx = 0.35 + static_cast<double> (extShape) * 2.2;
                    extLfoPhaseA += std::max (0.02, extRate * (1.0 + fmIdx * sinB)) / sampleRate;
                    extLfoPhaseB += std::max (0.02, extRate * 0.618 * (1.0 + fmIdx * 0.8 * sinA)) / sampleRate;
                    extLfoPhaseA -= std::floor (extLfoPhaseA);
                    extLfoPhaseB -= std::floor (extLfoPhaseB);
                    periodicValL = static_cast<float> (0.72 * std::sin (twoPi * extLfoPhaseA) + 0.28 * sinB);
                    if (hasStereoModPhase)
                    {
                        periodicValR = static_cast<float> (0.72 * std::sin (twoPi * (extLfoPhaseA + stereoPhaseCycles))
                                                         + 0.28 * std::sin (twoPi * (extLfoPhaseB + stereoPhaseCycles)));
                    }
                    else
                    {
                        periodicValR = periodicValL;
                    }
                    break;
                }
                case 5: // Viscous Oil Can Flywheel Vibrato + Pulsing Tremolo (Tel-Ray / OBNE Black Fountain)
                default:
                {
                    const double w = twoPi * extLfoPhaseA;
                    const double visc = 0.22 + 0.35 * static_cast<double> (extShape);
                    extLfoPhaseA += (extRate * (1.0 + visc * std::sin (w))) / sampleRate;
                    extLfoPhaseA -= std::floor (extLfoPhaseA);
                    const double lopeL = std::sin (twoPi * extLfoPhaseA) + 0.28 * std::sin (2.0 * twoPi * extLfoPhaseA + 0.7);
                    periodicValL = juce::jlimit (-1.0f, 1.0f, static_cast<float> (lopeL * 0.78));
                    const float tremAmt = (0.14f + 0.22f * extShape) * extDepth;
                    oilCanAmpGainL = 1.0f - tremAmt * (0.5f - 0.5f * periodicValL);
                    if (hasStereoModPhase)
                    {
                        const double phR = extLfoPhaseA + stereoPhaseCycles;
                        const double lopeR = std::sin (twoPi * phR) + 0.28 * std::sin (2.0 * twoPi * phR + 0.7);
                        periodicValR = juce::jlimit (-1.0f, 1.0f, static_cast<float> (lopeR * 0.78));
                        oilCanAmpGainR = 1.0f - tremAmt * (0.5f - 0.5f * periodicValR);
                    }
                    else
                    {
                        periodicValR = periodicValL;
                        oilCanAmpGainR = oilCanAmpGainL;
                    }
                    break;
                }
            }

            if (extLfoPhaseA < prevA)
            {
                randHoldTarget = nextWhiteNoise();
                randHoldTargetR = hasStereoModPhase ? nextWhiteNoise() : randHoldTarget;
            }

            const float blendedL = periodicValL * (1.0f - extRandRatio) + randHoldTarget * extRandRatio;
            modGlideState += extGlideCoeff * (blendedL - modGlideState);
            extLagL = modGlideState * extMaxSamples;

            if (hasStereoModPhase)
            {
                const float blendedR = periodicValR * (1.0f - extRandRatio) + randHoldTargetR * extRandRatio;
                modGlideStateR += extGlideCoeff * (blendedR - modGlideStateR);
                extLagR = modGlideStateR * extMaxSamples;
            }
            else
            {
                modGlideStateR = modGlideState;
                extLagR = extLagL;
            }
        }
        else
        {
            modGlideState *= 0.995f;
            modGlideStateR *= 0.995f;
        }

        // Audio-rate SOMA Lyra-8 Self-FM from prior block feedback buffer
        float selfFmLag = 0.0f;
        if (safeSelfFm > 0.0005f && static_cast<size_t> (i) < lastFeedbackMono.size())
            selfFmLag = std::tanh (lastFeedbackMono[static_cast<size_t> (i)] * 1.4f) * selfFmMaxSamples;

        const float rawInL = Layer4Safety::sanitizeSample (dryL[i]) * safeSend;
        const float rawInR = Layer4Safety::sanitizeSample (dryR[i]) * safeSend;

        // Zone C (#7): Threshold-triggered Envelope Tape-Eating Warp (Snazzy FX Wow & Flutter)
        float envWarpSamp = 0.0f;
        if (safeEnvWarp > 0.0005f)
        {
            const float pk = juce::jmax (std::abs (rawInL), std::abs (rawInR));
            envWarpDet = (pk > envWarpDet) ? (envWarpAtt * envWarpDet + (1.0f - envWarpAtt) * pk)
                                           : (envWarpRel * envWarpDet + (1.0f - envWarpRel) * pk);
            const float excess = juce::jmax (0.0f, envWarpDet - safeEnvThresh) / juce::jmax (0.08f, 1.0f - safeEnvThresh);
            const float tgt = juce::jlimit (0.0f, 1.25f, excess * (degrade.envWarpRunaway ? 2.1f : 1.35f));
            // Underdamped spring portamento for rubber-band "boing" overshoot
            const float omega = static_cast<float> ((degrade.envWarpRunaway ? 38.0 : 24.0) / sampleRate);
            const float damp = degrade.envWarpRunaway ? 0.22f : 0.48f;
            envWarpVel += omega * omega * (tgt - envWarpLag) - 2.0f * damp * omega * envWarpVel;
            envWarpLag = juce::jlimit (-0.4f, 1.5f, envWarpLag + envWarpVel);
            envWarpSamp = envWarpLag * envWarpMaxSamp;
            blockPeakWarp = juce::jmax (blockPeakWarp, std::abs (envWarpLag));
        }
        else
        {
            envWarpDet *= 0.995f;
            envWarpLag *= 0.995f;
            envWarpVel = 0.0f;
        }

        // Zone C (#7): Momentary FSR Pressure Clock Drop (Ezhi & Aka)
        const float fsrTarget = degrade.fsrClockDrop ? 0.0f : 1.0f;
        fsrSpeed += fsrSlew * (fsrTarget - fsrSpeed);
        if (fsrSpeed < 0.998f)
            fsrLag = juce::jmin (maxSafeModLag * 0.45f, fsrLag + (1.0f - fsrSpeed) * 1.4f);
        else
            fsrLag *= fsrRelDec;

        currentWowSamples = modDepthSamples * static_cast<float> (0.78 * std::sin (wowPhase) + 0.22 * std::sin (flutterPhase)) + crinkleLag;

        brakeSpeed += brakeSlew * (targetBrakeSpeed - brakeSpeed);
        if (brakeSpeed < 0.999f)
            brakeFreezeLag = juce::jmin (maxDelaySamp * 0.45f, brakeFreezeLag + (1.0f - brakeSpeed));
        else
            brakeFreezeLag *= brakeReleaseDecay;

        const float sharedLag = currentWowSamples + selfFmLag + envWarpSamp + brakeFreezeLag + fsrLag;
        const float totalLagL = juce::jlimit (-maxSafeModLag, maxSafeModLag, Layer4Safety::sanitizeSample (sharedLag + extLagL));
        const float totalLagR = juce::jlimit (-maxSafeModLag, maxSafeModLag, Layer4Safety::sanitizeSample (sharedLag + extLagR));
        if (static_cast<size_t> (i) < modLagPerSample.size())
            modLagPerSample[static_cast<size_t> (i)] = totalLagL;
        if (static_cast<size_t> (i) < modLagPerSampleR.size())
            modLagPerSampleR[static_cast<size_t> (i)] = totalLagR;

        // Zone C (#5): Non-frozen click-free Buffer Jumps via 8ms raised-cosine dual-read crossfade
        if (! preFreezeActive)
        {
            if (safeJumpMode > 0)
            {
                jumpClockPhase += jumpInc;
                if (jumpClockPhase >= 1.0)
                {
                    jumpClockPhase -= std::floor (jumpClockPhase);
                    const float roll = 0.5f * (nextWhiteNoise() + 1.0f);
                    if (roll <= safeJumpProb)
                    {
                        const float maxSpan = juce::jmin (maxSafeModLag * 0.45f, static_cast<float> (degrade.loopPeriodSamples));
                        float nextLag = 0.0f;
                        if (safeJumpMode == 1) // Quantized 1/8-period grid
                        {
                            const int stepIdx = static_cast<int> (std::floor (0.5f * (nextWhiteNoise() + 1.0f) * 8.0f)) & 7;
                            nextLag = (static_cast<float> (stepIdx) * 0.125f) * maxSpan;
                        }
                        else // Random or ReverseJump offset
                        {
                            nextLag = 0.5f * (nextWhiteNoise() + 1.0f) * maxSpan;
                        }
                        liveJumpOldLag = liveJumpNewLag;
                        liveJumpNewLag = juce::jlimit (0.0f, maxSafeModLag * 0.45f, nextLag);
                        liveJumpFadePos = 0;
                        bufJumpCount.fetch_add (1, std::memory_order_relaxed);
                    }
                }
            }
            else if (liveJumpNewLag > 0.5f)
            {
                liveJumpOldLag = liveJumpNewLag;
                liveJumpNewLag = 0.0f;
                liveJumpFadePos = 0;
            }

            float jMix = 1.0f;
            if (liveJumpFadePos < liveJumpFadeLen)
            {
                const float u = static_cast<float> (liveJumpFadePos) / static_cast<float> (juce::jmax (1, liveJumpFadeLen));
                jMix = 0.5f * (1.0f - std::cos (juce::MathConstants<float>::pi * u));
                ++liveJumpFadePos;
            }
            if (static_cast<size_t> (i) < liveJumpMixPerSample.size())
            {
                liveJumpMixPerSample[static_cast<size_t> (i)] = jMix;
                liveJumpOldLagPerSample[static_cast<size_t> (i)] = liveJumpOldLag;
                liveJumpNewLagPerSample[static_cast<size_t> (i)] = liveJumpNewLag;
            }
        }
        else if (static_cast<size_t> (i) < liveJumpMixPerSample.size())
        {
            liveJumpMixPerSample[static_cast<size_t> (i)] = 1.0f;
            liveJumpOldLagPerSample[static_cast<size_t> (i)] = 0.0f;
            liveJumpNewLagPerSample[static_cast<size_t> (i)] = 0.0f;
        }

        float sL = rawInL * oilCanAmpGainL;
        float sR = rawInR * oilCanAmpGainR;

        if (inputSwell > 0.001f)
        {
            const float peak = juce::jmax (std::abs (sL), std::abs (sR));
            swellFastEnv = (peak > swellFastEnv) ? (fastAtt * swellFastEnv + (1.0f - fastAtt) * peak)
                                                 : (fastRel * swellFastEnv + (1.0f - fastRel) * peak);
            if (peak > swellSlowEnv * 2.4f + 0.015f)
                swellGain = 0.0f;
            swellSlowEnv = swellSlowDecay * swellSlowEnv + (1.0f - swellSlowDecay) * peak;
            swellGain += swellRiseCoeff * (1.0f - swellGain);
            const float effSwell = (1.0f - inputSwell) + inputSwell * swellGain;
            sL *= effSwell;
            sR *= effSwell;
        }

        if (companderOn)
        {
            const float pk = juce::jmax (std::abs (sL), std::abs (sR));
            companderInEnv = (pk > companderInEnv) ? (compAtt * companderInEnv + (1.0f - compAtt) * pk)
                                                   : (compRel * companderInEnv + (1.0f - compRel) * pk);
            const float cGain = juce::jlimit (0.35f, 2.4f, 1.0f / std::sqrt (juce::jmax (0.04f, companderInEnv * 3.2f)));
            sL *= cGain;
            sR *= cGain;
        }

        if (preampModel > 0 || driveGain > 1.005f)
        {
            sL = shapePreampSample (sL, preampModel, driveGain);
            sR = shapePreampSample (sR, preampModel, driveGain);
        }

        if (safeNoise > 0.0005f)
        {
            const float wnL = nextWhiteNoise();
            const float wnR = nextWhiteNoise();
            hissLp[0] += hissLpCoeff * (wnL - hissLp[0]);
            hissLp[1] += hissLpCoeff * (wnR - hissLp[1]);
            hissHp[0] += hissHpCoeff * (hissLp[0] - hissHp[0]);
            hissHp[1] += hissHpCoeff * (hissLp[1] - hissHp[1]);
            sL += (hissLp[0] - hissHp[0]) * hissGain;
            sR += (hissLp[1] - hissHp[1]) * hissGain;
        }

        if (decimFactor > 1)
        {
            if (decimCounter <= 0)
            {
                heldSample[0] = sL;
                heldSample[1] = sR;
                decimCounter = decimFactor;
            }
            --decimCounter;
            sL = heldSample[0] + aaCoeff * (sL - heldSample[0]);
            sR = heldSample[1] + aaCoeff * (sR - heldSample[1]);
        }

        if (dacModel > 0)
        {
            sL = processDacSample (sL, 0, dacModel);
            sR = processDacSample (sR, 1, dacModel);
        }

        if (safeAge > 0.001f)
        {
            ageLpState[0] += ageLpCoeff * (sL - ageLpState[0]);
            ageLpState[1] += ageLpCoeff * (sR - ageLpState[1]);
            ageBumpState[0] += ageBumpCoeff * (ageLpState[0] - ageBumpState[0]);
            ageBumpState[1] += ageBumpCoeff * (ageLpState[1] - ageBumpState[1]);
            const float bumpAmt = 0.22f * safeAge;
            const float agedL = std::tanh ((ageLpState[0] + bumpAmt * ageBumpState[0]) * (1.0f + 0.18f * safeAge)) * crinkleGain;
            const float agedR = std::tanh ((ageLpState[1] + bumpAmt * ageBumpState[1]) * (1.0f + 0.18f * safeAge)) * crinkleGain;
            sL = sL * (1.0f - safeAge) + agedL * safeAge;
            sR = sR * (1.0f - safeAge) + agedR * safeAge;
        }

        if (eraMode == 1) // Past: warm converter roll-off + low-mid body
        {
            eraLpWarm[0] += eraWarmCoeff * (sL - eraLpWarm[0]);
            eraLpWarm[1] += eraWarmCoeff * (sR - eraLpWarm[1]);
            eraLpSub[0]  += eraSubCoeff  * (sL - eraLpSub[0]);
            eraLpSub[1]  += eraSubCoeff  * (sR - eraLpSub[1]);
            sL = std::tanh (0.86f * eraLpWarm[0] + 0.34f * eraLpSub[0]);
            sR = std::tanh (0.86f * eraLpWarm[1] + 0.34f * eraLpSub[1]);
        }
        else if (eraMode == 2) // Future: crisp modern air + tight low-end clarity
        {
            eraLpTilt[0] += eraTiltCoeff * (sL - eraLpTilt[0]);
            eraLpTilt[1] += eraTiltCoeff * (sR - eraLpTilt[1]);
            sL = Layer4Safety::sanitizeSample (0.66f * eraLpTilt[0] + 1.28f * (sL - eraLpTilt[0]));
            sR = Layer4Safety::sanitizeSample (0.66f * eraLpTilt[1] + 1.28f * (sR - eraLpTilt[1]));
        }

        // Zone C (#7): Unfiltered downsampling Degrade (comb static), Bit Crush, VHS Scrape, Burned Oxide, Rev Trem, Splice Click & FSR starve
        if (safeDegrade > 0.0005f)
        {
            degradeAccum += 1.0f;
            if (degradeAccum >= degradeRatio)
            {
                degradeAccum -= degradeRatio;
                degradeHeld[0] = sL;
                degradeHeld[1] = sR;
            }
            sL = degradeHeld[0];
            sR = degradeHeld[1];
        }

        if (doBitCrush && bitLevels > 1.0f)
        {
            sL = std::round (juce::jlimit (-1.5f, 1.5f, sL) * bitLevels) / bitLevels;
            sR = std::round (juce::jlimit (-1.5f, 1.5f, sR) * bitLevels) / bitLevels;
        }

        if (safeVhs > 0.0005f)
        {
            vhsHpState[0] += vhsHpCoeff * (sL - vhsHpState[0]);
            vhsHpState[1] += vhsHpCoeff * (sR - vhsHpState[1]);
            const float hL = sL - vhsHpState[0];
            const float hR = sR - vhsHpState[1];
            vhsLpState[0] += vhsLpCoeff * (std::tanh (hL * (1.0f + 0.35f * safeVhs)) - vhsLpState[0]);
            vhsLpState[1] += vhsLpCoeff * (std::tanh (hR * (1.0f + 0.35f * safeVhs)) - vhsLpState[1]);
            sL = vhsLpState[0];
            sR = vhsLpState[1];
        }

        if (safeBurn > 0.0005f)
        {
            const float pk = juce::jmax (std::abs (sL), std::abs (sR));
            burnEnv = juce::jmax (pk, burnEnv * burnRel);
            const float gateThresh = 0.006f + 0.085f * safeBurn * safeBurn;
            const float gate = juce::jlimit (0.0f, 1.0f, (burnEnv - gateThresh * 0.5f) / juce::jmax (0.004f, gateThresh));
            const float rn = nextWhiteNoise();
            if (std::abs (rn) > (0.9975f - 0.011f * safeBurn))
                burnDropEnv = juce::jmin (1.0f, burnDropEnv + 0.85f * safeBurn);
            burnDropEnv *= burnDropDec;
            const float crackle = (std::abs (rn) > (0.996f - 0.008f * safeBurn)) ? (rn * 0.14f * safeBurn) : 0.0f;
            const float dropMul = 1.0f - 0.72f * safeBurn * burnDropEnv;
            sL = sL * gate * dropMul + crackle * (0.3f + 0.7f * gate);
            sR = sR * gate * dropMul - crackle * 0.75f * (0.3f + 0.7f * gate);
        }

        if (safeRevTrem > 0.0005f)
        {
            const double prevPh = revTremPhase;
            revTremPhase += revTremInc;
            if (revTremPhase >= 1.0)
            {
                revTremPhase -= std::floor (revTremPhase);
                if (prevPh > 0.5)
                    revTremClickEnv = 1.0f;
            }
            const float ramp = static_cast<float> (revTremPhase * revTremPhase);
            const float tGain = (1.0f - safeRevTrem) + safeRevTrem * (0.20f + 1.15f * ramp);
            const float click = revTremClickEnv * 0.035f * safeRevTrem * nextWhiteNoise();
            revTremClickEnv *= revTremClickDec;
            sL = sL * tGain + click;
            sR = sR * tGain + click;
        }

        if (safeSplice > 0.0005f)
        {
            splicePhaseSamples += 1.0;
            if (splicePhaseSamples >= splicePeriod)
            {
                splicePhaseSamples -= splicePeriod;
                spliceEnv = 1.0f;
                spliceClickCount.fetch_add (1, std::memory_order_relaxed);
            }
            if (spliceEnv > 0.001f)
            {
                const float thump = spliceEnv * 0.095f * safeSplice * std::sin (spliceEnv * 14.0f);
                const float dip = 1.0f - 0.45f * safeSplice * spliceEnv;
                sL = sL * dip + thump;
                sR = sR * dip + thump;
                spliceEnv *= spliceDec;
            }
        }

        if (fsrSpeed < 0.998f)
        {
            const float starveNoise = (1.0f - fsrSpeed) * fsrSpeed * 0.08f * nextWhiteNoise();
            const float starveGain = fsrSpeed * fsrSpeed;
            sL = sL * starveGain + starveNoise;
            sR = sR * starveGain + starveNoise;
        }

        // Zone C (#29): Independent continuous Tape Dropouts & Dust controls (Taps & Portals)
        if (safeDropouts > 0.001f)
        {
            const float rn = nextWhiteNoise();
            if (std::abs (rn) > (0.9986f - 0.011f * safeDropouts * safeDropouts))
                dropoutEnv = juce::jmin (1.0f, dropoutEnv + 0.85f * safeDropouts);
            dropoutEnv *= dropDecay;
            const float dropMul = 1.0f - 0.82f * safeDropouts * dropoutEnv;
            sL *= dropMul;
            sR *= dropMul;
        }
        else
        {
            dropoutEnv = 0.0f;
        }

        if (safeDust > 0.001f)
        {
            const float rn = nextWhiteNoise();
            if (std::abs (rn) > (0.9968f - 0.012f * safeDust))
                dustCrackleEnv = rn * safeDust;
            else
                dustCrackleEnv *= dustDecay;
            const float tick = dustCrackleEnv * 0.038f;
            sL += tick;
            sR -= tick * 0.72f;
        }
        else
        {
            dustCrackleEnv = 0.0f;
        }

        if (stereoMode == 1) // PingPong: sum dry input into Left channel so odd/even taps & feedback alternate L <-> R
        {
            sL = (sL + sR) * 0.70710678f;
            sR = 0.0f;
        }

        if (preFreezeActive && flL != nullptr && flR != nullptr && freezeLoopLen > 1)
        {
            if (freezeMode == 3) // Note-Triggered Sample & Hold Freeze
            {
                const float trigPk = juce::jmax (std::abs (rawInL), std::abs (rawInR));
                if (shCooldownSamples > 0)
                    --shCooldownSamples;

                const bool isAbove = trigPk >= safeShThresh;
                if (isAbove && ! shWasAbove && shCooldownSamples <= 0 && ! shCapturing)
                {
                    freezeLoopLen = juce::jlimit (64, totalSize - 8, juce::roundToInt (freezeLoopSamples));
                    shCapturing = true;
                    shCapturePos = 0;
                    shCooldownSamples = shDebounceLen;
                    freezeReadPhase = 0.0;
                    shCaptureCount.fetch_add (1, std::memory_order_relaxed);
                }
                shWasAbove = isAbove;

                if (shCapturing)
                {
                    flL[shCapturePos] = std::abs (sL) > 0.95f ? std::tanh (sL) : sL;
                    flR[shCapturePos] = std::abs (sR) > 0.95f ? std::tanh (sR) : sR;
                    dL[pos] = flL[shCapturePos];
                    dR[pos] = flR[shCapturePos];
                    fL[pos] = 0.0f;
                    fR[pos] = 0.0f;

                    if (++shCapturePos >= freezeLoopLen)
                    {
                        // Soft crossfade seam between end and start of newly captured S&H slice
                        const int seam = juce::jmin (24, freezeLoopLen / 6);
                        for (int k = 0; k < seam; ++k)
                        {
                            const float a = static_cast<float> (k) / static_cast<float> (juce::jmax (1, seam));
                            const int tailIdx = freezeLoopLen - seam + k;
                            flL[tailIdx] = flL[tailIdx] * (1.0f - a) + flL[k] * a;
                            flR[tailIdx] = flR[tailIdx] * (1.0f - a) + flR[k] * a;
                        }
                        shCapturing = false;
                        freezeReadPhase = 0.0;
                    }

                    if (++pos >= totalSize)
                        pos = 0;
                    continue;
                }
            }
            else if (freezeMode == 1) // Overdub (Sound-on-Sound)
            {
                flL[freezeWriteIdx] = std::tanh (Layer4Safety::sanitizeSample (flL[freezeWriteIdx] * 0.9985f + sL));
                flR[freezeWriteIdx] = std::tanh (Layer4Safety::sanitizeSample (flR[freezeWriteIdx] * 0.9985f + sR));
            }
            else if (freezeMode == 2) // Replace (Punch-In)
            {
                flL[freezeWriteIdx] = sL;
                flR[freezeWriteIdx] = sR;
            }

            if (++freezeWriteIdx >= freezeLoopLen)
                freezeWriteIdx = 0;

            // Zone C (#5): Click-free Buffer Jumps + 300ms Live Loop-Edit Window + 1V/Oct MIDI Pitch playback
            const double activeSpan = static_cast<double> (loopMem.loopEditWindow ? editSpanSamp : effLoopLen);
            if (safeJumpMode > 0)
            {
                jumpClockPhase += jumpInc;
                if (jumpClockPhase >= 1.0)
                {
                    jumpClockPhase -= std::floor (jumpClockPhase);
                    const float roll = 0.5f * (nextWhiteNoise() + 1.0f);
                    if (roll <= safeJumpProb)
                    {
                        jumpFromPhase = freezeReadPhase;
                        jumpFadePos = 0;
                        if (safeJumpMode == 1) // Quantized 1/8 loop slice
                        {
                            const int stepIdx = static_cast<int> (std::floor (0.5f * (nextWhiteNoise() + 1.0f) * 8.0f)) & 7;
                            freezeReadPhase = (static_cast<double> (stepIdx) * 0.125) * activeSpan;
                            jumpReverseActive = false;
                        }
                        else if (safeJumpMode == 2) // Random phase jump
                        {
                            freezeReadPhase = static_cast<double> (0.5f * (nextWhiteNoise() + 1.0f)) * activeSpan;
                            jumpReverseActive = false;
                        }
                        else // ReverseJump
                        {
                            freezeReadPhase = static_cast<double> (0.5f * (nextWhiteNoise() + 1.0f)) * activeSpan;
                            jumpReverseActive = ! jumpReverseActive;
                        }
                        bufJumpCount.fetch_add (1, std::memory_order_relaxed);
                    }
                }
            }
            else
            {
                jumpReverseActive = false;
            }

            const double effStep = jumpReverseActive ? -baseLoopStep : baseLoopStep;
            const int trimSeam = juce::jmin (effLoopLen / 6, juce::jmax (16, static_cast<int> (std::round (0.006 * sampleRate))));
            auto sampleTrimmedLoop = [&] (double posInTrim) noexcept -> std::pair<float, float>
            {
                const double eLen = static_cast<double> (effLoopLen);
                const double fLen = static_cast<double> (freezeLoopLen);
                double p = posInTrim - std::floor (posInTrim / eLen) * eLen;
                auto readRaw = [&] (double rawPos) noexcept -> std::pair<float, float>
                {
                    double bp = rawPos - std::floor (rawPos / fLen) * fLen;
                    const int i0 = juce::jlimit (0, freezeLoopLen - 1, static_cast<int> (std::floor (bp)));
                    const float f = static_cast<float> (bp - static_cast<double> (i0));
                    const int i1 = (i0 + 1 < freezeLoopLen) ? (i0 + 1) : 0;
                    return { flL[i0] * (1.0f - f) + flL[i1] * f, flR[i0] * (1.0f - f) + flR[i1] * f };
                };

                auto cur = readRaw (static_cast<double> (effLoopStart) + p);
                const double seamStart = eLen - static_cast<double> (trimSeam);
                if (trimSeam > 1 && p >= seamStart)
                {
                    const double k = p - seamStart;
                    const float u = static_cast<float> (k / static_cast<double> (trimSeam));
                    const float w = 0.5f * (1.0f - std::cos (juce::MathConstants<float>::pi * u));
                    const double prePos = static_cast<double> (effLoopStart) - static_cast<double> (trimSeam) + k;
                    auto head = readRaw (prePos);
                    cur.first  = cur.first  * (1.0f - w) + head.first  * w;
                    cur.second = cur.second * (1.0f - w) + head.second * w;
                }
                return cur;
            };

            auto sampleFreezeAt = [&] (double logicalPhase) noexcept -> std::pair<float, float>
            {
                double lp = logicalPhase;
                lp -= std::floor (lp / activeSpan) * activeSpan;
                if (loopMem.loopEditWindow)
                {
                    // Audition 300ms straddling the trimmed splice boundary (last 150ms -> first 150ms)
                    const double posInTrim = (lp < static_cast<double> (editHalfSamp))
                                                 ? (static_cast<double> (effLoopLen - editHalfSamp) + lp)
                                                 : (lp - static_cast<double> (editHalfSamp));
                    return sampleTrimmedLoop (posInTrim);
                }
                return sampleTrimmedLoop (lp);
            };

            auto [outL, outR] = sampleFreezeAt (freezeReadPhase + static_cast<double> (currentWowSamples));
            if (jumpFadePos < jumpFadeLen)
            {
                auto [oldL, oldR] = sampleFreezeAt (jumpFromPhase + static_cast<double> (currentWowSamples));
                const float u = static_cast<float> (jumpFadePos) / static_cast<float> (juce::jmax (1, jumpFadeLen));
                const float wNew = 0.5f * (1.0f - std::cos (juce::MathConstants<float>::pi * u));
                outL = oldL * (1.0f - wNew) + outL * wNew;
                outR = oldR * (1.0f - wNew) + outR * wNew;
                jumpFromPhase += effStep;
                ++jumpFadePos;
            }

            dL[pos] = outL;
            dR[pos] = outR;
            fL[pos] = 0.0f;
            fR[pos] = 0.0f;

            freezeReadPhase += effStep;
            freezeReadPhase -= std::floor (freezeReadPhase / activeSpan) * activeSpan;

            if (++pos >= totalSize)
                pos = 0;
            continue;
        }

        dL[pos] = sL;
        dR[pos] = sR;
        fL[pos] = 0.0f;
        fR[pos] = 0.0f;
        if (++pos >= totalSize)
            pos = 0;
    }

    writePos = pos;
    envWarpLevel.store (blockPeakWarp, std::memory_order_relaxed);
}

void Layer1Clock::processPostFxLooper (juce::AudioBuffer<float>& wetBuffer,
                                       const float* triggerDryL,
                                       const float* triggerDryR,
                                       int numSamples,
                                       bool freezeEnabled,
                                       int freezeMode,
                                       bool loopHalfSpeed,
                                       bool loopReverse,
                                       float freezeLoopSamples,
                                       float shThreshold,
                                       const LoopMemoryConfig& loopMem) noexcept
{
    if (totalSize <= 16 || numSamples <= 0 || freezeLoopBuf.getNumSamples() < totalSize)
        return;

    float* flL = freezeLoopBuf.getWritePointer (0);
    float* flR = freezeLoopBuf.getWritePointer (1);
    float* wL = wetBuffer.getWritePointer (0);
    float* wR = wetBuffer.getWritePointer (1);

    if (! freezeEnabled)
    {
        for (int i = 0; i < numSamples; ++i)
        {
            flL[postHistoryWritePos] = Layer4Safety::sanitizeSample (wL[i]);
            flR[postHistoryWritePos] = Layer4Safety::sanitizeSample (wR[i]);
            if (++postHistoryWritePos >= totalSize)
                postHistoryWritePos = 0;
        }
        wasFrozenPost = false;
        return;
    }

    if (! wasFrozenPost)
    {
        freezeLoopLen = juce::jlimit (64, totalSize - 8, juce::roundToInt (freezeLoopSamples));
        // Anchor logical index 0 at the start of the most recent wet history window without extra allocation
        freezeWriteIdx = 0;
        freezeReadPhase = 0.0;
        shCapturing = false;
        shCapturePos = 0;
        shCooldownSamples = 0;
        shWasAbove = false;

        int startIdx = postHistoryWritePos - freezeLoopLen;
        while (startIdx < 0) startIdx += totalSize;
        postHistoryWritePos = startIdx; // repurpose as loop start offset while frozen

        const int seam = juce::jmin (24, freezeLoopLen / 6);
        for (int k = 0; k < seam; ++k)
        {
            const float a = static_cast<float> (k) / static_cast<float> (juce::jmax (1, seam));
            const int tailIdx = (postHistoryWritePos + freezeLoopLen - seam + k) % totalSize;
            const int headIdx = (postHistoryWritePos + k) % totalSize;
            flL[tailIdx] = flL[tailIdx] * (1.0f - a) + flL[headIdx] * a;
            flR[tailIdx] = flR[tailIdx] * (1.0f - a) + flR[headIdx] * a;
        }
        wasFrozenPost = true;
    }

    const int baseOff = postHistoryWritePos;
    const double midiRatio = juce::jlimit (0.125, 8.0, static_cast<double> (std::isfinite (loopMem.midiPitchRatio) ? loopMem.midiPitchRatio : 1.0f));
    const double baseLoopStep = (loopHalfSpeed ? 0.5 : 1.0) * (loopReverse ? -1.0 : 1.0) * midiRatio;
    const int trimStartSamp = juce::jlimit (0, juce::jmax (0, freezeLoopLen - 64),
                                            static_cast<int> (std::round (juce::jlimit (0.0f, 300.0f, loopMem.loopStartTrimMs) * 0.001 * sampleRate)));
    const int trimEndInward = juce::jlimit (0, juce::jmax (0, freezeLoopLen - trimStartSamp - 64),
                                            static_cast<int> (std::round (juce::jlimit (0.0f, 300.0f, loopMem.loopEndTrimMs) * 0.001 * sampleRate)));
    const int effLoopStart = trimStartSamp;
    const int effLoopLen = juce::jmax (64, freezeLoopLen - trimStartSamp - trimEndInward);
    const int editHalfSamp = juce::jmin (effLoopLen / 2, juce::jmax (32, static_cast<int> (std::round (0.150 * sampleRate))));
    const int editSpanSamp = juce::jmax (64, editHalfSamp * 2);
    const double activeSpan = static_cast<double> (loopMem.loopEditWindow ? editSpanSamp : effLoopLen);
    const int safeJumpMode = juce::jlimit (0, 3, loopMem.bufJumpMode);
    const double jumpInc = juce::jlimit (0.25, 16.0, static_cast<double> (loopMem.bufJumpRate)) / sampleRate;
    const float safeJumpProb = juce::jlimit (0.0f, 1.0f, loopMem.bufJumpProb);
    const float safeShThresh = juce::jlimit (0.015f, 0.9f, shThreshold);
    const int shDebounceLen = juce::jmax (128, static_cast<int> (std::round (0.11 * sampleRate)));

    for (int i = 0; i < numSamples; ++i)
    {
        const float inL = Layer4Safety::sanitizeSample (wL[i]);
        const float inR = Layer4Safety::sanitizeSample (wR[i]);

        if (freezeMode == 3) // S&H Post-FX capture
        {
            const float tL = (triggerDryL != nullptr) ? std::abs (triggerDryL[i]) : std::abs (inL);
            const float tR = (triggerDryR != nullptr) ? std::abs (triggerDryR[i]) : std::abs (inR);
            const float trigPk = juce::jmax (tL, tR);
            if (shCooldownSamples > 0)
                --shCooldownSamples;
            const bool isAbove = trigPk >= safeShThresh;
            if (isAbove && ! shWasAbove && shCooldownSamples <= 0 && ! shCapturing)
            {
                freezeLoopLen = juce::jlimit (64, totalSize - 8, juce::roundToInt (freezeLoopSamples));
                shCapturing = true;
                shCapturePos = 0;
                shCooldownSamples = shDebounceLen;
                freezeReadPhase = 0.0;
                shCaptureCount.fetch_add (1, std::memory_order_relaxed);
            }
            shWasAbove = isAbove;

            if (shCapturing)
            {
                const int pIdx = (baseOff + shCapturePos) % totalSize;
                flL[pIdx] = std::abs (inL) > 0.95f ? std::tanh (inL) : inL;
                flR[pIdx] = std::abs (inR) > 0.95f ? std::tanh (inR) : inR;
                wL[i] = flL[pIdx];
                wR[i] = flR[pIdx];
                if (++shCapturePos >= freezeLoopLen)
                {
                    const int seam = juce::jmin (24, freezeLoopLen / 6);
                    for (int k = 0; k < seam; ++k)
                    {
                        const float a = static_cast<float> (k) / static_cast<float> (juce::jmax (1, seam));
                        const int tailIdx = (baseOff + freezeLoopLen - seam + k) % totalSize;
                        const int headIdx = (baseOff + k) % totalSize;
                        flL[tailIdx] = flL[tailIdx] * (1.0f - a) + flL[headIdx] * a;
                        flR[tailIdx] = flR[tailIdx] * (1.0f - a) + flR[headIdx] * a;
                    }
                    shCapturing = false;
                    freezeReadPhase = 0.0;
                }
                continue;
            }
        }
        else if (freezeMode == 1) // Overdub
        {
            const int wIdx = (baseOff + freezeWriteIdx) % totalSize;
            flL[wIdx] = std::tanh (Layer4Safety::sanitizeSample (flL[wIdx] * 0.9985f + inL));
            flR[wIdx] = std::tanh (Layer4Safety::sanitizeSample (flR[wIdx] * 0.9985f + inR));
        }
        else if (freezeMode == 2) // Replace
        {
            const int wIdx = (baseOff + freezeWriteIdx) % totalSize;
            flL[wIdx] = inL;
            flR[wIdx] = inR;
        }

        if (++freezeWriteIdx >= freezeLoopLen)
            freezeWriteIdx = 0;

        if (safeJumpMode > 0)
        {
            jumpClockPhase += jumpInc;
            if (jumpClockPhase >= 1.0)
            {
                jumpClockPhase -= std::floor (jumpClockPhase);
                const float roll = 0.5f * (nextWhiteNoise() + 1.0f);
                if (roll <= safeJumpProb)
                {
                    jumpFromPhase = freezeReadPhase;
                    jumpFadePos = 0;
                    if (safeJumpMode == 1)
                    {
                        const int stepIdx = static_cast<int> (std::floor (0.5f * (nextWhiteNoise() + 1.0f) * 8.0f)) & 7;
                        freezeReadPhase = (static_cast<double> (stepIdx) * 0.125) * activeSpan;
                        jumpReverseActive = false;
                    }
                    else
                    {
                        freezeReadPhase = static_cast<double> (0.5f * (nextWhiteNoise() + 1.0f)) * activeSpan;
                        jumpReverseActive = (safeJumpMode == 3) ? ! jumpReverseActive : false;
                    }
                    bufJumpCount.fetch_add (1, std::memory_order_relaxed);
                }
            }
        }
        else
        {
            jumpReverseActive = false;
        }

        const double effStep = jumpReverseActive ? -baseLoopStep : baseLoopStep;
        const int trimSeam = juce::jmin (effLoopLen / 6, juce::jmax (16, static_cast<int> (std::round (0.006 * sampleRate))));
        auto samplePostTrimmed = [&] (double posInTrim) noexcept -> std::pair<float, float>
        {
            const double eLen = static_cast<double> (effLoopLen);
            const double fLen = static_cast<double> (freezeLoopLen);
            double p = posInTrim - std::floor (posInTrim / eLen) * eLen;
            auto readRaw = [&] (double rawPos) noexcept -> std::pair<float, float>
            {
                double bp = rawPos - std::floor (rawPos / fLen) * fLen;
                const int idx0 = juce::jlimit (0, freezeLoopLen - 1, static_cast<int> (std::floor (bp)));
                const float frac = static_cast<float> (bp - static_cast<double> (idx0));
                const int idx1 = (idx0 + 1 < freezeLoopLen) ? (idx0 + 1) : 0;
                const int p0 = (baseOff + idx0) % totalSize;
                const int p1 = (baseOff + idx1) % totalSize;
                return { flL[p0] * (1.0f - frac) + flL[p1] * frac, flR[p0] * (1.0f - frac) + flR[p1] * frac };
            };
            auto cur = readRaw (static_cast<double> (effLoopStart) + p);
            const double seamStart = eLen - static_cast<double> (trimSeam);
            if (trimSeam > 1 && p >= seamStart)
            {
                const double k = p - seamStart;
                const float u = static_cast<float> (k / static_cast<double> (trimSeam));
                const float w = 0.5f * (1.0f - std::cos (juce::MathConstants<float>::pi * u));
                auto head = readRaw (static_cast<double> (effLoopStart) - static_cast<double> (trimSeam) + k);
                cur.first  = cur.first  * (1.0f - w) + head.first  * w;
                cur.second = cur.second * (1.0f - w) + head.second * w;
            }
            return cur;
        };

        auto samplePostAt = [&] (double logicalPhase) noexcept -> std::pair<float, float>
        {
            double lp = logicalPhase;
            lp -= std::floor (lp / activeSpan) * activeSpan;
            if (loopMem.loopEditWindow)
            {
                const double posInTrim = (lp < static_cast<double> (editHalfSamp))
                                             ? (static_cast<double> (effLoopLen - editHalfSamp) + lp)
                                             : (lp - static_cast<double> (editHalfSamp));
                return samplePostTrimmed (posInTrim);
            }
            return samplePostTrimmed (lp);
        };

        auto [outL, outR] = samplePostAt (freezeReadPhase);
        if (jumpFadePos < jumpFadeLen)
        {
            auto [oldL, oldR] = samplePostAt (jumpFromPhase);
            const float u = static_cast<float> (jumpFadePos) / static_cast<float> (juce::jmax (1, jumpFadeLen));
            const float wNew = 0.5f * (1.0f - std::cos (juce::MathConstants<float>::pi * u));
            outL = oldL * (1.0f - wNew) + outL * wNew;
            outR = oldR * (1.0f - wNew) + outR * wNew;
            jumpFromPhase += effStep;
            ++jumpFadePos;
        }
        wL[i] = outL;
        wR[i] = outR;

        freezeReadPhase += effStep;
        freezeReadPhase -= std::floor (freezeReadPhase / activeSpan) * activeSpan;
    }
}

void Layer1Clock::pushFeedback (const float* fbL, const float* fbR, int numSamples, bool freezeEnabled)
{
    if (totalSize <= 0 || numSamples <= 0 || freezeEnabled)
        return;

    float* fL = fbBuffer.getWritePointer (0);
    float* fR = fbBuffer.getWritePointer (1);

    int pos = blockStartPos;
    const size_t fmSz = lastFeedbackMono.size();
    for (int i = 0; i < numSamples; ++i)
    {
        fL[pos] = fbL[i];
        fR[pos] = fbR[i];
        if (static_cast<size_t> (i) < fmSz)
            lastFeedbackMono[static_cast<size_t> (i)] = 0.5f * (fbL[i] + fbR[i]);
        if (++pos >= totalSize)
            pos = 0;
    }
}

float Layer1Clock::readLagrange (const float* buf, int totalSz, int writeIdx, float delaySamples) noexcept
{
    int dInt = static_cast<int> (std::floor (delaySamples));
    float dFrac = delaySamples - static_cast<float> (dInt);

    if (dFrac < 2.0f && dInt >= 1)
    {
        dFrac += 1.0f;
        dInt -= 1;
    }

    auto wrap = [totalSz] (int idx) noexcept -> int
    {
        while (idx < 0)
            idx += totalSz;
        while (idx >= totalSz)
            idx -= totalSz;
        return idx;
    };

    const int i0 = wrap (writeIdx - dInt);
    const int i1 = (i0 == 0) ? (totalSz - 1) : (i0 - 1);
    const int i2 = (i1 == 0) ? (totalSz - 1) : (i1 - 1);
    const int i3 = (i2 == 0) ? (totalSz - 1) : (i2 - 1);

    const float p0 = buf[i0];
    const float p1 = buf[i1];
    const float p2 = buf[i2];
    const float p3 = buf[i3];

    const float d1 = dFrac - 1.0f;
    const float d2 = dFrac - 2.0f;
    const float d3 = dFrac - 3.0f;

    const float c1 = -d1 * d2 * d3 / 6.0f;
    const float c2 = d2 * d3 * 0.5f;
    const float c3 = -d1 * d3 * 0.5f;
    const float c4 = d1 * d2 / 6.0f;

    return p0 * c1 + dFrac * (p1 * c2 + p2 * c3 + p3 * c4);
}

void Layer1Clock::readTapSampleStereo (int sampleIdxInBlock,
                                       int blockSamples,
                                       float delaySamplesL,
                                       float delaySamplesR,
                                       float& outL,
                                       float& outR) const noexcept
{
    if (totalSize <= 4)
    {
        outL = 0.0f;
        outR = 0.0f;
        return;
    }

    const int w = (blockStartPos + sampleIdxInBlock) % totalSize;
    const float modLagL = (sampleIdxInBlock >= 0 && static_cast<size_t> (sampleIdxInBlock) < modLagPerSample.size())
                              ? modLagPerSample[static_cast<size_t> (sampleIdxInBlock)]
                              : currentWowSamples + brakeFreezeLag;
    const float modLagR = (sampleIdxInBlock >= 0 && static_cast<size_t> (sampleIdxInBlock) < modLagPerSampleR.size())
                              ? modLagPerSampleR[static_cast<size_t> (sampleIdxInBlock)]
                              : modLagL;
    const float maxDelaySamp = maxDelaySamples.load (std::memory_order_relaxed);
    const float minFbDelay = static_cast<float> (blockSamples + 1);

    const float clampedL = juce::jlimit (0.0f, maxDelaySamp, delaySamplesL + modLagL);
    const float clampedR = juce::jlimit (0.0f, maxDelaySamp, delaySamplesR + modLagR);
    const float fbDelayL = juce::jlimit (minFbDelay, maxDelaySamp, clampedL);
    const float fbDelayR = juce::jlimit (minFbDelay, maxDelaySamp, clampedR);

    const float* dL = dryBuffer.getReadPointer (0);
    const float* dR = dryBuffer.getReadPointer (1);
    const float* fL = fbBuffer.getReadPointer (0);
    const float* fR = fbBuffer.getReadPointer (1);

    const bool hasLiveJump = (sampleIdxInBlock >= 0 && static_cast<size_t> (sampleIdxInBlock) < liveJumpMixPerSample.size())
                          && (liveJumpMixPerSample[static_cast<size_t> (sampleIdxInBlock)] < 0.9995f
                              || liveJumpNewLagPerSample[static_cast<size_t> (sampleIdxInBlock)] > 0.5f);
    if (! hasLiveJump)
    {
        outL = readLagrange (dL, totalSize, w, clampedL) + readLagrange (fL, totalSize, w, fbDelayL);
        outR = readLagrange (dR, totalSize, w, clampedR) + readLagrange (fR, totalSize, w, fbDelayR);
        return;
    }

    const auto si = static_cast<size_t> (sampleIdxInBlock);
    const float jMix = liveJumpMixPerSample[si];
    const float newLag = liveJumpNewLagPerSample[si];
    const float cNewL = juce::jlimit (0.0f, maxDelaySamp, clampedL + newLag);
    const float cNewR = juce::jlimit (0.0f, maxDelaySamp, clampedR + newLag);
    const float fNewL = juce::jlimit (minFbDelay, maxDelaySamp, cNewL);
    const float fNewR = juce::jlimit (minFbDelay, maxDelaySamp, cNewR);
    const float nL = readLagrange (dL, totalSize, w, cNewL) + readLagrange (fL, totalSize, w, fNewL);
    const float nR = readLagrange (dR, totalSize, w, cNewR) + readLagrange (fR, totalSize, w, fNewR);
    if (jMix >= 0.9995f)
    {
        outL = nL;
        outR = nR;
        return;
    }
    const float oldLag = liveJumpOldLagPerSample[si];
    const float cOldL = juce::jlimit (0.0f, maxDelaySamp, clampedL + oldLag);
    const float cOldR = juce::jlimit (0.0f, maxDelaySamp, clampedR + oldLag);
    const float fOldL = juce::jlimit (minFbDelay, maxDelaySamp, cOldL);
    const float fOldR = juce::jlimit (minFbDelay, maxDelaySamp, cOldR);
    const float oL = readLagrange (dL, totalSize, w, cOldL) + readLagrange (fL, totalSize, w, fOldL);
    const float oR = readLagrange (dR, totalSize, w, cOldR) + readLagrange (fR, totalSize, w, fOldR);
    outL = oL * (1.0f - jMix) + nL * jMix;
    outR = oR * (1.0f - jMix) + nR * jMix;
}

void Layer1Clock::readTapSample (int sampleIdxInBlock, int blockSamples, float delaySamples, float& outL, float& outR) const noexcept
{
    readTapSampleStereo (sampleIdxInBlock, blockSamples, delaySamples, delaySamples, outL, outR);
}

//==============================================================================
// Layer2Routing
//==============================================================================
void Layer2Routing::prepare (double sampleRate)
{
    currentSampleRate = sampleRate > 0.0 ? sampleRate : 44100.0;
    const double slewSec = juce::jlimit (0.005, 1.0, static_cast<double> (currentDelaySlewMs) * 0.001);
    for (size_t i = 0; i < kNumTaps; ++i)
    {
        delaySmoothersL[i].reset (currentSampleRate, slewSec);
        delaySmoothersR[i].reset (currentSampleRate, slewSec);
        serialBlendSmoothers[i].reset (currentSampleRate, 0.02);
        serialBlendSmoothers[i].setCurrentAndTargetValue (serialBlendTargets[i]);
        needsDelaySnap[i] = true;
        fadeActive[i] = false;
        fadeHeadAL[i] = 0.0f;
        fadeHeadAR[i] = 0.0f;
        fadeHeadBL[i] = 0.0f;
        fadeHeadBR[i] = 0.0f;
        fadePos[i] = 0;
        fadeLen[i] = 512;
    }
}

void Layer2Routing::reset()
{
    for (size_t i = 0; i < kNumTaps; ++i)
    {
        needsDelaySnap[i] = true;
        fadeActive[i] = false;
        fadePos[i] = 0;
        serialBlendSmoothers[i].setCurrentAndTargetValue (serialBlendTargets[i]);
    }
}

void Layer2Routing::setDelaySlewMs (float slewMs) noexcept
{
    const float clamped = juce::jlimit (5.0f, 1000.0f, slewMs);
    if (std::abs (clamped - currentDelaySlewMs) <= 0.25f)
        return;

    currentDelaySlewMs = clamped;
    const double slewSec = static_cast<double> (clamped) * 0.001;
    const double sr = currentSampleRate > 0.0 ? currentSampleRate : 44100.0;
    for (size_t i = 0; i < kNumTaps; ++i)
    {
        const float curL = delaySmoothersL[i].getCurrentValue();
        const float tgtL = delaySmoothersL[i].getTargetValue();
        delaySmoothersL[i].reset (sr, slewSec);
        delaySmoothersL[i].setCurrentAndTargetValue (curL);
        delaySmoothersL[i].setTargetValue (tgtL);

        const float curR = delaySmoothersR[i].getCurrentValue();
        const float tgtR = delaySmoothersR[i].getTargetValue();
        delaySmoothersR[i].reset (sr, slewSec);
        delaySmoothersR[i].setCurrentAndTargetValue (curR);
        delaySmoothersR[i].setTargetValue (tgtR);
    }
}

void Layer2Routing::setTapSerialBlend (int tapIndex, float blend) noexcept
{
    if (tapIndex >= 0 && tapIndex < kNumTaps)
    {
        const auto idx = static_cast<size_t> (tapIndex);
        const float clamped = juce::jlimit (0.0f, 1.0f, blend);
        serialBlendTargets[idx] = clamped;
        serialBlendSmoothers[idx].setTargetValue (clamped);
    }
}

void Layer2Routing::setGlobalSerialMode (bool serialEnabled) noexcept
{
    const float target = serialEnabled ? 1.0f : 0.0f;
    for (int i = 0; i < kNumTaps; ++i)
        setTapSerialBlend (i, target);
}

float Layer2Routing::computeSpacingMultiplier (int spacingMode,
                                               int tapIndex,
                                               int activeTaps,
                                               float subdivMultiplier) noexcept
{
    const int n = juce::jmax (1, activeTaps);
    const int k = juce::jlimit (0, n - 1, tapIndex);

    switch (spacingMode)
    {
        case 1: // Golden Ratio (phi-spaced non-periodic reflections around 1.0x)
        {
            constexpr float kPhi = 1.27201965f; // sqrt(1.61803399) for musical multi-tap progression
            return 0.25f * std::pow (kPhi, static_cast<float> (k));
        }
        case 2: // Bouncing-Ball (exponential gravity acceleration curve)
        {
            const float norm = (1.0f - std::pow (0.76f, static_cast<float> (k + 1)))
                             / (1.0f - std::pow (0.76f, static_cast<float> (n)));
            return juce::jmax (0.08f, norm * 2.0f);
        }
        case 3: // Euclidean (Bresenham even pulse distribution across a 16-step grid)
        {
            constexpr int kTotalSteps = 16;
            const int step = ((k * kTotalSteps) / n) + 1;
            return static_cast<float> (step) * 0.25f;
        }
        case 4: // Quad Swell (Valhalla-style blooming 4-head swell spacing, expanding smoothly past 4 taps)
        {
            static constexpr std::array<float, 4> kQuadBase {{ 0.25f, 0.56f, 0.94f, 1.42f }};
            const int group = k / 4;
            const int pos   = k % 4;
            return kQuadBase[static_cast<size_t> (pos)] + static_cast<float> (group) * 1.42f * 0.92f;
        }
        case 5: // Prime Drift (#10 SOMA Cosmos pairwise coprime asynchronous loop ratios)
        {
            static constexpr std::array<float, kMaxTaps> kPrimeRatios {{
                0.13f, 0.19f, 0.31f, 0.43f, 0.67f, 0.83f, 1.07f, 1.27f,
                1.49f, 1.73f, 1.99f, 2.29f, 2.63f, 2.93f, 3.31f, 3.73f
            }};
            return kPrimeRatios[static_cast<size_t> (k)];
        }
        case 6: // SST-282 (#10 Ursa Major Space Station 16-tap early-reflection cluster)
        {
            static constexpr std::array<float, kMaxTaps> kSst282Ratios {{
                0.047f, 0.089f, 0.141f, 0.198f, 0.264f, 0.337f, 0.415f, 0.502f,
                0.596f, 0.695f, 0.803f, 0.918f, 1.041f, 1.172f, 1.311f, 1.460f
            }};
            return kSst282Ratios[static_cast<size_t> (k)];
        }
        default:
            return subdivMultiplier;
    }
}

float Layer2Routing::computeTaperGain (float taperAmount, int tapIndex, int activeTaps) noexcept
{
    if (std::abs (taperAmount) <= 0.005f || activeTaps <= 1)
        return 1.0f;

    const float norm = static_cast<float> (juce::jlimit (0, activeTaps - 1, tapIndex))
                     / static_cast<float> (activeTaps - 1);

    if (taperAmount < 0.0f)
    {
        const float amt = juce::jlimit (0.0f, 1.0f, -taperAmount);
        return std::pow (1.0f - norm * 0.84f, amt * 1.8f);
    }

    const float amt = juce::jlimit (0.0f, 1.0f, taperAmount);
    return std::pow (0.16f + norm * 0.84f, amt * 1.8f);
}

float Layer2Routing::computeAccentGain (int accentCurve, float accentDepth, int tapIndex, int activeTaps) noexcept
{
    if (accentCurve <= 0 || accentDepth <= 0.001f || activeTaps <= 1)
        return 1.0f;

    const int k = juce::jmax (0, tapIndex);
    float pattern = 1.0f;

    switch (accentCurve)
    {
        case 1: // Downbeat (1 > 3 > 2,4)
            pattern = (k % 4 == 0) ? 1.22f : ((k % 4 == 2) ? 0.82f : 0.48f);
            break;
        case 2: // Backbeat (2,4 > 1,3)
            pattern = (k % 2 == 1) ? 1.22f : 0.48f;
            break;
        case 3: // Ramp Up (4-step crescendo)
            pattern = 0.36f + 0.28f * static_cast<float> (k % 4);
            break;
        case 4: // Ramp Down (4-step decrescendo)
            pattern = 1.20f - 0.28f * static_cast<float> (k % 4);
            break;
        case 5: // Pulse 3 (3-against-4 accent)
            pattern = (k % 3 == 0) ? 1.22f : 0.50f;
            break;
        case 6: // Syncopated tresillo (3-3-2)
        {
            const int m = k % 8;
            pattern = (m == 0 || m == 3 || m == 6) ? 1.22f : 0.46f;
            break;
        }
        default:
            return 1.0f;
    }

    const float d = juce::jlimit (0.0f, 1.0f, accentDepth);
    return juce::jlimit (0.15f, 1.35f, 1.0f + d * (pattern - 1.0f));
}

float Layer2Routing::computeTapDelaySamples (double sampleRate,
                                             float masterTimeMs,
                                             bool syncEnabled,
                                             double bpm,
                                             float subdivMultiplier,
                                             int pluginLatencySamples,
                                             bool pluginLatencyActive,
                                             float maxDelaySamples,
                                             int spacingMode,
                                             int tapIndex,
                                             int activeTaps,
                                             float dragAmount,
                                             bool delayOff,
                                             float perfTimeScale,
                                             float grooveSwing,
                                             float grooveFeel,
                                             float tapSpread,
                                             float tapSkew,
                                             float tapRandom,
                                             float tapClockRate,
                                             float netWarpAmt) const noexcept
{
    if (delayOff)
        return 0.0f;

    const double safeBpm = juce::jlimit (20.0, 400.0, bpm);
    const double baseMs = syncEnabled ? (60000.0 / safeBpm) : static_cast<double> (masterTimeMs);
    const float effMult = computeSpacingMultiplier (spacingMode, tapIndex, activeTaps, subdivMultiplier);
    const double safeClk = juce::jlimit (0.25, 4.0, static_cast<double> (tapClockRate));
    double tapMs = juce::jlimit (0.0, kMaxDelaySec * 1000.0, (baseMs * static_cast<double> (effMult)) / safeClk);

    // ÜberMod Skew: crowds interior taps toward early reflections (< 0) or late bloom (> 0) while keeping endpoints anchored
    if (std::abs (tapSkew) > 0.001f && activeTaps > 2)
    {
        const double skew = static_cast<double> (juce::jlimit (-1.0f, 1.0f, tapSkew));
        const double u = static_cast<double> (juce::jlimit (0, activeTaps - 1, tapIndex))
                       / static_cast<double> (activeTaps - 1);
        const double arch = 4.0 * u * (1.0 - u);
        tapMs = juce::jmax (1.0, tapMs + skew * arch * (0.34 * baseMs));
    }

    // ÜberMod Spread: 1.0 = full multi-tap span, 0.0 = stacked unison/flange cluster
    const double spread = static_cast<double> (juce::jlimit (0.0f, 1.0f, tapSpread));
    if (spread < 0.999)
    {
        const double centerMs = juce::jmax (2.0, 0.62 * baseMs);
        tapMs = juce::jmax (1.0, centerMs + (tapMs - centerMs) * spread);
    }

    // EchoBoy Groove Swing: shifts odd-indexed taps earlier (< 0) or later (> 0)
    if (std::abs (grooveSwing) > 0.001f && (tapIndex % 2 == 1))
    {
        const double sw = static_cast<double> (juce::jlimit (-1.0f, 1.0f, grooveSwing));
        tapMs = juce::jmax (1.0, tapMs + sw * (0.14 * baseMs));
    }

    // EchoBoy Groove Feel: Rushing (< 0) vs Dragging (> 0) pocket offset up to +-35 ms across all taps
    if (std::abs (grooveFeel) > 0.001f)
    {
        const double fl = static_cast<double> (juce::jlimit (-1.0f, 1.0f, grooveFeel));
        tapMs = juce::jmax (1.0, tapMs + fl * 35.0);
    }

    // ÜberMod Random: deterministic signed per-tap micro-time jitter (zero audio-thread state jumps)
    if (tapRandom > 0.001f)
    {
        static constexpr std::array<double, kMaxTaps> kTapJitter {{
            -0.62,  0.79, -0.47,  0.91, -0.83,  0.53, -0.71,  0.66,
            -0.55,  0.86, -0.74,  0.44, -0.89,  0.61, -0.49,  0.77
        }};
        const double rnd = static_cast<double> (juce::jlimit (0.0f, 1.0f, tapRandom));
        const double jit = kTapJitter[static_cast<size_t> (juce::jlimit (0, kMaxTaps - 1, tapIndex))];
        tapMs = juce::jmax (1.0, tapMs * (1.0 + rnd * 0.14 * jit));
    }

    // "Drag" macro: compresses all active taps smoothly into a 5..40 ms short-reflection cluster
    if (dragAmount > 0.001f)
    {
        const float dAmt = juce::jlimit (0.0f, 1.0f, dragAmount);
        const double clusterMs = 5.0 + 35.0 * (static_cast<double> (tapIndex + 1) / static_cast<double> (juce::jmax (1, activeTaps)));
        const double safeTapMs = juce::jmax (1.0, tapMs);
        tapMs = std::exp (std::log (safeTapMs) * (1.0 - dAmt) + std::log (clusterMs) * dAmt);
    }

    // Zone C (#10) Supermassive Network Warp: exponential early compression + late cloud expansion
    if (netWarpAmt > 0.001f && activeTaps > 1)
    {
        const double w = static_cast<double> (juce::jlimit (0.0f, 1.0f, netWarpAmt));
        const double u = static_cast<double> (juce::jlimit (0, activeTaps - 1, tapIndex))
                       / static_cast<double> (activeTaps - 1);
        const double warpCurve = std::pow (u, 1.0 + 2.2 * w);
        const double warpedMs = juce::jmax (2.0, (0.08 + 2.6 * warpCurve) * baseMs);
        tapMs = tapMs * (1.0 - w) + warpedMs * w;
    }

    tapMs = juce::jlimit (0.0, kMaxDelaySec * 1000.0, tapMs * static_cast<double> (juce::jlimit (0.125f, 4.0f, perfTimeScale)));

    double tapSamples = (tapMs * 0.001) * sampleRate;

    if (pluginLatencyActive && pluginLatencySamples > 0 && tapSamples >= static_cast<double> (pluginLatencySamples))
        tapSamples -= static_cast<double> (pluginLatencySamples);

    return juce::jlimit (0.0f, maxDelaySamples, static_cast<float> (tapSamples));
}

void Layer2Routing::fillTapInputStereo (int tapIndex,
                                        const Layer1Clock& clock,
                                        float targetDelaySamplesL,
                                        float targetDelaySamplesR,
                                        const juce::AudioBuffer<float>& serialPrevBuf,
                                        juce::AudioBuffer<float>& destTapBuf,
                                        int numSamples,
                                        float pdcClockOffsetSamples,
                                        bool crossfadeTimeMode) noexcept
{
    const auto idx = static_cast<size_t> (tapIndex);
    auto& smoothL = delaySmoothersL[idx];
    auto& smoothR = delaySmoothersR[idx];
    auto& serialSmoother = serialBlendSmoothers[idx];

    if (needsDelaySnap[idx])
    {
        smoothL.setCurrentAndTargetValue (targetDelaySamplesL);
        smoothR.setCurrentAndTargetValue (targetDelaySamplesR);
        fadeHeadAL[idx] = targetDelaySamplesL;
        fadeHeadAR[idx] = targetDelaySamplesR;
        fadeHeadBL[idx] = targetDelaySamplesL;
        fadeHeadBR[idx] = targetDelaySamplesR;
        fadeActive[idx] = false;
        fadePos[idx] = 0;
        needsDelaySnap[idx] = false;
    }
    else
    {
        smoothL.setTargetValue (targetDelaySamplesL);
        smoothR.setTargetValue (targetDelaySamplesR);
    }

    float* outL = destTapBuf.getWritePointer (0);
    float* outR = destTapBuf.getWritePointer (1);
    const float* prevL = (tapIndex > 0) ? serialPrevBuf.getReadPointer (0) : nullptr;
    const float* prevR = (tapIndex > 0) ? serialPrevBuf.getReadPointer (1) : nullptr;

    if (crossfadeTimeMode)
    {
        const int targetFadeSamp = juce::jlimit (
            128,
            juce::jmax (256, static_cast<int> (std::round (currentSampleRate * 0.25))),
            static_cast<int> (std::round (currentSampleRate * juce::jlimit (0.012, 0.25, static_cast<double> (currentDelaySlewMs) * 0.001))));

        for (int s = 0; s < numSamples; ++s)
        {
            if (! fadeActive[idx]
                && (std::abs (targetDelaySamplesL - fadeHeadAL[idx]) > 1.5f
                    || std::abs (targetDelaySamplesR - fadeHeadAR[idx]) > 1.5f))
            {
                fadeHeadBL[idx] = targetDelaySamplesL;
                fadeHeadBR[idx] = targetDelaySamplesR;
                fadeLen[idx] = targetFadeSamp;
                fadePos[idx] = 0;
                fadeActive[idx] = true;
            }

            float clockL = 0.0f;
            float clockR = 0.0f;
            if (fadeActive[idx])
            {
                const float t = static_cast<float> (fadePos[idx]) / static_cast<float> (juce::jmax (1, fadeLen[idx]));
                const float gA = std::cos (juce::MathConstants<float>::halfPi * t);
                const float gB = std::sin (juce::MathConstants<float>::halfPi * t);
                float aL = 0.0f, aR = 0.0f, bL = 0.0f, bR = 0.0f;
                clock.readTapSampleStereo (s, numSamples, fadeHeadAL[idx] + pdcClockOffsetSamples, fadeHeadAR[idx] + pdcClockOffsetSamples, aL, aR);
                clock.readTapSampleStereo (s, numSamples, fadeHeadBL[idx] + pdcClockOffsetSamples, fadeHeadBR[idx] + pdcClockOffsetSamples, bL, bR);
                clockL = aL * gA + bL * gB;
                clockR = aR * gA + bR * gB;

                if (++fadePos[idx] >= fadeLen[idx])
                {
                    fadeHeadAL[idx] = fadeHeadBL[idx];
                    fadeHeadAR[idx] = fadeHeadBR[idx];
                    fadeActive[idx] = false;
                }
            }
            else
            {
                clock.readTapSampleStereo (s, numSamples, fadeHeadAL[idx] + pdcClockOffsetSamples, fadeHeadAR[idx] + pdcClockOffsetSamples, clockL, clockR);
            }

            if (tapIndex == 0)
            {
                outL[s] = clockL;
                outR[s] = clockR;
            }
            else
            {
                const float sb = serialSmoother.getNextValue();
                outL[s] = clockL * (1.0f - sb) + prevL[s] * sb;
                outR[s] = clockR * (1.0f - sb) + prevR[s] * sb;
            }
        }

        // Keep varispeed smoothers aligned if user flips back to Tape mode
        smoothL.setCurrentAndTargetValue (fadeActive[idx] ? fadeHeadBL[idx] : fadeHeadAL[idx]);
        smoothR.setCurrentAndTargetValue (fadeActive[idx] ? fadeHeadBR[idx] : fadeHeadAR[idx]);
        if (tapIndex == 0)
            serialSmoother.skip (numSamples);
        return;
    }

    fadeActive[idx] = false;

    if (tapIndex == 0)
    {
        for (int s = 0; s < numSamples; ++s)
        {
            const float dL = smoothL.getNextValue() + pdcClockOffsetSamples;
            const float dR = smoothR.getNextValue() + pdcClockOffsetSamples;
            clock.readTapSampleStereo (s, numSamples, dL, dR, outL[s], outR[s]);
        }
        fadeHeadAL[idx] = smoothL.getCurrentValue();
        fadeHeadAR[idx] = smoothR.getCurrentValue();
        serialSmoother.skip (numSamples);
        return;
    }

    for (int s = 0; s < numSamples; ++s)
    {
        const float dL = smoothL.getNextValue() + pdcClockOffsetSamples;
        const float dR = smoothR.getNextValue() + pdcClockOffsetSamples;
        const float sb = serialSmoother.getNextValue();

        float clockL = 0.0f;
        float clockR = 0.0f;
        clock.readTapSampleStereo (s, numSamples, dL, dR, clockL, clockR);

        outL[s] = clockL * (1.0f - sb) + prevL[s] * sb;
        outR[s] = clockR * (1.0f - sb) + prevR[s] * sb;
    }
    fadeHeadAL[idx] = smoothL.getCurrentValue();
    fadeHeadAR[idx] = smoothR.getCurrentValue();
}

void Layer2Routing::fillTapInput (int tapIndex,
                                  const Layer1Clock& clock,
                                  float targetDelaySamples,
                                  const juce::AudioBuffer<float>& serialPrevBuf,
                                  juce::AudioBuffer<float>& destTapBuf,
                                  int numSamples,
                                  float pdcClockOffsetSamples) noexcept
{
    fillTapInputStereo (tapIndex, clock, targetDelaySamples, targetDelaySamples,
                        serialPrevBuf, destTapBuf, numSamples, pdcClockOffsetSamples, false);
}

float Layer2Routing::getEffectiveDelayMs (int tapIndex, double sampleRate) const noexcept
{
    if (tapIndex < 0 || tapIndex >= kNumTaps || sampleRate <= 0.0)
        return 0.0f;

    return static_cast<float> ((delaySmoothersL[static_cast<size_t> (tapIndex)].getTargetValue() / sampleRate) * 1000.0);
}

float Layer2Routing::getCurrentDelaySamples (int tapIndex) const noexcept
{
    if (tapIndex < 0 || tapIndex >= kNumTaps)
        return 0.0f;
    return delaySmoothersL[static_cast<size_t> (tapIndex)].getCurrentValue();
}

//==============================================================================
// Layer3TapStrip
//==============================================================================
int Layer3TapStrip::computeScaleDegreeSemitones (int scaleMode, int /*scaleRoot*/, int degree) noexcept
{
    if (scaleMode <= 0 || degree == 0)
        return 0;

    static constexpr int kMajor[7]    = { 0, 2, 4, 5, 7, 9, 11 };
    static constexpr int kMinor[7]    = { 0, 2, 3, 5, 7, 8, 10 };
    static constexpr int kDorian[7]   = { 0, 2, 3, 5, 7, 9, 10 };
    static constexpr int kPhrygian[7] = { 0, 1, 3, 5, 7, 8, 10 };
    static constexpr int kLydian[7]   = { 0, 2, 4, 6, 7, 9, 11 };
    static constexpr int kMixo[7]     = { 0, 2, 4, 5, 7, 9, 10 };
    static constexpr int kPentaMaj[5] = { 0, 2, 4, 7, 9 };
    static constexpr int kPentaMin[5] = { 0, 3, 5, 7, 10 };

    const int* table = kMajor;
    int len = 7;
    switch (scaleMode)
    {
        case 1: table = kMajor;    len = 7; break;
        case 2: table = kMinor;    len = 7; break;
        case 3: table = kDorian;   len = 7; break;
        case 4: table = kPhrygian; len = 7; break;
        case 5: table = kLydian;   len = 7; break;
        case 6: table = kMixo;     len = 7; break;
        case 7: table = kPentaMaj; len = 5; break;
        case 8: table = kPentaMin; len = 5; break;
        default: return 0;
    }

    const int d = juce::jlimit (-14, 14, degree);
    const int oct = (d >= 0) ? (d / len) : ((d - len + 1) / len);
    const int rem = d - oct * len;
    return juce::jlimit (-24, 24, oct * 12 + table[rem]);
}

int Layer3TapStrip::quantizeSemitoneToScale (int semitone, int scaleMode, int scaleRoot) noexcept
{
    if (scaleMode <= 0 || semitone == 0)
        return semitone;

    const int rootPc = ((scaleRoot % 12) + 12) % 12;
    const int absNote = rootPc + semitone;
    int bestNote = absNote;
    int bestDist = 999;

    for (int deg = -14; deg <= 14; ++deg)
    {
        const int cand = rootPc + computeScaleDegreeSemitones (scaleMode, scaleRoot, deg);
        const int dist = std::abs (cand - absNote);
        if (dist < bestDist)
        {
            bestDist = dist;
            bestNote = cand;
        }
    }
    return juce::jlimit (-24, 24, bestNote - rootPc);
}

void Layer3TapStrip::prepare (double sr, int maxBlock)
{
    sampleRate = sr > 0.0 ? sr : 44100.0;
    const int safeMaxBlock = juce::jmax (64, maxBlock);

    juce::dsp::ProcessSpec spec { sampleRate, static_cast<juce::uint32> (safeMaxBlock), 2 };
    xoverFilter.prepare (spec);
    xoverFilter.setType (juce::dsp::LinkwitzRileyFilterType::lowpass);
    xoverFilter.setCutoffFrequency (350.0f);
    lastXoverBand = 0;
    loCutFilter.prepare (spec);
    hiCutFilter.prepare (spec);
    synthFilter2.prepare (spec);
    loCutFilter.setType (juce::dsp::StateVariableTPTFilterType::highpass);
    hiCutFilter.setType (juce::dsp::StateVariableTPTFilterType::lowpass);
    synthFilter2.setType (juce::dsp::StateVariableTPTFilterType::lowpass);
    loCutFilter.setResonance (0.70710678f);
    hiCutFilter.setResonance (0.70710678f);
    synthFilter2.setResonance (0.70710678f);

    drySlotBuffer.setSize (2, safeMaxBlock, false, true, false);
    grainWindowSamples = juce::jmax (512, static_cast<int> (std::round (sampleRate * (2048.0 / 48000.0))));
    grainBufLen = grainWindowSamples * 2;
    xingFadeLen = juce::jmax (64, static_cast<int> (std::round (sampleRate * 0.006)));
    haasBufLen = juce::jmax (2048, static_cast<int> (std::ceil (sampleRate * 0.025)));
    grainBuffer.setSize (2, grainBufLen, false, true, false);
    haasBuffer.setSize (1, haasBufLen, false, true, false);
    grainWritePos = 0;
    haasWritePos = 0;

    // Prime-length stereo all-pass stages for Tera-style transient dispersion
    constexpr std::array<int, kNumAllpassStages> kBasePrimeLens { 113, 197, 337, 541 };
    const double srScale = juce::jlimit (0.5, 4.0, sampleRate / 48000.0);
    int totalApSamples = 0;
    for (size_t st = 0; st < kNumAllpassStages; ++st)
    {
        apStageOffset[st] = totalApSamples;
        apStageLen[st] = juce::jmax (16, static_cast<int> (std::round (static_cast<double> (kBasePrimeLens[st]) * srScale)));
        apWriteIdx[st] = 0;
        totalApSamples += apStageLen[st];
    }
    allpassBuffer.setSize (2, juce::jmax (64, totalApSamples), false, true, false);

    smoothGain.reset (sampleRate, 0.02);
    smoothPan.reset (sampleRate, 0.02);
    slotWetMix.reset (sampleRate, 0.015);
    slotWetMix.setCurrentAndTargetValue (slot.hasInstance() ? 1.0f : 0.0f);

    reset();
    slot.prepare (sampleRate, safeMaxBlock);
}

void Layer3TapStrip::reset()
{
    xoverFilter.reset();
    lastXoverBand = 0;
    loCutFilter.reset();
    hiCutFilter.reset();
    synthFilter2.reset();
    drySlotBuffer.clear();
    grainBuffer.clear();
    allpassBuffer.clear();
    haasBuffer.clear();
    haasWritePos = 0;
    grainWritePos = 0;
    grainPhaseL = 0.0;
    grainPhaseR = 0.0;
    xingDelayL = static_cast<double> (grainWindowSamples / 2);
    xingDelayR = static_cast<double> (grainWindowSamples / 2);
    xingOldDelayL = xingDelayL;
    xingOldDelayR = xingDelayR;
    xingFadePosL = xingFadeLen;
    xingFadePosR = xingFadeLen;
    transRevFastEnv = 0.0f;
    transRevSlowEnv = 0.0f;
    transRevGate = 0.0f;
    apWriteIdx = { 0, 0, 0, 0 };
    tapFastEnv = 0.0f;
    tapAttackGain = 1.0f;
    envFollowState = 0.0f;
    silentSamples = 0;
    needsSnap = true;
    sleeping.store (false, std::memory_order_release);
    outputPeakLinear.store (0.0f, std::memory_order_release);
    envelopeLevel.store (0.0f, std::memory_order_relaxed);
}

float Layer3TapStrip::computeRms (const juce::AudioBuffer<float>& buf, int numSamples) noexcept
{
    if (numSamples <= 0 || buf.getNumChannels() <= 0)
        return 0.0f;

    double sumSq = 0.0;
    const int chCount = juce::jmin (2, buf.getNumChannels());
    for (int ch = 0; ch < chCount; ++ch)
    {
        const float* data = buf.getReadPointer (ch);
        for (int i = 0; i < numSamples; ++i)
        {
            const float v = Layer4Safety::sanitizeSample (data[i]);
            sumSq += static_cast<double> (v) * static_cast<double> (v);
        }
    }

    return static_cast<float> (std::sqrt (sumSq / static_cast<double> (numSamples * chCount)));
}

void Layer3TapStrip::processPlayheadPitchAndReverse (juce::AudioBuffer<float>& buf,
                                                     int numSamples,
                                                     bool reverse,
                                                     int pitchSemitones,
                                                     float detuneCents,
                                                     bool transientReverse,
                                                     int playheadPitchMode) noexcept
{
    if (grainBuffer.getNumSamples() < grainBufLen || grainBufLen <= 8)
        return;

    float* gL = grainBuffer.getWritePointer (0);
    float* gR = grainBuffer.getWritePointer (1);
    float* ioL = buf.getWritePointer (0);
    float* ioR = buf.getWritePointer (1);

    const float safeDetune = juce::jlimit (-50.0f, 50.0f, detuneCents);
    const bool hasDetune = std::abs (safeDetune) > 0.05f;

    // Always keep the circular grain buffer warm so enabling Reverse/Pitch/Detune is click-free
    if (! reverse && ! transientReverse && pitchSemitones == 0 && ! hasDetune)
    {
        for (int i = 0; i < numSamples; ++i)
        {
            gL[grainWritePos] = Layer4Safety::sanitizeSample (ioL[i]);
            gR[grainWritePos] = Layer4Safety::sanitizeSample (ioR[i]);
            if (++grainWritePos >= grainBufLen)
                grainWritePos = 0;
        }
        transRevGate = 0.0f;
        return;
    }

    const double baseSemi = static_cast<double> (juce::jlimit (-24, 24, pitchSemitones));
    const double ratioL = std::pow (2.0, (baseSemi + static_cast<double> (safeDetune) * 0.01) / 12.0);
    const double ratioR = std::pow (2.0, (baseSemi - static_cast<double> (safeDetune) * 0.01) / 12.0);
    const double invWin = 1.0 / static_cast<double> (grainWindowSamples);

    const float trFastAtt = static_cast<float> (std::exp (-1.0 / (0.002 * sampleRate)));
    const float trSlowRel = static_cast<float> (std::exp (-1.0 / (0.045 * sampleRate)));
    const float trGateDecay = static_cast<float> (std::exp (-1.0 / (0.32 * sampleRate)));

    const int bufLen = grainBufLen;
    auto readGrainInterp = [bufLen] (const float* ring, int writePos, double delaySamp) noexcept -> float
    {
        const double clamped = juce::jlimit (1.0, static_cast<double> (bufLen - 4), delaySamp);
        const int d0 = static_cast<int> (std::floor (clamped));
        const float frac = static_cast<float> (clamped - static_cast<double> (d0));
        int idx0 = writePos - d0;
        while (idx0 < 0) idx0 += bufLen;
        int idx1 = idx0 - 1;
        if (idx1 < 0) idx1 += bufLen;
        return ring[idx0] * (1.0f - frac) + ring[idx1] * frac;
    };

    for (int i = 0; i < numSamples; ++i)
    {
        const float inL = Layer4Safety::sanitizeSample (ioL[i]);
        const float inR = Layer4Safety::sanitizeSample (ioR[i]);
        gL[grainWritePos] = inL;
        gR[grainWritePos] = inR;

        bool revNow = reverse;
        float revBlend = 1.0f;
        if (transientReverse && ! reverse)
        {
            const float pk = juce::jmax (std::abs (inL), std::abs (inR));
            transRevFastEnv = (pk > transRevFastEnv) ? (trFastAtt * transRevFastEnv + (1.0f - trFastAtt) * pk) : (trSlowRel * transRevFastEnv + (1.0f - trSlowRel) * pk);
            if (pk > transRevSlowEnv * 2.3f + 0.02f && transRevGate < 0.35f)
            {
                transRevGate = 1.0f;
                grainPhaseL = 0.0;
                grainPhaseR = 0.0;
            }
            transRevSlowEnv = trSlowRel * transRevSlowEnv + (1.0f - trSlowRel) * pk;
            transRevGate *= trGateDecay;
            if (transRevGate > 0.01f)
            {
                revNow = true;
                revBlend = juce::jlimit (0.0f, 1.0f, transRevGate * 1.45f);
            }
        }

        const double signedL = revNow ? -ratioL : ratioL;
        const double signedR = revNow ? -ratioR : ratioR;
        float outGL = 0.0f;
        float outGR = 0.0f;

        if (playheadPitchMode == 1) // Eltro Mark II 4-head rotary magnetic drum splice
        {
            grainPhaseL += (1.0 - signedL) * invWin;
            grainPhaseL -= std::floor (grainPhaseL);
            grainPhaseR += (1.0 - signedR) * invWin;
            grainPhaseR -= std::floor (grainPhaseR);

            // 4 quadrature pickup heads spaced 90 deg around rotating drum with sharp trapezoidal contact window
            auto evalRotaryHead = [] (double ph) noexcept -> float
            {
                // Active over [0.0, 0.50): 0..0.125 ramp up, 0.125..0.375 flat contact, 0.375..0.50 ramp down
                if (ph >= 0.50)
                    return 0.0f;
                if (ph < 0.125)
                    return static_cast<float> (ph * 8.0);
                if (ph > 0.375)
                    return static_cast<float> ((0.50 - ph) * 8.0);
                return 1.0f;
            };

            float sumWL = 0.0f, sumWR = 0.0f;
            for (int h = 0; h < 4; ++h)
            {
                const double pL = std::fmod (grainPhaseL + 0.25 * static_cast<double> (h), 1.0);
                const float wL = evalRotaryHead (pL);
                if (wL > 0.0001f)
                {
                    outGL += readGrainInterp (gL, grainWritePos, 32.0 + pL * static_cast<double> (grainWindowSamples)) * wL;
                    sumWL += wL;
                }
                const double pR = std::fmod (grainPhaseR + 0.25 * static_cast<double> (h), 1.0);
                const float wR = evalRotaryHead (pR);
                if (wR > 0.0001f)
                {
                    outGR += readGrainInterp (gR, grainWritePos, 32.0 + pR * static_cast<double> (grainWindowSamples)) * wR;
                    sumWR += wR;
                }
            }
            outGL = (sumWL > 0.001f) ? (outGL / sumWL) : 0.0f;
            outGR = (sumWR > 0.001f) ? (outGR / sumWR) : 0.0f;
        }
        else if (playheadPitchMode == 2) // Publison DHM 89 / AMS DMX autocorrelation zero-crossing splicer
        {
            const double minD = 48.0;
            const double maxD = static_cast<double> (grainWindowSamples) - 64.0;
            const double midD = 0.5 * (minD + maxD);
            const double rateL = 1.0 - signedL;
            const double rateR = 1.0 - signedR;

            auto findBestXingLag = [&] (const float* ring, double curDelay, double targetCenter) noexcept -> double
            {
                const float ref0 = readGrainInterp (ring, grainWritePos, curDelay);
                const float ref1 = readGrainInterp (ring, grainWritePos, curDelay + 1.0);
                const float ref2 = readGrainInterp (ring, grainWritePos, curDelay + 2.0);
                const float refSlope = ref0 - ref1;
                double bestD = juce::jlimit (minD + 16.0, maxD - 16.0, targetCenter);
                float bestErr = 1.0e9f;
                const int searchSpan = 96;
                for (int off = -searchSpan; off <= searchSpan; off += 2)
                {
                    const double cand = juce::jlimit (minD + 16.0, maxD - 16.0, targetCenter + static_cast<double> (off));
                    const float c0 = readGrainInterp (ring, grainWritePos, cand);
                    const float c1 = readGrainInterp (ring, grainWritePos, cand + 1.0);
                    const float c2 = readGrainInterp (ring, grainWritePos, cand + 2.0);
                    const float cSlope = c0 - c1;
                    float err = std::abs (c0 - ref0) + std::abs (c1 - ref1) + std::abs (c2 - ref2)
                              + 0.75f * std::abs (cSlope - refSlope);
                    if (refSlope * cSlope < 0.0f)
                        err += 0.25f; // penalize opposite slope polarity at splice
                    if (err < bestErr)
                    {
                        bestErr = err;
                        bestD = cand;
                    }
                }
                return bestD;
            };

            auto stepXingChannel = [&] (const float* ring, double& curD, double& oldD, int& fadePos, double rate) noexcept -> float
            {
                curD += rate;
                if (fadePos < xingFadeLen)
                    oldD += rate;
                if (curD < minD || curD > maxD)
                {
                    oldD = juce::jlimit (minD, maxD, curD);
                    const double targetC = (curD < minD) ? (midD + 0.35 * (maxD - midD)) : (midD - 0.35 * (midD - minD));
                    curD = findBestXingLag (ring, oldD, targetC);
                    fadePos = 0;
                }
                float y = readGrainInterp (ring, grainWritePos, curD);
                if (fadePos < xingFadeLen)
                {
                    const float yOld = readGrainInterp (ring, grainWritePos, oldD);
                    const float u = static_cast<float> (fadePos) / static_cast<float> (juce::jmax (1, xingFadeLen));
                    const float wNew = 0.5f * (1.0f - std::cos (juce::MathConstants<float>::pi * u));
                    y = yOld * (1.0f - wNew) + y * wNew;
                    ++fadePos;
                }
                return y;
            };

            outGL = stepXingChannel (gL, xingDelayL, xingOldDelayL, xingFadePosL, rateL);
            outGR = stepXingChannel (gR, xingDelayR, xingOldDelayR, xingFadePosR, rateR);
        }
        else // Default dual-Hann granular pitch/reverse
        {
            grainPhaseL += (1.0 - signedL) * invWin;
            grainPhaseL -= std::floor (grainPhaseL);
            grainPhaseR += (1.0 - signedR) * invWin;
            grainPhaseR -= std::floor (grainPhaseR);

            const double pAL = grainPhaseL;
            const double pBL = std::fmod (grainPhaseL + 0.5, 1.0);
            const float sAL = static_cast<float> (std::sin (juce::MathConstants<double>::pi * pAL));
            const float sBL = static_cast<float> (std::sin (juce::MathConstants<double>::pi * pBL));
            outGL = readGrainInterp (gL, grainWritePos, 32.0 + pAL * static_cast<double> (grainWindowSamples)) * (sAL * sAL)
                  + readGrainInterp (gL, grainWritePos, 32.0 + pBL * static_cast<double> (grainWindowSamples)) * (sBL * sBL);

            const double pAR = grainPhaseR;
            const double pBR = std::fmod (grainPhaseR + 0.5, 1.0);
            const float sAR = static_cast<float> (std::sin (juce::MathConstants<double>::pi * pAR));
            const float sBR = static_cast<float> (std::sin (juce::MathConstants<double>::pi * pBR));
            outGR = readGrainInterp (gR, grainWritePos, 32.0 + pAR * static_cast<double> (grainWindowSamples)) * (sAR * sAR)
                  + readGrainInterp (gR, grainWritePos, 32.0 + pBR * static_cast<double> (grainWindowSamples)) * (sBR * sBR);
        }

        if (transientReverse && ! reverse && pitchSemitones == 0 && ! hasDetune)
        {
            const float mixAmt = revNow ? revBlend : 0.0f;
            ioL[i] = inL * (1.0f - mixAmt) + outGL * mixAmt;
            ioR[i] = inR * (1.0f - mixAmt) + outGR * mixAmt;
        }
        else
        {
            ioL[i] = outGL;
            ioR[i] = outGR;
        }

        if (++grainWritePos >= grainBufLen)
            grainWritePos = 0;
    }
}

void Layer3TapStrip::processAllpassDispersion (juce::AudioBuffer<float>& buf, int numSamples, float amount) noexcept
{
    if (amount <= 0.001f || allpassBuffer.getNumSamples() <= 0)
        return;

    const float mix = juce::jlimit (0.0f, 1.0f, amount);
    const float gCoeff = 0.66f;

    auto stageIdx = apWriteIdx;
    for (int ch = 0; ch < 2; ++ch)
    {
        float* io = buf.getWritePointer (ch);
        float* apBase = allpassBuffer.getWritePointer (ch);
        stageIdx = apWriteIdx;

        for (int i = 0; i < numSamples; ++i)
        {
            const float dry = Layer4Safety::sanitizeSample (io[i]);
            float sig = dry;

            for (size_t st = 0; st < kNumAllpassStages; ++st)
            {
                float* line = apBase + apStageOffset[st];
                const int len = apStageLen[st];
                int idx = stageIdx[st];

                const float delayed = line[idx];
                const float v = Layer4Safety::sanitizeSample (sig - gCoeff * delayed);
                line[idx] = v;
                sig = delayed + gCoeff * v;

                if (++idx >= len)
                    idx = 0;
                stageIdx[st] = idx;
            }

            io[i] = dry * (1.0f - mix) + Layer4Safety::sanitizeSample (sig) * mix;
        }
    }
    apWriteIdx = stageIdx;
}

void Layer3TapStrip::processAttackSoftener (juce::AudioBuffer<float>& buf, int numSamples, float attackAmt) noexcept
{
    if (attackAmt <= 0.001f)
        return;

    const float amt = juce::jlimit (0.0f, 1.0f, attackAmt);
    const double riseSec = 0.008 + static_cast<double> (amt) * 0.34;
    const float riseCoeff = static_cast<float> (1.0 - std::exp (-1.0 / (riseSec * sampleRate)));
    const float tapFastAtt = static_cast<float> (std::exp (-1.0 / (0.000128 * sampleRate)));
    const float tapFastRel = static_cast<float> (std::exp (-1.0 / (0.0260 * sampleRate)));

    float* l = buf.getWritePointer (0);
    float* r = buf.getWritePointer (1);

    for (int i = 0; i < numSamples; ++i)
    {
        const float pk = juce::jmax (std::abs (l[i]), std::abs (r[i]));
        if (pk > tapFastEnv * 2.3f + 0.012f)
            tapAttackGain = 0.0f;
        tapFastEnv = (pk > tapFastEnv) ? (tapFastAtt * tapFastEnv + (1.0f - tapFastAtt) * pk)
                                       : (tapFastRel * tapFastEnv + (1.0f - tapFastRel) * pk);
        tapAttackGain += riseCoeff * (1.0f - tapAttackGain);

        const float envG = (1.0f - amt) + amt * tapAttackGain;
        l[i] *= envG;
        r[i] *= envG;
    }
}

void Layer3TapStrip::processHaasOffset (juce::AudioBuffer<float>& buf, int numSamples, bool lagRightChannel) noexcept
{
    if (haasBuffer.getNumSamples() < haasBufLen || haasBufLen <= 16)
        return;

    float* ring = haasBuffer.getWritePointer (0);
    float* lagCh = buf.getWritePointer (lagRightChannel ? 1 : 0);
    const double targetMs = lagRightChannel ? 9.5 : 13.5;
    const int lagSamples = juce::jlimit (8, haasBufLen - 8, static_cast<int> (std::round (sampleRate * targetMs * 0.001)));

    for (int i = 0; i < numSamples; ++i)
    {
        ring[haasWritePos] = Layer4Safety::sanitizeSample (lagCh[i]);
        int rd = haasWritePos - lagSamples;
        if (rd < 0)
            rd += haasBufLen;
        lagCh[i] = ring[rd];
        if (++haasWritePos >= haasBufLen)
            haasWritePos = 0;
    }
}

void Layer3TapStrip::processBlock (juce::AudioBuffer<float>& stereoBuffer,
                                   juce::MidiBuffer& scratchMidi,
                                   juce::AudioPlayHead* playHead,
                                   bool hostBypass,
                                   float loCutHz,
                                   float hiCutHz,
                                   bool phaseFlip,
                                   float pan,
                                   float gain,
                                   bool muted,
                                   bool autoSleepEnabled,
                                   bool reversePlayhead,
                                   int pitchSemitones,
                                   int filterMode,
                                   float filterResonance,
                                   float dispersionAmount,
                                   float attackAmount,
                                   int xoverBand,
                                   float xoverFreqHz,
                                   int chanMode,
                                   float detuneCents,
                                   bool transientReverse,
                                   int envFollowTarget,
                                   float envFollowDepth,
                                   float envPanSign,
                                   juce::AudioBuffer<float>* outPreVstClean,
                                   int playheadPitchMode)
{
    const int n = stereoBuffer.getNumSamples();
    if (n <= 0)
        return;

    constexpr float kSleepThresholdLin = 1.0e-4f; // -80 dBFS
    const float inRms = computeRms (stereoBuffer, n);

    // Update Verbos-style per-tap envelope follower (smooth attack ~5 ms, release ~120 ms)
    {
        const float att = static_cast<float> (std::exp (-static_cast<double> (n) / (0.005 * sampleRate)));
        const float rel = static_cast<float> (std::exp (-static_cast<double> (n) / (0.120 * sampleRate)));
        const float targetEnv = juce::jlimit (0.0f, 1.0f, inRms * 2.2f);
        envFollowState = (targetEnv > envFollowState)
                             ? (att * envFollowState + (1.0f - att) * targetEnv)
                             : (rel * envFollowState + (1.0f - rel) * targetEnv);
        envelopeLevel.store (envFollowState, std::memory_order_relaxed);
    }

    if (! autoSleepEnabled || inRms >= kSleepThresholdLin)
    {
        sleeping.store (false, std::memory_order_release);
        silentSamples = 0;
    }

    const float effEnvDepth = juce::jlimit (-1.0f, 1.0f, envFollowDepth);
    float modPan = pan;
    if (envFollowTarget == 2 && std::abs (effEnvDepth) > 0.001f)
        modPan = juce::jlimit (-1.0f, 1.0f, pan + envFollowState * effEnvDepth * envPanSign * 0.90f);

    const bool hasPlugin = slot.hasInstance();
    const float targetSlotWet = (hasPlugin && ! hostBypass) ? 1.0f : 0.0f;
    const float targetGain = muted ? 0.0f : gain;
    const float targetPan = juce::jlimit (-1.0f, 1.0f, modPan);

    if (needsSnap)
    {
        slotWetMix.setCurrentAndTargetValue (targetSlotWet);
        smoothGain.setCurrentAndTargetValue (targetGain);
        smoothPan.setCurrentAndTargetValue (targetPan);
        needsSnap = false;
    }
    else
    {
        slotWetMix.setTargetValue (targetSlotWet);
        smoothGain.setTargetValue (targetGain);
        smoothPan.setTargetValue (targetPan);
    }

    if (autoSleepEnabled && sleeping.load (std::memory_order_acquire))
    {
        stereoBuffer.clear();
        if (outPreVstClean != nullptr && outPreVstClean->getNumSamples() >= n)
            outPreVstClean->clear (0, n);
        slotWetMix.skip (n);
        smoothGain.skip (n);
        smoothPan.skip (n);
        return;
    }

    // 0a. Pre-tap Frequency Crossover (Linkwitz-Riley 24 dB/oct Low or High band)
    if (xoverBand != lastXoverBand)
    {
        xoverFilter.reset();
        lastXoverBand = xoverBand;
    }
    if (xoverBand == 1 || xoverBand == 2)
    {
        const float maxXover = static_cast<float> (sampleRate * 0.42);
        xoverFilter.setType (xoverBand == 1 ? juce::dsp::LinkwitzRileyFilterType::lowpass
                                            : juce::dsp::LinkwitzRileyFilterType::highpass);
        xoverFilter.setCutoffFrequency (juce::jlimit (40.0f, maxXover, xoverFreqHz));
        juce::dsp::AudioBlock<float> xBlock (stereoBuffer);
        juce::dsp::ProcessContextReplacing<float> xCtx (xBlock);
        xoverFilter.process (xCtx);
    }

    // 0b. Pre-tap Channel / M-S / Ping-Pong Input Matrix
    if (chanMode == 1) // Swap L <-> R
    {
        float* cL = stereoBuffer.getWritePointer (0);
        float* cR = stereoBuffer.getWritePointer (1);
        for (int i = 0; i < n; ++i)
            std::swap (cL[i], cR[i]);
    }
    else if (chanMode == 2) // Mid-Only
    {
        float* cL = stereoBuffer.getWritePointer (0);
        float* cR = stereoBuffer.getWritePointer (1);
        for (int i = 0; i < n; ++i)
        {
            const float m = 0.5f * (Layer4Safety::sanitizeSample (cL[i]) + Layer4Safety::sanitizeSample (cR[i]));
            cL[i] = m;
            cR[i] = m;
        }
    }
    else if (chanMode == 3) // Side-Only
    {
        float* cL = stereoBuffer.getWritePointer (0);
        float* cR = stereoBuffer.getWritePointer (1);
        for (int i = 0; i < n; ++i)
        {
            const float s = 0.5f * (Layer4Safety::sanitizeSample (cL[i]) - Layer4Safety::sanitizeSample (cR[i]));
            cL[i] = s;
            cR[i] = -s;
        }
    }

    // 1. Per-tap Playhead Reverse, Transient-Reverse, Pitch & Stereo Micro-Pitch Detune (Grain / Eltro / Xing)
    processPlayheadPitchAndReverse (stereoBuffer, n, reversePlayhead, pitchSemitones, detuneCents, transientReverse, playheadPitchMode);

    // 2. Per-tap Filter (with optional Verbos envelope-follower cutoff modulation)
    const float maxCutoff = static_cast<float> (sampleRate * 0.45);
    float effHiCut = hiCutHz;
    float effLoCut = loCutHz;
    if (envFollowTarget == 1 && std::abs (effEnvDepth) > 0.001f)
    {
        const float octShift = envFollowState * effEnvDepth * 3.0f;
        const float mult = std::pow (2.0f, octShift);
        if (filterMode == 3)
            effLoCut = juce::jlimit (20.0f, maxCutoff, loCutHz * mult);
        else
            effHiCut = juce::jlimit (20.0f, maxCutoff, hiCutHz * mult);
    }

    const float safeRes = juce::jlimit (0.0f, 0.92f, filterResonance);
    const float qVal = 0.70710678f + safeRes * 8.5f;

    juce::dsp::AudioBlock<float> block (stereoBuffer);
    juce::dsp::ProcessContextReplacing<float> ctx (block);

    if (filterMode <= 0)
    {
        loCutFilter.setType (juce::dsp::StateVariableTPTFilterType::highpass);
        hiCutFilter.setType (juce::dsp::StateVariableTPTFilterType::lowpass);
        const bool lpfActive = effHiCut < 19500.0f;
        const bool hpfOnlyActive = (! lpfActive) && (effLoCut > 25.0f);
        loCutFilter.setResonance (hpfOnlyActive ? qVal : 0.70710678f);
        hiCutFilter.setResonance (lpfActive ? qVal : 0.70710678f);
        loCutFilter.setCutoffFrequency (juce::jlimit (20.0f, maxCutoff, effLoCut));
        hiCutFilter.setCutoffFrequency (juce::jlimit (20.0f, maxCutoff, effHiCut));
        loCutFilter.process (ctx);
        hiCutFilter.process (ctx);
    }
    else
    {
        const auto svfType = (filterMode == 2) ? juce::dsp::StateVariableTPTFilterType::bandpass
                           : ((filterMode == 3) ? juce::dsp::StateVariableTPTFilterType::highpass
                                                : juce::dsp::StateVariableTPTFilterType::lowpass);
        const float cutoffHz = (filterMode == 3) ? effLoCut : effHiCut;
        hiCutFilter.setType (svfType);
        synthFilter2.setType (svfType);
        hiCutFilter.setResonance (qVal * 0.75f);
        synthFilter2.setResonance (qVal);
        hiCutFilter.setCutoffFrequency (juce::jlimit (20.0f, maxCutoff, cutoffHz));
        synthFilter2.setCutoffFrequency (juce::jlimit (20.0f, maxCutoff, cutoffHz));

        hiCutFilter.process (ctx);
        if (safeRes > 0.35f)
        {
            for (int ch = 0; ch < 2; ++ch)
            {
                float* d = stereoBuffer.getWritePointer (ch);
                for (int i = 0; i < n; ++i)
                    d[i] = std::tanh (Layer4Safety::sanitizeSample (d[i]));
            }
        }
        synthFilter2.process (ctx);
    }

    // 3. Tera-style All-Pass Dispersion
    processAllpassDispersion (stereoBuffer, n, dispersionAmount);

    // Optional clean pre-VST copy for Pladask Tåken "Direct" external loop topology (VST colors direct output only)
    const bool captureCleanPreVst = (outPreVstClean != nullptr && outPreVstClean->getNumChannels() >= 2 && outPreVstClean->getNumSamples() >= n);
    if (captureCleanPreVst)
    {
        outPreVstClean->copyFrom (0, 0, stereoBuffer, 0, 0, n);
        outPreVstClean->copyFrom (1, 0, stereoBuffer, 1, 0, n);
    }

    // 4. Hosted VST3/AU slot with click-free crossfade bypass
    const bool runSlot = hasPlugin && (targetSlotWet > 0.0f || slotWetMix.isSmoothing() || slotWetMix.getCurrentValue() > 1.0e-4f);
    if (runSlot && n <= drySlotBuffer.getNumSamples())
    {
        drySlotBuffer.copyFrom (0, 0, stereoBuffer, 0, 0, n);
        drySlotBuffer.copyFrom (1, 0, stereoBuffer, 1, 0, n);

        slot.processAudio (stereoBuffer, scratchMidi, playHead);

        float* l = stereoBuffer.getWritePointer (0);
        float* r = stereoBuffer.getWritePointer (1);
        const float* dl = drySlotBuffer.getReadPointer (0);
        const float* dr = drySlotBuffer.getReadPointer (1);

        for (int i = 0; i < n; ++i)
        {
            const float w = slotWetMix.getNextValue();
            const float wl = Layer4Safety::sanitizeSample (l[i]);
            const float wr = Layer4Safety::sanitizeSample (r[i]);
            l[i] = dl[i] * (1.0f - w) + wl * w;
            r[i] = dr[i] * (1.0f - w) + wr * w;
        }
    }
    else
    {
        slotWetMix.skip (n);
    }

    // 5. Per-tap Attack Envelope Softener
    processAttackSoftener (stereoBuffer, n, attackAmount);

    // 5b. Post-slot M/S purity & Haas micro-delay stereo placement
    if (chanMode == 2)
    {
        float* cL = stereoBuffer.getWritePointer (0);
        float* cR = stereoBuffer.getWritePointer (1);
        for (int i = 0; i < n; ++i)
        {
            const float m = 0.5f * (Layer4Safety::sanitizeSample (cL[i]) + Layer4Safety::sanitizeSample (cR[i]));
            cL[i] = m;
            cR[i] = m;
        }
    }
    else if (chanMode == 3)
    {
        float* cL = stereoBuffer.getWritePointer (0);
        float* cR = stereoBuffer.getWritePointer (1);
        for (int i = 0; i < n; ++i)
        {
            const float s = 0.5f * (Layer4Safety::sanitizeSample (cL[i]) - Layer4Safety::sanitizeSample (cR[i]));
            cL[i] = s;
            cR[i] = -s;
        }
    }
    else if (chanMode == 4 || chanMode == 5)
    {
        processHaasOffset (stereoBuffer, n, chanMode == 4);
    }

    // 6. Auto-sleep check (in + out < -80dB for 500ms)
    const float outRms = computeRms (stereoBuffer, n);
    if (autoSleepEnabled)
    {
        if (inRms < kSleepThresholdLin && outRms < kSleepThresholdLin)
        {
            silentSamples += n;
            if (silentSamples >= static_cast<int> (sampleRate * 0.5))
                sleeping.store (true, std::memory_order_release);
        }
        else
        {
            silentSamples = 0;
        }
    }

    // 7. Phase, Pan, Gain, Mute + Output Peak Capture
    const float phaseSign = phaseFlip ? -1.0f : 1.0f;
    float* l = stereoBuffer.getWritePointer (0);
    float* r = stereoBuffer.getWritePointer (1);
    float* clL = captureCleanPreVst ? outPreVstClean->getWritePointer (0) : nullptr;
    float* clR = captureCleanPreVst ? outPreVstClean->getWritePointer (1) : nullptr;
    float postPeak = 0.0f;

    for (int i = 0; i < n; ++i)
    {
        const float g = smoothGain.getNextValue() * phaseSign;
        const float p = smoothPan.getNextValue();
        const float panL = juce::jlimit (0.0f, 1.0f, 1.0f - p);
        const float panR = juce::jlimit (0.0f, 1.0f, 1.0f + p);

        l[i] = Layer4Safety::sanitizeSample (l[i]) * g * panL;
        r[i] = Layer4Safety::sanitizeSample (r[i]) * g * panR;
        if (captureCleanPreVst)
        {
            clL[i] = Layer4Safety::sanitizeSample (clL[i]) * g * panL;
            clR[i] = Layer4Safety::sanitizeSample (clR[i]) * g * panR;
        }
        postPeak = juce::jmax (postPeak, std::abs (l[i]), std::abs (r[i]));
    }

    if (std::isfinite (postPeak) && postPeak > 0.0f)
    {
        float prev = outputPeakLinear.load (std::memory_order_relaxed);
        while (postPeak > prev
               && ! outputPeakLinear.compare_exchange_weak (prev, postPeak, std::memory_order_release, std::memory_order_relaxed))
        {}
    }
}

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

    wetSweepFilter.prepare (stereoSpec);
    wetSweepFilter.setType (juce::dsp::StateVariableTPTFilterType::lowpass);
    wetSweepFilter.setResonance (2.3f);
    fbSweepFilter.prepare (stereoSpec);
    fbSweepFilter.setType (juce::dsp::StateVariableTPTFilterType::lowpass);
    fbSweepFilter.setResonance (2.3f);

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
            auto readOct = [bLen] (const float* ring, int wp, double phase, double winLen) noexcept -> float
            {
                auto tapAt = [bLen, winLen, ring, wp] (double p) noexcept -> float
                {
                    const double d = juce::jlimit (1.0, static_cast<double> (bLen - 4), 24.0 + p * winLen);
                    const int d0 = static_cast<int> (std::floor (d));
                    const float frac = static_cast<float> (d - static_cast<double> (d0));
                    int i0 = wp - d0;
                    while (i0 < 0) i0 += bLen;
                    int i1 = (i0 == 0) ? (bLen - 1) : (i0 - 1);
                    const float sn = static_cast<float> (std::sin (juce::MathConstants<double>::pi * p));
                    return (ring[i0] * (1.0f - frac) + ring[i1] * frac) * (sn * sn);
                };
                return tapAt (phase) + tapAt (std::fmod (phase + 0.5, 1.0));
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
                    addL += readOct (gL, octWritePos, octPhaseSub, wSamp) * subM;
                    addR += readOct (gR, octWritePos, octPhaseSub, wSamp) * subM;
                }
                if (up1M > 0.001f)
                {
                    addL += readOct (gL, octWritePos, octPhaseUp1, wSamp) * up1M;
                    addR += readOct (gR, octWritePos, octPhaseUp1, wSamp) * up1M;
                }
                if (up2M > 0.001f)
                {
                    addL += readOct (gL, octWritePos, octPhaseUp2, wUp2) * up2M * 0.85f;
                    addR += readOct (gR, octWritePos, octPhaseUp2, wUp2) * up2M * 0.85f;
                }

                wL[i] = sanitizeSample ((inL + addL) * normGain);
                wR[i] = sanitizeSample ((inR + addR) * normGain);

                if (++octWritePos >= octBufLen)
                    octWritePos = 0;
            }
        }
    }

    // 2. Smooth EQ parameters and update inline biquads (zero allocations)
    const float tgtF = juce::jlimit (20.0f, 18000.0f, eqFreqHz);
    const float tgtQ = juce::jlimit (0.27f, 34.6f, eqQ);
    const float tgtG = juce::jlimit (-15.0f, 15.0f, eqGainDb);
    const float tgtT = juce::jlimit (-12.0f, 12.0f, tiltDb);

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
        wetPeakEq.setPeaking (sr, curF, curQ, curG);
        for (int i = 0; i < numSamples; ++i)
        {
            wL[i] = sanitizeSample (wetPeakEq.processSample (0, wL[i]));
            wR[i] = sanitizeSample (wetPeakEq.processSample (1, wR[i]));
        }
    }

    if (std::abs (curT) >= 0.02f)
    {
        wetTiltLo.setLowShelf (sr, 1000.0f, 0.55f, -curT * 0.5f);
        wetTiltHi.setHighShelf (sr, 1000.0f, 0.55f,  curT * 0.5f);
        for (int i = 0; i < numSamples; ++i)
        {
            float sL = wetTiltLo.processSample (0, wL[i]);
            float sR = wetTiltLo.processSample (1, wR[i]);
            wL[i] = sanitizeSample (wetTiltHi.processSample (0, sL));
            wR[i] = sanitizeSample (wetTiltHi.processSample (1, sR));
        }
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
        wetSweepFilter.setCutoffFrequency (cutHz);
        wetSweepFilter.setResonance (1.2f + swDepth * 2.8f);
        for (int i = 0; i < numSamples; ++i)
        {
            const float inL = wL[i];
            const float inR = wR[i];
            const float fL = wetSweepFilter.processSample (0, inL);
            const float fR = wetSweepFilter.processSample (1, inR);
            wL[i] = sanitizeSample (inL * (1.0f - swDepth) + fL * swDepth);
            wR[i] = sanitizeSample (inR * (1.0f - swDepth) + fR * swDepth);
        }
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

    if (std::abs (eqGainDb) >= 0.02f)
    {
        fbPeakEq.setPeaking (sr, eqFreqHz, eqQ, eqGainDb);
        for (int i = 0; i < numSamples; ++i)
        {
            l[i] = sanitizeSample (fbPeakEq.processSample (0, l[i]));
            r[i] = sanitizeSample (fbPeakEq.processSample (1, r[i]));
        }
    }

    if (std::abs (tiltDb) >= 0.02f)
    {
        fbTiltLo.setLowShelf (sr, 1000.0f, 0.55f, -tiltDb * 0.5f);
        fbTiltHi.setHighShelf (sr, 1000.0f, 0.55f,  tiltDb * 0.5f);
        for (int i = 0; i < numSamples; ++i)
        {
            l[i] = sanitizeSample (fbTiltHi.processSample (0, fbTiltLo.processSample (0, l[i])));
            r[i] = sanitizeSample (fbTiltHi.processSample (1, fbTiltLo.processSample (1, r[i])));
        }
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
        fbSweepFilter.setCutoffFrequency (cutHz);
        fbSweepFilter.setResonance (1.2f + swDepth * 2.8f);
        for (int i = 0; i < numSamples; ++i)
        {
            const float inL = l[i];
            const float inR = r[i];
            l[i] = sanitizeSample (inL * (1.0f - swDepth) + fbSweepFilter.processSample (0, inL) * swDepth);
            r[i] = sanitizeSample (inR * (1.0f - swDepth) + fbSweepFilter.processSample (1, inR) * swDepth);
        }
    }
}

void Layer4Safety::processEchoVerbDiffusion (juce::AudioBuffer<float>& wetBuffer,
                                             int numSamples,
                                             float densityAmount,
                                             float diffSize,
                                             float diffModRateHz,
                                             float diffModDepth)
{
    const float dens = juce::jlimit (0.0f, 1.0f, densityAmount);
    const float targetSize = juce::jlimit (0.25f, 2.0f, diffSize);
    smoothDiffSize.setTargetValue (targetSize);

    if (dens <= 0.001f || echoDiffBuffer.getNumSamples() <= 0 || numSamples <= 0)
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
    const double sr = currentSampleRate > 0.0 ? currentSampleRate : 48000.0;
    const float fbCompAtt = static_cast<float> (std::exp (-1.0 / (0.00138 * sr)));
    const float fbCompRel = static_cast<float> (std::exp (-1.0 / (0.0347 * sr)));

    const bool useRecPan = std::abs (recursivePan) > 0.001f;
    const float rp = juce::jlimit (-1.0f, 1.0f, recursivePan);
    const float rpCos = std::cos (rp * 0.42f);
    const float rpSin = std::sin (rp * 0.42f);
    const float tiltL = juce::jlimit (0.55f, 1.25f, 1.0f - rp * 0.35f);
    const float tiltR = juce::jlimit (0.55f, 1.25f, 1.0f + rp * 0.35f);
    const float rpNorm = 1.0f / std::sqrt (0.5f * (tiltL * tiltL + tiltR * tiltR));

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

        l[i] = std::tanh (dcBlockFb[0].processSample (inL));
        r[i] = std::tanh (dcBlockFb[1].processSample (inR));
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
                                        float masterFuzz)
{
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
    const float hpCrossCoeff = static_cast<float> (1.0 - std::exp (-juce::MathConstants<double>::twoPi * 280.0 / sr));
    const float duckAtt = static_cast<float> (std::exp (-1.0 / (0.00082 * sr)));
    const float duckRel = static_cast<float> (std::exp (-1.0 / (0.0208 * sr)));
    const float expAtt  = static_cast<float> (std::exp (-1.0 / (0.004 * sr)));
    const float expRel  = static_cast<float> (std::exp (-1.0 / (0.075 * sr)));
    const double apInc  = juce::MathConstants<double>::twoPi * juce::jlimit (0.05, 8.0, static_cast<double> (autopanRateHz)) / sr;

    const float wetSignL = (wetPhaseMode == 1) ? -1.0f : 1.0f;
    const float wetSignR = (wetPhaseMode == 1 || wetPhaseMode == 2) ? -1.0f : 1.0f;

    const int dBufLen = dimBufLen;
    auto readDimInterp = [dBufLen] (const float* ring, int wPos, float dSamp) noexcept -> float
    {
        const float clamped = juce::jlimit (1.0f, static_cast<float> (dBufLen - 4), dSamp);
        const int d0 = static_cast<int> (std::floor (clamped));
        const float frac = clamped - static_cast<float> (d0);
        int i0 = wPos - d0;
        while (i0 < 0) i0 += dBufLen;
        int i1 = (i0 == 0) ? (dBufLen - 1) : (i0 - 1);
        return ring[i0] * (1.0f - frac) + ring[i1] * frac;
    };

    float prePeak = 0.0f;

    for (int i = 0; i < numSamples; ++i)
    {
        const float dL = sanitizeSample (dryL[i]);
        const float dR = sanitizeSample (dryR[i]);

        float duckGain = 1.0f;
        if (safeDuck > 0.001f)
        {
            const float dryPk = juce::jmax (std::abs (dL), std::abs (dR));
            duckEnv = (dryPk > duckEnv) ? (duckAtt * duckEnv + (1.0f - duckAtt) * dryPk)
                                        : (duckRel * duckEnv + (1.0f - duckRel) * dryPk);
            duckGain = 1.0f / (1.0f + safeDuck * duckEnv * 9.0f);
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

        // Zone C (#10): DBA Echo Dream 2 Post-Sum Master Fuzz (asymmetric clipping intermodulating dry + wet)
        if (masterFuzz > 0.001f)
        {
            const float fz = juce::jlimit (0.0f, 1.0f, masterFuzz);
            const float drive = 1.0f + fz * fz * 18.0f;
            auto clipFuzz = [drive] (float x) noexcept -> float
            {
                const float d = x * drive + 0.16f * x * std::abs (x) * drive;
                const float clipped = std::tanh (d) - 0.14f * std::tanh (d * 2.4f);
                return juce::jlimit (-1.15f, 1.15f, clipped * 0.88f);
            };
            mixedL = mixedL * (1.0f - fz) + clipFuzz (mixedL) * fz;
            mixedR = mixedR * (1.0f - fz) + clipFuzz (mixedR) * fz;
        }

        const float dcL = sanitizeSample (dcBlockOut[0].processSample (sanitizeSample (mixedL)));
        const float dcR = sanitizeSample (dcBlockOut[1].processSample (sanitizeSample (mixedR)));
        prePeak = juce::jmax (prePeak, std::abs (dcL), std::abs (dcR));

        outL[i] = std::tanh (dcL);
        outR[i] = std::tanh (dcR);
    }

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
            const float sA = static_cast<float> (std::sin (juce::MathConstants<double>::pi * pA));
            const float sB = static_cast<float> (std::sin (juce::MathConstants<double>::pi * pB));
            const float wA = sA * sA;
            const float wB = sB * sB;

            for (size_t ch = 0; ch < 2; ++ch)
            {
                const float inS = sanitizeSample (ch == 0 ? wL[i] : wR[i]);
                const float drive = std::tanh (inS + barberFbPrev[ch] * safeFb);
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
        const float envAtt = static_cast<float> (std::exp (-1.0 / (0.006 * sr)));
        const float envRel = static_cast<float> (std::exp (-1.0 / (0.140 * sr)));
        const float refSamp = static_cast<float> (sr * 0.0032); // 3.2 ms TZ center

        auto readFrac = [bLen] (const float* buf, int wp, float dSamp) noexcept -> float
        {
            const float d = juce::jlimit (1.0f, static_cast<float> (bLen - 4), dSamp);
            const int d0 = static_cast<int> (std::floor (d));
            const float frac = d - static_cast<float> (d0);
            int i0 = wp - d0;
            while (i0 < 0) i0 += bLen;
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
            const float lfoR = static_cast<float> (std::sin (twoPi * (spectralModPhase + (mode == 3 ? 0.0 : 0.25))));

            if (mode == 2) // Envelope-Triggered Dynamic Flanger
            {
                const float pk = juce::jmax (std::abs (inL), std::abs (inR));
                dynFlangeEnv = (pk > dynFlangeEnv) ? (envAtt * dynFlangeEnv + (1.0f - envAtt) * pk)
                                                   : (envRel * dynFlangeEnv + (1.0f - envRel) * pk);
                const float envMod = juce::jlimit (0.0f, 1.0f, dynFlangeEnv * 2.2f);
                const float dL = static_cast<float> (sr * (0.0005 + 0.0065 * depth * juce::jlimit (0.0f, 1.0f, 0.65f * envMod + 0.35f * (0.5f + 0.5f * lfoL))));
                const float dR = static_cast<float> (sr * (0.0005 + 0.0065 * depth * juce::jlimit (0.0f, 1.0f, 0.65f * envMod + 0.35f * (0.5f + 0.5f * lfoR))));
                fBufL[flangeWritePos] = std::tanh (inL + flangeFbPrev[0] * fb * 0.82f);
                fBufR[flangeWritePos] = std::tanh (inR + flangeFbPrev[1] * fb * 0.82f);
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
                fBufL[flangeWritePos] = std::tanh (inL + flangeFbPrev[0] * fb * 0.68f);
                fBufR[flangeWritePos] = std::tanh (inR + flangeFbPrev[1] * fb * 0.68f);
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
                const float dL = static_cast<float> (sr * (0.0014 + 0.0042 * depth * (0.5f + 0.5f * lfoL)));
                const float dR = static_cast<float> (sr * (0.0019 + 0.0042 * depth * (0.5f + 0.5f * lfoR)));
                // Cross-coupled vertical feedback matrix (L<->R resonant comb)
                const float fbL = (0.62f * flangeFbPrev[0] + 0.38f * flangeFbPrev[1]) * fb * 0.86f;
                const float fbR = (0.62f * flangeFbPrev[1] - 0.38f * flangeFbPrev[0]) * fb * 0.86f;
                fBufL[flangeWritePos] = std::tanh (inL + fbL);
                fBufR[flangeWritePos] = std::tanh (inR + fbR);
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

        auto readGrain = [bLen, win] (const float* buf, int wp, double ph) noexcept -> float
        {
            auto tap = [bLen, win, buf, wp] (double p) noexcept -> float
            {
                const double d = juce::jlimit (2.0, static_cast<double> (bLen - 4), 16.0 + p * win);
                const int d0 = static_cast<int> (std::floor (d));
                const float frac = static_cast<float> (d - static_cast<double> (d0));
                int i0 = wp - d0; while (i0 < 0) i0 += bLen;
                const int i1 = (i0 == 0) ? (bLen - 1) : (i0 - 1);
                const float sn = static_cast<float> (std::sin (juce::MathConstants<double>::pi * p));
                return (buf[i0] * (1.0f - frac) + buf[i1] * frac) * (sn * sn);
            };
            return tap (ph) + tap (std::fmod (ph + 0.5, 1.0));
        };

        for (int i = 0; i < numSamples; ++i)
        {
            const float inL = sanitizeSample (wL[i]);
            const float inR = sanitizeSample (wR[i]);
            mL[magicWritePos] = std::tanh (inL + magicFbPrev[1] * mFb);
            mR[magicWritePos] = std::tanh (inR + magicFbPrev[0] * mFb);
            magicPhaseA += incUp; magicPhaseA -= std::floor (magicPhaseA);
            magicPhaseB += incDn; magicPhaseB -= std::floor (magicPhaseB);
            const float gL = 0.65f * readGrain (mL, magicWritePos, magicPhaseA) + 0.35f * readGrain (mL, magicWritePos, magicPhaseB);
            const float gR = 0.65f * readGrain (mR, magicWritePos, magicPhaseA) + 0.35f * readGrain (mR, magicWritePos, magicPhaseB);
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
