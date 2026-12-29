#pragma once

#include "DelayEngine.h"
#include <juce_audio_basics/juce_audio_basics.h>
#include <array>
#include <atomic>
#include <cstdint>
#include <memory>
#include <vector>

// =============================================================================
// Issue #4: Experimental Physics Lab (Cooper Time Cube, Abbey Road ADT/STEED, Satin Tape)
// =============================================================================

struct PhysicsLabConfig
{
    int playheadPitchMode = 0;  // 0=Grain, 1=Eltro (4-head rotary), 2=Xing (autocorrelation), 3=Smooth (4-grain), 4=PSOLA
    int cooperMode = 0;         // 0=Off, 1=14ms, 2=16ms, 3=30ms, 4=Dual(14/16ms)
    float cooperMix = 0.0f;     // 0..1
    bool adtEnable = false;
    float adtOffsetMs = 0.0f;   // -25..+25 ms (negative = ahead of dry via 25ms lookahead PDC)
    float adtRateHz = 0.45f;    // 0.05..5.0 Hz
    float adtDepth = 0.35f;     // 0..1
    float steedEqAmt = 0.0f;    // 0..1 EMI RS127/RS106 S.T.E.E.D. bandpass presence
    int satinIps = 0;           // 0=Off, 1=30, 2=15, 3=7.5, 4=3.75, 5=1.875 IPS
    float satinAzimuthMs = 0.0f;// -0.5..+0.5 ms L/R head azimuth phase offset
    float satinCrosstalk = 0.0f;// 0..0.35 stereo HF crosstalk
    bool satinDolbyA = false;   // Dolby A 4-band HF encode exciter
};

class CooperTimeCubeWaveguide
{
public:
    void prepare (double sampleRate);
    void reset() noexcept;
    void ensureAllocatedOffThread() { ring.ensureAllocatedOffThread(); }
    void reclaimRetiredOffThread() noexcept { ring.reclaimRetiredOffThread(); }
    bool isAllocRequested() const noexcept { return ring.isAllocRequested(); }
    size_t getAllocatedBytes() const noexcept { return ring.getAllocatedBytes(); }
    void processBlock (juce::AudioBuffer<float>& buffer, int numSamples, int mode, float mix) noexcept;

private:
    double sr = 48000.0;
    LazyAudioBuffer ring;
    int ringSize = 4096;
    int writeIdx = 0;
    std::array<std::array<float, 3>, 2> apState {};
    StereoBiquad preEmphBiquad;
    std::array<float, 2> airLpState { 0.0f, 0.0f };
};

class AbbeyRoadAdtSteed
{
public:
    void prepare (double sampleRate);
    void reset() noexcept;
    void ensureAllocatedOffThread() { ring.ensureAllocatedOffThread(); }
    void reclaimRetiredOffThread() noexcept { ring.reclaimRetiredOffThread(); }
    bool isAllocRequested() const noexcept { return ring.isAllocRequested(); }
    size_t getAllocatedBytes() const noexcept { return ring.getAllocatedBytes(); }
    int getLookaheadSamples() const noexcept { return lookaheadSamples.load (std::memory_order_acquire); }

    // Delays dryBuf by lookaheadSamples (for PDC alignment) and outputs negative/positive modulated ADT signal
    // into adtOutBuf (pre-sized by caller) with optional EMI RS127 S.T.E.E.D. sculpting.
    void processDryAndAdt (juce::AudioBuffer<float>& dryBuf,
                           juce::AudioBuffer<float>& adtOutBuf,
                           int numSamples,
                           float offsetMs,
                           float rateHz,
                           float depth,
                           float steedEqAmt) noexcept;

    void applySteedFilter (juce::AudioBuffer<float>& buf, int numSamples, float steedEqAmt) noexcept;

private:
    double sr = 48000.0;
    std::atomic<int> lookaheadSamples { 1200 }; // 25 ms
    int ringSize = 4096;
    int writeIdx = 0;
    double lfoPhase = 0.0;
    LazyAudioBuffer ring;
    std::array<float, 2> steedHp { 0.0f, 0.0f };
    std::array<float, 2> steedLp { 0.0f, 0.0f };
    float cachedSteedHpC = 0.02f;
    float cachedSteedLpC = 0.59f;
    StereoBiquad rs127Bell;
};

