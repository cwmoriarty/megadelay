#pragma once

#include <vector>

#include "PluginHostSlot.h"
#include <juce_dsp/juce_dsp.h>
#include <array>
#include <atomic>

static constexpr int kMinTaps = 2;
static constexpr int kDefaultTaps = 8;
static constexpr int kMaxTaps = 16;
static constexpr int kNumTaps = kMaxTaps;
static constexpr double kMaxDelaySec = 9.0;
// Audio is processed in chunks of at most this many samples, so feedback timing does not depend on the host buffer size.
static constexpr int kMaxInternalChunk = 128;
static constexpr int kNumSubdivs = 15;
static constexpr int kNumPitchChoices = 7;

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

inline constexpr std::array<int, kNumPitchChoices> kPitchSemitoneTable {
    -12, -7, -5, 0, 5, 7, 12
};

inline constexpr std::array<int, kMaxTaps> kDefaultTapSubdivIndices {
    2, 3, 5, 7, 8, 10, 11, 12, 13, 14, 2, 5, 7, 8, 10, 11
};

class Layer1Clock
{
public:
    void prepare (double sampleRate, int maxBlock);
    void clear();

    void beginBlock (const float* dryL,
                     const float* dryR,
                     int numSamples,
                     float inputSendGain,
                     int preampModel = 0,
                     float preampDrive = 0.0f,
                     float inputSwell = 0.0f,
                     int dacModel = 0,
                     int clockMultIdx = 0,
                     bool freezeEnabled = false,
                     bool momentaryRubber = false,
                     bool momentaryBrake = false,
                     float freezeLoopSamples = 22050.0f,
                     int stereoMode = 0,
                     int freezeMode = 0,
                     bool loopHalfSpeed = false,
                     bool loopReverse = false,
                     int eraMode = 0);

    void pushFeedback (const float* fbL, const float* fbR, int numSamples, bool freezeEnabled = false);
    void readTapSample (int sampleIdxInBlock, int blockSamples, float delaySamples, float& outL, float& outR) const noexcept;

    float getMaxDelaySamples() const noexcept { return maxDelaySamples.load (std::memory_order_relaxed); }
    double getSampleRate() const noexcept { return sampleRate; }
    float getPerformanceTimeScale() const noexcept { return currentPerfTimeScale.load (std::memory_order_relaxed); }

private:
    static float readLagrange (const float* buf, int totalSize, int writeIdx, float delaySamples) noexcept;
    static float shapePreampSample (float x, int model, float driveGain) noexcept;
    float processDacSample (float x, int channel, int dacModel) noexcept;

    juce::AudioBuffer<float> dryBuffer;
    juce::AudioBuffer<float> fbBuffer;
    int totalSize = 0;
    int writePos = 0;
    int blockStartPos = 0;
    std::atomic<float> maxDelaySamples { 441000.0f };
    double sampleRate = 44100.0;

    // Input Auto-Swell state
    float swellFastEnv = 0.0f;
    float swellSlowEnv = 0.0f;
    float swellGain = 1.0f;

    // Clock Multiply (1x/2x/4x/8x) & DAC/Tape/BBD state
    int decimCounter = 0;
    std::array<float, 2> heldSample { 0.0f, 0.0f };
    std::array<float, 2> clockLpState { 0.0f, 0.0f };
    std::array<float, 2> admIntegrator { 0.0f, 0.0f };
    std::array<float, 2> admStep { 0.01f, 0.01f };
    double wowPhase = 0.0;
    double flutterPhase = 0.0;
    float currentWowSamples = 0.0f;
    std::vector<float> modLagPerSample; // wow/flutter + brake lag for each sample of the current block

    // Momentary Rubberneck & Tape Brake state
    std::atomic<float> currentPerfTimeScale { 1.0f };
    float brakeSpeed = 1.0f;
    float brakeFreezeLag = 0.0f;

    // Non-destructive Looper (Lock / Overdub / Replace + Half-Speed + Reverse) & Era voicing state
    juce::AudioBuffer<float> freezeLoopBuf;
    bool wasFrozen = false;
    int freezeLoopLen = 4096;
    int freezeWriteIdx = 0;
    double freezeReadPhase = 0.0;
    std::array<float, 2> eraLpWarm { 0.0f, 0.0f };
    std::array<float, 2> eraLpSub  { 0.0f, 0.0f };
    std::array<float, 2> eraLpTilt { 0.0f, 0.0f };
};

