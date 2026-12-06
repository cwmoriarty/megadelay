#pragma once

#include "PluginHostSlot.h"
#include <juce_dsp/juce_dsp.h>
#include <array>
#include <atomic>

static constexpr int kMinTaps = 2;
static constexpr int kDefaultTaps = 8;
static constexpr int kMaxTaps = 16;
static constexpr int kNumTaps = kMaxTaps;
static constexpr double kMaxDelaySec = 10.0;
static constexpr int kNumSubdivs = 15;

struct SubdivOption
{
    const char* label;
    float multiplier;
};

inline constexpr std::array<SubdivOption, kNumSubdivs> kSubdivTable {{
    { "1/32",  0.125f },
    { "1/16T", 1.0f / 6.0f },
    { "1/16",  0.25f },
    { "1/8T",  1.0f / 3.0f },
    { "1/16.", 0.375f },
    { "1/8",   0.5f },
    { "1/4T",  2.0f / 3.0f },
    { "1/8.",  0.75f },
    { "1/4",   1.0f },
    { "1/2T",  4.0f / 3.0f },
    { "1/4.",  1.5f },
    { "1/2",   2.0f },
    { "1/2.",  3.0f },
    { "1/1",   4.0f },
    { "2/1",   8.0f }
}};

inline constexpr std::array<int, kMaxTaps> kDefaultTapSubdivIndices {
    2, 3, 5, 7, 8, 10, 11, 12, 13, 14, 2, 5, 7, 8, 10, 11
};

class Layer1Clock
{
public:
    void prepare (double sampleRate, int maxBlock);
    void clear();

    void beginBlock (const float* dryL, const float* dryR, int numSamples, float inputSendGain);
    void pushFeedback (const float* fbL, const float* fbR, int numSamples);
    void readTapSample (int sampleIdxInBlock, int blockSamples, float delaySamples, float& outL, float& outR) const noexcept;

    float getMaxDelaySamples() const noexcept { return maxDelaySamples; }
    double getSampleRate() const noexcept { return sampleRate; }

private:
    static float readLagrange (const float* buf, int totalSize, int writeIdx, float delaySamples) noexcept;

    juce::AudioBuffer<float> dryBuffer;
    juce::AudioBuffer<float> fbBuffer;
    int totalSize = 0;
    int writePos = 0;
    int blockStartPos = 0;
    float maxDelaySamples = 441000.0f;
    double sampleRate = 44100.0;
};

class Layer2Routing
{
public:
    void prepare (double sampleRate);
    void reset();

    void setTapSerialBlend (int tapIndex, float blend) noexcept;
    void setGlobalSerialMode (bool serialEnabled) noexcept;

    float computeTapDelaySamples (double sampleRate,
                                  float masterTimeMs,
                                  bool syncEnabled,
                                  double bpm,
                                  float subdivMultiplier,
                                  int pluginLatencySamples,
                                  bool pluginLatencyActive,
                                  float maxDelaySamples) const noexcept;

    void fillTapInput (int tapIndex,
                       const Layer1Clock& clock,
                       float targetDelaySamples,
                       const juce::AudioBuffer<float>& serialPrevBuf,
                       juce::AudioBuffer<float>& destTapBuf,
                       int numSamples) noexcept;

    float getEffectiveDelayMs (int tapIndex, double sampleRate) const noexcept;

private:
    std::array<juce::SmoothedValue<float>, kNumTaps> delaySmoothers;
    std::array<juce::SmoothedValue<float>, kNumTaps> serialBlendSmoothers;
    std::array<float, kNumTaps> serialBlendTargets {};
    std::array<bool, kNumTaps> needsDelaySnap {};
};

class Layer3TapStrip
{
public:
    Layer3TapStrip() = default;

    void prepare (double sampleRate, int maxBlock);
    void reset();

    void processBlock (juce::AudioBuffer<float>& stereoBuffer,
                       juce::MidiBuffer& scratchMidi,
                       juce::AudioPlayHead* playHead,
                       bool hostBypass,
                       float loCutHz,
                       float hiCutHz,
                       bool phaseFlip,
                       float pan,
                       float gain,
                       bool muted,
                       bool autoSleepEnabled);

    HostedSlot& getSlot() noexcept { return slot; }
    const HostedSlot& getSlot() const noexcept { return slot; }

    bool isSleeping() const noexcept { return sleeping.load (std::memory_order_acquire); }
    float consumeOutputPeak() noexcept { return outputPeakLinear.exchange (0.0f, std::memory_order_acq_rel); }
    size_t getBufferBytes() const noexcept
    {
        return static_cast<size_t> (drySlotBuffer.getNumChannels() * drySlotBuffer.getNumSamples()) * sizeof (float)
             + sizeof (Layer3TapStrip);
    }

private:
    static float computeRms (const juce::AudioBuffer<float>& buf, int numSamples) noexcept;

    HostedSlot slot;
    juce::dsp::StateVariableTPTFilter<float> loCutFilter;
    juce::dsp::StateVariableTPTFilter<float> hiCutFilter;
    juce::AudioBuffer<float> drySlotBuffer;

    juce::SmoothedValue<float> smoothGain;
    juce::SmoothedValue<float> smoothPan;
    juce::SmoothedValue<float> slotWetMix;

    double sampleRate = 44100.0;
    int silentSamples = 0;
    bool needsSnap = true;
    std::atomic<bool> sleeping { false };
    std::atomic<float> outputPeakLinear { 0.0f };
};

class Layer4Safety
{
public:
    void prepare (double sampleRate, int maxBlock);
    void reset();

    void processFeedbackReturn (juce::AudioBuffer<float>& fbBuffer, int numSamples, float feedbackAmount);
    void processMasterOutput (juce::AudioBuffer<float>& outBuffer,
                              const juce::AudioBuffer<float>& dryBuffer,
                              const juce::AudioBuffer<float>& wetBuffer,
                              int numSamples,
                              float mixAmount,
                              bool killDry);

    void triggerPanic() noexcept { panicFlag.store (true, std::memory_order_release); }
    bool consumePanic() noexcept { return panicFlag.exchange (false, std::memory_order_acq_rel); }

    float consumeOutputPeakLinear() noexcept { return outputPeakLinear.exchange (0.0f, std::memory_order_acq_rel); }
    float consumeGainReductionDb() noexcept { return gainReductionDb.exchange (0.0f, std::memory_order_acq_rel); }

    static inline float sanitizeSample (float x) noexcept
    {
        return std::isfinite (x) ? juce::jlimit (-16.0f, 16.0f, x) : 0.0f;
    }

private:
    std::array<juce::dsp::IIR::Filter<float>, 2> dcBlockFb;
    std::array<juce::dsp::IIR::Filter<float>, 2> dcBlockOut;
    juce::dsp::Limiter<float> limiter;

    juce::SmoothedValue<float> smoothFeedback;
    juce::SmoothedValue<float> smoothMix;
    juce::SmoothedValue<float> smoothDryGain;

    float brickwallCeiling = 0.96605088f; // -0.3 dBFS
    bool needsFeedbackSnap = true;
    bool needsOutputSnap = true;
    std::atomic<bool> panicFlag { false };
    std::atomic<float> outputPeakLinear { 0.0f };
    std::atomic<float> gainReductionDb { 0.0f };
};