class SatinTapeMechanics
{
public:
    void prepare (double sampleRate);
    void reset() noexcept;
    void processBlock (juce::AudioBuffer<float>& buffer,
                       int numSamples,
                       int ipsMode,
                       float azimuthMs,
                       float crosstalk,
                       bool dolbyA) noexcept;

private:
    double sr = 48000.0;
    int lastIps = -1;
    StereoBiquad headBump;
    std::array<float, 2> gapLp1 { 0.0f, 0.0f };
    std::array<float, 2> gapLp2 { 0.0f, 0.0f };
    std::array<float, 2> xtalkHp { 0.0f, 0.0f };
    std::array<float, 2> dolbyHpMid { 0.0f, 0.0f };
    std::array<float, 2> dolbyHpHigh { 0.0f, 0.0f };
    std::array<float, 2> dolbyEnvMid { 0.0f, 0.0f };
    std::array<float, 2> dolbyEnvHigh { 0.0f, 0.0f };
    static constexpr int kAzimRingSize = 128;
    std::array<std::array<float, kAzimRingSize>, 2> azimRing {};
    int azimWrite = 0;
};

// =============================================================================
// Issue #5: 3-Minute Rolling Memory Scanner (Chase Bliss Habit)
// =============================================================================

struct MemoryLabConfig
{
    bool memScanEnable = false;
    float memScanPos = 0.25f;      // 0..1 across recorded 3-minute history
    float memScanWander = 0.0f;    // 0..1 autonomous wander across history
    float memScanMix = 0.0f;       // 0..1 blend into tap input
    bool loopEditWindow = false;   // 300ms splice audition window
    float loopStartTrimMs = 0.0f;  // 0..300 ms inward start trim (1 ms steps)
    float loopEndTrimMs = 0.0f;    // 0..300 ms inward end trim (1 ms steps)
    bool midiPitchEnable = false;
    int midiPitchNote = 60;        // 24..96 (updated by MIDI note-on or APVTS)
    int midiPitchRoot = 60;        // 24..96
    int bufJumpMode = 0;           // 0=Off, 1=Quantized, 2=Random, 3=ReverseJump
    float bufJumpRate = 2.0f;      // 0.25..16.0 Hz
    float bufJumpProb = 0.5f;      // 0..1
};

class RollingMemoryScanner
{
public:
    struct HistoryBuffer
    {
        juce::AudioBuffer<float> audio;
        int totalSamples = 0;
        int writePos = 0;
        std::atomic<int> validSamples { 0 };
        double sampleRate = 48000.0;
    };

    void prepare (double sampleRate) noexcept;
    void setMaxSeconds (float seconds) noexcept { maxSeconds = juce::jlimit (2.0f, 180.0f, seconds); }
    // Must be called off the audio thread (e.g., message thread / AutomationPoller / test setup).
    void ensureAllocatedOffThread();
    // Safe to call off the audio thread when audio processing is stopped (prepareToPlay / releaseResources).
    void reclaimRetiredOffThread() noexcept;
    void clear() noexcept;
    bool isAllocated() const noexcept { return activeBuf.load (std::memory_order_acquire) != nullptr; }
    bool needsReallocForSampleRate() const noexcept;
    int getValidSamples() const noexcept;

    // Audio-thread safe (zero allocations). Records dry input and mixes scanned past audio into destBuf.
    void processAudioThread (const float* inL,
                             const float* inR,
                             float* destL,
                             float* destR,
                             int numSamples,
                             float scanPos,
                             float wander,
                             float mix) noexcept;

private:
    std::atomic<double> sr { 48000.0 };
    float maxSeconds = 180.0f;
    double wanderPhaseA = 0.0;
    double wanderPhaseB = 0.27;
    double smoothedDelaySamp = 0.0;
    juce::CriticalSection allocLock;
    std::shared_ptr<HistoryBuffer> ownedBuf;
    std::atomic<HistoryBuffer*> activeBuf { nullptr };
    std::vector<std::shared_ptr<HistoryBuffer>> retiredBufs;
};

