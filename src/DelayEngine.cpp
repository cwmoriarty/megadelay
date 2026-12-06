#include "DelayEngine.h"
#include <cmath>

//==============================================================================
// Layer1Clock
//==============================================================================
void Layer1Clock::prepare (double sr, int maxBlock)
{
    sampleRate = sr > 0.0 ? sr : 44100.0;
    const int safeMaxBlock = juce::jmax (64, maxBlock);
    maxDelaySamples = static_cast<float> (sampleRate * kMaxDelaySec);
    totalSize = static_cast<int> (std::ceil (maxDelaySamples)) + safeMaxBlock + 16;

    dryBuffer.setSize (2, totalSize, false, true, false);
    fbBuffer.setSize (2, totalSize, false, true, false);
    clear();
}

void Layer1Clock::clear()
{
    dryBuffer.clear();
    fbBuffer.clear();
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
    wowPhase = 0.0;
    flutterPhase = 0.0;
    currentWowSamples = 0.0f;
    currentPerfTimeScale = 1.0f;
    brakeSpeed = 1.0f;
    brakeFreezeLag = 0.0f;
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
        case 4: // 16-Bit Early Rack Crunch (reduced headroom + 11 kHz bandwidth)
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
                              int stereoMode)
{
    if (totalSize <= 0 || numSamples <= 0)
        return;

    blockStartPos = writePos;
    float* dL = dryBuffer.getWritePointer (0);
    float* dR = dryBuffer.getWritePointer (1);
    float* fL = fbBuffer.getWritePointer (0);
    float* fR = fbBuffer.getWritePointer (1);

    const float safeSend = Layer4Safety::sanitizeSample (inputSendGain);
    const float driveGain = (preampDrive > 0.001f) ? std::pow (10.0f, (preampDrive * 16.0f) / 20.0f) : 1.0f;
    const int decimFactor = (clockMultIdx == 1) ? 2 : ((clockMultIdx == 2) ? 4 : ((clockMultIdx == 3) ? 8 : 1));
    const double aaCutoff = 18000.0 / static_cast<double> (decimFactor);
    const float aaCoeff = static_cast<float> (1.0 - std::exp (-juce::MathConstants<double>::twoPi * aaCutoff / sampleRate));

    // Envelope constants for Input Auto-Swell
    const float fastAtt = static_cast<float> (std::exp (-1.0 / (0.003 * sampleRate)));
    const float fastRel = static_cast<float> (std::exp (-1.0 / (0.080 * sampleRate)));
    const double swellRiseSec = 0.035 + static_cast<double> (juce::jlimit (0.0f, 1.0f, inputSwell)) * 0.62;
    const float swellRiseCoeff = static_cast<float> (1.0 - std::exp (-1.0 / (swellRiseSec * sampleRate)));

    // Momentary Rubberneck (slewed 0.5x octave-up clock) & Tape Brake (reel stop)
    const float targetScale = momentaryRubber ? 0.5f : 1.0f;
    const float scaleSlew = static_cast<float> (1.0 - std::exp (-static_cast<double> (numSamples) / (0.14 * sampleRate)));
    currentPerfTimeScale += scaleSlew * (targetScale - currentPerfTimeScale);

    const float targetBrakeSpeed = momentaryBrake ? 0.0f : 1.0f;
    const float brakeSlew = static_cast<float> (1.0 - std::exp (-1.0 / (0.18 * sampleRate)));

    // Tape / BBD analog drift LFOs
    const double twoPi = juce::MathConstants<double>::twoPi;
    const double wowInc = twoPi * 0.58 / sampleRate;
    const double flutInc = twoPi * 6.3 / sampleRate;
    const float modDepthSamples = (dacModel == 1) ? static_cast<float> (sampleRate * 0.00085)
                                : ((dacModel == 2) ? static_cast<float> (sampleRate * 0.00045) : 0.0f);

    int pos = writePos;
    for (int i = 0; i < numSamples; ++i)
    {
        wowPhase += wowInc;
        if (wowPhase >= twoPi) wowPhase -= twoPi;
        flutterPhase += flutInc;
        if (flutterPhase >= twoPi) flutterPhase -= twoPi;

        currentWowSamples = modDepthSamples * static_cast<float> (0.78 * std::sin (wowPhase) + 0.22 * std::sin (flutterPhase));

        brakeSpeed += brakeSlew * (targetBrakeSpeed - brakeSpeed);
        if (brakeSpeed < 0.999f)
            brakeFreezeLag = juce::jmin (maxDelaySamples * 0.45f, brakeFreezeLag + (1.0f - brakeSpeed));
        else
            brakeFreezeLag *= 0.996f;

        if (freezeEnabled)
        {
            const float loopDly = juce::jlimit (64.0f, maxDelaySamples, freezeLoopSamples + currentWowSamples);
            const float frozenL = readLagrange (dL, totalSize, pos, loopDly) + readLagrange (fL, totalSize, pos, loopDly);
            const float frozenR = readLagrange (dR, totalSize, pos, loopDly) + readLagrange (fR, totalSize, pos, loopDly);
            dL[pos] = std::abs (frozenL) > 0.95f ? std::tanh (frozenL) : frozenL;
            dR[pos] = std::abs (frozenR) > 0.95f ? std::tanh (frozenR) : frozenR;
            fL[pos] = 0.0f;
            fR[pos] = 0.0f;
            if (++pos >= totalSize)
                pos = 0;
            continue;
        }

        float sL = Layer4Safety::sanitizeSample (dryL[i]) * safeSend;
        float sR = Layer4Safety::sanitizeSample (dryR[i]) * safeSend;

        if (inputSwell > 0.001f)
        {
            const float peak = juce::jmax (std::abs (sL), std::abs (sR));
            swellFastEnv = (peak > swellFastEnv) ? (fastAtt * swellFastEnv + (1.0f - fastAtt) * peak)
                                                 : (fastRel * swellFastEnv + (1.0f - fastRel) * peak);
            if (peak > swellSlowEnv * 2.4f + 0.015f)
                swellGain = 0.0f;
            swellSlowEnv = 0.9985f * swellSlowEnv + 0.0015f * peak;
            swellGain += swellRiseCoeff * (1.0f - swellGain);
            const float effSwell = (1.0f - inputSwell) + inputSwell * swellGain;
            sL *= effSwell;
            sR *= effSwell;
        }

        if (preampModel > 0 || driveGain > 1.005f)
        {
            sL = shapePreampSample (sL, preampModel, driveGain);
            sR = shapePreampSample (sR, preampModel, driveGain);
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

        if (stereoMode == 1) // PingPong: sum dry input into Left channel so odd/even taps & feedback alternate L <-> R
        {
            dL[pos] = (sL + sR) * 0.70710678f;
            dR[pos] = 0.0f;
        }
        else
        {
            dL[pos] = sL;
            dR[pos] = sR;
        }
        fL[pos] = 0.0f;
        fR[pos] = 0.0f;
        if (++pos >= totalSize)
            pos = 0;
    }

    writePos = pos;
}

void Layer1Clock::pushFeedback (const float* fbL, const float* fbR, int numSamples, bool freezeEnabled)
{
    if (totalSize <= 0 || numSamples <= 0 || freezeEnabled)
        return;

    float* fL = fbBuffer.getWritePointer (0);
    float* fR = fbBuffer.getWritePointer (1);

    int pos = blockStartPos;
    for (int i = 0; i < numSamples; ++i)
    {
        fL[pos] = fbL[i];
        fR[pos] = fbR[i];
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

void Layer1Clock::readTapSample (int sampleIdxInBlock, int blockSamples, float delaySamples, float& outL, float& outR) const noexcept
{
    if (totalSize <= 4)
    {
        outL = 0.0f;
        outR = 0.0f;
        return;
    }

    const int w = (blockStartPos + sampleIdxInBlock) % totalSize;
    const float totalModDelay = delaySamples + currentWowSamples + brakeFreezeLag;
    const float clampedDelay = juce::jlimit (0.0f, maxDelaySamples, totalModDelay);
    const float fbDelay = juce::jlimit (static_cast<float> (blockSamples + 1), maxDelaySamples, clampedDelay);

    const float* dL = dryBuffer.getReadPointer (0);
    const float* dR = dryBuffer.getReadPointer (1);
    const float* fL = fbBuffer.getReadPointer (0);
    const float* fR = fbBuffer.getReadPointer (1);

    outL = readLagrange (dL, totalSize, w, clampedDelay) + readLagrange (fL, totalSize, w, fbDelay);
    outR = readLagrange (dR, totalSize, w, clampedDelay) + readLagrange (fR, totalSize, w, fbDelay);
}

//==============================================================================
// Layer2Routing
//==============================================================================
void Layer2Routing::prepare (double sampleRate)
{
    const double sr = sampleRate > 0.0 ? sampleRate : 44100.0;
    for (size_t i = 0; i < kNumTaps; ++i)
    {
        delaySmoothers[i].reset (sr, 0.05);
        serialBlendSmoothers[i].reset (sr, 0.02);
        serialBlendSmoothers[i].setCurrentAndTargetValue (serialBlendTargets[i]);
        needsDelaySnap[i] = true;
    }
}

void Layer2Routing::reset()
{
    for (size_t i = 0; i < kNumTaps; ++i)
    {
        needsDelaySnap[i] = true;
        serialBlendSmoothers[i].setCurrentAndTargetValue (serialBlendTargets[i]);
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
        // Fade-Out across Taps 1..N
        const float amt = juce::jlimit (0.0f, 1.0f, -taperAmount);
        return std::pow (1.0f - norm * 0.84f, amt * 1.8f);
    }

    // Reverse Swell across Taps 1..N
    const float amt = juce::jlimit (0.0f, 1.0f, taperAmount);
    return std::pow (0.16f + norm * 0.84f, amt * 1.8f);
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
                                             float perfTimeScale) const noexcept
{
    if (delayOff)
        return 0.0f;

    const double safeBpm = juce::jlimit (20.0, 400.0, bpm);
    const double baseMs = syncEnabled ? (60000.0 / safeBpm) : static_cast<double> (masterTimeMs);
    const float effMult = computeSpacingMultiplier (spacingMode, tapIndex, activeTaps, subdivMultiplier);
    double tapMs = juce::jlimit (0.0, kMaxDelaySec * 1000.0, baseMs * static_cast<double> (effMult));

    // "Drag" macro: compresses all active taps smoothly into a 5..40 ms short-reflection cluster
    if (dragAmount > 0.001f)
    {
        const float dAmt = juce::jlimit (0.0f, 1.0f, dragAmount);
        const double clusterMs = 5.0 + 35.0 * (static_cast<double> (tapIndex + 1) / static_cast<double> (juce::jmax (1, activeTaps)));
        const double safeTapMs = juce::jmax (1.0, tapMs);
        tapMs = std::exp (std::log (safeTapMs) * (1.0 - dAmt) + std::log (clusterMs) * dAmt);
    }

    tapMs *= static_cast<double> (juce::jlimit (0.125f, 4.0f, perfTimeScale));

    double tapSamples = (tapMs * 0.001) * sampleRate;

    if (pluginLatencyActive && pluginLatencySamples > 0 && tapSamples >= static_cast<double> (pluginLatencySamples))
        tapSamples -= static_cast<double> (pluginLatencySamples);

    return juce::jlimit (0.0f, maxDelaySamples, static_cast<float> (tapSamples));
}

void Layer2Routing::fillTapInput (int tapIndex,
                                  const Layer1Clock& clock,
                                  float targetDelaySamples,
                                  const juce::AudioBuffer<float>& serialPrevBuf,
                                  juce::AudioBuffer<float>& destTapBuf,
                                  int numSamples) noexcept
{
    const auto idx = static_cast<size_t> (tapIndex);
    auto& delaySmoother = delaySmoothers[idx];
    auto& serialSmoother = serialBlendSmoothers[idx];

    if (needsDelaySnap[idx])
    {
        delaySmoother.setCurrentAndTargetValue (targetDelaySamples);
        needsDelaySnap[idx] = false;
    }
    else
    {
        delaySmoother.setTargetValue (targetDelaySamples);
    }

    float* outL = destTapBuf.getWritePointer (0);
    float* outR = destTapBuf.getWritePointer (1);

    if (tapIndex == 0)
    {
        for (int s = 0; s < numSamples; ++s)
        {
            const float d = delaySmoother.getNextValue();
            clock.readTapSample (s, numSamples, d, outL[s], outR[s]);
        }
        serialSmoother.skip (numSamples);
        return;
    }

    const float* prevL = serialPrevBuf.getReadPointer (0);
    const float* prevR = serialPrevBuf.getReadPointer (1);

    for (int s = 0; s < numSamples; ++s)
    {
        const float d = delaySmoother.getNextValue();
        const float sb = serialSmoother.getNextValue();

        float clockL = 0.0f;
        float clockR = 0.0f;
        clock.readTapSample (s, numSamples, d, clockL, clockR);

        outL[s] = clockL * (1.0f - sb) + prevL[s] * sb;
        outR[s] = clockR * (1.0f - sb) + prevR[s] * sb;
    }
}

float Layer2Routing::getEffectiveDelayMs (int tapIndex, double sampleRate) const noexcept
{
    if (tapIndex < 0 || tapIndex >= kNumTaps || sampleRate <= 0.0)
        return 0.0f;

    return static_cast<float> ((delaySmoothers[static_cast<size_t> (tapIndex)].getTargetValue() / sampleRate) * 1000.0);
}

//==============================================================================
// Layer3TapStrip
//==============================================================================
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
    grainBuffer.setSize (2, kGrainBufSize, false, true, false);
    haasBuffer.setSize (1, kHaasBufSize, false, true, false);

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
    grainPhase = 0.0;
    apWriteIdx = { 0, 0, 0, 0 };
    tapFastEnv = 0.0f;
    tapAttackGain = 1.0f;
    silentSamples = 0;
    needsSnap = true;
    sleeping.store (false, std::memory_order_release);
    outputPeakLinear.store (0.0f, std::memory_order_release);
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
                                                     int pitchSemitones) noexcept
{
    if (grainBuffer.getNumSamples() < kGrainBufSize)
        return;

    float* gL = grainBuffer.getWritePointer (0);
    float* gR = grainBuffer.getWritePointer (1);
    float* ioL = buf.getWritePointer (0);
    float* ioR = buf.getWritePointer (1);

    // Always keep the circular grain buffer warm so enabling Reverse/Pitch is click-free
    if (! reverse && pitchSemitones == 0)
    {
        for (int i = 0; i < numSamples; ++i)
        {
            gL[grainWritePos] = Layer4Safety::sanitizeSample (ioL[i]);
            gR[grainWritePos] = Layer4Safety::sanitizeSample (ioR[i]);
            if (++grainWritePos >= kGrainBufSize)
                grainWritePos = 0;
        }
        return;
    }

    const double pitchRatio = std::pow (2.0, static_cast<double> (juce::jlimit (-24, 24, pitchSemitones)) / 12.0);
    const double signedRatio = reverse ? -pitchRatio : pitchRatio;
    const double phaseInc = (1.0 - signedRatio) / static_cast<double> (kGrainWindow);

    auto readGrainInterp = [] (const float* ring, int writePos, double delaySamp) noexcept -> float
    {
        const double clamped = juce::jlimit (1.0, static_cast<double> (kGrainBufSize - 4), delaySamp);
        const int d0 = static_cast<int> (std::floor (clamped));
        const float frac = static_cast<float> (clamped - static_cast<double> (d0));
        int idx0 = writePos - d0;
        while (idx0 < 0) idx0 += kGrainBufSize;
        int idx1 = idx0 - 1;
        if (idx1 < 0) idx1 += kGrainBufSize;
        return ring[idx0] * (1.0f - frac) + ring[idx1] * frac;
    };

    for (int i = 0; i < numSamples; ++i)
    {
        gL[grainWritePos] = Layer4Safety::sanitizeSample (ioL[i]);
        gR[grainWritePos] = Layer4Safety::sanitizeSample (ioR[i]);

        grainPhase += phaseInc;
        grainPhase -= std::floor (grainPhase);

        const double pA = grainPhase;
        const double pB = std::fmod (grainPhase + 0.5, 1.0);

        const float winA = static_cast<float> (std::sin (juce::MathConstants<double>::pi * pA));
        const float winB = static_cast<float> (std::sin (juce::MathConstants<double>::pi * pB));
        const float wA = winA * winA;
        const float wB = winB * winB;

        const double dA = 32.0 + pA * static_cast<double> (kGrainWindow);
        const double dB = 32.0 + pB * static_cast<double> (kGrainWindow);

        ioL[i] = readGrainInterp (gL, grainWritePos, dA) * wA + readGrainInterp (gL, grainWritePos, dB) * wB;
        ioR[i] = readGrainInterp (gR, grainWritePos, dA) * wA + readGrainInterp (gR, grainWritePos, dB) * wB;

        if (++grainWritePos >= kGrainBufSize)
            grainWritePos = 0;
    }
}

void Layer3TapStrip::processAllpassDispersion (juce::AudioBuffer<float>& buf, int numSamples, float amount) noexcept
{
    if (amount <= 0.001f || allpassBuffer.getNumSamples() <= 0)
        return;

    const float mix = juce::jlimit (0.0f, 1.0f, amount);
    const float gCoeff = 0.66f;

    for (int ch = 0; ch < 2; ++ch)
    {
        float* io = buf.getWritePointer (ch);
        float* apBase = allpassBuffer.getWritePointer (ch);

        for (int i = 0; i < numSamples; ++i)
        {
            const float dry = Layer4Safety::sanitizeSample (io[i]);
            float sig = dry;

            for (size_t st = 0; st < kNumAllpassStages; ++st)
            {
                float* line = apBase + apStageOffset[st];
                const int len = apStageLen[st];
                int idx = apWriteIdx[st];

                const float delayed = line[idx];
                const float v = Layer4Safety::sanitizeSample (sig - gCoeff * delayed);
                line[idx] = v;
                sig = delayed + gCoeff * v;

                if (ch == 1)
                {
                    if (++idx >= len)
                        idx = 0;
                    apWriteIdx[st] = idx;
                }
            }

            io[i] = dry * (1.0f - mix) + Layer4Safety::sanitizeSample (sig) * mix;
        }
    }
}

void Layer3TapStrip::processAttackSoftener (juce::AudioBuffer<float>& buf, int numSamples, float attackAmt) noexcept
{
    if (attackAmt <= 0.001f)
        return;

    const float amt = juce::jlimit (0.0f, 1.0f, attackAmt);
    const double riseSec = 0.008 + static_cast<double> (amt) * 0.34;
    const float riseCoeff = static_cast<float> (1.0 - std::exp (-1.0 / (riseSec * sampleRate)));

    float* l = buf.getWritePointer (0);
    float* r = buf.getWritePointer (1);

    for (int i = 0; i < numSamples; ++i)
    {
        const float pk = juce::jmax (std::abs (l[i]), std::abs (r[i]));
        if (pk > tapFastEnv * 2.3f + 0.012f)
            tapAttackGain = 0.0f;
        tapFastEnv = (pk > tapFastEnv) ? (0.85f * tapFastEnv + 0.15f * pk) : (0.9992f * tapFastEnv + 0.0008f * pk);
        tapAttackGain += riseCoeff * (1.0f - tapAttackGain);

        const float envG = (1.0f - amt) + amt * tapAttackGain;
        l[i] *= envG;
        r[i] *= envG;
    }
}

void Layer3TapStrip::processHaasOffset (juce::AudioBuffer<float>& buf, int numSamples, bool lagRightChannel) noexcept
{
    if (haasBuffer.getNumSamples() < kHaasBufSize)
        return;

    float* ring = haasBuffer.getWritePointer (0);
    float* lagCh = buf.getWritePointer (lagRightChannel ? 1 : 0);
    const double targetMs = lagRightChannel ? 9.5 : 13.5;
    const int lagSamples = juce::jlimit (8, kHaasBufSize - 8, static_cast<int> (std::round (sampleRate * targetMs * 0.001)));

    for (int i = 0; i < numSamples; ++i)
    {
        ring[haasWritePos] = Layer4Safety::sanitizeSample (lagCh[i]);
        int rd = haasWritePos - lagSamples;
        if (rd < 0)
            rd += kHaasBufSize;
        lagCh[i] = ring[rd];
        if (++haasWritePos >= kHaasBufSize)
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
                                   int chanMode)
{
    const int n = stereoBuffer.getNumSamples();
    if (n <= 0)
        return;

    constexpr float kSleepThresholdLin = 1.0e-4f; // -80 dBFS
    const float inRms = computeRms (stereoBuffer, n);

    if (! autoSleepEnabled || inRms >= kSleepThresholdLin)
    {
        sleeping.store (false, std::memory_order_release);
        silentSamples = 0;
    }

    const bool hasPlugin = slot.hasInstance();
    const float targetSlotWet = (hasPlugin && ! hostBypass) ? 1.0f : 0.0f;
    const float targetGain = muted ? 0.0f : gain;
    const float targetPan = juce::jlimit (-1.0f, 1.0f, pan);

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

    // 0b. Pre-tap Channel / M-S / Ping-Pong Input Matrix (so hosted VST processes the selected stereo component)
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

    // 1. Per-tap Playhead Reverse & Quantized Pitch Shifter
    processPlayheadPitchAndReverse (stereoBuffer, n, reversePlayhead, pitchSemitones);

    // 2. Per-tap Filter (12dB clean Hi/Lo cut or 24dB/oct Resonant LP/BP/HP synth filter)
    const float maxCutoff = static_cast<float> (sampleRate * 0.45);
    const float safeRes = juce::jlimit (0.0f, 0.92f, filterResonance);
    const float qVal = 0.70710678f + safeRes * 8.5f;

    juce::dsp::AudioBlock<float> block (stereoBuffer);
    juce::dsp::ProcessContextReplacing<float> ctx (block);

    if (filterMode <= 0)
    {
        loCutFilter.setType (juce::dsp::StateVariableTPTFilterType::highpass);
        hiCutFilter.setType (juce::dsp::StateVariableTPTFilterType::lowpass);
        const bool lpfActive = hiCutHz < 19500.0f;
        const bool hpfOnlyActive = (! lpfActive) && (loCutHz > 25.0f);
        loCutFilter.setResonance (hpfOnlyActive ? qVal : 0.70710678f);
        hiCutFilter.setResonance (lpfActive ? qVal : 0.70710678f);
        loCutFilter.setCutoffFrequency (juce::jlimit (20.0f, maxCutoff, loCutHz));
        hiCutFilter.setCutoffFrequency (juce::jlimit (20.0f, maxCutoff, hiCutHz));
        loCutFilter.process (ctx);
        hiCutFilter.process (ctx);
    }
    else
    {
        const auto svfType = (filterMode == 2) ? juce::dsp::StateVariableTPTFilterType::bandpass
                           : ((filterMode == 3) ? juce::dsp::StateVariableTPTFilterType::highpass
                                                : juce::dsp::StateVariableTPTFilterType::lowpass);
        const float cutoffHz = (filterMode == 3 && loCutHz > 25.0f) ? loCutHz : hiCutHz;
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
    if (chanMode == 2) // Lock output to Mid-Only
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
    else if (chanMode == 3) // Lock output to Side-Only (+S, -S)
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
    else if (chanMode == 4 || chanMode == 5) // Haas micro-delay (4 = lag R, 5 = lag L)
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
    float postPeak = 0.0f;

    for (int i = 0; i < n; ++i)
    {
        const float g = smoothGain.getNextValue() * phaseSign;
        const float p = smoothPan.getNextValue();
        const float panL = juce::jlimit (0.0f, 1.0f, 1.0f - p);
        const float panR = juce::jlimit (0.0f, 1.0f, 1.0f + p);

        l[i] = Layer4Safety::sanitizeSample (l[i]) * g * panL;
        r[i] = Layer4Safety::sanitizeSample (r[i]) * g * panR;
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

    dimBuffer.setSize (2, kDimBufSize, false, true, false);
    brickwallCeiling = juce::Decibels::decibelsToGain (-0.3f);

    smoothFeedback.reset (sr, 0.02);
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
    }
    limiter.reset();
    dimBuffer.clear();
    dimWritePos = 0;
    dimPhaseA = 0.0;
    dimPhaseB = 0.25;
    dimCrossLp = { 0.0f, 0.0f };
    fbCompEnv = 0.0f;
    duckEnv = 0.0f;
    needsFeedbackSnap = true;
    needsOutputSnap = true;
    panicFlag.store (false, std::memory_order_release);
    outputPeakLinear.store (0.0f, std::memory_order_release);
    gainReductionDb.store (0.0f, std::memory_order_release);
}

void Layer4Safety::processFeedbackReturn (juce::AudioBuffer<float>& fbBuffer,
                                          int numSamples,
                                          float feedbackAmount,
                                          bool fbCompressorEnabled,
                                          int stereoMode)
{
    const float targetFb = juce::jlimit (0.0f, 1.2f, feedbackAmount);
    if (needsFeedbackSnap)
    {
        smoothFeedback.setCurrentAndTargetValue (targetFb);
        needsFeedbackSnap = false;
    }
    else
    {
        smoothFeedback.setTargetValue (targetFb);
    }

    float* l = fbBuffer.getWritePointer (0);
    float* r = fbBuffer.getWritePointer (1);

    for (int i = 0; i < numSamples; ++i)
    {
        const float fb = smoothFeedback.getNextValue();
        float rawL = sanitizeSample (l[i]);
        float rawR = sanitizeSample (r[i]);

        if (stereoMode == 1) // PingPong: swap L <-> R on every recirculation pass
        {
            std::swap (rawL, rawR);
        }
        else if (stereoMode == 2) // CrissX: stereo cross-coupled ping-pong
        {
            const float nextL = 0.88f * rawR + 0.22f * rawL;
            const float nextR = 0.88f * rawL + 0.22f * rawR;
            rawL = nextL;
            rawR = nextR;
        }

        float inL = rawL * fb;
        float inR = rawR * fb;

        if (fbCompressorEnabled)
        {
            const float pk = juce::jmax (std::abs (inL), std::abs (inR));
            fbCompEnv = (pk > fbCompEnv) ? (0.985f * fbCompEnv + 0.015f * pk)
                                         : (0.9994f * fbCompEnv + 0.0006f * pk);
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
                                        float stereoWidth)
{
    const float targetMix   = juce::jlimit (0.0f, 1.0f, mixAmount);
    const float targetDry   = killDry ? 0.0f : 1.0f;
    const float safeDuck    = juce::jlimit (0.0f, 1.0f, duckAmount);
    const float targetWidth = juce::jlimit (0.0f, 2.0f, stereoWidth);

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

    const bool useDimWidener = (stereoMode == 5) && (dimBuffer.getNumSamples() >= kDimBufSize);
    float* dimL = useDimWidener ? dimBuffer.getWritePointer (0) : nullptr;
    float* dimR = useDimWidener ? dimBuffer.getWritePointer (1) : nullptr;
    const double sr = currentSampleRate > 0.0 ? currentSampleRate : 44100.0;
    const double dimIncA = 0.43 / sr;
    const double dimIncB = 0.57 / sr;
    const float dimBaseSamp = static_cast<float> (sr * 0.0068);
    const float dimDepthSamp = static_cast<float> (sr * 0.0019);
    const float hpCrossCoeff = static_cast<float> (1.0 - std::exp (-juce::MathConstants<double>::twoPi * 280.0 / sr));

    auto readDimInterp = [] (const float* ring, int wPos, float dSamp) noexcept -> float
    {
        const float clamped = juce::jlimit (1.0f, static_cast<float> (kDimBufSize - 4), dSamp);
        const int d0 = static_cast<int> (std::floor (clamped));
        const float frac = clamped - static_cast<float> (d0);
        int i0 = wPos - d0;
        while (i0 < 0) i0 += kDimBufSize;
        int i1 = (i0 == 0) ? (kDimBufSize - 1) : (i0 - 1);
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
            duckEnv = (dryPk > duckEnv) ? (0.975f * duckEnv + 0.025f * dryPk)
                                        : (0.9990f * duckEnv + 0.0010f * dryPk);
            duckGain = 1.0f / (1.0f + safeDuck * duckEnv * 9.0f);
        }

        const float wetG = smoothMix.getNextValue() * duckGain;
        const float dryG = smoothDryGain.getNextValue();
        const float widthG = smoothStereoWidth.getNextValue();

        float wL = sanitizeSample (wetL[i]);
        float wR = sanitizeSample (wetR[i]);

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

            if (++dimWritePos >= kDimBufSize)
                dimWritePos = 0;
        }

        if (std::abs (widthG - 1.0f) > 1.0e-5f)
        {
            const float mid  = 0.5f * (wL + wR);
            const float side = 0.5f * (wL - wR) * widthG;
            wL = mid + side;
            wR = mid - side;
        }

        const float mixedL = dL * dryG + wL * wetG;
        const float mixedR = dR * dryG + wR * wetG;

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
