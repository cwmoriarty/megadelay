#pragma once

#include <vector>

#include "PluginHostSlot.h"
#include <juce_dsp/juce_dsp.h>
#include <array>
#include <atomic>
#include <cstdint>

static constexpr int kMinTaps = 2;
static constexpr int kDefaultTaps = 8;
static constexpr int kMaxTaps = 16;
static constexpr int kNumTaps = kMaxTaps;
static constexpr double kMaxDelaySec = 9.0;
// Audio is processed in chunks of at most this many samples, so feedback timing does not depend on the host buffer size.
static constexpr int kMaxInternalChunk = 128;
static constexpr int kNumSubdivs = 15;
static constexpr int kNumPitchChoices = 7;
static constexpr int kNumTapClockRates = 8;
static constexpr int kNumLrClockDivs = 7;
static constexpr int kNumScaleModes = 9;
static constexpr int kNumAccentCurves = 7;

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

// Per-tap playhead clock rate multipliers/dividers (div 4 .. x4; delay time scales by 1 / rate)
inline constexpr std::array<SubdivOption, kNumTapClockRates> kTapClockRateTable {{
    { "/4",   0.25f },
    { "/3",   1.0f / 3.0f },
    { "/2",   0.5f },
    { "1x",   1.0f },
    { "1.5x", 1.5f },
    { "2x",   2.0f },
    { "3x",   3.0f },
    { "4x",   4.0f }
}};

// Independent Left/Right clock multipliers/dividers (delay time scales by 1 / rate)
inline constexpr std::array<SubdivOption, kNumLrClockDivs> kLrClockDivTable {{
    { "/2",  0.5f },
    { "2/3", 2.0f / 3.0f },
    { "3/4", 0.75f },
    { "1x",  1.0f },
    { "4/3", 4.0f / 3.0f },
    { "3/2", 1.5f },
    { "2x",  2.0f }
}};

inline constexpr std::array<int, kMaxTaps> kDefaultTapSubdivIndices {
    2, 3, 5, 7, 8, 10, 11, 12, 13, 14, 2, 5, 7, 8, 10, 11
};

// Lightweight zero-allocation stereo DF-II transposed biquad filter for real-time audio thread use.
struct StereoBiquad
{
    void reset() noexcept
    {
        z1 = { 0.0f, 0.0f };
        z2 = { 0.0f, 0.0f };
    }

    void setBypass() noexcept
    {
        b0 = 1.0f; b1 = 0.0f; b2 = 0.0f;
        a1 = 0.0f; a2 = 0.0f;
    }

    void setPeaking (double sampleRate, float freqHz, float q, float gainDb) noexcept;
    void setLowShelf (double sampleRate, float freqHz, float q, float gainDb) noexcept;
    void setHighShelf (double sampleRate, float freqHz, float q, float gainDb) noexcept;

    inline float processSample (int ch, float x) noexcept
    {
        const size_t c = static_cast<size_t> (ch & 1);
        const float y = b0 * x + z1[c];
        z1[c] = b1 * x - a1 * y + z2[c];
        z2[c] = b2 * x - a2 * y;
        return y;
    }

    float b0 = 1.0f, b1 = 0.0f, b2 = 0.0f;
    float a1 = 0.0f, a2 = 0.0f;
    std::array<float, 2> z1 { 0.0f, 0.0f };
    std::array<float, 2> z2 { 0.0f, 0.0f };
};

// 16th-order Olli Niemitalo half-band Hilbert SSB frequency shifter (>44 dB image rejection, 40 Hz - 22 kHz).
struct StereoHilbertShifter
{
    struct Allpass2
    {
        double x1 = 0.0, x2 = 0.0, y1 = 0.0, y2 = 0.0;
        void reset() noexcept { x1 = x2 = y1 = y2 = 0.0; }
        inline double process (double x, double c) noexcept
        {
            double y = c * (x + y2) - x2;
            if (! std::isfinite (y) || std::abs (y) < 1.0e-24)
                y = 0.0;
            x2 = x1; x1 = x;
            y2 = y1; y1 = y;
            return y;
        }
    };