// =============================================================================
// Issue #9: Granular Micro-Loops, Dropper/Trimmer, Cross-Tap Stretch Weave,
//           16-Step Gated Slicer & Sequential Tap Scanner
// =============================================================================

struct MicroLoopSlicerConfig
{
    float microLoopMs = 60.0f;    // 15..150 ms
    float microLoopMix = 0.0f;    // 0..1
    float dropperProb = 0.0f;     // 0..1 stochastic Hann-windowed dropout
    float trimmerAmt = 0.0f;      // 0..1 rhythmic tail-envelope trimming
    float stretchWeaveAmt = 0.0f; // 0..1 cross-tap time-stretched grain weaving
    int slicerMode = 0;           // 0=Off, 1=Pulse, 2=Trance, 3=Syncop, 4=Triplet, 5=Altern, 6=Ramp, 7=Random
    float slicerDepth = 0.0f;     // 0..1
    float slicerRateHz = 4.0f;    // 0.5..32 Hz
    int tapScannerMode = 0;       // 0=Off, 1=Forward, 2=Pendulum, 3=Random
    float tapScannerRateHz = 2.0f;// 0.25..16 Hz
};

class MicroLoopAndSlicerEngine
{
public:
    void prepare (double sampleRate);
    void reset() noexcept;
    void ensureMicroAllocatedOffThread() { microRing.ensureAllocatedOffThread(); }
    void ensureWeaveAllocatedOffThread() { weaveRingL.ensureAllocatedOffThread(); weaveRingR.ensureAllocatedOffThread(); }
    void reclaimRetiredOffThread() noexcept
    {
        microRing.reclaimRetiredOffThread();
        weaveRingL.reclaimRetiredOffThread();
        weaveRingR.reclaimRetiredOffThread();
    }
    bool isMicroAllocRequested() const noexcept { return microRing.isAllocRequested(); }
    bool isWeaveAllocRequested() const noexcept { return weaveRingL.isAllocRequested() || weaveRingR.isAllocRequested(); }
    size_t getAllocatedBytes() const noexcept
    {
        return microRing.getAllocatedBytes() + weaveRingL.getAllocatedBytes() + weaveRingR.getAllocatedBytes();
    }

    // Cross-tap stretch weaving (#9 Drolo Stamme[n] / Stretch Weaver):
    // Records each active tap into its own tiny weave ring and blends a 0.5x stretched Hann grain
    // pulled from the neighboring active tap. Zero audio-thread allocations.
    void processTapStretchWeave (int tapIndex,
                                 int activeTaps,
                                 juce::AudioBuffer<float>& tapBuf,
                                 int numSamples,
                                 float amount) noexcept;

    // Sequential Tap Scanner (#9 Montreal Assembly 856 / CT5):
    // Advances the active tap step clock and returns smooth [0..1] per-tap gate gains.
    void advanceTapScanner (int numSamples,
                            int activeTaps,
                            int mode,
                            float rateHz,
                            std::array<float, kMaxTaps>& outTapGains) noexcept;

    int getScannerCurrentTap() const noexcept { return scannerCurrentTap.load (std::memory_order_relaxed); }

    // Wet-bus granular micro-loop stutter (15..150 ms), Dropper, Trimmer & 16-step Gated Slicer.
    void processWetBlock (juce::AudioBuffer<float>& wetBuf,
                          int numSamples,
                          const MicroLoopSlicerConfig& cfg) noexcept;

private:
    float nextNoise01() noexcept;

    double sr = 48000.0;
    uint32_t rng = 0x2468ace1u;