class Layer2Routing
{
public:
    void prepare (double sampleRate);
    void reset();

    void setTapSerialBlend (int tapIndex, float blend) noexcept;
    void setGlobalSerialMode (bool serialEnabled) noexcept;

    static float computeSpacingMultiplier (int spacingMode,
                                           int tapIndex,
                                           int activeTaps,
                                           float subdivMultiplier) noexcept;

    static float computeTaperGain (float taperAmount, int tapIndex, int activeTaps) noexcept;

    float computeTapDelaySamples (double sampleRate,
                                  float masterTimeMs,
                                  bool syncEnabled,
                                  double bpm,
                                  float subdivMultiplier,
                                  int pluginLatencySamples,
                                  bool pluginLatencyActive,
                                  float maxDelaySamples,
                                  int spacingMode = 0,
                                  int tapIndex = 0,
                                  int activeTaps = kDefaultTaps,
                                  float dragAmount = 0.0f,
                                  bool delayOff = false,
                                  float perfTimeScale = 1.0f,
                                  float grooveSwing = 0.0f,
                                  float grooveFeel = 0.0f,
                                  float tapSpread = 1.0f,
                                  float tapSkew = 0.0f,
                                  float tapRandom = 0.0f) const noexcept;

    void fillTapInput (int tapIndex,
                       const Layer1Clock& clock,
                       float targetDelaySamples,
                       const juce::AudioBuffer<float>& serialPrevBuf,
                       juce::AudioBuffer<float>& destTapBuf,
                       int numSamples,
                       float pdcClockOffsetSamples = 0.0f) noexcept;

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
                       bool autoSleepEnabled,
                       bool reversePlayhead = false,
                       int pitchSemitones = 0,
                       int filterMode = 0,
                       float filterResonance = 0.0f,
                       float dispersionAmount = 0.0f,
                       float attackAmount = 0.0f,
                       int xoverBand = 0,
                       float xoverFreqHz = 350.0f,
                       int chanMode = 0);

    HostedSlot& getSlot() noexcept { return slot; }
    const HostedSlot& getSlot() const noexcept { return slot; }

    bool isSleeping() const noexcept { return sleeping.load (std::memory_order_acquire); }
    float consumeOutputPeak() noexcept { return outputPeakLinear.exchange (0.0f, std::memory_order_acq_rel); }
    size_t getBufferBytes() const noexcept
    {
        const size_t dryBytes   = static_cast<size_t> (drySlotBuffer.getNumChannels() * drySlotBuffer.getNumSamples()) * sizeof (float);
        const size_t grainBytes = static_cast<size_t> (grainBuffer.getNumChannels() * grainBuffer.getNumSamples()) * sizeof (float);
        const size_t apBytes    = static_cast<size_t> (allpassBuffer.getNumChannels() * allpassBuffer.getNumSamples()) * sizeof (float);
        const size_t haasBytes  = static_cast<size_t> (haasBuffer.getNumChannels() * haasBuffer.getNumSamples()) * sizeof (float);
        return dryBytes + grainBytes + apBytes + haasBytes + sizeof (Layer3TapStrip);
    }