    static constexpr std::array<double, 4> kCoeffI {
        0.6923878 * 0.6923878,
        0.9360654322959 * 0.9360654322959,
        0.9882295226860 * 0.9882295226860,
        0.9987488452737 * 0.9987488452737
    };
    static constexpr std::array<double, 4> kCoeffQ {
        0.4021921162426 * 0.4021921162426,
        0.8561710882420 * 0.8561710882420,
        0.9722909545651 * 0.9722909545651,
        0.9952884791278 * 0.9952884791278
    };

    void reset() noexcept
    {
        for (size_t ch = 0; ch < 2; ++ch)
        {
            for (auto& s : apI[ch]) s.reset();
            for (auto& s : apQ[ch]) s.reset();
            prevI[ch] = 0.0;
            oscPhase[ch] = 0.0;
        }
    }

    inline float processSample (int ch, float input, double shiftHz, double sampleRate) noexcept
    {
        const size_t c = static_cast<size_t> (ch & 1);
        double iVal = std::isfinite (input) ? static_cast<double> (input) : 0.0;
        double qVal = iVal;
        for (size_t k = 0; k < 4; ++k)
        {
            iVal = apI[c][k].process (iVal, kCoeffI[k]);
            qVal = apQ[c][k].process (qVal, kCoeffQ[k]);
        }
        const double iDelayed = prevI[c];
        prevI[c] = iVal;

        const double twoPi = juce::MathConstants<double>::twoPi;
        double ph = oscPhase[c];
        const double out = iDelayed * std::cos (ph) + qVal * std::sin (ph);
        ph += twoPi * shiftHz / (sampleRate > 0.0 ? sampleRate : 48000.0);
        ph -= std::floor (ph / twoPi) * twoPi;
        oscPhase[c] = ph;
        return std::isfinite (out) ? static_cast<float> (out) : 0.0f;
    }

    std::array<std::array<Allpass2, 4>, 2> apI;
    std::array<std::array<Allpass2, 4>, 2> apQ;
    std::array<double, 2> prevI { 0.0, 0.0 };
    std::array<double, 2> oscPhase { 0.0, 0.0 };
};

// Zone C (#6): Extended clock modulation sources (Morph, RandWalk, Lorenz Chaos, CrossLFO, OilCan, OverMod, VCO, Self-FM)
struct ClockModConfigData
{
    int waveMode = 0;         // 0=Off, 1=Morph(Tri->Sq), 2=RandWalk, 3=Chaos(Lorenz), 4=CrossLFO, 5=OilCan
    float rateHz = 1.1f;      // 0.05..20 Hz
    float depth = 0.0f;       // 0..1
    float shape = 0.0f;       // 0..1 (Morph Tri->Sq, CrossLFO FM, OilCan viscosity/trem)
    float randRatio = 0.0f;   // 0..1 (periodic to random S&H blend)
    float glideMs = 40.0f;    // 1..400 ms edge-slew glide
    int overModIdx = 0;       // 0=1X, 1=4X, 2=8X, 3=16X, 4=32X
    float vcoFactor = 1.0f;      // 0.25..1.25 VCO clock multiplier
    float selfFmAmt = 0.0f;      // 0..1 audio-rate feedback-to-clock FM
    float stereoPhaseDeg = 0.0f; // 0..180 deg L/R modulation phase offset
};

// Zone C (#7): Envelope tape-eating warp, lo-fi degrade, burned oxide, reverse tremolo, splice clicks & FSR clock drop
struct DegradeConfigData
{
    float envWarpAmt = 0.0f;      // 0..1
    float envWarpThresh = 0.25f;  // 0.02..0.90
    bool envWarpRunaway = false;  // Calm vs Runaway overshoot
    float degradeAmt = 0.0f;      // 0..1 pre-delay downsampling static (1x..28x ZOH)
    float bitCrushBits = 24.0f;   // 4..24 bits (24 = off)
    float vhsScrape = 0.0f;       // 0..1 simultaneous HP/LP bandwidth scraping
    float burnTape = 0.0f;        // 0..1 gated oxide crackle & dropouts
    float revTremAmt = 0.0f;      // 0..1 reverse-saw gain tremolo with edge click
    float spliceClick = 0.0f;     // 0..1 periodic once-per-loop Copicat splice thump
    bool fsrClockDrop = false;    // momentary pressure clock starvation
    float loopPeriodSamples = 22050.0f;
    float tapeDropouts = 0.0f;    // #29 separate continuous tape dropout intensity (0..1)
    float tapeDust = 0.0f;        // #29 separate continuous tape dust / oxide crackle (0..1)
};