    // 200ms stereo ring for 15..150ms granular micro-loop stutter
    LazyAudioBuffer microRing;
    int microRingSize = 9600;
    int microWriteIdx = 0;
    double microGrainPhase = 0.0;
    int microTargetAnchor = 0;
    int microFreezeAnchorA = 0;
    int microFreezeAnchorB = 0;
    int microRepeatCount = 0;

    // Dropper & Trimmer envelope state
    double dropClockPhase = 0.0;
    float dropTargetGain = 1.0f;
    float dropSmoothGain = 1.0f;
    float trimEnv = 0.0f;
    float trimGateTimer = 0.0f;

    // 16-step Gated Slicer state
    double slicerPhase = 0.0;
    int lastSlicerStep = -1;
    float slicerRandL = 1.0f;
    float slicerRandR = 1.0f;
    float slicerGainL = 1.0f;
    float slicerGainR = 1.0f;

    // Sequential Tap Scanner state
    double scannerPhase = 0.0;
    int scannerIdx = 0;
    int scannerDir = 1;
    std::array<float, kMaxTaps> scannerSmoothedGains {};
    std::atomic<int> scannerCurrentTap { 0 };

    // Cross-tap stretch weaving rings (16 taps x 2048 stereo samples ~ 256 KB total)
    static constexpr int kWeaveLen = 2048;
    LazyAudioBuffer weaveRingL; // kMaxTaps channels x kWeaveLen
    LazyAudioBuffer weaveRingR;
    std::array<int, kMaxTaps> weaveWriteIdx {};
    std::array<double, kMaxTaps> weavePhase {};
};

// =============================================================================
// Issue #10: Binson Echorec Dedicated Swell Bus Helper
// =============================================================================

class EchorecSwellBus
{
public:
    void prepare (double sampleRate);
    void reset() noexcept;
    void processAddToFeedback (juce::AudioBuffer<float>& fbBuf,
                               const juce::AudioBuffer<float>& swellSumBuf,
                               int numSamples,
                               float swellAmt) noexcept;

private:
    double sr = 48000.0;
    std::array<float, 2> hpState { 0.0f, 0.0f };
    std::array<float, 2> lpState { 0.0f, 0.0f };
};

// =============================================================================
// Issue #27: Karplus-Strong 1V/Oct & 16-Tap Modal Comb, Raw BBD Stages,
//            Spring-Tank Dispersion & Sub-Oscillator Tube Ensemble
// =============================================================================

struct CombBbdSpringConfig
{
    bool combEnable = false;
    int combMidiNote = 69;       // 24..96 (69 = A4 = 440 Hz)
    float combDecay = 0.84f;     // 0..0.985
    float combColor = 0.55f;     // 0..1 Karplus loop damping (0=dark wood, 1=bright string)
    float combGlimmer = 0.0f;    // 0..1 octave harmonic regeneration
    float combModalAmt = 0.0f;   // 0..1 16-tap harmonic/chord modal comb bank
    int bbdStages = 0;           // 0=Off, 1=128, 2=256, 3=512, 4=1024, 5=2048, 6=4096
    bool bbdAaBypass = false;    // bypass AA/reconstruction filter for raw ZOH aliasing
    float bbdClockBleed = 0.0f;  // 0..1 audible HSVCO clock whine
    int springMode = 0;          // 0=Off, 1=Pre, 2=Post
    float springAmt = 0.0f;      // 0..1 spring-tank dispersion
    float tubeEnsembleAmt = 0.0f;// 0..1 sub-oscillator vintage tube ensemble chorus

    // Polyphonic / MPE live MIDI chord voices (up to 4 simultaneous strings with per-voice bend/timbre/pressure)
    int polyVoiceCount = 0;
    std::array<float, 4> polyNotes { 69.0f, 69.0f, 69.0f, 69.0f };
    std::array<float, 4> polyTimbre { 0.0f, 0.0f, 0.0f, 0.0f };
    std::array<float, 4> polyPressure { 0.0f, 0.0f, 0.0f, 0.0f };
};

class KarplusModalCombEngine
{
public:
    static constexpr int kMaxCombVoices = 4;

