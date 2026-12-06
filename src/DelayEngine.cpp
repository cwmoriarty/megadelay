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
}

void Layer1Clock::beginBlock (const float* dryL, const float* dryR, int numSamples, float inputSendGain)
{
    if (totalSize <= 0 || numSamples <= 0)
        return;

    blockStartPos = writePos;
    float* dL = dryBuffer.getWritePointer (0);
    float* dR = dryBuffer.getWritePointer (1);
    float* fL = fbBuffer.getWritePointer (0);
    float* fR = fbBuffer.getWritePointer (1);

    const float safeSend = Layer4Safety::sanitizeSample (inputSendGain);
    int pos = writePos;
    for (int i = 0; i < numSamples; ++i)
    {
        dL[pos] = Layer4Safety::sanitizeSample (dryL[i]) * safeSend;
        dR[pos] = Layer4Safety::sanitizeSample (dryR[i]) * safeSend;
        fL[pos] = 0.0f;
        fR[pos] = 0.0f;
        if (++pos >= totalSize)
            pos = 0;
    }

    writePos = pos;
}

void Layer1Clock::pushFeedback (const float* fbL, const float* fbR, int numSamples)
{
    if (totalSize <= 0 || numSamples <= 0)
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
    const float clampedDelay = juce::jlimit (0.0f, maxDelaySamples, delaySamples);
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

float Layer2Routing::computeTapDelaySamples (double sampleRate,
                                             float masterTimeMs,
                                             bool syncEnabled,
                                             double bpm,
                                             float subdivMultiplier,
                                             int pluginLatencySamples,
                                             bool pluginLatencyActive,
                                             float maxDelaySamples) const noexcept
{
    const double safeBpm = juce::jlimit (20.0, 400.0, bpm);
    const double baseMs = syncEnabled ? (60000.0 / safeBpm) : static_cast<double> (masterTimeMs);
    const double tapMs = juce::jlimit (0.0, kMaxDelaySec * 1000.0, baseMs * static_cast<double> (subdivMultiplier));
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
    loCutFilter.prepare (spec);
    hiCutFilter.prepare (spec);
    loCutFilter.setType (juce::dsp::StateVariableTPTFilterType::highpass);
    hiCutFilter.setType (juce::dsp::StateVariableTPTFilterType::lowpass);
    loCutFilter.setResonance (0.70710678f);
    hiCutFilter.setResonance (0.70710678f);

    drySlotBuffer.setSize (2, safeMaxBlock, false, true, false);

    smoothGain.reset (sampleRate, 0.02);
    smoothPan.reset (sampleRate, 0.02);
    slotWetMix.reset (sampleRate, 0.015);
    slotWetMix.setCurrentAndTargetValue (slot.hasInstance() ? 1.0f : 0.0f);

    needsSnap = true;
    silentSamples = 0;
    sleeping.store (false, std::memory_order_release);

    slot.prepare (sampleRate, safeMaxBlock);
}

void Layer3TapStrip::reset()
{
    loCutFilter.reset();
    hiCutFilter.reset();
    drySlotBuffer.clear();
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
                                   bool autoSleepEnabled)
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

    // 1. TPT SVF Lo/Hi-cut
    const float maxCutoff = static_cast<float> (sampleRate * 0.45);
    loCutFilter.setCutoffFrequency (juce::jlimit (20.0f, maxCutoff, loCutHz));
    hiCutFilter.setCutoffFrequency (juce::jlimit (20.0f, maxCutoff, hiCutHz));

    juce::dsp::AudioBlock<float> block (stereoBuffer);
    juce::dsp::ProcessContextReplacing<float> ctx (block);
    loCutFilter.process (ctx);
    hiCutFilter.process (ctx);

    // 2. Hosted VST3/AU slot with click-free crossfade bypass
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

    // 3. Auto-sleep check (in + out < -80dB for 500ms)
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

    // 4. Phase, Pan, Gain, Mute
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

    brickwallCeiling = juce::Decibels::decibelsToGain (-0.3f);

    smoothFeedback.reset (sr, 0.02);
    smoothMix.reset (sr, 0.02);
    smoothDryGain.reset (sr, 0.02);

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
    needsFeedbackSnap = true;
    needsOutputSnap = true;
    panicFlag.store (false, std::memory_order_release);
    outputPeakLinear.store (0.0f, std::memory_order_release);
    gainReductionDb.store (0.0f, std::memory_order_release);
}

void Layer4Safety::processFeedbackReturn (juce::AudioBuffer<float>& fbBuffer, int numSamples, float feedbackAmount)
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
        const float inL = sanitizeSample (l[i]) * fb;
        const float inR = sanitizeSample (r[i]) * fb;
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
                                        bool killDry)
{
    const float targetMix = juce::jlimit (0.0f, 1.0f, mixAmount);
    const float targetDry = killDry ? 0.0f : 1.0f;

    if (needsOutputSnap)
    {
        smoothMix.setCurrentAndTargetValue (targetMix);
        smoothDryGain.setCurrentAndTargetValue (targetDry);
        needsOutputSnap = false;
    }
    else
    {
        smoothMix.setTargetValue (targetMix);
        smoothDryGain.setTargetValue (targetDry);
    }

    float* outL = outBuffer.getWritePointer (0);
    float* outR = outBuffer.getWritePointer (1);
    const float* dryL = dryBuffer.getReadPointer (0);
    const float* dryR = dryBuffer.getReadPointer (1);
    const float* wetL = wetBuffer.getReadPointer (0);
    const float* wetR = wetBuffer.getReadPointer (1);

    float prePeak = 0.0f;

    for (int i = 0; i < numSamples; ++i)
    {
        const float wetG = smoothMix.getNextValue();
        const float dryG = smoothDryGain.getNextValue();

        const float mixedL = sanitizeSample (dryL[i]) * dryG + sanitizeSample (wetL[i]) * wetG;
        const float mixedR = sanitizeSample (dryR[i]) * dryG + sanitizeSample (wetR[i]) * wetG;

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