// Zone C (#5): 300ms Live Loop-Edit Window, 1V/Oct MIDI Pitch playback & click-free Buffer Jumps
struct LoopMemoryConfigData
{
    bool loopEditWindow = false;
    float loopStartTrimMs = 0.0f; // 0..300 ms
    float loopEndTrimMs = 0.0f;   // 0..300 ms
    float midiPitchRatio = 1.0f;  // 0.125..8.0 (1.0 = off)
    int bufJumpMode = 0;          // 0=Off, 1=Quantized, 2=Random, 3=ReverseJump
    float bufJumpRate = 2.0f;     // 0.25..16.0 Hz
    float bufJumpProb = 0.5f;     // 0..1
};

class Layer1Clock
{
public:
    using ClockModConfig  = ClockModConfigData;
    using DegradeConfig   = DegradeConfigData;
    using LoopMemoryConfig = LoopMemoryConfigData;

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
                     int eraMode = 0,
                     float tapeAge = 0.0f,
                     float driveNoise = 0.0f,
                     bool companderOn = false,
                     float shThreshold = 0.15f,
                     float rubberSlewMs = 140.0f,
                     float mashAmount = 0.0f,
                     bool looperPostFx = false,
                     const ClockModConfig& clockMod = {},
                     const DegradeConfig& degrade = {},
                     const LoopMemoryConfig& loopMem = {});

    void processPostFxLooper (juce::AudioBuffer<float>& wetBuffer,
                              const float* triggerDryL,
                              const float* triggerDryR,
                              int numSamples,
                              bool freezeEnabled,
                              int freezeMode,
                              bool loopHalfSpeed,
                              bool loopReverse,
                              float freezeLoopSamples,
                              float shThreshold,
                              const LoopMemoryConfig& loopMem = {}) noexcept;

    void pushFeedback (const float* fbL, const float* fbR, int numSamples, bool freezeEnabled = false);
    void readTapSample (int sampleIdxInBlock, int blockSamples, float delaySamples, float& outL, float& outR) const noexcept;
    void readTapSampleStereo (int sampleIdxInBlock,
                              int blockSamples,
                              float delaySamplesL,
                              float delaySamplesR,
                              float& outL,
                              float& outR) const noexcept;
    void readTapBlockStereo (int numSamples,
                             const float* delaySamplesL,
                             const float* delaySamplesR,
                             float* outL,
                             float* outR) const noexcept;

    float getMaxDelaySamples() const noexcept { return maxDelaySamples.load (std::memory_order_relaxed); }
    double getSampleRate() const noexcept { return sampleRate; }
    float getPerformanceTimeScale() const noexcept { return currentPerfTimeScale.load (std::memory_order_relaxed); }
    int getShCaptureCount() const noexcept { return shCaptureCount.load (std::memory_order_relaxed); }
    float getEnvWarpLevel() const noexcept { return envWarpLevel.load (std::memory_order_relaxed); }
    int getSpliceClickCount() const noexcept { return spliceClickCount.load (std::memory_order_relaxed); }
    int getBufferJumpCount() const noexcept { return bufJumpCount.load (std::memory_order_relaxed); }