    void prepare (double sampleRate);
    void reset() noexcept;
    void ensureAllocatedOffThread() { ringL.ensureAllocatedOffThread(); ringR.ensureAllocatedOffThread(); }
    void reclaimRetiredOffThread() noexcept { ringL.reclaimRetiredOffThread(); ringR.reclaimRetiredOffThread(); }
    bool isAllocRequested() const noexcept { return ringL.isAllocRequested() || ringR.isAllocRequested(); }
    size_t getAllocatedBytes() const noexcept { return ringL.getAllocatedBytes() + ringR.getAllocatedBytes(); }
    void processBlock (juce::AudioBuffer<float>& buffer, int numSamples, const CombBbdSpringConfig& cfg) noexcept;

private:
    double sr = 48000.0;
    LazyAudioBuffer ringL; // kMaxCombVoices x ringSize
    LazyAudioBuffer ringR; // kMaxCombVoices x ringSize
    int ringSize = 4096;
    int ringMask = 4095;
    int writeIdx = 0;
    int lastVoiceCount = 1;
    std::array<int, kMaxCombVoices> voiceValidSamples {};
    float smoothedVoiceScale = 1.0f;
    float cachedScaleSlew = 0.0026f;
    std::array<std::array<float, 2>, kMaxCombVoices> prevDelayed {};
    std::array<std::array<float, 2>, kMaxCombVoices> dcX1 {};
    std::array<std::array<float, 2>, kMaxCombVoices> dcY1 {};
};

class RawBbdStageEngine
{
public:
    void prepare (double sampleRate);
    void reset() noexcept;
    void processBlock (juce::AudioBuffer<float>& buffer,
                       int numSamples,
                       float delayMs,
                       int stagesChoice,
                       bool aaBypass,
                       float clockBleed) noexcept;

private:
    double sr = 48000.0;
    double clockAccum = 0.0;
    double bleedPhase = 0.0;
    std::array<float, 2> aaLp1 { 0.0f, 0.0f };
    std::array<float, 2> aaLp2 { 0.0f, 0.0f };
    std::array<float, 2> held { 0.0f, 0.0f };
    std::array<float, 2> recLp1 { 0.0f, 0.0f };
    std::array<float, 2> recLp2 { 0.0f, 0.0f };
};

class SpringTankAndEnsemble
{
public:
    void prepare (double sampleRate);
    void reset() noexcept;
    void ensureSpringAllocatedOffThread() { springApBuf.ensureAllocatedOffThread(); tankRing.ensureAllocatedOffThread(); }
    void ensureEnsembleAllocatedOffThread() { ensRing.ensureAllocatedOffThread(); }
    void reclaimRetiredOffThread() noexcept
    {
        springApBuf.reclaimRetiredOffThread();
        tankRing.reclaimRetiredOffThread();
        ensRing.reclaimRetiredOffThread();
    }
    bool isSpringAllocRequested() const noexcept { return springApBuf.isAllocRequested() || tankRing.isAllocRequested(); }
    bool isEnsembleAllocRequested() const noexcept { return ensRing.isAllocRequested(); }
    size_t getAllocatedBytes() const noexcept
    {
        return springApBuf.getAllocatedBytes() + tankRing.getAllocatedBytes() + ensRing.getAllocatedBytes();
    }
    void processSpring (juce::AudioBuffer<float>& buffer, int numSamples, float amount) noexcept;
    void processTubeEnsemble (juce::AudioBuffer<float>& buffer, int numSamples, float amount) noexcept;

private:
    static constexpr int kNumSpringAp = 8;
    static constexpr int kNumChirpAp = 16;
    double sr = 48000.0;
    LazyAudioBuffer springApBuf;
    std::array<int, kNumSpringAp> apOffset {};
    std::array<int, kNumSpringAp> apLen {};
    std::array<int, kNumSpringAp> apWrite {};
    std::array<std::array<float, kNumChirpAp>, 2> chirpState {};
    std::array<Adaa1Tanh, 2> springAdaa {};
    LazyAudioBuffer tankRing;
    int tankLen = 4096;
    int tankWrite = 0;
    std::array<float, 2> springHp { 0.0f, 0.0f };
    std::array<float, 2> springLp { 0.0f, 0.0f };
    float cachedSpringHpC = 0.02f;
    float cachedSpringLpC = 0.44f;