private:
    static float computeRms (const juce::AudioBuffer<float>& buf, int numSamples) noexcept;
    void processPlayheadPitchAndReverse (juce::AudioBuffer<float>& buf, int numSamples, bool reverse, int pitchSemitones) noexcept;
    void processAllpassDispersion (juce::AudioBuffer<float>& buf, int numSamples, float amount) noexcept;
    void processAttackSoftener (juce::AudioBuffer<float>& buf, int numSamples, float attackAmt) noexcept;
    void processHaasOffset (juce::AudioBuffer<float>& buf, int numSamples, bool lagRightChannel) noexcept;

    HostedSlot slot;
    juce::dsp::LinkwitzRileyFilter<float> xoverFilter;
    int lastXoverBand = 0;
    juce::dsp::StateVariableTPTFilter<float> loCutFilter;
    juce::dsp::StateVariableTPTFilter<float> hiCutFilter;
    juce::dsp::StateVariableTPTFilter<float> synthFilter2;
    juce::AudioBuffer<float> drySlotBuffer;

    int haasBufLen = 8192;
    juce::AudioBuffer<float> haasBuffer;
    int haasWritePos = 0;

    // Pre-allocated granular pitch/reverse buffer (zero audio-thread allocations)
    int grainBufLen = 4096;
    int grainWindowSamples = 2048;
    juce::AudioBuffer<float> grainBuffer;
    int grainWritePos = 0;
    double grainPhase = 0.0;

    // Pre-allocated 4-stage all-pass dispersion buffer
    static constexpr int kNumAllpassStages = 4;
    juce::AudioBuffer<float> allpassBuffer;
    std::array<int, kNumAllpassStages> apStageOffset {};
    std::array<int, kNumAllpassStages> apStageLen {};
    std::array<int, kNumAllpassStages> apWriteIdx {};

    // Per-tap Attack envelope softener
    float tapFastEnv = 0.0f;
    float tapAttackGain = 1.0f;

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

    void processFeedbackReturn (juce::AudioBuffer<float>& fbBuffer,
                                int numSamples,
                                float feedbackAmount,
                                bool fbCompressorEnabled = false,
                                int stereoMode = 0);
    void processEchoVerbDiffusion (juce::AudioBuffer<float>& wetBuffer,
                                   int numSamples,
                                   float densityAmount);
    void processMasterOutput (juce::AudioBuffer<float>& outBuffer,
                              const juce::AudioBuffer<float>& dryBuffer,
                              const juce::AudioBuffer<float>& wetBuffer,
                              int numSamples,
                              float mixAmount,
                              bool killDry,
                              float duckAmount = 0.0f,
                              int stereoMode = 0,
                              float stereoWidth = 1.0f);

    void triggerPanic() noexcept { panicFlag.store (true, std::memory_order_release); }
    bool consumePanic() noexcept { return panicFlag.exchange (false, std::memory_order_acq_rel); }

    float consumeOutputPeakLinear() noexcept { return outputPeakLinear.exchange (0.0f, std::memory_order_acq_rel); }
    float consumeGainReductionDb() noexcept { return gainReductionDb.exchange (0.0f, std::memory_order_acq_rel); }

    static inline float sanitizeSample (float x) noexcept
    {
        return std::isfinite (x) ? juce::jlimit (-16.0f, 16.0f, x) : 0.0f;
    }

private:
    int dimBufLen = 2048;
    static constexpr int kNumDiffStages = 4;

    std::array<juce::dsp::IIR::Filter<float>, 2> dcBlockFb;
    std::array<juce::dsp::IIR::Filter<float>, 2> dcBlockOut;
    juce::dsp::Limiter<float> limiter;

    juce::AudioBuffer<float> dimBuffer;
    int dimWritePos = 0;
    double dimPhaseA = 0.0;
    double dimPhaseB = 0.25;
    std::array<float, 2> dimCrossLp { 0.0f, 0.0f };

    juce::AudioBuffer<float> echoDiffBuffer;
    std::array<std::array<int, kNumDiffStages>, 2> echoDiffOffset {};
    std::array<std::array<int, kNumDiffStages>, 2> echoDiffLen {};
    std::array<std::array<int, kNumDiffStages>, 2> echoDiffWriteIdx {};
    double echoDiffModPhase = 0.0;

    double currentSampleRate = 44100.0;

    juce::SmoothedValue<float> smoothFeedback;
    juce::SmoothedValue<float> smoothMix;
    juce::SmoothedValue<float> smoothDryGain;
    juce::SmoothedValue<float> smoothStereoWidth;

    float fbCompEnv = 0.0f;
    float duckEnv = 0.0f;

    float brickwallCeiling = 0.96605088f; // -0.3 dBFS
    bool needsFeedbackSnap = true;
    bool needsOutputSnap = true;
    std::atomic<bool> panicFlag { false };
    std::atomic<float> outputPeakLinear { 0.0f };
    std::atomic<float> gainReductionDb { 0.0f };
};