private:
    static float readLagrange (const float* buf, int totalSize, int writeIdx, float delaySamples) noexcept;
    static float shapePreampSample (float x, int model, float driveGain) noexcept;
    float processDacSample (float x, int channel, int dacModel) noexcept;
    float nextWhiteNoise() noexcept;
    void applySeamCrossfade (float* flL, float* flR, int len, const float* preL, const float* preR, int preCount) noexcept;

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

    // Clock Multiply (1x/2x/4x/8x), DAC/Tape/BBD, Tape Age/Crinkle, Drive Noise & Compander state
    int decimCounter = 0;
    std::array<float, 2> heldSample { 0.0f, 0.0f };
    std::array<float, 2> clockLpState { 0.0f, 0.0f };
    std::array<float, 2> admIntegrator { 0.0f, 0.0f };
    std::array<float, 2> admStep { 0.01f, 0.01f };
    std::array<float, 2> ageLpState { 0.0f, 0.0f };
    std::array<float, 2> ageBumpState { 0.0f, 0.0f };
    float crinkleLagState = 0.0f;
    float crinkleDropEnv = 0.0f;
    uint32_t noiseRng = 0x13579bdfu;
    std::array<float, 2> hissLp { 0.0f, 0.0f };
    std::array<float, 2> hissHp { 0.0f, 0.0f };
    float companderInEnv = 0.0f;

    double wowPhase = 0.0;
    double flutterPhase = 0.0;
    float currentWowSamples = 0.0f;
    std::vector<float> modLagPerSample;  // L wow/flutter + crinkle + brake + ext mod lag per sample
    std::vector<float> modLagPerSampleR; // R lag per sample (diverges when stereoPhaseDeg > 0)

    // Momentary Rubberneck & Tape Brake state
    std::atomic<float> currentPerfTimeScale { 1.0f };
    float brakeSpeed = 1.0f;
    float brakeFreezeLag = 0.0f;

    // Non-destructive Looper (Lock / Overdub / Replace / S&H + Half-Speed + Reverse) shared across Pre/Post FX
    juce::AudioBuffer<float> freezeLoopBuf;
    bool wasFrozen = false;
    bool wasFrozenPost = false;
    int freezeLoopLen = 4096;
    int freezeWriteIdx = 0;
    double freezeReadPhase = 0.0;
    int postHistoryWritePos = 0;
    bool shCapturing = false;
    int shCapturePos = 0;
    int shCooldownSamples = 0;
    bool shWasAbove = false;
    std::atomic<int> shCaptureCount { 0 };

    std::array<float, 2> eraLpWarm { 0.0f, 0.0f };
    std::array<float, 2> eraLpSub  { 0.0f, 0.0f };
    std::array<float, 2> eraLpTilt { 0.0f, 0.0f };
    std::array<float, 2> oilCanHp  { 0.0f, 0.0f };
    std::array<float, 2> oilCanBp  { 0.0f, 0.0f };

    // Precomputed sample-rate DAC filter coefficients (eliminates per-sample std::exp)
    float dacTapeCoeff = 0.65f;
    float dacBbdCoeff = 0.39f;
    float dac10BitCoeff = 0.78f;
    float dac18BitCoeff = 0.86f;
    float dac8BitCoeff = 0.72f;
    float dacPtCoeff = 0.33f;
    float dacOilHpCoeff = 0.025f;
    float dacOilLpCoeff = 0.29f;

    // Zone C (#6): Extended clock modulation state
    double extLfoPhaseA = 0.0;
    double extLfoPhaseB = 0.23;
    double lorenzX = 0.1, lorenzY = 0.0, lorenzZ = 20.0;
    float randWalkState = 0.0f;
    float randWalkStateR = 0.0f;
    float randHoldTarget = 0.0f;
    float randHoldTargetR = 0.0f;
    float modGlideState = 0.0f;
    float modGlideStateR = 0.0f;
    std::vector<float> lastFeedbackMono;

    // Zone C (#7): Envelope warp, degrade, VHS scrape, burned oxide, reverse tremolo, splice click & FSR drop
    float envWarpDet = 0.0f;
    float envWarpLag = 0.0f;
    float envWarpVel = 0.0f;
    std::atomic<float> envWarpLevel { 0.0f };
    float degradeAccum = 0.0f;
    std::array<float, 2> degradeHeld { 0.0f, 0.0f };
    std::array<float, 2> vhsHpState { 0.0f, 0.0f };
    std::array<float, 2> vhsLpState { 0.0f, 0.0f };
    float burnEnv = 0.0f;
    float burnDropEnv = 0.0f;
    double revTremPhase = 0.0;
    float revTremClickEnv = 0.0f;
    double splicePhaseSamples = 0.0;
    float spliceEnv = 0.0f;
    std::atomic<int> spliceClickCount { 0 };
    float fsrSpeed = 1.0f;
    float fsrLag = 0.0f;
    float dustCrackleEnv = 0.0f;
    float dropoutEnv = 0.0f;

    // Zone C (#5): Click-free loop splice & buffer jump state
    double jumpClockPhase = 0.0;
    double jumpFromPhase = 0.0;
    int jumpFadePos = 0;
    int jumpFadeLen = 384;
    bool jumpReverseActive = false;
    int liveJumpFadePos = 0;
    int liveJumpFadeLen = 384;
    float liveJumpOldLag = 0.0f;
    float liveJumpNewLag = 0.0f;
    std::vector<float> liveJumpMixPerSample;
    std::vector<float> liveJumpOldLagPerSample;
    std::vector<float> liveJumpNewLagPerSample;
    std::atomic<int> bufJumpCount { 0 };
};