    LazyAudioBuffer ensRing;
    int ensLen = 2048;
    int ensWrite = 0;
    double ensPhaseA = 0.0;
    double ensPhaseB = 0.33;
    double subOctPhase = 0.0;
    std::array<Adaa1Tanh, 2> ensTubeAdaa {};
    std::array<bool, 2> subHigh { false, false };
    std::array<float, 2> subFlip { 1.0f, 1.0f };
    std::array<float, 2> subLp { 0.0f, 0.0f };
};

// =============================================================================
// Issue #28: Circuit-Bent CD-Skip/CMOS, Reel Splices/Genes/Spar, A-Law RAM/Blur,
//            Progressive Overdub Wear/Inertia & Dual-PT2399 Chaos + Chroma
// =============================================================================

struct CircuitBentReelConfig
{
    float cdSkipAmt = 0.0f;      // 0..1 clocked CD-skip stutter
    float cdSkipRateHz = 8.0f;   // 1..32 Hz
    float cmosBendAmt = 0.0f;    // 0..1 CMOS/PT2399 bit-hash bend
    int reelSplices = 1;         // 1..8 splice markers
    float geneSize = 0.45f;      // 0.05..1.0 microsound grain size
    float geneSlide = 0.0f;      // 0..1 position inside active splice
    float sparScatter = 0.0f;    // 0..1 bidirectional scatter & jitter (Attenurandomizer)
    int ramMode = 0;             // 0=Off, 1=8-Bit Lin, 2=A-Law G.711
    float ramScrub = 0.0f;       // 0..1 RAM address scrub
    float ramBend = 0.0f;        // 0..1 bit-flip corruption
    float halfSpeedBlur = 0.0f;  // 0..1 2x unfiltered half-speed blur
    float overdubWear = 0.0f;    // 0..1 progressive per-pass tape wear (feedback)
    float motorInertia = 0.0f;   // 0..1 flywheel inertia/stall slew
    float dualPtChaos = 0.0f;    // 0..1 dual-PT2399 cross-mod feedback chaos
    float chromaAmt = 0.0f;      // 0..1 wavefold + bitcrush feedback Chroma
};

class CircuitBentReelEngine
{
public:
    void prepare (double sampleRate);
    void reset() noexcept;
    void ensureAllocatedOffThread() { reelRing.ensureAllocatedOffThread(); }
    void reclaimRetiredOffThread() noexcept { reelRing.reclaimRetiredOffThread(); }
    bool isAllocRequested() const noexcept { return reelRing.isAllocRequested(); }
    size_t getAllocatedBytes() const noexcept { return reelRing.getAllocatedBytes(); }
    void processWetBlock (juce::AudioBuffer<float>& wetBuf, int numSamples, const CircuitBentReelConfig& cfg) noexcept;
    void processFeedbackBlock (juce::AudioBuffer<float>& fbBuf, int numSamples, const CircuitBentReelConfig& cfg) noexcept;

private:
    float nextNoise01() noexcept;
    static float quantizeALaw (float x, float bitFlipProb, uint32_t& rngState) noexcept;

    double sr = 48000.0;
    uint32_t rng = 0x9e3779b9u;
    LazyAudioBuffer reelRing;
    int reelSize = 96000;
    int reelWrite = 0;

    // CD-skip state
    double cdPhase = 0.0;
    int cdSkipAnchor = 0;
    int cdSkipLen = 1024;
    int cdSkipReadOff = 0;
    bool cdSkipping = false;

    // Morphagene gene/splice microsound state
    double genePhase = 0.0;
    double geneDirA = 1.0;
    double geneDirB = 1.0;
    float geneJitterOffA = 0.0f;
    float geneJitterOffB = 0.0f;

