#include "DelayEngine.h"
#include <cmath>

//==============================================================================
// StereoBiquad (inline RBJ Audio EQ Cookbook, zero heap allocations)
//==============================================================================
void StereoBiquad::setPeaking (double sampleRate, float freqHz, float q, float gainDb) noexcept
{
    if (! std::isfinite (sampleRate) || sampleRate <= 0.0
        || ! std::isfinite (freqHz) || ! std::isfinite (q) || ! std::isfinite (gainDb)
        || std::abs (gainDb) < 0.02f)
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
    if (! std::isfinite (sampleRate) || sampleRate <= 0.0
        || ! std::isfinite (freqHz) || ! std::isfinite (q) || ! std::isfinite (gainDb)
        || std::abs (gainDb) < 0.02f)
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
    if (! std::isfinite (sampleRate) || sampleRate <= 0.0
        || ! std::isfinite (freqHz) || ! std::isfinite (q) || ! std::isfinite (gainDb)
        || std::abs (gainDb) < 0.02f)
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

void StereoBiquad::setLowpass (double sampleRate, float freqHz, float q) noexcept
{
    if (! std::isfinite (sampleRate) || sampleRate <= 0.0 || ! std::isfinite (freqHz) || ! std::isfinite (q))
    {
        setBypass();
        return;
    }
    const double safeFreq = juce::jlimit (20.0, sampleRate * 0.46, static_cast<double> (freqHz));
    const double safeQ    = juce::jlimit (0.3, 12.0, static_cast<double> (q));
    const double omega    = juce::MathConstants<double>::twoPi * safeFreq / sampleRate;
    const double sn       = std::sin (omega);
    const double cs       = std::cos (omega);
    const double alpha    = sn / (2.0 * safeQ);
    const double a0       = 1.0 + alpha;
    if (std::abs (a0) < 1.0e-12)
    {
        setBypass();
        return;
    }
    const double invA0 = 1.0 / a0;
    b0 = static_cast<float> (((1.0 - cs) * 0.5) * invA0);
    b1 = static_cast<float> ((1.0 - cs) * invA0);
    b2 = b0;
    a1 = static_cast<float> ((-2.0 * cs) * invA0);
    a2 = static_cast<float> ((1.0 - alpha) * invA0);
}

void StereoBiquad::setHighpass (double sampleRate, float freqHz, float q) noexcept
{
    if (! std::isfinite (sampleRate) || sampleRate <= 0.0 || ! std::isfinite (freqHz) || ! std::isfinite (q))
    {
        setBypass();
        return;
    }
    const double safeFreq = juce::jlimit (15.0, sampleRate * 0.45, static_cast<double> (freqHz));
    const double safeQ    = juce::jlimit (0.3, 12.0, static_cast<double> (q));
    const double omega    = juce::MathConstants<double>::twoPi * safeFreq / sampleRate;
    const double sn       = std::sin (omega);
    const double cs       = std::cos (omega);
    const double alpha    = sn / (2.0 * safeQ);
    const double a0       = 1.0 + alpha;
    if (std::abs (a0) < 1.0e-12)
    {
        setBypass();
        return;
    }
    const double invA0 = 1.0 / a0;
    b0 = static_cast<float> (((1.0 + cs) * 0.5) * invA0);
    b1 = static_cast<float> (-(1.0 + cs) * invA0);
    b2 = b0;
    a1 = static_cast<float> ((-2.0 * cs) * invA0);
    a2 = static_cast<float> ((1.0 - alpha) * invA0);
}

void StereoBiquad::setBandpass (double sampleRate, float freqHz, float q) noexcept
{
    if (! std::isfinite (sampleRate) || sampleRate <= 0.0 || ! std::isfinite (freqHz) || ! std::isfinite (q))
    {
        setBypass();
        return;
    }
    const double safeFreq = juce::jlimit (20.0, sampleRate * 0.45, static_cast<double> (freqHz));
    const double safeQ    = juce::jlimit (0.25, 16.0, static_cast<double> (q));
    const double omega    = juce::MathConstants<double>::twoPi * safeFreq / sampleRate;
    const double sn       = std::sin (omega);
    const double cs       = std::cos (omega);
    const double alpha    = sn / (2.0 * safeQ);
    const double a0       = 1.0 + alpha;
    if (std::abs (a0) < 1.0e-12)
    {
        setBypass();
        return;
    }
    const double invA0 = 1.0 / a0;
    // Constant 0 dB peak gain bandpass (exact complementary mid split: outer = x - bp(x))
    b0 = static_cast<float> (alpha * invA0);
    b1 = 0.0f;
    b2 = static_cast<float> (-alpha * invA0);
    a1 = static_cast<float> ((-2.0 * cs) * invA0);
    a2 = static_cast<float> ((1.0 - alpha) * invA0);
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
    totalSize = nextPowerOfTwo (static_cast<int> (std::ceil (maxSamp)) + safeMaxBlock + 16);
    totalMask = totalSize - 1;
    blockHasModLag = false;

    dryBuffer.setSize (2, totalSize, false, true, false);
    fbBuffer.setSize (2, totalSize, false, true, false);
    sumRing.assign (static_cast<size_t> (totalSize) * 2u, 0.0f);
    freezeLoopBuf.reclaimRetiredOffThread();
    freezeLoopBuf.setSpec (2, totalSize, sampleRate);
    dryBuffer.clear();
    fbBuffer.clear();
    freezeLoopBuf.clearAudioThread();
    modLagPerSample.assign (static_cast<size_t> (safeMaxBlock) + 16u, 0.0f);
    modLagPerSampleR.assign (static_cast<size_t> (safeMaxBlock) + 16u, 0.0f);
    liveJumpMixPerSample.assign (static_cast<size_t> (safeMaxBlock) + 16u, 1.0f);
    liveJumpOldLagPerSample.assign (static_cast<size_t> (safeMaxBlock) + 16u, 0.0f);
    liveJumpNewLagPerSample.assign (static_cast<size_t> (safeMaxBlock) + 16u, 0.0f);
    jumpFadeLen = juce::jmax (64, static_cast<int> (std::round (sampleRate * 0.008)));
    liveJumpFadeLen = jumpFadeLen;
    auto onePoleCoeff = [this] (double hz) noexcept -> float
    {
        return static_cast<float> (1.0 - std::exp (-juce::MathConstants<double>::twoPi * hz / sampleRate));
    };
    auto decayCoeff = [this] (double sec) noexcept -> float
    {
        return static_cast<float> (std::exp (-1.0 / (sec * sampleRate)));
    };
    dacTapeCoeff  = onePoleCoeff (7500.0);
    dacBbdCoeff   = onePoleCoeff (3600.0);
    dac10BitCoeff = onePoleCoeff (11000.0);
    dac18BitCoeff = onePoleCoeff (14500.0);
    dac8BitCoeff  = onePoleCoeff (9500.0);
    dacPtCoeff    = onePoleCoeff (2900.0);
    dacOilHpCoeff = onePoleCoeff (185.0);
    dacOilLpCoeff = onePoleCoeff (2550.0);
    admLeakCoeff  = decayCoeff (0.04166); // ~0.9995 at 48 kHz
    cachedAaLpCoeff = {
        onePoleCoeff (18000.0),
        onePoleCoeff (9000.0),
        onePoleCoeff (4500.0),
        onePoleCoeff (2250.0)
    };
    cachedDropDecay        = decayCoeff (0.026);
    cachedDustDecay        = decayCoeff (0.0014);
    cachedEraWarmCoeff     = onePoleCoeff (3200.0);
    cachedEraSubCoeff      = onePoleCoeff (280.0);
    cachedEraTiltCoeff     = onePoleCoeff (900.0);
    cachedAgeBumpCoeff     = onePoleCoeff (115.0);
    cachedCrinkleLpCoeff   = onePoleCoeff (14.0);
    cachedCrinkleDropDecay = decayCoeff (0.032);
    cachedHissLpCoeff      = onePoleCoeff (4800.0);
    cachedHissHpCoeff      = onePoleCoeff (190.0);
    cachedCompAtt          = decayCoeff (0.0032);
    cachedCompRel          = decayCoeff (0.068);
    cachedFastAtt          = decayCoeff (0.003);
    cachedFastRel          = decayCoeff (0.080);
    cachedBrakeSlew        = static_cast<float> (1.0 - std::exp (-1.0 / (0.18 * sampleRate)));
    cachedSwellSlowDecay   = decayCoeff (0.0139);
    cachedEnvWarpAtt       = decayCoeff (0.004);
    cachedEnvWarpRel       = decayCoeff (0.110);
    cachedBurnRel          = decayCoeff (0.045);
    cachedBurnDropDec      = decayCoeff (0.022);
    cachedRevTremClickDec  = decayCoeff (0.0018);
    cachedSpliceDec        = decayCoeff (0.0028);
    cachedFsrSlew          = static_cast<float> (1.0 - std::exp (-1.0 / (0.085 * sampleRate)));
    cachedTapeFluxAtt      = decayCoeff (0.0022);
    cachedTapeFluxRel      = decayCoeff (0.048);
    cachedTapeBumpCoeff    = onePoleCoeff (95.0);
    srRateScale            = juce::jlimit (0.15f, 2.0f, static_cast<float> (48000.0 / sampleRate));
    preampOsBuf.setSize (2, juce::jmax (kMaxInternalChunk, safeMaxBlock), false, true, false);
    preampOversampler.initProcessing (static_cast<size_t> (juce::jmax (kMaxInternalChunk, safeMaxBlock)));
    cachedBbdCutHz = -1.0f;
    bbdRecon1.setLowpass (sampleRate, 3200.0f, 0.5411961f);
    bbdRecon2.setLowpass (sampleRate, 3200.0f, 1.3065630f);
    clear();
}

void Layer1Clock::clear()
{
    // O(1) audio-thread safe clear: zero valid history counters instead of multi-MB synchronous memset.
    writePos = 0;
    blockStartPos = 0;
    validHistorySamples = 0;
    blockValidBefore = 0;
    postHistoryWritePos = 0;
    postHistoryValidSamples = 0;
    postLoopStartPos = 0;
    postLoopValidAtCapture = 0;
    postFreezeUnreadPrefix = 0;
    postFreezeZeroCursor = 0;
    preFreezeStartPos = 0;
    preFreezeCopiedCount = 0;
    preFreezeValidAtCapture = 0;
    preFreezeSeamLen = 0;
    swellFastEnv = 0.0f;
    swellSlowEnv = 0.0f;
    swellGain = 1.0f;
    decimCounter = 0;
    heldSample = { 0.0f, 0.0f };
    aaLpState = { 0.0f, 0.0f };
    clockLpState = { 0.0f, 0.0f };
    clockLpState2 = { 0.0f, 0.0f };
    tapeFluxEnv = { 0.0f, 0.0f };
    tapeBumpState = { 0.0f, 0.0f };
    cachedTapeDynC = { dacTapeCoeff, dacTapeCoeff };
    tapeDynTick = { 0u, 0u };
    bbdRecon1.reset();
    bbdRecon2.reset();
    for (size_t c = 0; c < 2; ++c)
    {
        preampAdaaTanh[c].reset();
        preampAdaaDmm[c].reset();
        preampAdaaTube[c].reset();
        dacAdaaTanh[c].reset();
    }
    preampOversampler.reset();
    lastPreampModel = -1;
    lastDacModel = -1;
    lastHqPreampActive = false;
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
    blockHasLiveJump = false;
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

float Layer1Clock::shapePreampSample (float x, int channel, int model, float driveGain, float invSqrtDrive) noexcept
{
    const float in = Layer4Safety::sanitizeSample (x);
    if (model <= 0 && driveGain <= 1.005f)
        return in;

    const size_t c = static_cast<size_t> (channel & 1);
    // Authentic analog stereo component tolerance (~1.8% R/L variance) on vintage models; Clean stays bit-identical.
    const float chTol = (model > 0 && c == 1) ? 1.018f : 1.0f;
    const float driven = in * driveGain * chTol;
    const float comp = invSqrtDrive;

    switch (model)
    {
        case 1: // EP-3 FET (asymmetric warm even-order saturation, DC-compensated, ADAA1 antialiased)
        {
            const float kBias = (c == 1) ? 0.095f : 0.088f;
            const float dcRef = (c == 1) ? 0.0947147f : 0.0877736f; // std::tanh(kBias)
            return (preampAdaaTanh[c].process (driven * 1.06f + kBias) - dcRef) * comp;
        }
        case 2: // DMM Analog BBD input drive (ADAA1 algebraic soft clip)
        {
            const float soft = preampAdaaDmm[c].process (driven);
            return juce::jlimit (-1.25f, 1.25f, soft * 1.32f * comp);
        }
        case 3: // Tube triode (ADAA1 asymmetric triode)
        {
            return preampAdaaTube[c].process (driven) * comp;
        }
        case 4: // Studio Tape (ADAA1 smooth magnetic compression)
        {
            const float s = preampAdaaTanh[c].process (driven * 0.95f);
            return (s - 0.08f * s * s * s) * 1.06f * comp;
        }
        default: // Clean + pure drive soft-clip (ADAA1 tanh)
            return preampAdaaTanh[c].process (driven) * comp;
    }
}

float Layer1Clock::processDacSample (float x, int ch, int dacModel) noexcept
{
    const size_t c = static_cast<size_t> (ch & 1);
    float s = Layer4Safety::sanitizeSample (x);

    switch (dacModel)
    {
        case 1: // Tape: ADAA1 magnetic saturation + dynamic HF self-erasure (11.5 -> 3.6 kHz) + 95 Hz head bump
        {
            const float ax = std::abs (s);
            tapeFluxEnv[c] = (ax > tapeFluxEnv[c])
                                 ? (cachedTapeFluxAtt * tapeFluxEnv[c] + (1.0f - cachedTapeFluxAtt) * ax)
                                 : (cachedTapeFluxRel * tapeFluxEnv[c] + (1.0f - cachedTapeFluxRel) * ax);
            // Hot hits compress HF bandwidth via magnetic self-erasure; quiet tails stay open
            if ((tapeDynTick[c]++ & 15u) == 0u)
            {
                const float chCutScale = (c == 1) ? 1.032f : 0.984f;
                const float dynCutHz = juce::jlimit (3500.0f, 12000.0f, (11500.0f * chCutScale) / (1.0f + 1.85f * tapeFluxEnv[c]));
                cachedTapeDynC[c] = juce::jlimit (0.05f, 0.96f,
                                                  static_cast<float> (1.0 - std::exp (-juce::MathConstants<double>::twoPi
                                                                                      * static_cast<double> (dynCutHz) / sampleRate)));
            }
            const float dynC = cachedTapeDynC[c];
            const float sat = dacAdaaTanh[c].process (s * 1.12f);
            tapeBumpState[c] += cachedTapeBumpCoeff * (sat - tapeBumpState[c]);
            const float bumped = sat + 0.14f * tapeBumpState[c];
            clockLpState[c]  += dynC * (bumped - clockLpState[c]);
            clockLpState2[c] += dynC * (clockLpState[c] - clockLpState2[c]);
            return Layer4Safety::sanitizeSample (clockLpState2[c]);
        }
        case 2: // BBD: ADAA1 bucket headroom + delay-time-coupled 4-pole (24 dB/oct) Butterworth reconstruction filter
        {
            const float sat = dacAdaaTanh[c].process (s * 1.18f);
            const float y1  = bbdRecon1.processSample (ch, sat);
            const float y2  = bbdRecon2.processSample (ch, y1);
            return Layer4Safety::sanitizeSample (y2);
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
            admIntegrator[c] = integ * admLeakCoeff;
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
        case 8: // PT2399 Lo-Fi CMOS Echo (ADAA1 gritty saturation + dark 2.9 kHz noise + analog R/L trim)
        {
            const float sat = dacAdaaTanh[c].process (s * ((c == 1) ? 1.50f : 1.46f)) + 0.0022f * nextWhiteNoise();
            constexpr float kPtLevels = 320.0f;
            const float q = std::round (sat * kPtLevels) / kPtLevels;
            const float ptC = juce::jlimit (0.02f, 0.95f, dacPtCoeff * ((c == 1) ? 1.035f : 0.975f));
            clockLpState[c] += ptC * (q - clockLpState[c]);
            return Layer4Safety::sanitizeSample (clockLpState[c] * 1.05f);
        }
        case 9: // Tel-Ray / Oil Can (warm resonant bandpass + ADAA1 charge saturation + stereo cavity tolerance)
        {
            const float hpC = juce::jlimit (0.005f, 0.90f, dacOilHpCoeff * ((c == 1) ? 0.965f : 1.025f));
            const float lpC = juce::jlimit (0.02f,  0.95f, dacOilLpCoeff * ((c == 1) ? 1.032f : 0.978f));
            oilCanHp[c] += hpC * (s - oilCanHp[c]);
            const float hpOut = s - oilCanHp[c];
            const float driven = dacAdaaTanh[c].process ((hpOut - 0.18f * oilCanBp[c]) * 1.24f);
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
                              const LoopMemoryConfig& loopMem,
                              bool hqOversample,
                              float effBaseTimeMs)
{
    if (totalSize <= 0 || numSamples <= 0)
        return;

    blockStartPos = writePos;
    blockValidBefore = validHistorySamples;
    float* dL = dryBuffer.getWritePointer (0);
    float* dR = dryBuffer.getWritePointer (1);
    float* fL = fbBuffer.getWritePointer (0);
    float* fR = fbBuffer.getWritePointer (1);

    if (! looperPostFx)
    {
        wasFrozenPost = false;
        postHistoryValidSamples = 0;
        postHistoryWritePos = 0;
        postFreezeUnreadPrefix = 0;
        postFreezeZeroCursor = 0;
    }

    const bool preFreezeActive = freezeEnabled && ! looperPostFx;
    auto readDryFbAt = [dL, dR, fL, fR, this] (int offsetFromAnchor, int validAtCap) noexcept -> std::pair<float, float>
    {
        const int ageFromWrite = freezeLoopLen - offsetFromAnchor;
        if (ageFromWrite > validAtCap)
            return { 0.0f, 0.0f };
        int srcIdx = preFreezeStartPos + offsetFromAnchor;
        while (srcIdx < 0) srcIdx += totalSize;
        while (srcIdx >= totalSize) srcIdx -= totalSize;
        const float vL = Layer4Safety::sanitizeSample (dL[srcIdx] + fL[srcIdx]);
        const float vR = Layer4Safety::sanitizeSample (dR[srcIdx] + fR[srcIdx]);
        return { std::abs (vL) > 0.95f ? fastTanh (vL) : vL,
                 std::abs (vR) > 0.95f ? fastTanh (vR) : vR };
    };

    auto* freezeBufPtr = preFreezeActive ? freezeLoopBuf.getAudioThread() : freezeLoopBuf.peekAudioThread();
    const bool hasFreezeBuf = (freezeBufPtr != nullptr && freezeBufPtr->getNumSamples() >= totalSize);

    if (preFreezeActive && ! wasFrozen && hasFreezeBuf)
    {
        freezeLoopLen = juce::jlimit (64, totalSize - 8, juce::roundToInt (freezeLoopSamples));
        int anchor = writePos - freezeLoopLen;
        while (anchor < 0) anchor += totalSize;
        preFreezeStartPos = anchor;
        preFreezeCopiedCount = 0;
        preFreezeValidAtCapture = validHistorySamples;
        preFreezeSeamLen = juce::jmin (24, freezeLoopLen / 6);

        // Precompute the 24-sample loop-end seam crossfade immediately (O(24) work, zero spike)
        for (int k = 0; k < preFreezeSeamLen; ++k)
        {
            const int tailOff = freezeLoopLen - preFreezeSeamLen + k;
            const auto [tL, tR] = readDryFbAt (tailOff, preFreezeValidAtCapture);
            const auto [pL, pR] = readDryFbAt (k - preFreezeSeamLen, preFreezeValidAtCapture);
            const float a = static_cast<float> (k) / static_cast<float> (juce::jmax (1, preFreezeSeamLen));
            preFreezeTailSeamL[static_cast<size_t> (k)] = tL * (1.0f - a) + pL * a;
            preFreezeTailSeamR[static_cast<size_t> (k)] = tR * (1.0f - a) + pR * a;
        }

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
        preFreezeCopiedCount = 0;
        if (! freezeEnabled)
        {
            shCapturing = false;
            shCapturePos = 0;
            shCooldownSamples = 0;
            shWasAbove = false;
        }
    }

    float* flL = hasFreezeBuf ? freezeBufPtr->getWritePointer (0) : nullptr;
    float* flR = hasFreezeBuf ? freezeBufPtr->getWritePointer (1) : nullptr;

    // Incremental bounded copy (4x audio rate) moves freeze history into freezeLoopBuf before writePos wraps,
    // avoiding a multi-MB synchronous stall on the first frozen chunk while keeping random access exact.
    if (preFreezeActive && flL != nullptr && flR != nullptr && ! shCapturing && preFreezeCopiedCount < freezeLoopLen)
    {
        const int batch = juce::jmin (freezeLoopLen - preFreezeCopiedCount, juce::jmax (numSamples * 4, 512));
        for (int k = 0; k < batch; ++k)
        {
            const int dstIdx = preFreezeCopiedCount + k;
            const auto [vL, vR] = readDryFbAt (dstIdx, preFreezeValidAtCapture);
            flL[dstIdx] = vL;
            flR[dstIdx] = vR;
        }
        preFreezeCopiedCount += batch;
        if (preFreezeCopiedCount >= freezeLoopLen)
        {
            for (int k = 0; k < preFreezeSeamLen; ++k)
            {
                const int tailIdx = freezeLoopLen - preFreezeSeamLen + k;
                flL[tailIdx] = preFreezeTailSeamL[static_cast<size_t> (k)];
                flR[tailIdx] = preFreezeTailSeamR[static_cast<size_t> (k)];
            }
        }
    }

    const double midiRatio = juce::jlimit (0.125, 8.0, static_cast<double> (std::isfinite (loopMem.midiPitchRatio) ? loopMem.midiPitchRatio : 1.0f));
    const double baseLoopStep = (loopHalfSpeed ? 0.5 : 1.0) * (loopReverse ? -1.0 : 1.0) * midiRatio;
    const int safeJumpMode = juce::jlimit (0, 3, loopMem.bufJumpMode);
    const double jumpInc = juce::jlimit (0.25, 16.0, static_cast<double> (loopMem.bufJumpRate)) / sampleRate;
    const float safeJumpProb = juce::jlimit (0.0f, 1.0f, loopMem.bufJumpProb);
    const int trimStartSamp = juce::jlimit (0, juce::jmax (0, freezeLoopLen - 64),
                                            static_cast<int> (std::round (juce::jlimit (0.0f, 300.0f, loopMem.loopStartTrimMs) * 0.001 * sampleRate)));
    const int trimEndInward = juce::jlimit (0, juce::jmax (0, freezeLoopLen - trimStartSamp - 64),
                                            static_cast<int> (std::round (juce::jlimit (0.0f, 300.0f, loopMem.loopEndTrimMs) * 0.001 * sampleRate)));
    const bool isLoopTrimmed = (trimStartSamp > 0 || trimEndInward > 0);
    const int effLoopStart = trimStartSamp;
    const int effLoopLen = juce::jmax (64, freezeLoopLen - trimStartSamp - trimEndInward);
    const int editHalfSamp = juce::jmin (effLoopLen / 2, juce::jmax (32, static_cast<int> (std::round (0.150 * sampleRate))));
    const int editSpanSamp = juce::jmax (64, editHalfSamp * 2);
    const float safeDropouts = juce::jlimit (0.0f, 1.0f, degrade.tapeDropouts);
    const float safeDust = juce::jlimit (0.0f, 1.0f, degrade.tapeDust);
    const float dropDecay = cachedDropDecay;
    const float dustDecay = cachedDustDecay;

    const float safeSend = Layer4Safety::sanitizeSample (inputSendGain);
    const float safeAge = juce::jlimit (0.0f, 1.0f, tapeAge);
    const float safeNoise = juce::jlimit (0.0f, 1.0f, driveNoise);
    const float safeMash = juce::jlimit (0.0f, 1.0f, mashAmount);
    const float safeShThresh = juce::jlimit (0.015f, 0.9f, shThreshold);
    const float driveGain = (preampDrive > 0.001f) ? std::pow (10.0f, (preampDrive * 16.0f) / 20.0f) : 1.0f;
    const float invSqrtDrive = (driveGain > 1.005f) ? (1.0f / std::sqrt (driveGain)) : 1.0f;
    const bool preampActive = (preampModel > 0 || driveGain > 1.005f);
    if (preampModel != lastPreampModel)
    {
        for (size_t c = 0; c < 2; ++c)
        {
            preampAdaaTanh[c].reset();
            preampAdaaDmm[c].reset();
            preampAdaaTube[c].reset();
        }
        lastPreampModel = preampModel;
    }
    if (dacModel != lastDacModel)
    {
        for (size_t c = 0; c < 2; ++c)
            dacAdaaTanh[c].reset();
        bbdRecon1.reset();
        bbdRecon2.reset();
        clockLpState = { 0.0f, 0.0f };
        clockLpState2 = { 0.0f, 0.0f };
        tapeFluxEnv = { 0.0f, 0.0f };
        tapeBumpState = { 0.0f, 0.0f };
        cachedBbdCutHz = -1.0f;
        lastDacModel = dacModel;
    }
    if (dacModel == 2)
    {
        // Time-coupled 4-pole (24 dB/oct) Butterworth BBD reconstruction filter:
        // shorter slapback = brighter (~6.8 kHz), 300ms = warm (~3.2 kHz), 600ms+ = dark (~1.75 kHz).
        const float delaySec = juce::jlimit (0.04f, 2.0f, effBaseTimeMs * 0.001f);
        const float targetBbdCut = juce::jlimit (1750.0f, juce::jmin (6800.0f, static_cast<float> (sampleRate * 0.42)),
                                                 950.0f / delaySec);
        if (std::abs (targetBbdCut - cachedBbdCutHz) > 8.0f)
        {
            bbdRecon1.setLowpass (sampleRate, targetBbdCut, 0.5411961f);
            bbdRecon2.setLowpass (sampleRate, targetBbdCut, 1.3065630f);
            cachedBbdCutHz = targetBbdCut;
        }
    }
    const bool useHqPreamp = hqOversample && preampActive && (numSamples <= preampOsBuf.getNumSamples());
    if (useHqPreamp != lastHqPreampActive)
    {
        preampOversampler.reset();
        lastHqPreampActive = useHqPreamp;
    }
    const float hqSwellRiseC = (useHqPreamp && inputSwell > 0.001f)
                                   ? static_cast<float> (1.0 - std::exp (-1.0 / ((0.035 + static_cast<double> (juce::jlimit (0.0f, 1.0f, inputSwell)) * 0.62) * sampleRate)))
                                   : 1.0f;
    if (useHqPreamp)
    {
        float* osL = preampOsBuf.getWritePointer (0);
        float* osR = preampOsBuf.getWritePointer (1);
        for (int i = 0; i < numSamples; ++i)
        {
            float xL = Layer4Safety::sanitizeSample (dryL[i]) * safeSend;
            float xR = Layer4Safety::sanitizeSample (dryR[i]) * safeSend;
            if (inputSwell > 0.001f)
            {
                const float peak = juce::jmax (std::abs (xL), std::abs (xR));
                swellFastEnv = (peak > swellFastEnv) ? (cachedFastAtt * swellFastEnv + (1.0f - cachedFastAtt) * peak)
                                                     : (cachedFastRel * swellFastEnv + (1.0f - cachedFastRel) * peak);
                if (peak > swellSlowEnv * 2.4f + 0.015f)
                    swellGain *= 0.65f; // Smooth ~3 ms duck instead of 1-sample click to 0.0f
                swellSlowEnv = cachedSwellSlowDecay * swellSlowEnv + (1.0f - cachedSwellSlowDecay) * peak;
                swellGain += hqSwellRiseC * (1.0f - swellGain);
                const float effSwell = (1.0f - inputSwell) + inputSwell * swellGain;
                xL *= effSwell;
                xR *= effSwell;
            }
            if (companderOn)
            {
                const float pk = juce::jmax (std::abs (xL), std::abs (xR));
                companderInEnv = (pk > companderInEnv) ? (cachedCompAtt * companderInEnv + (1.0f - cachedCompAtt) * pk)
                                                       : (cachedCompRel * companderInEnv + (1.0f - cachedCompRel) * pk);
                const float cGain = juce::jlimit (0.35f, 2.4f, 1.0f / std::sqrt (juce::jmax (0.04f, companderInEnv * 3.2f)));
                xL *= cGain;
                xR *= cGain;
            }
            osL[i] = xL;
            osR[i] = xR;
        }
        juce::dsp::AudioBlock<float> osBase (preampOsBuf.getArrayOfWritePointers(), 2, static_cast<size_t> (numSamples));
        auto upBlock = preampOversampler.processSamplesUp (osBase);
        const int upN = static_cast<int> (upBlock.getNumSamples());
        float* upL = upBlock.getChannelPointer (0);
        float* upR = upBlock.getChannelPointer (1);
        for (int k = 0; k < upN; ++k)
        {
            upL[k] = shapePreampSample (upL[k], 0, preampModel, driveGain, invSqrtDrive);
            upR[k] = shapePreampSample (upR[k], 1, preampModel, driveGain, invSqrtDrive);
        }
        preampOversampler.processSamplesDown (osBase);
    }
    const int safeClockMultIdx = juce::jlimit (0, 3, clockMultIdx);
    const int decimFactor = (safeClockMultIdx == 1) ? 2 : ((safeClockMultIdx == 2) ? 4 : ((safeClockMultIdx == 3) ? 8 : 1));
    const float aaCoeff = cachedAaLpCoeff[static_cast<size_t> (safeClockMultIdx)];

    // Era Voicing filter coefficients: Past (warm 3.2 kHz rolloff + 280 Hz body) vs Future (900 Hz clarity tilt)
    const float eraWarmCoeff = cachedEraWarmCoeff;
    const float eraSubCoeff  = cachedEraSubCoeff;
    const float eraTiltCoeff = cachedEraTiltCoeff;

    // Tape Age / Crinkle & Drive Noise coefficients
    const float ageLpCoeff = (safeAge > 0.001f)
                                 ? static_cast<float> (1.0 - std::exp (-juce::MathConstants<double>::twoPi
                                                                       * (14500.0 * std::pow (3100.0 / 14500.0, static_cast<double> (safeAge))) / sampleRate))
                                 : 1.0f;
    const float ageBumpCoeff = cachedAgeBumpCoeff;
    const float crinkleLpCoeff = cachedCrinkleLpCoeff;
    const float crinkleDropDecay = cachedCrinkleDropDecay;
    const float hissLpCoeff = cachedHissLpCoeff;
    const float hissHpCoeff = cachedHissHpCoeff;
    const float hissGain = safeNoise * safeNoise * 0.028f;

    // Vintage Compander input 2:1 compressor coefficients (NE570 style)
    const float compAtt = cachedCompAtt;
    const float compRel = cachedCompRel;

    // Envelope constants for Input Auto-Swell
    const float fastAtt = cachedFastAtt;
    const float fastRel = cachedFastRel;
    const float swellRiseCoeff = (inputSwell > 0.001f)
                                     ? static_cast<float> (1.0 - std::exp (-1.0 / ((0.035 + static_cast<double> (juce::jlimit (0.0f, 1.0f, inputSwell)) * 0.62) * sampleRate)))
                                     : 1.0f;

    // Momentary Rubberneck (tunable slew, 0.5x octave-up) + MASH + Zone C VCO clock sweep (x0.25..x1.25)
    const float mashScale = 1.0f - 0.12f * safeMash;
    const float safeVco = juce::jlimit (0.25f, 1.25f, std::isfinite (clockMod.vcoFactor) ? clockMod.vcoFactor : 1.0f);
    const float targetScale = (momentaryRubber ? 0.5f : 1.0f) * mashScale * safeVco;
    const double rubSec = juce::jlimit (0.020, 0.800, static_cast<double> (rubberSlewMs) * 0.001);
    const float curPerfScale = currentPerfTimeScale.load (std::memory_order_relaxed);
    if (std::abs (targetScale - curPerfScale) > 1.0e-5f)
    {
        const float scaleSlew = static_cast<float> (1.0 - std::exp (-static_cast<double> (numSamples) / (rubSec * sampleRate)));
        currentPerfTimeScale.store (curPerfScale + scaleSlew * (targetScale - curPerfScale), std::memory_order_relaxed);
    }

    const float targetBrakeSpeed = momentaryBrake ? 0.0f : 1.0f;
    const float brakeSlew = cachedBrakeSlew;
    const float swellSlowDecay = cachedSwellSlowDecay;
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
    const bool extModActive = (extWave > 0 && extDepth > 0.0005f);
    const double extGlideSec = juce::jlimit (0.001, 0.400, static_cast<double> (clockMod.glideMs) * 0.001);
    const float extGlideCoeff = extModActive ? static_cast<float> (1.0 - std::exp (-1.0 / (extGlideSec * sampleRate))) : 1.0f;
    const float overModMult = kOverModMults[static_cast<size_t> (juce::jlimit (0, 4, clockMod.overModIdx))];
    const float safeSelfFm = juce::jlimit (0.0f, 1.0f, clockMod.selfFmAmt);
    const double stereoPhaseRad = juce::jlimit (0.0, juce::MathConstants<double>::pi,
                                                static_cast<double> (clockMod.stereoPhaseDeg) * (juce::MathConstants<double>::pi / 180.0));
    const double stereoPhaseCycles = stereoPhaseRad / twoPi;
    const bool hasStereoModPhase = stereoPhaseRad > 1.0e-4;
    const float cosStereo = hasStereoModPhase ? static_cast<float> (std::cos (stereoPhaseRad)) : 1.0f;
    const float sinStereo = hasStereoModPhase ? static_cast<float> (std::sin (stereoPhaseRad)) : 0.0f;
    const float maxSafeModLag = maxDelaySamp * 0.48f;
    const float extMaxSamples = juce::jmin (maxSafeModLag * 0.65f,
                                            extDepth * overModMult * static_cast<float> (sampleRate * 0.0045));
    const float selfFmMaxSamples = juce::jmin (maxSafeModLag * 0.35f,
                                               safeSelfFm * (1.0f + 0.18f * (overModMult - 1.0f)) * static_cast<float> (sampleRate * 0.0065));
    const double lorenzDt = juce::jlimit (1.0e-5, 0.0075, (extRate * 1.55) / sampleRate);
    const float rwStep = (extWave == 2 && extModActive) ? (static_cast<float> (std::sqrt (extRate / sampleRate)) * 0.55f) : 0.0f;
    const float rwLeak = (extWave == 2 && extModActive) ? static_cast<float> (std::exp (-extRate * 0.25 / sampleRate)) : 1.0f;

    // Zone C (#7) envelope tape-eating warp, lo-fi degrade, VHS scrape, burned oxide, rev trem, splice clicks & FSR drop
    const float safeEnvWarp = juce::jlimit (0.0f, 1.0f, degrade.envWarpAmt);
    const float safeEnvThresh = juce::jlimit (0.02f, 0.90f, degrade.envWarpThresh);
    const float envWarpAtt = cachedEnvWarpAtt;
    const float envWarpRel = cachedEnvWarpRel;
    const float envWarpMaxSamp = juce::jmin (maxSafeModLag * 0.40f,
                                             safeEnvWarp * (degrade.envWarpRunaway ? 1.85f : 1.0f) * static_cast<float> (sampleRate * 0.026));
    const float safeDegrade = juce::jlimit (0.0f, 1.0f, degrade.degradeAmt);
    const float degradeRatio = 1.0f + safeDegrade * safeDegrade * 27.0f; // 1x..28x ZOH downsampling
    const float safeBits = juce::jlimit (4.0f, 24.0f, degrade.bitCrushBits);
    const bool doBitCrush = safeBits < 23.5f;
    const float bitLevels = doBitCrush ? std::pow (2.0f, safeBits - 1.0f) : 0.0f;
    const float safeVhs = juce::jlimit (0.0f, 1.0f, degrade.vhsScrape);
    const float vhsHpCoeff = (safeVhs > 0.0005f)
                                 ? static_cast<float> (1.0 - std::exp (-twoPi * (28.0 + static_cast<double> (safeVhs * safeVhs) * 490.0) / sampleRate))
                                 : 0.0f;
    const float vhsLpCoeff = (safeVhs > 0.0005f)
                                 ? static_cast<float> (1.0 - std::exp (-twoPi * (18000.0 * std::pow (1900.0 / 18000.0, static_cast<double> (safeVhs))) / sampleRate))
                                 : 1.0f;
    const float safeBurn = juce::jlimit (0.0f, 1.0f, degrade.burnTape);
    const float burnRel = cachedBurnRel;
    const float burnDropDec = cachedBurnDropDec;
    const float safeRevTrem = juce::jlimit (0.0f, 1.0f, degrade.revTremAmt);
    const double revTremInc = (1.6 + static_cast<double> (extRate) * 0.45) / sampleRate;
    const float revTremClickDec = cachedRevTremClickDec;
    const float safeSplice = juce::jlimit (0.0f, 1.0f, degrade.spliceClick);
    const double splicePeriod = juce::jmax (256.0, static_cast<double> (degrade.loopPeriodSamples));
    const float spliceDec = cachedSpliceDec;
    const float fsrSlew = cachedFsrSlew;
    float blockPeakWarp = 0.0f;
    bool anyLiveJumpThisBlock = false;
    const int mask = totalMask;
    float* sumPtr = sumRing.data();

    // Clean fast path: skip all 25+ modulation/degrade/freeze checks when none are active
    const bool isCleanFastPath = ! preFreezeActive && ! freezeEnabled && ! extModActive
                              && ! preampActive && ! useHqPreamp
                              && inputSwell <= 0.001f && ! companderOn
                              && safeNoise <= 0.0005f && decimFactor <= 1 && dacModel == 0
                              && safeAge <= 0.001f && eraMode == 0
                              && safeDegrade <= 0.001f && ! doBitCrush && safeVhs <= 0.0005f
                              && safeBurn <= 0.0005f && safeRevTrem <= 0.0005f && safeSplice <= 0.0005f
                              && safeDropouts <= 0.001f && safeDust <= 0.001f
                              && safeEnvWarp <= 0.0005f && safeSelfFm <= 0.0005f
                              && safeJumpMode == 0 && liveJumpNewLag <= 0.5f && liveJumpFadePos >= liveJumpFadeLen
                              && modDepthSamples <= 0.0f && targetBrakeSpeed >= 0.999f
                              && brakeSpeed >= 0.999f && brakeFreezeLag <= 0.0f
                              && ! degrade.fsrClockDrop && fsrSpeed >= 0.998f && fsrLag <= 0.0f
                              && std::abs (modGlideState) < 1.0e-5f && std::abs (modGlideStateR) < 1.0e-5f
                              && std::abs (envWarpLag) < 1.0e-5f;

    if (isCleanFastPath)
    {
        int pos = writePos;
        if (stereoMode == 1)
        {
            const float ppSend = safeSend * 0.70710678f;
            for (int i = 0; i < numSamples; ++i)
            {
                const float sL = (Layer4Safety::sanitizeSample (dryL[i]) + Layer4Safety::sanitizeSample (dryR[i])) * ppSend;
                dL[pos] = sL;
                dR[pos] = 0.0f;
                fL[pos] = 0.0f;
                fR[pos] = 0.0f;
                sumPtr[static_cast<size_t> (pos) * 2u]      = sL;
                sumPtr[static_cast<size_t> (pos) * 2u + 1u] = 0.0f;
                pos = (pos + 1) & mask;
            }
        }
        else
        {
            for (int i = 0; i < numSamples; ++i)
            {
                const float sL = Layer4Safety::sanitizeSample (dryL[i]) * safeSend;
                const float sR = Layer4Safety::sanitizeSample (dryR[i]) * safeSend;
                dL[pos] = sL;
                dR[pos] = sR;
                fL[pos] = 0.0f;
                fR[pos] = 0.0f;
                sumPtr[static_cast<size_t> (pos) * 2u]      = sL;
                sumPtr[static_cast<size_t> (pos) * 2u + 1u] = sR;
                pos = (pos + 1) & mask;
            }
        }
        writePos = pos;
        validHistorySamples = juce::jmin (totalSize, validHistorySamples + numSamples);
        blockHasLiveJump = false;
        blockHasModLag = false;
        currentWowSamples = 0.0f;
        envWarpLevel.store (0.0f, std::memory_order_relaxed);
        return;
    }

    // Quadrature oscillators for wow & flutter (skipped completely when modDepthSamples == 0)
    const bool needWowFlut = (modDepthSamples > 0.0f);
    float wowSin = needWowFlut ? static_cast<float> (std::sin (wowPhase)) : 0.0f;
    float wowCos = needWowFlut ? static_cast<float> (std::cos (wowPhase)) : 1.0f;
    const float wowIncS = needWowFlut ? static_cast<float> (std::sin (wowInc)) : 0.0f;
    const float wowIncC = needWowFlut ? static_cast<float> (std::cos (wowInc)) : 1.0f;
    float flutSin = needWowFlut ? static_cast<float> (std::sin (flutterPhase)) : 0.0f;
    float flutCos = needWowFlut ? static_cast<float> (std::cos (flutterPhase)) : 1.0f;
    const float flutIncS = needWowFlut ? static_cast<float> (std::sin (flutInc)) : 0.0f;
    const float flutIncC = needWowFlut ? static_cast<float> (std::cos (flutInc)) : 1.0f;
    if (needWowFlut)
    {
        wowPhase += wowInc * static_cast<double> (numSamples);
        wowPhase -= std::floor (wowPhase / twoPi) * twoPi;
        flutterPhase += flutInc * static_cast<double> (numSamples);
        flutterPhase -= std::floor (flutterPhase / twoPi) * twoPi;
    }

    bool anyModLagThisBlock = false;
    int pos = writePos;
    for (int i = 0; i < numSamples; ++i)
    {
        if (needWowFlut)
        {
            const float nWowS = wowSin * wowIncC + wowCos * wowIncS;
            const float nWowC = wowCos * wowIncC - wowSin * wowIncS;
            wowSin = nWowS; wowCos = nWowC;
            const float nFlutS = flutSin * flutIncC + flutCos * flutIncS;
            const float nFlutC = flutCos * flutIncC - flutSin * flutIncS;
            flutSin = nFlutS; flutCos = nFlutC;
        }

        float crinkleLag = 0.0f;
        float crinkleGain = 1.0f;
        if (safeAge > 0.001f)
        {
            const float nVal = nextWhiteNoise();
            if (std::abs (nVal) > (1.0f - (0.0035f + 0.008f * safeAge) * srRateScale))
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
        if (extModActive)
        {
            const double prevA = extLfoPhaseA;
            float periodicValL = 0.0f;
            float periodicValR = 0.0f;

            switch (extWave)
            {
                case 1: // Morphing Triangle -> Sine -> Square (EQD Space Spiral / T-120, phase-aligned)
                {
                    extLfoPhaseA += extRate / sampleRate;
                    if (extLfoPhaseA >= 1.0) extLfoPhaseA -= std::floor (extLfoPhaseA);
                    const float triL = static_cast<float> (1.0 - 4.0 * std::abs (extLfoPhaseA - 0.5));
                    const float sqL  = (extLfoPhaseA >= 0.25 && extLfoPhaseA < 0.75) ? 1.0f : -1.0f;
                    periodicValL = triL * (1.0f - extShape) + sqL * extShape;
                    if (hasStereoModPhase)
                    {
                        double phR = extLfoPhaseA + stereoPhaseCycles;
                        if (phR >= 1.0) phR -= 1.0;
                        const float triR = static_cast<float> (1.0 - 4.0 * std::abs (phR - 0.5));
                        const float sqR  = (phR >= 0.25 && phR < 0.75) ? 1.0f : -1.0f;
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
                    const double sinB = Adaa1SinFold::fastSin (twoPi * extLfoPhaseB);
                    const double sinA = Adaa1SinFold::fastSin (twoPi * extLfoPhaseA);
                    const double fmIdx = 0.35 + static_cast<double> (extShape) * 2.2;
                    extLfoPhaseA += std::max (0.02, extRate * (1.0 + fmIdx * sinB)) / sampleRate;
                    extLfoPhaseB += std::max (0.02, extRate * 0.618 * (1.0 + fmIdx * 0.8 * sinA)) / sampleRate;
                    if (extLfoPhaseA >= 1.0) extLfoPhaseA -= std::floor (extLfoPhaseA);
                    if (extLfoPhaseB >= 1.0) extLfoPhaseB -= std::floor (extLfoPhaseB);
                    periodicValL = static_cast<float> (0.72 * Adaa1SinFold::fastSin (twoPi * extLfoPhaseA) + 0.28 * sinB);
                    if (hasStereoModPhase)
                    {
                        periodicValR = static_cast<float> (0.72 * Adaa1SinFold::fastSin (twoPi * (extLfoPhaseA + stereoPhaseCycles))
                                                         + 0.28 * Adaa1SinFold::fastSin (twoPi * (extLfoPhaseB + stereoPhaseCycles)));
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
                    extLfoPhaseA += (extRate * (1.0 + visc * Adaa1SinFold::fastSin (w))) / sampleRate;
                    if (extLfoPhaseA >= 1.0) extLfoPhaseA -= std::floor (extLfoPhaseA);
                    const double lopeL = Adaa1SinFold::fastSin (twoPi * extLfoPhaseA)
                                       + 0.28 * Adaa1SinFold::fastSin (2.0 * twoPi * extLfoPhaseA + 0.7);
                    periodicValL = juce::jlimit (-1.0f, 1.0f, static_cast<float> (lopeL * 0.78));
                    const float tremAmt = (0.14f + 0.22f * extShape) * extDepth;
                    oilCanAmpGainL = 1.0f - tremAmt * (0.5f - 0.5f * periodicValL);
                    if (hasStereoModPhase)
                    {
                        const double phR = extLfoPhaseA + stereoPhaseCycles;
                        const double lopeR = Adaa1SinFold::fastSin (twoPi * phR)
                                           + 0.28 * Adaa1SinFold::fastSin (2.0 * twoPi * phR + 0.7);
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

        // Audio-rate SOMA Lyra-8 Self-FM from circular feedback buffer (chunk-size invariant, muted during Pre-FX freeze)
        float selfFmLag = 0.0f;
        if (safeSelfFm > 0.0005f && ! preFreezeActive && (blockValidBefore + i) > kMaxInternalChunk)
        {
            int fbIdx = pos - kMaxInternalChunk;
            if (fbIdx < 0)
                fbIdx += totalSize;
            const float fbMono = 0.5f * (Layer4Safety::sanitizeSample (fL[fbIdx]) + Layer4Safety::sanitizeSample (fR[fbIdx]));
            selfFmLag = fastTanh (fbMono * 1.4f) * selfFmMaxSamples;
        }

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

        // Zone C (#7): Momentary FSR Pressure Clock Drop (stalls smoothly to 0x; slew-limited <= 1.75x catch-up)
        const float fsrTarget = degrade.fsrClockDrop ? 0.0f : 1.0f;
        fsrSpeed += fsrSlew * (fsrTarget - fsrSpeed);
        if (fsrSpeed < 0.998f)
            fsrLag = juce::jmin (maxSafeModLag * 0.45f, fsrLag + (1.0f - fsrSpeed));
        else if (fsrLag > 0.0f)
            fsrLag = juce::jmax (0.0f, fsrLag - juce::jmin (0.75f, fsrLag * 0.004f + 0.02f));

        currentWowSamples = (modDepthSamples > 0.0f)
                                ? (modDepthSamples * (0.78f * wowSin + 0.22f * flutSin) + crinkleLag)
                                : crinkleLag;

        brakeSpeed += brakeSlew * (targetBrakeSpeed - brakeSpeed);
        if (brakeSpeed < 0.999f)
            brakeFreezeLag = juce::jmin (maxDelaySamp * 0.45f, brakeFreezeLag + (1.0f - brakeSpeed));
        else if (brakeFreezeLag > 0.0f)
            brakeFreezeLag = juce::jmax (0.0f, brakeFreezeLag - juce::jmin (0.75f, brakeFreezeLag * 0.004f + 0.02f));

        const float sharedLag = currentWowSamples + selfFmLag + envWarpSamp + brakeFreezeLag + fsrLag;
        const float rawLagL = sharedLag + extLagL;
        const float rawLagR = sharedLag + extLagR;
        const float totalLagL = std::isfinite (rawLagL) ? juce::jlimit (-maxSafeModLag, maxSafeModLag, rawLagL) : 0.0f;
        const float totalLagR = std::isfinite (rawLagR) ? juce::jlimit (-maxSafeModLag, maxSafeModLag, rawLagR) : 0.0f;
        if (std::abs (totalLagL) > 1.0e-5f || std::abs (totalLagR) > 1.0e-5f)
            anyModLagThisBlock = true;
        if (static_cast<size_t> (i) < modLagPerSample.size())
            modLagPerSample[static_cast<size_t> (i)] = totalLagL;
        if (static_cast<size_t> (i) < modLagPerSampleR.size())
            modLagPerSampleR[static_cast<size_t> (i)] = totalLagR;

        // Zone C (#5): Non-frozen click-free Buffer Jumps via 8ms raised-cosine dual-read crossfade
        if (! freezeEnabled)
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
                const double u = static_cast<double> (liveJumpFadePos) / static_cast<double> (juce::jmax (1, liveJumpFadeLen));
                jMix = fastHannSq (u * 0.5);
                ++liveJumpFadePos;
            }
            if (jMix < 0.9995f || liveJumpNewLag > 0.5f)
                anyLiveJumpThisBlock = true;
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

        float sL = 0.0f;
        float sR = 0.0f;
        if (useHqPreamp)
        {
            sL = preampOsBuf.getSample (0, i) * oilCanAmpGainL;
            sR = preampOsBuf.getSample (1, i) * oilCanAmpGainR;
        }
        else
        {
            sL = rawInL * oilCanAmpGainL;
            sR = rawInR * oilCanAmpGainR;

            if (inputSwell > 0.001f)
            {
                const float peak = juce::jmax (std::abs (sL), std::abs (sR));
                swellFastEnv = (peak > swellFastEnv) ? (fastAtt * swellFastEnv + (1.0f - fastAtt) * peak)
                                                     : (fastRel * swellFastEnv + (1.0f - fastRel) * peak);
                if (peak > swellSlowEnv * 2.4f + 0.015f)
                    swellGain *= 0.65f; // Smooth ~3 ms duck instead of 1-sample click to 0.0f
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

            if (preampActive)
            {
                sL = shapePreampSample (sL, 0, preampModel, driveGain, invSqrtDrive);
                sR = shapePreampSample (sR, 1, preampModel, driveGain, invSqrtDrive);
            }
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
            aaLpState[0] += aaCoeff * (heldSample[0] - aaLpState[0]);
            aaLpState[1] += aaCoeff * (heldSample[1] - aaLpState[1]);
            sL = aaLpState[0];
            sR = aaLpState[1];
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
            const float agedL = fastTanh ((ageLpState[0] + bumpAmt * ageBumpState[0]) * (1.0f + 0.18f * safeAge)) * crinkleGain;
            const float agedR = fastTanh ((ageLpState[1] + bumpAmt * ageBumpState[1]) * (1.0f + 0.18f * safeAge)) * crinkleGain;
            sL = sL * (1.0f - safeAge) + agedL * safeAge;
            sR = sR * (1.0f - safeAge) + agedR * safeAge;
        }

        if (eraMode == 1) // Past: warm converter roll-off + low-mid body
        {
            eraLpWarm[0] += eraWarmCoeff * (sL - eraLpWarm[0]);
            eraLpWarm[1] += eraWarmCoeff * (sR - eraLpWarm[1]);
            eraLpSub[0]  += eraSubCoeff  * (sL - eraLpSub[0]);
            eraLpSub[1]  += eraSubCoeff  * (sR - eraLpSub[1]);
            sL = fastTanh (0.86f * eraLpWarm[0] + 0.34f * eraLpSub[0]);
            sR = fastTanh (0.86f * eraLpWarm[1] + 0.34f * eraLpSub[1]);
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
                degradeAccum = std::fmod (degradeAccum, degradeRatio);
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
            vhsLpState[0] += vhsLpCoeff * (fastTanh (hL * (1.0f + 0.35f * safeVhs)) - vhsLpState[0]);
            vhsLpState[1] += vhsLpCoeff * (fastTanh (hR * (1.0f + 0.35f * safeVhs)) - vhsLpState[1]);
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
            if (std::abs (rn) > (1.0f - (0.0025f + 0.011f * safeBurn) * srRateScale))
                burnDropEnv = juce::jmin (1.0f, burnDropEnv + 0.85f * safeBurn);
            burnDropEnv *= burnDropDec;
            const float crackle = (std::abs (rn) > (1.0f - (0.004f + 0.008f * safeBurn) * srRateScale)) ? (rn * 0.14f * safeBurn) : 0.0f;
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
                splicePhaseSamples = std::fmod (splicePhaseSamples, splicePeriod);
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
            if (std::abs (rn) > (1.0f - (0.0014f + 0.011f * safeDropouts * safeDropouts) * srRateScale))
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
            if (std::abs (rn) > (1.0f - (0.0032f + 0.012f * safeDust) * srRateScale))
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
            if (freezeMode != 3 && shCapturing)
            {
                shCapturing = false;
                const int captured = juce::jlimit (1, freezeLoopLen, shCapturePos);
                if (captured < 64)
                {
                    for (int k = captured; k < 64; ++k)
                    {
                        flL[k] = 0.0f;
                        flR[k] = 0.0f;
                    }
                    freezeLoopLen = 64;
                }
                else
                {
                    freezeLoopLen = captured;
                }
                preFreezeCopiedCount = freezeLoopLen;
                freezeWriteIdx = freezeWriteIdx % freezeLoopLen;
                freezeReadPhase = 0.0;
            }

            if (freezeMode == 3) // Note-Triggered Sample & Hold Freeze
            {
                const float trigPk = juce::jmax (std::abs (rawInL), std::abs (rawInR));
                if (shCooldownSamples > 0)
                    --shCooldownSamples;

                const bool isAbove = trigPk >= safeShThresh;
                if (isAbove && ! shWasAbove && shCooldownSamples <= 0 && ! shCapturing)
                {
                    freezeLoopLen = juce::jlimit (64, totalSize - 8, juce::roundToInt (freezeLoopSamples));
                    preFreezeCopiedCount = freezeLoopLen; // S&H writes flL/flR from scratch
                    shCapturing = true;
                    shCapturePos = 0;
                    freezeWriteIdx = 0;
                    shCooldownSamples = shDebounceLen;
                    freezeReadPhase = 0.0;
                    shCaptureCount.fetch_add (1, std::memory_order_relaxed);
                }
                shWasAbove = isAbove;

                if (shCapturing)
                {
                    const float capL = std::abs (sL) > 0.95f ? fastTanh (sL) : sL;
                    const float capR = std::abs (sR) > 0.95f ? fastTanh (sR) : sR;
                    flL[shCapturePos] = capL;
                    flR[shCapturePos] = capR;
                    dL[pos] = capL;
                    dR[pos] = capR;
                    fL[pos] = 0.0f;
                    fR[pos] = 0.0f;
                    sumPtr[static_cast<size_t> (pos) * 2u]      = capL;
                    sumPtr[static_cast<size_t> (pos) * 2u + 1u] = capR;

                    if (++shCapturePos >= freezeLoopLen)
                    {
                        // Smooth raised-cosine convergence of loop tail toward head sample fl[0] (SR-scaled ~4 ms seam)
                        const int seam = juce::jmin (juce::jmax (24, juce::roundToInt (sampleRate * 0.004)), freezeLoopLen / 6);
                        const float headL = flL[0];
                        const float headR = flR[0];
                        for (int k = 0; k < seam; ++k)
                        {
                            const float a = static_cast<float> (k + 1) / static_cast<float> (seam + 1);
                            const int tailIdx = freezeLoopLen - seam + k;
                            flL[tailIdx] = flL[tailIdx] * (1.0f - a) + headL * a;
                            flR[tailIdx] = flR[tailIdx] * (1.0f - a) + headR * a;
                        }
                        shCapturing = false;
                        freezeReadPhase = 0.0;
                    }

                    pos = (pos + 1) & mask;
                    continue;
                }
            }
            else if (freezeMode == 1) // Overdub (Sound-on-Sound)
            {
                if (freezeWriteIdx >= freezeLoopLen)
                    freezeWriteIdx %= freezeLoopLen;
                flL[freezeWriteIdx] = fastTanh (Layer4Safety::sanitizeSample (flL[freezeWriteIdx] * 0.9985f + sL));
                flR[freezeWriteIdx] = fastTanh (Layer4Safety::sanitizeSample (flR[freezeWriteIdx] * 0.9985f + sR));
            }
            else if (freezeMode == 2) // Replace (Punch-In)
            {
                if (freezeWriteIdx >= freezeLoopLen)
                    freezeWriteIdx %= freezeLoopLen;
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
            const int trimSeam = isLoopTrimmed ? juce::jmin (effLoopLen / 6, juce::jmax (16, static_cast<int> (std::round (0.006 * sampleRate)))) : 0;
            const bool copyDone = (preFreezeCopiedCount >= freezeLoopLen);
            auto readLoopSample = [&] (int idx) noexcept -> std::pair<float, float>
            {
                if (copyDone || idx < preFreezeCopiedCount)
                    return { flL[idx], flR[idx] };
                const int seamBase = freezeLoopLen - preFreezeSeamLen;
                if (idx >= seamBase)
                {
                    const auto si = static_cast<size_t> (idx - seamBase);
                    return { preFreezeTailSeamL[si], preFreezeTailSeamR[si] };
                }
                return readDryFbAt (idx, preFreezeValidAtCapture);
            };

            auto sampleTrimmedLoop = [&] (double posInTrim) noexcept -> std::pair<float, float>
            {
                const double eLen = static_cast<double> (effLoopLen);
                const double fLen = static_cast<double> (freezeLoopLen);
                double p = posInTrim - std::floor (posInTrim / eLen) * eLen;
                auto readRaw = [&] (double rawPos) noexcept -> std::pair<float, float>
                {
                    double bp = rawPos - std::floor (rawPos / fLen) * fLen;
                    const int i0 = juce::jlimit (0, freezeLoopLen - 1, static_cast<int> (bp));
                    const float f = static_cast<float> (bp - static_cast<double> (i0));
                    const int i1 = (i0 + 1 < freezeLoopLen) ? (i0 + 1) : 0;
                    const auto [aL, aR] = readLoopSample (i0);
                    const auto [bL, bR] = readLoopSample (i1);
                    return { aL * (1.0f - f) + bL * f, aR * (1.0f - f) + bR * f };
                };

                auto cur = readRaw (static_cast<double> (effLoopStart) + p);
                if (trimSeam > 1)
                {
                    const double seamStart = eLen - static_cast<double> (trimSeam);
                    if (p >= seamStart)
                    {
                        const double k = p - seamStart;
                        const double u = k / static_cast<double> (trimSeam);
                        const float w = fastHannSq (u * 0.5);
                        const double prePos = static_cast<double> (effLoopStart) - static_cast<double> (trimSeam) + k;
                        auto head = readRaw (prePos);
                        cur.first  = cur.first  * (1.0f - w) + head.first  * w;
                        cur.second = cur.second * (1.0f - w) + head.second * w;
                    }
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

            // Wow/flutter is already applied by Layer1Clock::readTapBlockStereo via modLagPerSample; don't double-apply here.
            auto [outL, outR] = sampleFreezeAt (freezeReadPhase);
            if (jumpFadePos < jumpFadeLen)
            {
                auto [oldL, oldR] = sampleFreezeAt (jumpFromPhase);
                const double u = static_cast<double> (jumpFadePos) / static_cast<double> (juce::jmax (1, jumpFadeLen));
                const float wNew = fastHannSq (u * 0.5);
                outL = oldL * (1.0f - wNew) + outL * wNew;
                outR = oldR * (1.0f - wNew) + outR * wNew;
                jumpFromPhase += effStep;
                ++jumpFadePos;
            }

            dL[pos] = outL;
            dR[pos] = outR;
            fL[pos] = 0.0f;
            fR[pos] = 0.0f;
            sumPtr[static_cast<size_t> (pos) * 2u]      = outL;
            sumPtr[static_cast<size_t> (pos) * 2u + 1u] = outR;

            freezeReadPhase += effStep;
            freezeReadPhase -= std::floor (freezeReadPhase / activeSpan) * activeSpan;

            pos = (pos + 1) & mask;
            continue;
        }

        dL[pos] = sL;
        dR[pos] = sR;
        fL[pos] = 0.0f;
        fR[pos] = 0.0f;
        sumPtr[static_cast<size_t> (pos) * 2u]      = sL;
        sumPtr[static_cast<size_t> (pos) * 2u + 1u] = sR;
        pos = (pos + 1) & mask;
    }

    writePos = pos;
    validHistorySamples = juce::jmin (totalSize, validHistorySamples + numSamples);
    blockHasLiveJump = anyLiveJumpThisBlock;
    blockHasModLag = anyModLagThisBlock;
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
    if (totalSize <= 16 || numSamples <= 0)
        return;

    auto* freezeBufPtr = freezeEnabled ? freezeLoopBuf.getAudioThread() : freezeLoopBuf.peekAudioThread();
    if (freezeBufPtr == nullptr || freezeBufPtr->getNumSamples() < totalSize)
        return;

    float* flL = freezeBufPtr->getWritePointer (0);
    float* flR = freezeBufPtr->getWritePointer (1);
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
        postHistoryValidSamples = juce::jmin (totalSize, postHistoryValidSamples + numSamples);
        wasFrozenPost = false;
        return;
    }

    if (! wasFrozenPost)
    {
        freezeLoopLen = juce::jlimit (64, totalSize - 8, juce::roundToInt (freezeLoopSamples));
        // Anchor logical index 0 at the start of the most recent wet history window without overwriting postHistoryWritePos
        freezeWriteIdx = 0;
        freezeReadPhase = 0.0;
        shCapturing = false;
        shCapturePos = 0;
        shCooldownSamples = 0;
        shWasAbove = false;

        int startIdx = postHistoryWritePos - freezeLoopLen;
        while (startIdx < 0) startIdx += totalSize;
        postLoopStartPos = startIdx;
        postLoopValidAtCapture = postHistoryValidSamples;
        postFreezeUnreadPrefix = juce::jmax (0, freezeLoopLen - postLoopValidAtCapture);
        postFreezeZeroCursor = 0;

        // Crossfade loop tail with pre-head history samples (so wrap to index 0 is seamless, zero jump)
        const int seam = juce::jmin (24, freezeLoopLen / 6);
        const bool hasPreHistory = (postHistoryValidSamples >= freezeLoopLen + seam);
        const float headFallbackL = (postFreezeUnreadPrefix > 0) ? 0.0f : flL[postLoopStartPos];
        const float headFallbackR = (postFreezeUnreadPrefix > 0) ? 0.0f : flR[postLoopStartPos];
        for (int k = 0; k < seam; ++k)
        {
            const int logicalTail = freezeLoopLen - seam + k;
            if (logicalTail < postFreezeUnreadPrefix)
                continue;
            const float a = static_cast<float> (k + 1) / static_cast<float> (seam + 1);
            const int tailIdx = (postLoopStartPos + logicalTail) % totalSize;
            int preIdx = postLoopStartPos - seam + k;
            if (preIdx < 0) preIdx += totalSize;
            const float targetL = hasPreHistory ? flL[preIdx] : headFallbackL;
            const float targetR = hasPreHistory ? flR[preIdx] : headFallbackR;
            flL[tailIdx] = flL[tailIdx] * (1.0f - a) + targetL * a;
            flR[tailIdx] = flR[tailIdx] * (1.0f - a) + targetR * a;
        }
        wasFrozenPost = true;
    }

    const int baseOff = postLoopStartPos;
    // Bounded incremental zeroing of unread prefix slots (O(block), avoids multi-MB audio-thread stalls)
    if (postFreezeZeroCursor < postFreezeUnreadPrefix)
    {
        const int budget = juce::jmin (postFreezeUnreadPrefix - postFreezeZeroCursor, juce::jmax (numSamples * 4, 256));
        int zIdx = baseOff + postFreezeZeroCursor;
        if (zIdx >= totalSize) zIdx -= totalSize;
        for (int k = 0; k < budget; ++k)
        {
            flL[zIdx] = 0.0f;
            flR[zIdx] = 0.0f;
            if (++zIdx >= totalSize) zIdx = 0;
        }
        postFreezeZeroCursor += budget;
        if (postFreezeZeroCursor >= postFreezeUnreadPrefix)
        {
            postFreezeUnreadPrefix = 0;
            postFreezeZeroCursor = 0;
        }
    }
    const double midiRatio = juce::jlimit (0.125, 8.0, static_cast<double> (std::isfinite (loopMem.midiPitchRatio) ? loopMem.midiPitchRatio : 1.0f));
    const double baseLoopStep = (loopHalfSpeed ? 0.5 : 1.0) * (loopReverse ? -1.0 : 1.0) * midiRatio;
    const int trimStartSamp = juce::jlimit (0, juce::jmax (0, freezeLoopLen - 64),
                                            static_cast<int> (std::round (juce::jlimit (0.0f, 300.0f, loopMem.loopStartTrimMs) * 0.001 * sampleRate)));
    const int trimEndInward = juce::jlimit (0, juce::jmax (0, freezeLoopLen - trimStartSamp - 64),
                                            static_cast<int> (std::round (juce::jlimit (0.0f, 300.0f, loopMem.loopEndTrimMs) * 0.001 * sampleRate)));
    const bool isLoopTrimmed = (trimStartSamp > 0 || trimEndInward > 0);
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

        if (freezeMode != 3 && shCapturing)
        {
            shCapturing = false;
            const int captured = juce::jlimit (1, freezeLoopLen, shCapturePos);
            if (captured < 64)
            {
                for (int k = captured; k < 64; ++k)
                {
                    const int zIdx = (baseOff + k) % totalSize;
                    flL[zIdx] = 0.0f;
                    flR[zIdx] = 0.0f;
                }
                freezeLoopLen = 64;
            }
            else
            {
                freezeLoopLen = captured;
            }
            postFreezeUnreadPrefix = 0;
            postFreezeZeroCursor = 0;
            freezeWriteIdx = freezeWriteIdx % freezeLoopLen;
            freezeReadPhase = 0.0;
        }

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
                freezeWriteIdx = 0;
                postFreezeUnreadPrefix = 0;
                postFreezeZeroCursor = 0;
                shCooldownSamples = shDebounceLen;
                freezeReadPhase = 0.0;
                shCaptureCount.fetch_add (1, std::memory_order_relaxed);
            }
            shWasAbove = isAbove;

            if (shCapturing)
            {
                const int pIdx = (baseOff + shCapturePos) % totalSize;
                flL[pIdx] = std::abs (inL) > 0.95f ? fastTanh (inL) : inL;
                flR[pIdx] = std::abs (inR) > 0.95f ? fastTanh (inR) : inR;
                wL[i] = flL[pIdx];
                wR[i] = flR[pIdx];
                if (++shCapturePos >= freezeLoopLen)
                {
                    const int seam = juce::jmin (24, freezeLoopLen / 6);
                    const float headL = flL[baseOff];
                    const float headR = flR[baseOff];
                    for (int k = 0; k < seam; ++k)
                    {
                        const float a = static_cast<float> (k + 1) / static_cast<float> (seam + 1);
                        const int tailIdx = (baseOff + freezeLoopLen - seam + k) % totalSize;
                        flL[tailIdx] = flL[tailIdx] * (1.0f - a) + headL * a;
                        flR[tailIdx] = flR[tailIdx] * (1.0f - a) + headR * a;
                    }
                    shCapturing = false;
                    freezeReadPhase = 0.0;
                }
                continue;
            }
        }
        else if (freezeMode == 1) // Overdub
        {
            if (freezeWriteIdx >= freezeLoopLen)
                freezeWriteIdx %= freezeLoopLen;
            const int wIdx = (baseOff + freezeWriteIdx) % totalSize;
            const bool slotUnread = (freezeWriteIdx >= postFreezeZeroCursor && freezeWriteIdx < postFreezeUnreadPrefix);
            const float prevL = slotUnread ? 0.0f : flL[wIdx];
            const float prevR = slotUnread ? 0.0f : flR[wIdx];
            flL[wIdx] = fastTanh (Layer4Safety::sanitizeSample (prevL * 0.9985f + inL));
            flR[wIdx] = fastTanh (Layer4Safety::sanitizeSample (prevR * 0.9985f + inR));
        }
        else if (freezeMode == 2) // Replace
        {
            if (freezeWriteIdx >= freezeLoopLen)
                freezeWriteIdx %= freezeLoopLen;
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
        const int trimSeam = isLoopTrimmed ? juce::jmin (effLoopLen / 6, juce::jmax (16, static_cast<int> (std::round (0.006 * sampleRate)))) : 0;
        auto samplePostTrimmed = [&] (double posInTrim) noexcept -> std::pair<float, float>
        {
            const double eLen = static_cast<double> (effLoopLen);
            const double fLen = static_cast<double> (freezeLoopLen);
            double p = posInTrim - std::floor (posInTrim / eLen) * eLen;
            auto readRaw = [&] (double rawPos) noexcept -> std::pair<float, float>
            {
                double bp = rawPos - std::floor (rawPos / fLen) * fLen;
                const int idx0 = juce::jlimit (0, freezeLoopLen - 1, static_cast<int> (bp));
                const float frac = static_cast<float> (bp - static_cast<double> (idx0));
                const int idx1 = (idx0 + 1 < freezeLoopLen) ? (idx0 + 1) : 0;
                int p0 = baseOff + idx0;
                if (p0 >= totalSize) p0 -= totalSize;
                int p1 = baseOff + idx1;
                if (p1 >= totalSize) p1 -= totalSize;
                const bool u0 = (idx0 >= postFreezeZeroCursor && idx0 < postFreezeUnreadPrefix);
                const bool u1 = (idx1 >= postFreezeZeroCursor && idx1 < postFreezeUnreadPrefix);
                const float s0L = u0 ? 0.0f : flL[p0];
                const float s0R = u0 ? 0.0f : flR[p0];
                const float s1L = u1 ? 0.0f : flL[p1];
                const float s1R = u1 ? 0.0f : flR[p1];
                return { s0L * (1.0f - frac) + s1L * frac, s0R * (1.0f - frac) + s1R * frac };
            };
            auto cur = readRaw (static_cast<double> (effLoopStart) + p);
            if (trimSeam > 1)
            {
                const double seamStart = eLen - static_cast<double> (trimSeam);
                if (p >= seamStart)
                {
                    const double k = p - seamStart;
                    const double u = k / static_cast<double> (trimSeam);
                    const float w = fastHannSq (u * 0.5);
                    auto head = readRaw (static_cast<double> (effLoopStart) - static_cast<double> (trimSeam) + k);
                    cur.first  = cur.first  * (1.0f - w) + head.first  * w;
                    cur.second = cur.second * (1.0f - w) + head.second * w;
                }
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
            const double u = static_cast<double> (jumpFadePos) / static_cast<double> (juce::jmax (1, jumpFadeLen));
            const float wNew = fastHannSq (u * 0.5);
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

    const float* dL = dryBuffer.getReadPointer (0);
    const float* dR = dryBuffer.getReadPointer (1);
    float* fL = fbBuffer.getWritePointer (0);
    float* fR = fbBuffer.getWritePointer (1);
    float* sumPtr = sumRing.data();
    const int mask = totalMask;

    int pos = blockStartPos;
    for (int i = 0; i < numSamples; ++i)
    {
        const float fl = fbL[i];
        const float fr = fbR[i];
        fL[pos] = fl;
        fR[pos] = fr;
        sumPtr[static_cast<size_t> (pos) * 2u]      = dL[pos] + fl;
        sumPtr[static_cast<size_t> (pos) * 2u + 1u] = dR[pos] + fr;
        pos = (pos + 1) & mask;
    }
}

float Layer1Clock::readLagrange (const float* buf, int totalSz, int writeIdx, float delaySamples, int validSamples) noexcept
{
    if (! std::isfinite (delaySamples) || totalSz <= 4)
        return 0.0f;

    const float safeDelay = juce::jlimit (0.0f, static_cast<float> (totalSz - 4), delaySamples);
    int dInt = static_cast<int> (safeDelay);
    float dFrac = safeDelay - static_cast<float> (dInt);

    if (dInt >= 1)
    {
        dFrac += 1.0f;
        dInt -= 1;
    }

    if (dInt >= validSamples)
        return 0.0f;

    int i0 = writeIdx - dInt;
    if (i0 < 0) i0 += totalSz;
    else if (i0 >= totalSz) i0 -= totalSz;
    const int i1 = (i0 == 0) ? (totalSz - 1) : (i0 - 1);
    const int i2 = (i1 == 0) ? (totalSz - 1) : (i1 - 1);
    const int i3 = (i2 == 0) ? (totalSz - 1) : (i2 - 1);

    float p0, p1, p2, p3;
    if (dInt + 3 < validSamples)
    {
        p0 = buf[i0];
        p1 = buf[i1];
        p2 = buf[i2];
        p3 = buf[i3];
    }
    else
    {
        p0 = buf[i0];
        p1 = (dInt + 1 < validSamples) ? buf[i1] : 0.0f;
        p2 = (dInt + 2 < validSamples) ? buf[i2] : 0.0f;
        p3 = (dInt + 3 < validSamples) ? buf[i3] : 0.0f;
    }

    const float d1 = dFrac - 1.0f;
    const float d2 = dFrac - 2.0f;
    const float d3 = dFrac - 3.0f;

    constexpr float kInv6 = 1.0f / 6.0f;
    const float c1 = -d1 * d2 * d3 * kInv6;
    const float c2 = d2 * d3 * 0.5f;
    const float c3 = -d1 * d3 * 0.5f;
    const float c4 = d1 * d2 * kInv6;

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
    const int validAtS = juce::jmin (totalSize, blockValidBefore + sampleIdxInBlock + 1);
    const float modLagL = (sampleIdxInBlock >= 0 && static_cast<size_t> (sampleIdxInBlock) < modLagPerSample.size())
                              ? modLagPerSample[static_cast<size_t> (sampleIdxInBlock)]
                              : currentWowSamples + brakeFreezeLag;
    const float modLagR = (sampleIdxInBlock >= 0 && static_cast<size_t> (sampleIdxInBlock) < modLagPerSampleR.size())
                              ? modLagPerSampleR[static_cast<size_t> (sampleIdxInBlock)]
                              : modLagL;
    const float maxDelaySamp = maxDelaySamples.load (std::memory_order_relaxed);
    const float minFbDelay = static_cast<float> (juce::jmax (kMaxInternalChunk, blockSamples) + 1);

    const float rawL = std::isfinite (delaySamplesL) ? (delaySamplesL + modLagL) : 0.0f;
    const float rawR = std::isfinite (delaySamplesR) ? (delaySamplesR + modLagR) : 0.0f;
    const float clampedL = juce::jlimit (0.0f, maxDelaySamp, rawL);
    const float clampedR = juce::jlimit (0.0f, maxDelaySamp, rawR);
    const float fbDelayL = juce::jlimit (minFbDelay, maxDelaySamp, clampedL);
    const float fbDelayR = juce::jlimit (minFbDelay, maxDelaySamp, clampedR);

    const float* dL = dryBuffer.getReadPointer (0);
    const float* dR = dryBuffer.getReadPointer (1);
    const float* fL = fbBuffer.getReadPointer (0);
    const float* fR = fbBuffer.getReadPointer (1);

    const bool hasLiveJump = blockHasLiveJump
                          && (sampleIdxInBlock >= 0 && static_cast<size_t> (sampleIdxInBlock) < liveJumpMixPerSample.size())
                          && (liveJumpMixPerSample[static_cast<size_t> (sampleIdxInBlock)] < 0.9995f
                              || liveJumpNewLagPerSample[static_cast<size_t> (sampleIdxInBlock)] > 0.5f);
    if (! hasLiveJump)
    {
        outL = readLagrange (dL, totalSize, w, clampedL, validAtS) + readLagrange (fL, totalSize, w, fbDelayL, validAtS);
        outR = readLagrange (dR, totalSize, w, clampedR, validAtS) + readLagrange (fR, totalSize, w, fbDelayR, validAtS);
        return;
    }

    const auto si = static_cast<size_t> (sampleIdxInBlock);
    const float jMix = liveJumpMixPerSample[si];
    const float newLag = liveJumpNewLagPerSample[si];
    const float cNewL = juce::jlimit (0.0f, maxDelaySamp, clampedL + newLag);
    const float cNewR = juce::jlimit (0.0f, maxDelaySamp, clampedR + newLag);
    const float fNewL = juce::jlimit (minFbDelay, maxDelaySamp, cNewL);
    const float fNewR = juce::jlimit (minFbDelay, maxDelaySamp, cNewR);
    const float nL = readLagrange (dL, totalSize, w, cNewL, validAtS) + readLagrange (fL, totalSize, w, fNewL, validAtS);
    const float nR = readLagrange (dR, totalSize, w, cNewR, validAtS) + readLagrange (fR, totalSize, w, fNewR, validAtS);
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
    const float oL = readLagrange (dL, totalSize, w, cOldL, validAtS) + readLagrange (fL, totalSize, w, fOldL, validAtS);
    const float oR = readLagrange (dR, totalSize, w, cOldR, validAtS) + readLagrange (fR, totalSize, w, fOldR, validAtS);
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

    if (blockHasLiveJump)
    {
        for (int s = 0; s < numSamples; ++s)
            readTapSampleStereo (s, numSamples, delaySamplesL[s], delaySamplesR[s], outL[s], outR[s]);
        return;
    }

    const int sz = totalSize;
    const int mask = totalMask;
    const float maxDelaySamp = maxDelaySamples.load (std::memory_order_relaxed);
    const float minFbDelay = static_cast<float> (juce::jmax (kMaxInternalChunk, numSamples) + 1);
    const float* dL = dryBuffer.getReadPointer (0);
    const float* dR = dryBuffer.getReadPointer (1);
    const float* fL = fbBuffer.getReadPointer (0);
    const float* fR = fbBuffer.getReadPointer (1);
    const float* sumPtr = sumRing.data();

    const bool hasModVecL = blockHasModLag && static_cast<int> (modLagPerSample.size()) >= numSamples;
    const bool hasModVecR = blockHasModLag && static_cast<int> (modLagPerSampleR.size()) >= numSamples;
    const float fallbackLag = blockHasModLag ? (currentWowSamples + brakeFreezeLag) : 0.0f;
    const float* modPtrL = hasModVecL ? modLagPerSample.data() : nullptr;
    const float* modPtrR = hasModVecR ? modLagPerSampleR.data() : nullptr;

    constexpr float kInv6 = 1.0f / 6.0f;
    auto calcIdxCoeff = [mask] (int w, float delay, int& dIntOut, int& i0, int& i1, int& i2, int& i3,
                                float& c1, float& c2, float& c3, float& c4, float& dFrac) noexcept
    {
        int dInt = static_cast<int> (delay);
        dFrac = delay - static_cast<float> (dInt);
        if (dInt >= 1)
        {
            dFrac += 1.0f;
            dInt -= 1;
        }
        dIntOut = dInt;
        i0 = (w - dInt) & mask;
        i1 = (i0 - 1) & mask;
        i2 = (i0 - 2) & mask;
        i3 = (i0 - 3) & mask;

        const float d1 = dFrac - 1.0f;
        const float d2 = dFrac - 2.0f;
        const float d3 = dFrac - 3.0f;
        c1 = -d1 * d2 * d3 * kInv6;
        c2 =  d2 * d3 * 0.5f;
        c3 = -d1 * d3 * 0.5f;
        c4 =  d1 * d2 * kInv6;
    };

    int w = blockStartPos & mask;
    const bool historyFull = (blockValidBefore >= sz);

    for (int s = 0; s < numSamples; ++s)
    {
        const int validAtS = historyFull ? sz : juce::jmin (sz, blockValidBefore + s + 1);
        const float modL = modPtrL != nullptr ? modPtrL[s] : fallbackLag;
        const float modR = modPtrR != nullptr ? modPtrR[s] : modL;
        const float rawL = delaySamplesL[s] + modL;
        const float rawR = delaySamplesR[s] + modR;
        const float clampedL = juce::jlimit (0.0f, maxDelaySamp, std::isfinite (rawL) ? rawL : 0.0f);
        const float clampedR = juce::jlimit (0.0f, maxDelaySamp, std::isfinite (rawR) ? rawR : 0.0f);

        if (std::abs (clampedL - clampedR) < 1.0e-5f && clampedL >= minFbDelay)
        {
            int dInt, i0, i1, i2, i3;
            float c1, c2, c3, c4, dFrac;
            calcIdxCoeff (w, clampedL, dInt, i0, i1, i2, i3, c1, c2, c3, c4, dFrac);
            if (historyFull || dInt + 3 < validAtS)
            {
                const float* p0 = sumPtr + static_cast<size_t> (i0) * 2u;
                const float* p1 = sumPtr + static_cast<size_t> (i1) * 2u;
                const float* p2 = sumPtr + static_cast<size_t> (i2) * 2u;
                const float* p3 = sumPtr + static_cast<size_t> (i3) * 2u;
               #if MEGADELAY_NEON
                const float32x2_t v0 = vld1_f32 (p0);
                const float32x2_t v1 = vld1_f32 (p1);
                const float32x2_t v2 = vld1_f32 (p2);
                const float32x2_t v3 = vld1_f32 (p3);
                const float32x2_t tail = vfma_n_f32 (vfma_n_f32 (vmul_n_f32 (v1, c2), v2, c3), v3, c4);
                const float32x2_t res = vfma_n_f32 (vmul_n_f32 (v0, c1), tail, dFrac);
                outL[s] = vget_lane_f32 (res, 0);
                outR[s] = vget_lane_f32 (res, 1);
               #else
                outL[s] = p0[0] * c1 + dFrac * (p1[0] * c2 + p2[0] * c3 + p3[0] * c4);
                outR[s] = p0[1] * c1 + dFrac * (p1[1] * c2 + p2[1] * c3 + p3[1] * c4);
               #endif
            }
            else if (dInt >= validAtS)
            {
                outL[s] = 0.0f;
                outR[s] = 0.0f;
            }
            else
            {
                const float* p0 = sumPtr + static_cast<size_t> (i0) * 2u;
                const float* p1 = sumPtr + static_cast<size_t> (i1) * 2u;
                const float* p2 = sumPtr + static_cast<size_t> (i2) * 2u;
                const float* p3 = sumPtr + static_cast<size_t> (i3) * 2u;
                const float l0 = p0[0];
                const float l1 = (dInt + 1 < validAtS) ? p1[0] : 0.0f;
                const float l2 = (dInt + 2 < validAtS) ? p2[0] : 0.0f;
                const float l3 = (dInt + 3 < validAtS) ? p3[0] : 0.0f;
                const float r0 = p0[1];
                const float r1 = (dInt + 1 < validAtS) ? p1[1] : 0.0f;
                const float r2 = (dInt + 2 < validAtS) ? p2[1] : 0.0f;
                const float r3 = (dInt + 3 < validAtS) ? p3[1] : 0.0f;
                outL[s] = l0 * c1 + dFrac * (l1 * c2 + l2 * c3 + l3 * c4);
                outR[s] = r0 * c1 + dFrac * (r1 * c2 + r2 * c3 + r3 * c4);
            }
        }
        else
        {
            const float fbDelayL = juce::jlimit (minFbDelay, maxDelaySamp, clampedL);
            const float fbDelayR = juce::jlimit (minFbDelay, maxDelaySamp, clampedR);

            if (clampedL >= minFbDelay)
            {
                int dInt, i0, i1, i2, i3;
                float c1, c2, c3, c4, dFrac;
                calcIdxCoeff (w, clampedL, dInt, i0, i1, i2, i3, c1, c2, c3, c4, dFrac);
                if (historyFull || dInt + 3 < validAtS)
                {
                    const float l0 = sumPtr[static_cast<size_t> (i0) * 2u];
                    const float l1 = sumPtr[static_cast<size_t> (i1) * 2u];
                    const float l2 = sumPtr[static_cast<size_t> (i2) * 2u];
                    const float l3 = sumPtr[static_cast<size_t> (i3) * 2u];
                    outL[s] = l0 * c1 + dFrac * (l1 * c2 + l2 * c3 + l3 * c4);
                }
                else if (dInt >= validAtS)
                {
                    outL[s] = 0.0f;
                }
                else
                {
                    const float l0 = sumPtr[static_cast<size_t> (i0) * 2u];
                    const float l1 = (dInt + 1 < validAtS) ? sumPtr[static_cast<size_t> (i1) * 2u] : 0.0f;
                    const float l2 = (dInt + 2 < validAtS) ? sumPtr[static_cast<size_t> (i2) * 2u] : 0.0f;
                    const float l3 = (dInt + 3 < validAtS) ? sumPtr[static_cast<size_t> (i3) * 2u] : 0.0f;
                    outL[s] = l0 * c1 + dFrac * (l1 * c2 + l2 * c3 + l3 * c4);
                }
            }
            else
            {
                outL[s] = readLagrange (dL, sz, w, clampedL, validAtS) + readLagrange (fL, sz, w, fbDelayL, validAtS);
            }

            if (clampedR >= minFbDelay)
            {
                int dInt, i0, i1, i2, i3;
                float c1, c2, c3, c4, dFrac;
                calcIdxCoeff (w, clampedR, dInt, i0, i1, i2, i3, c1, c2, c3, c4, dFrac);
                if (historyFull || dInt + 3 < validAtS)
                {
                    const float r0 = sumPtr[static_cast<size_t> (i0) * 2u + 1u];
                    const float r1 = sumPtr[static_cast<size_t> (i1) * 2u + 1u];
                    const float r2 = sumPtr[static_cast<size_t> (i2) * 2u + 1u];
                    const float r3 = sumPtr[static_cast<size_t> (i3) * 2u + 1u];
                    outR[s] = r0 * c1 + dFrac * (r1 * c2 + r2 * c3 + r3 * c4);
                }
                else if (dInt >= validAtS)
                {
                    outR[s] = 0.0f;
                }
                else
                {
                    const float r0 = sumPtr[static_cast<size_t> (i0) * 2u + 1u];
                    const float r1 = (dInt + 1 < validAtS) ? sumPtr[static_cast<size_t> (i1) * 2u + 1u] : 0.0f;
                    const float r2 = (dInt + 2 < validAtS) ? sumPtr[static_cast<size_t> (i2) * 2u + 1u] : 0.0f;
                    const float r3 = (dInt + 3 < validAtS) ? sumPtr[static_cast<size_t> (i3) * 2u + 1u] : 0.0f;
                    outR[s] = r0 * c1 + dFrac * (r1 * c2 + r2 * c3 + r3 * c4);
                }
            }
            else
            {
                outR[s] = readLagrange (dR, sz, w, clampedR, validAtS) + readLagrange (fR, sz, w, fbDelayR, validAtS);
            }
        }

        w = (w + 1) & mask;
    }
}

void Layer1Clock::readTapBlockStereoConst (int numSamples,
                                           float delaySamplesL,
                                           float delaySamplesR,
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

    const float maxDelaySamp = maxDelaySamples.load (std::memory_order_relaxed);
    const float minFbDelay = static_cast<float> (juce::jmax (kMaxInternalChunk, numSamples) + 1);
    const float clampedL = juce::jlimit (0.0f, maxDelaySamp, std::isfinite (delaySamplesL) ? delaySamplesL : 0.0f);
    const float clampedR = juce::jlimit (0.0f, maxDelaySamp, std::isfinite (delaySamplesR) ? delaySamplesR : 0.0f);

    if (blockHasModLag || blockHasLiveJump || clampedL < minFbDelay || clampedR < minFbDelay)
    {
        if (numSamples <= kMaxInternalChunk)
        {
            float dLBuf[kMaxInternalChunk];
            float dRBuf[kMaxInternalChunk];
            for (int s = 0; s < numSamples; ++s) { dLBuf[s] = clampedL; dRBuf[s] = clampedR; }
            readTapBlockStereo (numSamples, dLBuf, dRBuf, outL, outR);
        }
        else
        {
            for (int s = 0; s < numSamples; ++s)
                readTapSampleStereo (s, numSamples, clampedL, clampedR, outL[s], outR[s]);
        }
        return;
    }

    auto calcConstWeights = [] (float dSamp, int& dIntOut, float& w0, float& w1, float& w2, float& w3) noexcept
    {
        int dInt = static_cast<int> (dSamp);
        float dFrac = dSamp - static_cast<float> (dInt);
        if (dInt >= 1) { dFrac += 1.0f; dInt -= 1; }
        constexpr float kInv6 = 1.0f / 6.0f;
        const float d1 = dFrac - 1.0f;
        const float d2 = dFrac - 2.0f;
        const float d3 = dFrac - 3.0f;
        dIntOut = dInt;
        w0 = -d1 * d2 * d3 * kInv6;
        w1 = dFrac * (d2 * d3 * 0.5f);
        w2 = dFrac * (-d1 * d3 * 0.5f);
        w3 = dFrac * (d1 * d2 * kInv6);
    };

    const int mask = totalMask;
    const float* sumPtr = sumRing.data();
    int w = blockStartPos & mask;

    // Constant-offset L != R fast path (stereoRatio != 1, stereoSpread != 0, or L/R clock dividers)
    if (std::abs (clampedL - clampedR) > 1.0e-5f)
    {
        int dIntL = 0, dIntR = 0;
        float w0L = 0.0f, w1L = 0.0f, w2L = 0.0f, w3L = 0.0f;
        float w0R = 0.0f, w1R = 0.0f, w2R = 0.0f, w3R = 0.0f;
        calcConstWeights (clampedL, dIntL, w0L, w1L, w2L, w3L);
        calcConstWeights (clampedR, dIntR, w0R, w1R, w2R, w3R);

        const bool historyFull = (blockValidBefore >= totalSize) || (juce::jmax (dIntL, dIntR) + 3 < blockValidBefore);
        if (historyFull)
        {
            const int baseL = (w - dIntL) & mask;
            const int baseR = (w - dIntR) & mask;
            if (baseL >= 3 && baseL + numSamples <= mask && baseR >= 3 && baseR + numSamples <= mask)
            {
                const float* ptrL = sumPtr + static_cast<size_t> (baseL) * 2u;
                const float* ptrR = sumPtr + static_cast<size_t> (baseR) * 2u + 1u;
                for (int s = 0; s < numSamples; ++s)
                {
                    const float* pL = ptrL + static_cast<size_t> (s) * 2u;
                    const float* pR = ptrR + static_cast<size_t> (s) * 2u;
                    outL[s] = pL[0] * w0L + pL[-2] * w1L + pL[-4] * w2L + pL[-6] * w3L;
                    outR[s] = pR[0] * w0R + pR[-2] * w1R + pR[-4] * w2R + pR[-6] * w3R;
                }
            }
            else
            {
                for (int s = 0; s < numSamples; ++s)
                {
                    const int i0L = (w - dIntL) & mask;
                    const int i0R = (w - dIntR) & mask;
                    outL[s] = sumPtr[static_cast<size_t> (i0L) * 2u] * w0L
                            + sumPtr[static_cast<size_t> ((i0L - 1) & mask) * 2u] * w1L
                            + sumPtr[static_cast<size_t> ((i0L - 2) & mask) * 2u] * w2L
                            + sumPtr[static_cast<size_t> ((i0L - 3) & mask) * 2u] * w3L;
                    outR[s] = sumPtr[static_cast<size_t> (i0R) * 2u + 1u] * w0R
                            + sumPtr[static_cast<size_t> ((i0R - 1) & mask) * 2u + 1u] * w1R
                            + sumPtr[static_cast<size_t> ((i0R - 2) & mask) * 2u + 1u] * w2R
                            + sumPtr[static_cast<size_t> ((i0R - 3) & mask) * 2u + 1u] * w3R;
                    w = (w + 1) & mask;
                }
            }
        }
        else
        {
            for (int s = 0; s < numSamples; ++s)
            {
                const int validAtS = juce::jmin (totalSize, blockValidBefore + s + 1);
                if (dIntL >= validAtS) outL[s] = 0.0f;
                else
                {
                    const int i0L = (w - dIntL) & mask;
                    const float l1 = (dIntL + 1 < validAtS) ? sumPtr[static_cast<size_t> ((i0L - 1) & mask) * 2u] : 0.0f;
                    const float l2 = (dIntL + 2 < validAtS) ? sumPtr[static_cast<size_t> ((i0L - 2) & mask) * 2u] : 0.0f;
                    const float l3 = (dIntL + 3 < validAtS) ? sumPtr[static_cast<size_t> ((i0L - 3) & mask) * 2u] : 0.0f;
                    outL[s] = sumPtr[static_cast<size_t> (i0L) * 2u] * w0L + l1 * w1L + l2 * w2L + l3 * w3L;
                }
                if (dIntR >= validAtS) outR[s] = 0.0f;
                else
                {
                    const int i0R = (w - dIntR) & mask;
                    const float r1 = (dIntR + 1 < validAtS) ? sumPtr[static_cast<size_t> ((i0R - 1) & mask) * 2u + 1u] : 0.0f;
                    const float r2 = (dIntR + 2 < validAtS) ? sumPtr[static_cast<size_t> ((i0R - 2) & mask) * 2u + 1u] : 0.0f;
                    const float r3 = (dIntR + 3 < validAtS) ? sumPtr[static_cast<size_t> ((i0R - 3) & mask) * 2u + 1u] : 0.0f;
                    outR[s] = sumPtr[static_cast<size_t> (i0R) * 2u + 1u] * w0R + r1 * w1R + r2 * w2R + r3 * w3R;
                }
                w = (w + 1) & mask;
            }
        }
        return;
    }

    int dInt = 0;
    float w0 = 0.0f, w1 = 0.0f, w2 = 0.0f, w3 = 0.0f;
    calcConstWeights (clampedL, dInt, w0, w1, w2, w3);

    const bool historyFull = (blockValidBefore >= totalSize) || (dInt + 3 < blockValidBefore);

    if (historyFull)
    {
        const int base0 = (w - dInt) & mask;
        if (base0 >= 3 && base0 + numSamples <= mask)
        {
            // Wrap-free contiguous fast path (~99.9% of blocks): linear streaming 4-tap FIR over interleaved sumRing
            const float* basePtr = sumPtr + static_cast<size_t> (base0) * 2u;
           #if MEGADELAY_NEON
            for (int s = 0; s < numSamples; ++s)
            {
                const float* p = basePtr + static_cast<size_t> (s) * 2u;
                float32x2_t acc = vmul_n_f32 (vld1_f32 (p),     w0);
                acc             = vfma_n_f32 (acc, vld1_f32 (p - 2), w1);
                acc             = vfma_n_f32 (acc, vld1_f32 (p - 4), w2);
                acc             = vfma_n_f32 (acc, vld1_f32 (p - 6), w3);
                outL[s] = vget_lane_f32 (acc, 0);
                outR[s] = vget_lane_f32 (acc, 1);
            }
           #else
            for (int s = 0; s < numSamples; ++s)
            {
                const float* p = basePtr + static_cast<size_t> (s) * 2u;
                outL[s] = p[0] * w0 + p[-2] * w1 + p[-4] * w2 + p[-6] * w3;
                outR[s] = p[1] * w0 + p[-1] * w1 + p[-3] * w2 + p[-5] * w3;
            }
           #endif
        }
        else
        {
            for (int s = 0; s < numSamples; ++s)
            {
                const int i0 = (w - dInt) & mask;
                const int i1 = (i0 - 1) & mask;
                const int i2 = (i0 - 2) & mask;
                const int i3 = (i0 - 3) & mask;
                const float* p0 = sumPtr + static_cast<size_t> (i0) * 2u;
                const float* p1 = sumPtr + static_cast<size_t> (i1) * 2u;
                const float* p2 = sumPtr + static_cast<size_t> (i2) * 2u;
                const float* p3 = sumPtr + static_cast<size_t> (i3) * 2u;
                outL[s] = p0[0] * w0 + p1[0] * w1 + p2[0] * w2 + p3[0] * w3;
                outR[s] = p0[1] * w0 + p1[1] * w1 + p2[1] * w2 + p3[1] * w3;
                w = (w + 1) & mask;
            }
        }
    }
    else
    {
        for (int s = 0; s < numSamples; ++s)
        {
            const int validAtS = juce::jmin (totalSize, blockValidBefore + s + 1);
            if (dInt >= validAtS)
            {
                outL[s] = 0.0f;
                outR[s] = 0.0f;
            }
            else
            {
                const int i0 = (w - dInt) & mask;
                const int i1 = (i0 - 1) & mask;
                const int i2 = (i0 - 2) & mask;
                const int i3 = (i0 - 3) & mask;
                const float* p0 = sumPtr + static_cast<size_t> (i0) * 2u;
                const float* p1 = sumPtr + static_cast<size_t> (i1) * 2u;
                const float* p2 = sumPtr + static_cast<size_t> (i2) * 2u;
                const float* p3 = sumPtr + static_cast<size_t> (i3) * 2u;
                const float l1 = (dInt + 1 < validAtS) ? p1[0] : 0.0f;
                const float l2 = (dInt + 2 < validAtS) ? p2[0] : 0.0f;
                const float l3 = (dInt + 3 < validAtS) ? p3[0] : 0.0f;
                const float r1 = (dInt + 1 < validAtS) ? p1[1] : 0.0f;
                const float r2 = (dInt + 2 < validAtS) ? p2[1] : 0.0f;
                const float r3 = (dInt + 3 < validAtS) ? p3[1] : 0.0f;
                outL[s] = p0[0] * w0 + l1 * w1 + l2 * w2 + l3 * w3;
                outR[s] = p0[1] * w0 + r1 * w1 + r2 * w2 + r3 * w3;
            }
            w = (w + 1) & mask;
        }
    }
}

void Layer1Clock::readTapSample (int sampleIdxInBlock, int blockSamples, float delaySamples, float& outL, float& outR) const noexcept
{
    readTapSampleStereo (sampleIdxInBlock, blockSamples, delaySamples, delaySamples, outL, outR);
}