class Layer2Routing
{
public:
    void prepare (double sampleRate);
    void reset();

    void setTapSerialBlend (int tapIndex, float blend) noexcept;
    void setGlobalSerialMode (bool serialEnabled) noexcept;
    void setDelaySlewMs (float slewMs) noexcept;

    static float computeSpacingMultiplier (int spacingMode,
                                           int tapIndex,
                                           int activeTaps,
                                           float subdivMultiplier) noexcept;

    static float computeTaperGain (float taperAmount, int tapIndex, int activeTaps) noexcept;
    static float computeAccentGain (int accentCurve, float accentDepth, int tapIndex, int activeTaps) noexcept;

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
                                  float tapRandom = 0.0f,
                                  float tapClockRate = 1.0f,
                                  float netWarpAmt = 0.0f) const noexcept;

    void fillTapInput (int tapIndex,
                       const Layer1Clock& clock,
                       float targetDelaySamples,
                       const juce::AudioBuffer<float>& serialPrevBuf,
                       juce::AudioBuffer<float>& destTapBuf,
                       int numSamples,
                       float pdcClockOffsetSamples = 0.0f) noexcept;

    void fillTapInputStereo (int tapIndex,
                             const Layer1Clock& clock,
                             float targetDelaySamplesL,
                             float targetDelaySamplesR,
                             const juce::AudioBuffer<float>& serialPrevBuf,
                             juce::AudioBuffer<float>& destTapBuf,
                             int numSamples,
                             float pdcClockOffsetSamples = 0.0f,
                             bool crossfadeTimeMode = false) noexcept;

    float getEffectiveDelayMs (int tapIndex, double sampleRate) const noexcept;
    float getCurrentDelaySamples (int tapIndex) const noexcept;

private:
    double currentSampleRate = 44100.0;
    float currentDelaySlewMs = 50.0f;
    std::array<juce::SmoothedValue<float>, kNumTaps> delaySmoothersL;
    std::array<juce::SmoothedValue<float>, kNumTaps> delaySmoothersR;
    std::array<juce::SmoothedValue<float>, kNumTaps> serialBlendSmoothers;
    std::array<float, kNumTaps> serialBlendTargets {};
    std::array<bool, kNumTaps> needsDelaySnap {};

    // Dual-readhead crossfade state ("Fade" time-change mode, Chronoblob2 / Sealegs style)
    std::array<bool, kNumTaps> fadeActive {};
    std::array<float, kNumTaps> fadeHeadAL {};
    std::array<float, kNumTaps> fadeHeadAR {};
    std::array<float, kNumTaps> fadeHeadBL {};
    std::array<float, kNumTaps> fadeHeadBR {};
    std::array<int, kNumTaps> fadePos {};
    std::array<int, kNumTaps> fadeLen {};
};

class Layer3TapStrip
{
public:
    Layer3TapStrip() = default;

    void prepare (double sampleRate, int maxBlock);
    void reset();