    // Half-speed blur & motor inertia state
    double halfSpeedRead = 0.0;
    float inertiaVel = 1.0f;
    float inertiaLag = 0.0f;

    // Progressive overdub wear & Dual-PT2399 cross-mod feedback state
    std::array<float, 2> wearLp { 0.0f, 0.0f };
    std::array<Adaa1Tanh, 2> wearAdaa {};
    std::array<Adaa1SinFold, 2> chromaAdaa {};
    double ptPhaseA = 0.0;
    double ptPhaseB = 0.41;
    std::array<float, 2> ptHeld { 0.0f, 0.0f };
    float ptClockAccumA = 0.0f;
    float ptClockAccumB = 0.0f;
};

// =============================================================================
// Issue #29 (Taps & Portals): Per-Tap 5-Mode Note-Tuned Pitch Bank,
//           3x Arbitrary/Nested Tap->Tap Portals, Feedback Noise Gate & Return Delay
// =============================================================================

class TapPitchResBank
{
public:
    void prepare (double sampleRate);
    void reset() noexcept;
    void ensureCombAllocatedOffThread() { tapCombL.ensureAllocatedOffThread(); tapCombR.ensureAllocatedOffThread(); }
    void reclaimRetiredOffThread() noexcept { tapCombL.reclaimRetiredOffThread(); tapCombR.reclaimRetiredOffThread(); }
    bool isCombAllocRequested() const noexcept { return tapCombL.isAllocRequested() || tapCombR.isAllocRequested(); }
    size_t getAllocatedBytes() const noexcept { return tapCombL.getAllocatedBytes() + tapCombR.getAllocatedBytes(); }

    // mode: 0=Off, 1=WideBPF, 2=NarrowBPF, 3=Comb, 4=FreqShft, 5=ToneGen
    void processTap (int tapIndex,
                     juce::AudioBuffer<float>& tapBuf,
                     int numSamples,
                     int mode,
                     float mix,
                     float targetFreqHz,
                     float rootFreqHz) noexcept;

private:
    double sr = 48000.0;
    std::array<StereoBiquad, kMaxTaps> bpFilters;
    std::array<float, kMaxTaps> lastFreqHz {};
    std::array<int, kMaxTaps> lastMode {};
    std::array<StereoHilbertShifter, kMaxTaps> tapHilbert;
    std::array<double, kMaxTaps> tonePhase {};
    std::array<float, kMaxTaps> toneEnv {};
    float cachedToneAtt = 0.995f;
    float cachedToneRel = 0.9998f;
    int tapCombLen = 2048; // Power-of-2 scaled with sampleRate (2048 @ 48k, 4096 @ 96k, 8192 @ 192k)
    LazyAudioBuffer tapCombL; // kMaxTaps x tapCombLen
    LazyAudioBuffer tapCombR;
    std::array<int, kMaxTaps> tapCombWrite {};
};

class FeedbackGateAndReturnDelay
{
public:
    void prepare (double sampleRate);
    void reset() noexcept;
    void ensureAllocatedOffThread() { retRing.ensureAllocatedOffThread(); }
    void reclaimRetiredOffThread() noexcept { retRing.reclaimRetiredOffThread(); }
    bool isAllocRequested() const noexcept { return retRing.isAllocRequested(); }
    size_t getAllocatedBytes() const noexcept { return retRing.getAllocatedBytes(); }

    void processBlock (juce::AudioBuffer<float>& fbBuf,
                       int numSamples,
                       float gateThreshDb,
                       float gateHoldMs,
                       float gateRelMs,
                       float returnDelayMs,
                       float returnFeel,
                       const juce::AudioBuffer<float>* gateKeyBuf = nullptr) noexcept;

private:
    double sr = 48000.0;
    float gateEnv = 0.0f;
    float gateGain = 1.0f;
    int gateHoldSamplesLeft = 0;

    LazyAudioBuffer retRing;
    int retRingSize = 52800;
    int retWriteIdx = 0;
    int retValidSamples = 0;
    float smoothedRetDelay = 0.0f;
};
