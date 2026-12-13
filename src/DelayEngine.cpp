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
    auto onePoleCoeff = [this] (double hz) noexcept -> float
    {
        return static_cast<float> (1.0 - std::exp (-juce::MathConstants<double>::twoPi * hz / sampleRate));
    };
    dacTapeCoeff  = onePoleCoeff (7500.0);
    dacBbdCoeff   = onePoleCoeff (3600.0);
    dac10BitCoeff = onePoleCoeff (11000.0);
    dac18BitCoeff = onePoleCoeff (14500.0);
    dac8BitCoeff  = onePoleCoeff (9500.0);
    dacPtCoeff    = onePoleCoeff (2900.0);
    dacOilHpCoeff = onePoleCoeff (185.0);
    dacOilLpCoeff = onePoleCoeff (2550.0);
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
            clockLpState[c] += dacTapeCoeff * (std::tanh (s * 1.12f) - clockLpState[c]);
            return Layer4Safety::sanitizeSample (clockLpState[c]);
        }
        case 2: // BBD (dark 3.6 kHz bucket-brigade rolloff)
        {
            clockLpState[c] += dacBbdCoeff * (std::tanh (s * 1.18f) - clockLpState[c]);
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
            clockLpState[c] += dac10BitCoeff * (q - clockLpState[c]);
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
            clockLpState[c] += dac18BitCoeff * (shaped - clockLpState[c]);
            return Layer4Safety::sanitizeSample (clockLpState[c]);
        }
        case 7: // 8-Bit Lo-Fi Crush (Bastl MicroGranny / Line 6 Low-Res)
        {
            constexpr float kLevels8 = 128.0f;
            const float q = std::round (juce::jlimit (-1.5f, 1.5f, s) * kLevels8) / kLevels8;
            clockLpState[c] += dac8BitCoeff * (q - clockLpState[c]);
            return Layer4Safety::sanitizeSample (clockLpState[c]);
        }
        case 8: // PT2399 Lo-Fi CMOS Echo (DBA Echo Dream 2 gritty saturation + dark 2.9 kHz noise)
        {
            const float sat = std::tanh (s * 1.48f) + 0.0022f * nextWhiteNoise();
            constexpr float kPtLevels = 320.0f;
            const float q = std::round (sat * kPtLevels) / kPtLevels;
            clockLpState[c] += dacPtCoeff * (q - clockLpState[c]);
            return Layer4Safety::sanitizeSample (clockLpState[c] * 1.05f);
        }
        case 9: // Tel-Ray / OBNE Black Fountain Oil Can (warm resonant bandpass + charge saturation)
        {
            oilCanHp[c] += dacOilHpCoeff * (s - oilCanHp[c]);
            const float hpOut = s - oilCanHp[c];
            const float driven = std::tanh ((hpOut - 0.18f * oilCanBp[c]) * 1.24f);
            oilCanBp[c] += dacOilLpCoeff * (driven - oilCanBp[c]);
            clockLpState[c] += dacOilLpCoeff * (oilCanBp[c] - clockLpState[c]);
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

void Layer1Clock::readTapBlockStereo (int numSamples,
                                      const float* delaySamplesL,
                                      const float* delaySamplesR,
                                      float* outL,
                                      float* outR) const noexcept
{
    if (numSamples <= 0)
        return;

    if (totalSize <= 4)
    {
        std::fill (outL, outL + numSamples, 0.0f);
        std::fill (outR, outR + numSamples, 0.0f);
        return;
    }

    const int sz = totalSize;
    const float maxDelaySamp = maxDelaySamples.load (std::memory_order_relaxed);
    const float minFbDelay = static_cast<float> (numSamples + 1);
    const float* dL = dryBuffer.getReadPointer (0);
    const float* dR = dryBuffer.getReadPointer (1);
    const float* fL = fbBuffer.getReadPointer (0);
    const float* fR = fbBuffer.getReadPointer (1);

    const bool hasModVecL = static_cast<int> (modLagPerSample.size()) >= numSamples;
    const bool hasModVecR = static_cast<int> (modLagPerSampleR.size()) >= numSamples;
    const float fallbackLag = currentWowSamples + brakeFreezeLag;
    const float* modPtrL = hasModVecL ? modLagPerSample.data() : nullptr;
    const float* modPtrR = hasModVecR ? modLagPerSampleR.data() : nullptr;

    bool anyLiveJump = false;
    if (static_cast<int> (liveJumpMixPerSample.size()) >= numSamples
        && static_cast<int> (liveJumpNewLagPerSample.size()) >= numSamples)
    {
        for (int s = 0; s < numSamples; ++s)
        {
            if (liveJumpMixPerSample[static_cast<size_t> (s)] < 0.9995f
                || liveJumpNewLagPerSample[static_cast<size_t> (s)] > 0.5f)
            {
                anyLiveJump = true;
                break;
            }
        }
    }

    if (anyLiveJump)
    {
        for (int s = 0; s < numSamples; ++s)
            readTapSampleStereo (s, numSamples, delaySamplesL[s], delaySamplesR[s], outL[s], outR[s]);
        return;
    }

    constexpr float kInv6 = 1.0f / 6.0f;
    auto calcIdxCoeff = [sz] (int w, float delay, int& i0, int& i1, int& i2, int& i3,
                              float& c1, float& c2, float& c3, float& c4, float& dFrac) noexcept
    {
        int dInt = static_cast<int> (delay);
        if (static_cast<float> (dInt) > delay)
            --dInt;
        dFrac = delay - static_cast<float> (dInt);
        if (dFrac < 2.0f && dInt >= 1)
        {
            dFrac += 1.0f;
            dInt -= 1;
        }
        int idx = w - dInt;
        if (idx < 0) idx += sz;
        else if (idx >= sz) idx -= sz;
        i0 = idx;
        i1 = (i0 == 0) ? (sz - 1) : (i0 - 1);
        i2 = (i1 == 0) ? (sz - 1) : (i1 - 1);
        i3 = (i2 == 0) ? (sz - 1) : (i2 - 1);

        const float d1 = dFrac - 1.0f;
        const float d2 = dFrac - 2.0f;
        const float d3 = dFrac - 3.0f;
        c1 = -d1 * d2 * d3 * kInv6;
        c2 =  d2 * d3 * 0.5f;
        c3 = -d1 * d3 * 0.5f;
        c4 =  d1 * d2 * kInv6;
    };

    int w = blockStartPos;
    if (w < 0 || w >= sz)
        w = ((w % sz) + sz) % sz;

    for (int s = 0; s < numSamples; ++s)
    {
        const float modL = modPtrL != nullptr ? modPtrL[s] : fallbackLag;
        const float modR = modPtrR != nullptr ? modPtrR[s] : modL;
        const float clampedL = juce::jlimit (0.0f, maxDelaySamp, delaySamplesL[s] + modL);
        const float clampedR = juce::jlimit (0.0f, maxDelaySamp, delaySamplesR[s] + modR);

        if (std::abs (clampedL - clampedR) < 1.0e-5f && clampedL >= minFbDelay)
        {
            // Fast path: identical L & R delay and dry == fb delay -> 1 Lagrange index/coeff calc instead of 4!
            int i0, i1, i2, i3;
            float c1, c2, c3, c4, dFrac;
            calcIdxCoeff (w, clampedL, i0, i1, i2, i3, c1, c2, c3, c4, dFrac);
            const float l0 = dL[i0] + fL[i0], l1 = dL[i1] + fL[i1], l2 = dL[i2] + fL[i2], l3 = dL[i3] + fL[i3];
            const float r0 = dR[i0] + fR[i0], r1 = dR[i1] + fR[i1], r2 = dR[i2] + fR[i2], r3 = dR[i3] + fR[i3];
            outL[s] = l0 * c1 + dFrac * (l1 * c2 + l2 * c3 + l3 * c4);
            outR[s] = r0 * c1 + dFrac * (r1 * c2 + r2 * c3 + r3 * c4);
        }
        else
        {
            const float fbDelayL = juce::jlimit (minFbDelay, maxDelaySamp, clampedL);
            const float fbDelayR = juce::jlimit (minFbDelay, maxDelaySamp, clampedR);

            if (clampedL >= minFbDelay)
            {
                int i0, i1, i2, i3;
                float c1, c2, c3, c4, dFrac;
                calcIdxCoeff (w, clampedL, i0, i1, i2, i3, c1, c2, c3, c4, dFrac);
                const float l0 = dL[i0] + fL[i0], l1 = dL[i1] + fL[i1], l2 = dL[i2] + fL[i2], l3 = dL[i3] + fL[i3];
                outL[s] = l0 * c1 + dFrac * (l1 * c2 + l2 * c3 + l3 * c4);
            }
            else
            {
                outL[s] = readLagrange (dL, sz, w, clampedL) + readLagrange (fL, sz, w, fbDelayL);
            }

            if (clampedR >= minFbDelay)
            {
                int i0, i1, i2, i3;
                float c1, c2, c3, c4, dFrac;
                calcIdxCoeff (w, clampedR, i0, i1, i2, i3, c1, c2, c3, c4, dFrac);
                const float r0 = dR[i0] + fR[i0], r1 = dR[i1] + fR[i1], r2 = dR[i2] + fR[i2], r3 = dR[i3] + fR[i3];
                outR[s] = r0 * c1 + dFrac * (r1 * c2 + r2 * c3 + r3 * c4);
            }
            else
            {
                outR[s] = readLagrange (dR, sz, w, clampedR) + readLagrange (fR, sz, w, fbDelayR);
            }
        }

        if (++w >= sz)
            w = 0;
    }
}

void Layer1Clock::readTapSample (int sampleIdxInBlock, int blockSamples, float delaySamples, float& outL, float& outR) const noexcept
{
    readTapSampleStereo (sampleIdxInBlock, blockSamples, delaySamples, delaySamples, outL, outR);
}