    static int computeScaleDegreeSemitones (int scaleMode, int scaleRoot, int degree) noexcept;
    static int quantizeSemitoneToScale (int semitone, int scaleMode, int scaleRoot) noexcept;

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
                       int chanMode = 0,
                       float detuneCents = 0.0f,
                       bool transientReverse = false,
                       int envFollowTarget = 0,
                       float envFollowDepth = 0.0f,
                       float envPanSign = 1.0f,
                       juce::AudioBuffer<float>* outPreVstClean = nullptr,
                       int playheadPitchMode = 0,
                       int tapModTarget = 0,
                       int tapModWave = 0,
                       float tapModRateHz = 1.2f,
                       float tapModDepth = 0.0f,
                       float slotMix = 1.0f);

    HostedSlot& getSlot() noexcept { return slot; }
    const HostedSlot& getSlot() const noexcept { return slot; }

    bool isSleeping() const noexcept { return sleeping.load (std::memory_order_acquire); }
    float consumeOutputPeak() noexcept { return outputPeakLinear.exchange (0.0f, std::memory_order_acq_rel); }
    float getEnvelopeLevel() const noexcept { return envelopeLevel.load (std::memory_order_relaxed); }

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
    void processPlayheadPitchAndReverse (juce::AudioBuffer<float>& buf,
                                         int numSamples,
                                         bool reverse,
                                         int pitchSemitones,
                                         float detuneCents,
                                         bool transientReverse,
                                         int playheadPitchMode) noexcept;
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

    // Pre-allocated stereo granular pitch / reverse / RevPitch / transient-reverse buffer
    int grainBufLen = 4096;
    int grainWindowSamples = 2048;
    juce::AudioBuffer<float> grainBuffer;
    int grainWritePos = 0;
    double grainPhaseL = 0.0;
    double grainPhaseR = 0.0;
    // Zone C (#4): Publison / AMS DMX zero-crossing autocorrelation pitch splicer state
    double xingDelayL = 512.0;
    double xingDelayR = 512.0;
    double xingOldDelayL = 512.0;
    double xingOldDelayR = 512.0;
    int xingFadePosL = 0;
    int xingFadePosR = 0;
    int xingFadeLen = 288;
    float transRevFastEnv = 0.0f;
    float transRevSlowEnv = 0.0f;
    float transRevGate = 0.0f;

    // Pre-allocated 4-stage all-pass dispersion buffer
    static constexpr int kNumAllpassStages = 4;
    juce::AudioBuffer<float> allpassBuffer;
    std::array<int, kNumAllpassStages> apStageOffset {};
    std::array<int, kNumAllpassStages> apStageLen {};
    std::array<int, kNumAllpassStages> apWriteIdx {};

    // Per-tap Attack envelope softener & Verbos-style envelope follower
    float tapFastEnv = 0.0f;
    float tapAttackGain = 1.0f;
    float envFollowState = 0.0f;
    double tapModPhase = 0.0;
    float tapModShVal = 0.0f;
    uint32_t tapModRng = 0x51a7c3d1u;

    // Precomputed sample-rate envelope coefficients & cached SVF parameters (avoid redundant std::exp/std::tan)
    float cachedTrFastAtt = 0.99f;
    float cachedTrSlowRel = 0.999f;
    float cachedTrGateDecay = 0.9999f;
    float cachedTapFastAtt = 0.85f;
    float cachedTapFastRel = 0.999f;
    int cachedEnvBlockLen = 0;
    float cachedEnvAtt = 0.75f;
    float cachedEnvRel = 0.97f;
    int cachedFltMode = -1;
    float cachedLoCutHz = -1.0f;
    float cachedHiCutHz = -1.0f;
    float cachedResQ = -1.0f;
    bool cachedLoActive = false;
    bool cachedHiActive = false;

    juce::SmoothedValue<float> smoothGain;
    juce::SmoothedValue<float> smoothPan;
    juce::SmoothedValue<float> slotWetMix;

    double sampleRate = 44100.0;
    int silentSamples = 0;
    bool needsSnap = true;
    std::atomic<bool> sleeping { false };
    std::atomic<float> outputPeakLinear { 0.0f };
    std::atomic<float> envelopeLevel { 0.0f };
};

class Layer4Safety
{
public:
    // Zone C (#8): Linear Hz frequency shifter, Ghost detuned diffusion, Barberpole phaser, Dynamic/TZ/Vertical BBD flanger & Magic
    struct SpectralFxConfig
    {
        float freqShiftHz = 0.0f;      // -2000..+2000 Hz
        int freqShiftMode = 0;         // 0=Shift-Once (wet), 1=Continuous (feedback spiral)
        float freqShiftMix = 1.0f;     // 0..1
        float ghostAmt = 0.0f;         // 0..1 opposite-sign L/R Hz detuned diffusion
        float ghostDetuneHz = 6.5f;    // 0..40 Hz
        int modMode = 0;               // 0=Off, 1=Barber, 2=DynFlng, 3=TZFlng, 4=VrtBBD
        float modRateHz = 0.35f;       // -5..+5 Hz (signed for Barberpole direction)
        float modDepth = 0.0f;         // 0..1
        float modFeedback = 0.45f;     // -0.9..+0.9
        float magicAmt = 0.0f;         // 0..1 Rainbow Machine Magic oscillating halo
    };

    void prepare (double sampleRate, int maxBlock);
    void reset();

    void processSpectralFx (juce::AudioBuffer<float>& wetBuffer,
                            int numSamples,
                            const SpectralFxConfig& cfg) noexcept;

    void processFeedbackSpectralFx (juce::AudioBuffer<float>& fbBuffer,
                                    int numSamples,
                                    const SpectralFxConfig& cfg) noexcept;

    void processWetToneAndOctaves (juce::AudioBuffer<float>& wetBuffer,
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
                                   float slurmAmount) noexcept;

    void processFeedbackTone (juce::AudioBuffer<float>& fbBuffer,
                              int numSamples,
                              float eqFreqHz,
                              float eqQ,
                              float eqGainDb,
                              float tiltDb,
                              float sweepRateHz,
                              float sweepDepth) noexcept;

    void processFeedbackReturn (juce::AudioBuffer<float>& fbBuffer,
                                int numSamples,
                                float feedbackAmount,
                                bool fbCompressorEnabled = false,
                                int stereoMode = 0,
                                float fbPolarity = 1.0f,
                                float crossFeedback = 0.0f,
                                float recursivePan = 0.0f);

    void processEchoVerbDiffusion (juce::AudioBuffer<float>& wetBuffer,
                                   int numSamples,
                                   float densityAmount,
                                   float diffSize = 1.0f,
                                   float diffModRateHz = 0.51f,
                                   float diffModDepth = 0.25f);

    void processMasterOutput (juce::AudioBuffer<float>& outBuffer,
                              const juce::AudioBuffer<float>& dryBuffer,
                              const juce::AudioBuffer<float>& wetBuffer,
                              int numSamples,
                              float mixAmount,
                              bool killDry,
                              float duckAmount = 0.0f,
                              int stereoMode = 0,
                              float stereoWidth = 1.0f,
                              int wetPhaseMode = 0,
                              float autopanRateHz = 0.6f,
                              float autopanDepth = 0.0f,
                              bool companderOn = false,
                              float masterFuzz = 0.0f,
                              const juce::AudioBuffer<float>* duckKeyBuffer = nullptr);

    void triggerPanic() noexcept { panicFlag.store (true, std::memory_order_release); }
    bool consumePanic() noexcept { return panicFlag.exchange (false, std::memory_order_acq_rel); }

    float consumeOutputPeakLinear() noexcept { return outputPeakLinear.exchange (0.0f, std::memory_order_acq_rel); }
    float consumeGainReductionDb() noexcept { return gainReductionDb.exchange (0.0f, std::memory_order_acq_rel); }
    float consumeDuckGainReductionDb() noexcept { return duckGainReductionDb.exchange (0.0f, std::memory_order_acq_rel); }

    static inline float sanitizeSample (float x) noexcept
    {
        return std::isfinite (x) ? juce::jlimit (-16.0f, 16.0f, x) : 0.0f;
    }

private:
    int dimBufLen = 2048;
    int slurmBufLen = 2048;
    static constexpr int kNumDiffStages = 4;

    std::array<juce::dsp::IIR::Filter<float>, 2> dcBlockFb;
    std::array<juce::dsp::IIR::Filter<float>, 2> dcBlockOut;
    juce::dsp::Limiter<float> limiter;

    // Surgical high-Q parametric EQ, Tilt EQ & resonant Sweep filter (wet + optional separate feedback instance)
    StereoBiquad wetPeakEq, wetTiltLo, wetTiltHi;
    StereoBiquad fbPeakEq, fbTiltLo, fbTiltHi;
    juce::dsp::StateVariableTPTFilter<float> wetSweepFilter;
    juce::dsp::StateVariableTPTFilter<float> fbSweepFilter;
    double wetSweepPhase = 0.0;
    double fbSweepPhase = 0.0;
    juce::SmoothedValue<float> smoothEqFreq;
    juce::SmoothedValue<float> smoothEqQ;
    juce::SmoothedValue<float> smoothEqGain;
    juce::SmoothedValue<float> smoothTiltDb;
    bool needsToneSnap = true;

    // Multi-octave voice blender (-1, +1, +2 oct shimmer / anti-shimmer)
    int octWindowSamples = 2048;
    int octBufLen = 4096;
    juce::AudioBuffer<float> octGrainBuf;
    int octWritePos = 0;
    double octPhaseSub = 0.0;
    double octPhaseUp1 = 0.0;
    double octPhaseUp2 = 0.0;

    // Eventide Slurm / Keeley Halo multi-tap chorus smear buffer
    juce::AudioBuffer<float> slurmBuffer;
    int slurmWritePos = 0;
    double slurmPhaseA = 0.0;
    double slurmPhaseB = 0.37;

    juce::AudioBuffer<float> dimBuffer;
    int dimWritePos = 0;
    double dimPhaseA = 0.0;
    double dimPhaseB = 0.25;
    std::array<float, 2> dimCrossLp { 0.0f, 0.0f };

    // Pre-allocated at 2.1x base prime lengths to support tunable diffSize (0.25..2.0) without allocation
    juce::AudioBuffer<float> echoDiffBuffer;
    std::array<std::array<int, kNumDiffStages>, 2> echoDiffOffset {};
    std::array<std::array<int, kNumDiffStages>, 2> echoDiffBaseLen {};
    std::array<std::array<int, kNumDiffStages>, 2> echoDiffAllocLen {};
    std::array<std::array<int, kNumDiffStages>, 2> echoDiffWriteIdx {};
    double echoDiffModPhase = 0.0;
    juce::SmoothedValue<float> smoothDiffSize;

    double currentSampleRate = 44100.0;

    juce::SmoothedValue<float> smoothFeedback;
    juce::SmoothedValue<float> smoothFbPolarity;
    juce::SmoothedValue<float> smoothCrossFb;
    juce::SmoothedValue<float> smoothMix;
    juce::SmoothedValue<float> smoothDryGain;
    juce::SmoothedValue<float> smoothStereoWidth;

    double autopanPhase = 0.0;
    float companderOutEnv = 0.0f;
    float fbCompEnv = 0.0f;
    float duckEnv = 0.0f;

    // Zone C (#8) pre-allocated spectral FX state
    StereoHilbertShifter wetHilbert;
    StereoHilbertShifter fbHilbert;
    StereoHilbertShifter ghostHilbert;
    static constexpr int kNumBarberStages = 6;
    std::array<std::array<std::array<float, kNumBarberStages>, 2>, 2> barberX1 {};
    std::array<std::array<std::array<float, kNumBarberStages>, 2>, 2> barberY1 {};
    std::array<float, 2> barberFbPrev { 0.0f, 0.0f };
    double spectralModPhase = 0.0;
    float dynFlangeEnv = 0.0f;
    int flangeBufLen = 2048;
    juce::AudioBuffer<float> flangeBuffer;
    int flangeWritePos = 0;
    std::array<float, 2> flangeFbPrev { 0.0f, 0.0f };
    int magicBufLen = 4096;
    juce::AudioBuffer<float> magicBuffer;
    int magicWritePos = 0;
    double magicPhaseA = 0.0;
    double magicPhaseB = 0.5;
    std::array<float, 2> magicFbPrev { 0.0f, 0.0f };

    float brickwallCeiling = 0.96605088f; // -0.3 dBFS
    bool needsFeedbackSnap = true;
    bool needsOutputSnap = true;
    std::atomic<bool> panicFlag { false };
    std::atomic<float> outputPeakLinear { 0.0f };
    std::atomic<float> gainReductionDb { 0.0f };
    std::atomic<float> duckGainReductionDb { 0.0f };
};
