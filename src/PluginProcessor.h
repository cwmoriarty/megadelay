#pragma once

#include "DelayEngine.h"
#include "ZoneCLabDsp.h"
#include "PedalRigs.h"
#include "ClapModParameter.h"
#include <juce_audio_processors/juce_audio_processors.h>
#if HAS_CLAP_JUCE_EXTENSIONS
 #ifdef None
  #undef None
 #endif
 #include <clap-juce-extensions/clap-juce-extensions.h>
#endif
#include <array>
#include <atomic>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

class MegaDelayProcessor : public juce::AudioProcessor
#if HAS_CLAP_JUCE_EXTENSIONS
                         , public clap_juce_extensions::clap_properties
                         , public clap_juce_extensions::clap_juce_audio_processor_capabilities
#endif
{
public:
    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();

    MegaDelayProcessor();
    ~MegaDelayProcessor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    void reset() override;
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;

    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlockBypassed (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    bool supportsMPE() const override { return true; }
    double getTailLengthSeconds() const override;

    int getNumPrograms() override;
    int getCurrentProgram() override;
    void setCurrentProgram (int index) override;
    void resetToInitPatch();
    const juce::String getProgramName (int index) override;
    void changeProgramName (int index, const juce::String& newName) override;
    static int getFactoryPresetCount() noexcept;
    static juce::String getFactoryPresetDisplayName (int index);

#if HAS_CLAP_JUCE_EXTENSIONS
    bool supportsPresetLoad() const noexcept override { return true; }
    bool presetLoadFromLocation (uint32_t location_kind, const char* location, const char* load_key) noexcept override;

    bool supportsParamIndication() const noexcept override { return true; }
    void paramIndicationSetMapping (const juce::RangedAudioParameter& param,
                                    bool has_mapping,
                                    const juce::Colour* colour,
                                    const juce::String& label,
                                    const juce::String& description) noexcept override;
    void paramIndicationSetAutomation (const juce::RangedAudioParameter& param,
                                       uint32_t automation_state,
                                       const juce::Colour* colour) noexcept override;

    bool supportsRemoteControls() const noexcept override { return true; }
    uint32_t remoteControlsPageCount() noexcept override { return 4u; }
    bool remoteControlsPageFill (uint32_t pageIndex,
                                 juce::String& sectionName,
                                 uint32_t& pageID,
                                 juce::String& pageName,
                                 std::array<juce::AudioProcessorParameter*, CLAP_REMOTE_CONTROLS_COUNT>& params) noexcept override;
#endif

    struct ParamVisualIndication
    {
        float modOffsetNorm = 0.0f;
        bool hasMapping = false;
        uint32_t mappingColourArgb = 0u;
        uint32_t automationState = 0u;
        uint32_t automationColourArgb = 0u;
    };

    ParamVisualIndication getParamVisualIndication (const juce::String& paramId) const noexcept;
    bool hasAnyActiveModulationOrIndication() const noexcept;
    bool hasAnyClapVisualState() const noexcept
    {
        return activeClapModCount.load (std::memory_order_acquire) > 0
            || cachedAnyIndication.load (std::memory_order_acquire);
    }
    uint64_t getClapModRevision() const noexcept { return clapModRevision.load (std::memory_order_acquire); }
    uint64_t getParamIndicationRevision() const noexcept { return paramIndicationRevision.load (std::memory_order_acquire); }
    void resetAllClapModulation() noexcept;

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState& getAPVTS() noexcept { return apvts; }
    juce::AudioPluginFormatManager& getFormatManager() noexcept;
    juce::KnownPluginList& getKnownPlugins() noexcept;
    juce::File getDeadMansPedalFile() const;
    juce::File getLoadCrashPedalFile() const;
    void setLoadCrashPedalOverrideForTest (const juce::File& file);
    void setSafeLoadModeForTest (bool enabled) noexcept { safeLoadForceForTest.store (enabled, std::memory_order_release); }
    bool wasSafeLoadTriggered() const noexcept { return safeLoadTriggered.load (std::memory_order_acquire); }
    juce::File getAppDataDir() const;
    void saveKnownPluginsCache() const;
    void startDefaultPluginScanIfEmpty();

    bool isPluginEnabledForLoad (const juce::PluginDescription& desc) const;
    void setPluginEnabledForLoad (const juce::PluginDescription& desc, bool enabled);
    static bool pluginMatchesFilter (const juce::PluginDescription& desc, const juce::String& filterText);
    juce::Array<juce::PluginDescription> getFilteredKnownPlugins (const juce::String& filterText = {},
                                                                  bool onlyEnabled = true) const;
    bool scanPluginFileSafely (const juce::File& file,
                               juce::OwnedArray<juce::PluginDescription>& outFound,
                               juce::String* errorOut = nullptr,
                               int timeoutMs = 12000);
    void scanPluginFileAsync (const juce::File& file,
                              std::function<void (bool ok, juce::Array<juce::PluginDescription> found, juce::String error)> onComplete,
                              int timeoutMs = 12000);

    static constexpr int kGlobalSlotFeedback = 0;
    static constexpr int kGlobalSlotMasterWet = 1;
    static constexpr int kGlobalSlotOdd = 2;  // Odd 1-based taps (T1, T3, T5, ... = 0-based i % 2 == 0)
    static constexpr int kGlobalSlotEven = 3; // Even 1-based taps (T2, T4, T6, ... = 0-based i % 2 == 1)
    static constexpr int kNumGlobalSlots = 4;

    Layer3TapStrip& getTap (int index) noexcept { return taps[static_cast<size_t> (index)]; }
    const Layer3TapStrip& getTap (int index) const noexcept { return taps[static_cast<size_t> (index)]; }
    HostedSlot& getSlot (int index) noexcept { return taps[static_cast<size_t> (index)].getSlot(); }
    HostedSlot& getGlobalSlot (int slotIndex) noexcept { return globalSlots[static_cast<size_t> (juce::jlimit (0, kNumGlobalSlots - 1, slotIndex))]; }
    const HostedSlot& getGlobalSlot (int slotIndex) const noexcept { return globalSlots[static_cast<size_t> (juce::jlimit (0, kNumGlobalSlots - 1, slotIndex))]; }
    DeletionPool& getDeletionPool() noexcept { return deletionPool; }

    bool loadPluginOnTap (int tapIndex, const juce::PluginDescription& desc, juce::String* errorOut = nullptr);
    void clearPluginOnTap (int tapIndex);
    bool loadPluginOnGlobalSlot (int slotIndex, const juce::PluginDescription& desc, juce::String* errorOut = nullptr);
    void clearPluginOnGlobalSlot (int slotIndex);
    bool hasActiveGlobalInserts() const noexcept;
    bool isGlobalSlotSleeping (int slotIndex) const noexcept;
    float getGlobalSlotCpuPercent (int slotIndex) const noexcept;
    size_t getGlobalSlotMemoryBytes (int slotIndex) const noexcept;
    int getGlobalSlotMacroParamIndex (int slotIndex) const noexcept;
    void setGlobalSlotMacroParamIndex (int slotIndex, int paramIndex) noexcept;
    float getGlobalSlotMacroMin (int slotIndex) const noexcept;
    float getGlobalSlotMacroMax (int slotIndex) const noexcept;
    void panic() noexcept { safety.triggerPanic(); }

    int getActiveTapCount() const noexcept;
    void setActiveTapCount (int count);
    bool isAutoScanning() const noexcept;

    float consumeOutputPeakLinear() noexcept { return safety.consumeOutputPeakLinear(); }
    std::pair<float, float> consumeInputPeaksLinear() noexcept
    {
        return { inputPeakLinearL.exchange (0.0f, std::memory_order_acq_rel),
                 inputPeakLinearR.exchange (0.0f, std::memory_order_acq_rel) };
    }
    std::pair<float, float> consumeOutputPeaksLinear() noexcept { return safety.consumeOutputPeaksLinear(); }
    float consumeGainReductionDb() noexcept { return safety.consumeGainReductionDb(); }
    float consumeDuckGainReductionDb() noexcept { return safety.consumeDuckGainReductionDb(); }

    static constexpr int kTapeVisBins = 64;
    void copyTapeSignalHistory (float* dst, int count) const noexcept;

    void setAllTapsSerialBlend (float blend);
    bool areAllActiveTapsSerial() const noexcept;
    float getTapSerialBlend (int tapIndex) const noexcept;
    void setTapSerialBlendParam (int tapIndex, float blend);

    bool isFeedbackAllTaps() const noexcept;
    void setFeedbackAllTaps (bool allTaps);

    void setMomentaryRubber (bool held) noexcept { momentaryRubber.store (held, std::memory_order_relaxed); }
    void setMomentaryBrake (bool held) noexcept  { momentaryBrake.store (held, std::memory_order_relaxed); }
    void setMomentaryWarp (bool held) noexcept   { momentaryWarp.store (held, std::memory_order_relaxed); }
    void setMomentaryFsrDrop (bool held) noexcept { momentaryFsrDrop.store (held, std::memory_order_relaxed); }
    bool isMomentaryRubber() const noexcept { return momentaryRubber.load (std::memory_order_relaxed); }
    bool isMomentaryWarp() const noexcept   { return momentaryWarp.load (std::memory_order_relaxed); }

    void applyVstMacroEscalation (float macroNormalized);
    void pollVstMacroAutomation();
    int getTapMacroParamIndex (int tapIndex) const noexcept;
    void setTapMacroParamIndex (int tapIndex, int paramIndex) noexcept;
    float getTapMacroMin (int tapIndex) const noexcept;
    float getTapMacroMax (int tapIndex) const noexcept;
    bool hasActiveTapZoneBEffects (int tapIndex) const noexcept;
    bool hasActiveGlobalZoneBEffects() const;
    bool hasActiveTapShapeSettings() const noexcept;
    bool hasActiveLooperSettings() const noexcept;
    bool hasActiveTempoSettings() const noexcept;
    bool hasActiveToneSettings() const noexcept;
    bool hasActiveWearSettings() const noexcept;
    bool hasActiveHarmonySettings() const;
    bool hasActiveClockModSettings() const noexcept;
    bool hasActiveSpectralFxSettings() const noexcept;
    bool hasActiveZoneCLabSettings() const noexcept;

    // Zone C Physics & Memory Lab helpers (#4, #5)
    void ensureMemoryScanReady();
    bool isMemoryScanEnabled() const noexcept;
    bool isMemoryScanAllocated() const noexcept { return rollingMemory.isAllocated(); }
    bool needsMemoryScanRealloc() const noexcept { return rollingMemory.needsReallocForSampleRate(); }
    int getRollingMemoryValidSamples() const noexcept { return rollingMemory.getValidSamples(); }
    void setRollingMemoryMaxSecondsForTest (float seconds) noexcept { rollingMemory.setMaxSeconds (seconds); }
    int getBufferJumpCount() const noexcept { return clock.getBufferJumpCount(); }
    int getTapScannerCurrentTap() const noexcept { return microSlicer.getScannerCurrentTap(); }

    void syncReportedLatencyOnMessageThread();
    void ensureActiveLazyBuffersOffThread();
    void serviceLazyBufferRequestsOffThread();
    void reclaimLazyBuffersOffThread() noexcept;
    size_t getLazyBufferBytes() const noexcept;
    uint64_t getStateRevision() const noexcept { return stateRevision.load (std::memory_order_acquire); }
    uint64_t getRigVersion() const noexcept { return rigVersion.load (std::memory_order_acquire); }
    uint64_t getMidiMapVersion() const noexcept { return midiMapVersion.load (std::memory_order_acquire); }
    void registerEditorOpen() noexcept { activeEditorCount.fetch_add (1, std::memory_order_relaxed); }
    void registerEditorClosed() noexcept { activeEditorCount.fetch_sub (1, std::memory_order_relaxed); }

    // Zone C (#10): Clocked 8-Snapshot Sequencer & Per-Knob "Robot" Modulators
    static constexpr int kNumSeqSlots = 8;
    static constexpr int kNumRobots = 2;
    void captureSeqSnapshot (int slotIndex);
    bool hasSeqSnapshot (int slotIndex) const;
    void recallSeqSnapshot (int slotIndex);
    void populateDefaultSeqSnapshots();
    int getSeqCurrentStep() const noexcept { return seqCurrentStep.load (std::memory_order_acquire); }
    void advanceSequencerSteps (int steps = 1);
    void setRobotCustomParamId (int slotIndex, const juce::String& paramId);
    juce::String getRobotCustomParamId (int slotIndex) const;
    static juce::String getRobotTargetParamId (int choiceIndex);
    void pollSequencerAndRobots (double dtSec = 1.0 / 30.0);

    // Zone C (#29): Global /2 & x2 rhythmic density scaling & Portal matrix constants
    static constexpr int kNumPortals = 3;
    void scaleBaseTimeByFactor (float factor);

    // DAW Tempo Sync & Manual Tap Tempo (#3)
    bool isTempoSyncEnabled() const noexcept;
    bool hasValidHostBpm() const noexcept { return hostBpmValid.load (std::memory_order_acquire); }
    double getActiveHostBpm() const noexcept { return lastHostBpm.load (std::memory_order_relaxed); }
    float getEffectiveBaseTimeMs() const noexcept;
    float recordTapTempo (double timestampSec, int localTapIndex = 0);
    float triggerTapTempo (int localTapIndex = 0);
    void resetTapTempoHistory() noexcept;

    // Audio-Strummed Tap Pattern Capture (#3)
    void armStrumCapture (bool armed) noexcept;
    bool isStrumCaptureArmed() const noexcept
    {
        const int st = strumState.load (std::memory_order_acquire);
        return st == static_cast<int> (StrumState::ArmRequested)
            || st == static_cast<int> (StrumState::Armed);
    }
    bool commitPendingStrumCapture();

    // Tapographic Velocity-Sensitive Tap Entry & 4 Morphable Banks (#26)
    static constexpr int kNumTapoBanks = 4;
    void clearTapographicSession() noexcept;
    int recordTapographicHit (float velocity01, double timestampSec);
    void storeTapographicBank (int bankIndex);
    bool recallTapographicBank (int bankIndex);
    bool hasTapographicBank (int bankIndex) const;

    // Hybrid P/S Routing Pattern Presets & Tap Polarity Matrix (#11, #26)
    void applyRoutingPattern (int patternIndex);
    void randomizeSerialPattern (uint32_t seed = 0u);
    void applyTapPolarityPreset (int presetIndex);

    // Note-Triggered S&H Freeze count diagnostic (#11)
    int getShCaptureCount() const noexcept { return clock.getShCaptureCount(); }
    float getEnvWarpLevel() const noexcept { return clock.getEnvWarpLevel(); }
    int getSpliceClickCount() const noexcept { return clock.getSpliceClickCount(); }
    float getTapCurrentDelaySamples (int tapIndex) const noexcept { return routing.getCurrentDelaySamples (tapIndex); }

    // A/B State Morph Snapshots
    void captureMorphSnapshot (int slotIndex);
    bool hasMorphSnapshot (int slotIndex) const;
    void applyMorphPosition (float morphNormalized);
    void pollMorphAutomation();

    // Continuous 4-Slot Meta-Preset Scan (#26)
    static constexpr int kNumMetaSlots = 4;
    void captureMetaSnapshot (int slotIndex);
    bool hasMetaSnapshot (int slotIndex) const;
    void populateDefaultMetaSnapshots();
    void applyMetaScanPosition (float scanNormalized);
    void pollMetaScanAutomation();

    // Hardware Pedal Rigs (Levels 1 & 2: voiced circuit profiles, core-parameter lock, 4 automatable macros)
    static constexpr int kNumRigMacros = 4;
    int getNumPedalRigs() const noexcept { return PedalRigs::getBuiltInRigCount(); }
    juce::String getPedalRigName (int rigIndex) const;
    juce::String getPedalRigCategory (int rigIndex) const;
    juce::String getActiveRigCategory() const;
    RigDefinition getPedalRigDefinition (int rigIndex) const;
    RigDefinition getActiveRigDefinition() const;
    int getActiveRigIndex() const noexcept { return activeRigIndex.load (std::memory_order_acquire); }
    bool hasActiveRig() const;
    bool isCustomRigProfileActive() const;
    void loadPedalRig (int rigIndex);
    void setCustomRigProfile (const RigDefinition& profile);
    void clearActiveRig();
    void applyRigMacros();
    void applySingleRigMacro (int macroIndex, float normVal);
    void pollRigMacroAutomation();
    bool isPresetLockCoreEnabled() const noexcept;
    void setPresetLockCore (bool locked);
    void randomizeParameters (bool mutateOnly, uint32_t seed = 0u);
    int getRigQuickRoutingMode() const noexcept; // 0=Par, 1=PingPong, 2=Ser
    void setRigQuickRoutingMode (int mode);

    // Selected tap index used by Local Tap Tempo mode
    void setSelectedTapForTempo (int tapIndex) noexcept { selectedTapForTempo.store (juce::jlimit (0, kMaxTaps - 1, tapIndex), std::memory_order_relaxed); }
    int getSelectedTapForTempo() const noexcept { return selectedTapForTempo.load (std::memory_order_relaxed); }

    // A/B Compare slots (instant parameter/rig/tap-name compare without reloading hosted plugins)
    int getActiveCompareSlot() const noexcept { return activeCompareSlot.load (std::memory_order_acquire); }
    void switchCompareSlot (int slotIndex);
    void copyCompareSlotToOther();

    // Undo / Redo history (coalesced message-thread state snapshots, max 64 entries)
    bool canUndo() const;
    bool canRedo() const;
    bool performUndo();
    bool performRedo();
    void recordUndoCheckpointNow();
    void pollUndoTracker();

    // MIDI Learn & Expression Pedal CC Mapping (RT-safe audio capture + message-thread apply, XML persisted)
    struct MidiCcMapping
    {
        int ccNumber = 1;       // 0..127 (e.g. 1=ModWheel, 11=Expression, 64=Sustain)
        int channel = 0;        // 0 = Omni, 1..16 = specific MIDI channel
        juce::String targetId;  // APVTS param ID OR "__warp", "__rubber", "__brake"
        float minVal = 0.0f;    // normalized [0..1]
        float maxVal = 1.0f;    // normalized [0..1]
        bool invert = false;
    };

    std::vector<MidiCcMapping> getMidiMappings() const;
    void addOrUpdateMidiMapping (const MidiCcMapping& mapping);
    void removeMidiMappingAt (int index);
    void removeMidiMappingsForTarget (const juce::String& targetId);
    void clearMidiMappings();
    bool hasMidiMappings() const;
    void startMidiLearn (const juce::String& targetId);
    void cancelMidiLearn();
    bool isMidiLearning() const;
    juce::String getMidiLearnTargetId() const;
    int getLastReceivedMidiCc() const noexcept { return lastMidiCcNumber.load (std::memory_order_relaxed); }
    float getLastReceivedMidiCcValue() const noexcept { return lastMidiCcValue.load (std::memory_order_relaxed); }
    int getActivePolyVoiceCount() const noexcept { return activePolyVoiceCount.load (std::memory_order_relaxed); }
    int getActivePolyMidiNote (int voiceIdx) const noexcept
    {
        return (voiceIdx >= 0 && voiceIdx < kMaxPolyVoices)
                   ? activePolyMidiNotes[static_cast<size_t> (voiceIdx)].load (std::memory_order_relaxed)
                   : -1;
    }
    void pollMidiMappings();
    static juce::String getMidiTargetDisplayName (const juce::String& targetId);

    // User Presets (.mdpreset) on disk
    static juce::File getDefaultUserPresetsDirectory();
    juce::File getUserPresetsDirectory() const;
    void setUserPresetsDirectoryForTest (const juce::File& dir);
    juce::Array<juce::File> getUserPresetFiles() const;
    bool saveUserPreset (const juce::String& presetName, juce::File* outFile = nullptr);
    bool saveUserPresetToFile (const juce::File& file, const juce::String& displayNameOverride = {});
    bool loadUserPresetFromFile (const juce::File& file);
    bool deleteUserPreset (const juce::File& file);
    bool isUserPresetActive() const;
    juce::File getActiveUserPresetFile() const;
    juce::String getActivePresetDisplayName() const;

    // Persistent favorites for Preset & Rig Browser
    bool isPresetFavorite (const juce::String& presetKey) const;
    void togglePresetFavorite (const juce::String& presetKey);

    bool getStackVerticalPref() const noexcept { return stackVerticalPref.load (std::memory_order_acquire); }
    void setStackVerticalPref (bool vertical) noexcept { stackVerticalPref.store (vertical, std::memory_order_release); }

    float getUiZoomFactor() const noexcept { return uiZoomFactor.load (std::memory_order_acquire); }
    void setUiZoomFactor (float zoom, bool persist = true);
    bool isLightThemeEnabled() const noexcept;
    void setLightThemeEnabled (bool light, bool persist = true);

    juce::String getTapCustomName (int tapIndex) const;
    void setTapCustomName (int tapIndex, const juce::String& newName);

    // Tap strip copy/paste, swap/reorder, and reset (undo-tracked, preserves hosted plugins)
    void copyTapStrip (int tapIndex);
    bool hasTapStripClipboard() const;
    void pasteTapStrip (int tapIndex, bool includePlugin = true);
    void swapTapStrips (int indexA, int indexB);
    void moveTapStrip (int fromIndex, int toIndex);
    void resetTapStrip (int tapIndex);

    double getPreparedSampleRate() const noexcept { return preparedSampleRate.load (std::memory_order_acquire); }
    bool isTapUsingFreeTime (int index) const noexcept;
    void setTapFreeDelayMs (int index, float delayMs);
    void clearTapFreeTime (int index, bool wrapGesture = true);
    float getTapEffectiveDelayMs (int index) const noexcept;
    float getTapTaperedGain (int index) const noexcept;
    float getTapCpuPercent (int index) const noexcept;
    size_t getTapMemoryBytes (int index) const noexcept;

    // Cheap fingerprint of everything the timeline / routing views draw (parameters, tap names,
    // sleeping and plugin state). The editor repaints only when this changes or audio is moving.
    // includeStats also folds in the CPU % / RAM text shown by the routing view.
    uint64_t getVisualStateHash (bool includeStats) const noexcept;

private:
    struct RawGlobalParams
    {
        std::atomic<float>* timeMs = nullptr;
        std::atomic<float>* feedback = nullptr;
        std::atomic<float>* mix = nullptr;
        std::atomic<float>* killDry = nullptr;
        std::atomic<float>* trails = nullptr;
        std::atomic<float>* fbAllTaps = nullptr;
        std::atomic<float>* numTaps = nullptr;

        // Zone B Global
        std::atomic<float>* spacingMode = nullptr;
        std::atomic<float>* taper = nullptr;
        std::atomic<float>* drag = nullptr;
        std::atomic<float>* preampModel = nullptr;
        std::atomic<float>* preampDrive = nullptr;
        std::atomic<float>* inputSwell = nullptr;
        std::atomic<float>* dacModel = nullptr;
        std::atomic<float>* clockMult = nullptr;
        std::atomic<float>* duck = nullptr;
        std::atomic<float>* sidechainExt = nullptr;
        std::atomic<float>* fbComp = nullptr;
        std::atomic<float>* freeze = nullptr;
        std::atomic<float>* delayOff = nullptr;
        std::atomic<float>* vstMacro = nullptr;
        std::atomic<float>* xoverMode = nullptr;
        std::atomic<float>* xoverFreq = nullptr;
        std::atomic<float>* stereoMode = nullptr;
        std::atomic<float>* stereoWidth = nullptr;
        std::atomic<float>* grooveSwing = nullptr;
        std::atomic<float>* grooveFeel = nullptr;
        std::atomic<float>* tapSpread = nullptr;
        std::atomic<float>* tapSkew = nullptr;
        std::atomic<float>* tapRandom = nullptr;
        std::atomic<float>* freezeMode = nullptr;
        std::atomic<float>* loopHalfSpeed = nullptr;
        std::atomic<float>* loopReverse = nullptr;
        std::atomic<float>* eraMode = nullptr;
        std::atomic<float>* echoDensity = nullptr;
        std::atomic<float>* abMorph = nullptr;

        // Zone B Expansion (#1, #2, #3, #11, #26)
        std::atomic<float>* tempoSync = nullptr;
        std::atomic<float>* tapTempoMode = nullptr;
        std::atomic<float>* accentCurve = nullptr;
        std::atomic<float>* accentDepth = nullptr;
        std::atomic<float>* delaySlewMs = nullptr;
        std::atomic<float>* rubberSlewMs = nullptr;
        std::atomic<float>* mashAmount = nullptr;

        std::atomic<float>* scaleMode = nullptr;
        std::atomic<float>* scaleRoot = nullptr;
        std::atomic<float>* octSubMix = nullptr;
        std::atomic<float>* octUp1Mix = nullptr;
        std::atomic<float>* octUp2Mix = nullptr;

        std::atomic<float>* fbEqFreq = nullptr;
        std::atomic<float>* fbEqQ = nullptr;
        std::atomic<float>* fbEqGainDb = nullptr;
        std::atomic<float>* tiltEqDb = nullptr;
        std::atomic<float>* sweepRateHz = nullptr;
        std::atomic<float>* sweepDepth = nullptr;
        std::atomic<float>* autopanRateHz = nullptr;
        std::atomic<float>* autopanDepth = nullptr;
        std::atomic<float>* diffSize = nullptr;
        std::atomic<float>* diffModRate = nullptr;
        std::atomic<float>* diffModDepth = nullptr;
        std::atomic<float>* slurmAmt = nullptr;
        std::atomic<float>* recPanAmt = nullptr;
        std::atomic<float>* stereoRatio = nullptr;
        std::atomic<float>* stereoSpreadMs = nullptr;
        std::atomic<float>* wetPhaseMode = nullptr;

        std::atomic<float>* psModMode = nullptr;
        std::atomic<float>* psModRateHz = nullptr;
        std::atomic<float>* psModDepth = nullptr;
        std::atomic<float>* loopTopology = nullptr;
        std::atomic<float>* shThreshold = nullptr;
        std::atomic<float>* looperPostFx = nullptr;
        std::atomic<float>* tapeAge = nullptr;
        std::atomic<float>* driveNoise = nullptr;
        std::atomic<float>* companderOn = nullptr;

        std::atomic<float>* envFollowTarget = nullptr;
        std::atomic<float>* envFollowDepth = nullptr;
        std::atomic<float>* fbPolarity = nullptr;
        std::atomic<float>* crossFeedback = nullptr;
        std::atomic<float>* leftClockDiv = nullptr;
        std::atomic<float>* rightClockDiv = nullptr;
        std::atomic<float>* timeChangeMode = nullptr;
        std::atomic<float>* metaScan = nullptr;

        // Zone C Wave 1 (#6 Clock Mod, #7 Tape Distress/Degrade, #8 Spectral FX)
        std::atomic<float>* clockModWave = nullptr;
        std::atomic<float>* clockModRate = nullptr;
        std::atomic<float>* clockModDepth = nullptr;
        std::atomic<float>* clockModShape = nullptr;
        std::atomic<float>* clockModRand = nullptr;
        std::atomic<float>* clockModGlide = nullptr;
        std::atomic<float>* overModScale = nullptr;
        std::atomic<float>* vcoFactor = nullptr;
        std::atomic<float>* selfFmAmt = nullptr;
        std::atomic<float>* clockModStereoPhase = nullptr;

        // Hardware Pedal Rigs (Lock Core + 4 automatable macro knobs)
        std::atomic<float>* presetLockCore = nullptr;
        std::array<std::atomic<float>*, 4> rigMacros {};

        std::atomic<float>* envWarpAmt = nullptr;
        std::atomic<float>* envWarpThresh = nullptr;
        std::atomic<float>* envWarpRunaway = nullptr;
        std::atomic<float>* degradeAmt = nullptr;
        std::atomic<float>* bitCrushBits = nullptr;
        std::atomic<float>* vhsScrape = nullptr;
        std::atomic<float>* burnTape = nullptr;
        std::atomic<float>* revTremAmt = nullptr;
        std::atomic<float>* spliceClick = nullptr;

        std::atomic<float>* freqShiftHz = nullptr;
        std::atomic<float>* freqShiftMode = nullptr;
        std::atomic<float>* freqShiftMix = nullptr;
        std::atomic<float>* ghostAmt = nullptr;
        std::atomic<float>* ghostDetuneHz = nullptr;
        std::atomic<float>* spectralModMode = nullptr;
        std::atomic<float>* spectralModRate = nullptr;
        std::atomic<float>* spectralModDepth = nullptr;
        std::atomic<float>* spectralModFb = nullptr;
        std::atomic<float>* magicAmt = nullptr;

        // Zone C (#4 Physics Lab & #5 Memory Lab)
        std::atomic<float>* playheadPitchMode = nullptr;
        std::atomic<float>* cooperMode = nullptr;
        std::atomic<float>* cooperMix = nullptr;
        std::atomic<float>* adtEnable = nullptr;
        std::atomic<float>* adtOffsetMs = nullptr;
        std::atomic<float>* adtRateHz = nullptr;
        std::atomic<float>* adtDepth = nullptr;
        std::atomic<float>* steedEqAmt = nullptr;
        std::atomic<float>* satinIps = nullptr;
        std::atomic<float>* satinAzimuthMs = nullptr;
        std::atomic<float>* satinCrosstalk = nullptr;
        std::atomic<float>* satinDolbyA = nullptr;

        std::atomic<float>* memScanEnable = nullptr;
        std::atomic<float>* memScanPos = nullptr;
        std::atomic<float>* memScanWander = nullptr;
        std::atomic<float>* memScanMix = nullptr;
        std::atomic<float>* loopEditWindow = nullptr;
        std::atomic<float>* loopStartTrimMs = nullptr;
        std::atomic<float>* loopEndTrimMs = nullptr;
        std::atomic<float>* midiPitchEnable = nullptr;
        std::atomic<float>* midiPitchNote = nullptr;
        std::atomic<float>* midiPitchRoot = nullptr;
        std::atomic<float>* bufJumpMode = nullptr;
        std::atomic<float>* bufJumpRate = nullptr;
        std::atomic<float>* bufJumpProb = nullptr;

        // Zone C (#9 Micro-Loops / Slicer / Tap Scanner & #10 Sequencer / Robots / Warp / Swell / Fuzz)
        std::atomic<float>* microLoopMs = nullptr;
        std::atomic<float>* microLoopMix = nullptr;
        std::atomic<float>* dropperProb = nullptr;
        std::atomic<float>* trimmerAmt = nullptr;
        std::atomic<float>* stretchWeaveAmt = nullptr;
        std::atomic<float>* slicerMode = nullptr;
        std::atomic<float>* slicerDepth = nullptr;
        std::atomic<float>* slicerRateHz = nullptr;
        std::atomic<float>* tapScannerMode = nullptr;
        std::atomic<float>* tapScannerRateHz = nullptr;

        std::atomic<float>* seqMode = nullptr;
        std::atomic<float>* seqRateHz = nullptr;
        std::atomic<float>* seqSmooth = nullptr;
        std::array<std::atomic<float>*, 2> robotTarget {};
        std::array<std::atomic<float>*, 2> robotWave {};
        std::array<std::atomic<float>*, 2> robotRate {};
        std::array<std::atomic<float>*, 2> robotDepth {};
        std::atomic<float>* netWarpAmt = nullptr;
        std::atomic<float>* echorecSwellAmt = nullptr;
        std::atomic<float>* brokenTapAmt = nullptr;
        std::atomic<float>* masterFuzz = nullptr;

        // Zone C (#27 Comb / BBD Stages / Spring / Tube Ensemble)
        std::atomic<float>* combEnable = nullptr;
        std::atomic<float>* combMidiNote = nullptr;
        std::atomic<float>* combDecay = nullptr;
        std::atomic<float>* combColor = nullptr;
        std::atomic<float>* combGlimmer = nullptr;
        std::atomic<float>* combModalAmt = nullptr;
        std::atomic<float>* bbdStages = nullptr;
        std::atomic<float>* bbdAaBypass = nullptr;
        std::atomic<float>* bbdClockBleed = nullptr;
        std::atomic<float>* springMode = nullptr;
        std::atomic<float>* springAmt = nullptr;
        std::atomic<float>* tubeEnsembleAmt = nullptr;

        // Zone C (#28 Circuit-Bent, Reel Splices/Genes, A-Law RAM/Blur, Wear/Inertia, Dual-PT2399 & Chroma)
        std::atomic<float>* cdSkipAmt = nullptr;
        std::atomic<float>* cdSkipRateHz = nullptr;
        std::atomic<float>* cmosBendAmt = nullptr;
        std::atomic<float>* reelSplices = nullptr;
        std::atomic<float>* geneSize = nullptr;
        std::atomic<float>* geneSlide = nullptr;
        std::atomic<float>* sparScatter = nullptr;
        std::atomic<float>* ramMode = nullptr;
        std::atomic<float>* ramScrub = nullptr;
        std::atomic<float>* ramBend = nullptr;
        std::atomic<float>* halfSpeedBlur = nullptr;
        std::atomic<float>* overdubWear = nullptr;
        std::atomic<float>* motorInertia = nullptr;
        std::atomic<float>* dualPtChaos = nullptr;
        std::atomic<float>* chromaAmt = nullptr;

        // Zone C (#29 Lunacy Taps & Portals: 5-Mode Tap Pitch Bank, 3x Portals, FB Gate, Return Delay, Dropouts & Dust)
        std::atomic<float>* tapPitchResMode = nullptr;
        std::atomic<float>* tapPitchResMix = nullptr;
        std::array<std::atomic<float>*, 3> portalSrc {};
        std::array<std::atomic<float>*, 3> portalDst {};
        std::array<std::atomic<float>*, 3> portalLvl {};
        std::atomic<float>* fbGateThreshDb = nullptr;
        std::atomic<float>* fbGateHoldMs = nullptr;
        std::atomic<float>* fbGateRelMs = nullptr;
        std::atomic<float>* fbReturnDelayMs = nullptr;
        std::atomic<float>* fbReturnFeel = nullptr;
        std::atomic<float>* tapeDropouts = nullptr;
        std::atomic<float>* tapeDust = nullptr;

        // Global Feedback-Loop & Master-Wet Plugin Slots
        std::atomic<float>* fbInsertBypass = nullptr;
        std::atomic<float>* fbInsertMix = nullptr;
        std::atomic<float>* fbInsertSleep = nullptr;
        std::atomic<float>* fbInsertMacroMin = nullptr;
        std::atomic<float>* fbInsertMacroMax = nullptr;
        std::atomic<float>* masterWetBypass = nullptr;
        std::atomic<float>* masterWetMix = nullptr;
        std::atomic<float>* masterWetSleep = nullptr;
        std::atomic<float>* masterWetMacroMin = nullptr;
        std::atomic<float>* masterWetMacroMax = nullptr;
        std::atomic<float>* oddInsertBypass = nullptr;
        std::atomic<float>* oddInsertMix = nullptr;
        std::atomic<float>* oddInsertSleep = nullptr;
        std::atomic<float>* oddInsertMacroMin = nullptr;
        std::atomic<float>* oddInsertMacroMax = nullptr;
        std::atomic<float>* evenInsertBypass = nullptr;
        std::atomic<float>* evenInsertMix = nullptr;
        std::atomic<float>* evenInsertSleep = nullptr;
        std::atomic<float>* evenInsertMacroMin = nullptr;
        std::atomic<float>* evenInsertMacroMax = nullptr;

        // Sonic Fidelity & Mix-Ready Wet Dynamics (v1.13.0+)
        std::atomic<float>* hqMode = nullptr;
        std::atomic<float>* bassMonoHz = nullptr;
        std::atomic<float>* duckMidFocus = nullptr;
        std::atomic<float>* outGainDb = nullptr;

        // Direct CLAP-modulatable typed pointers (immutable after ctor, lock-free RT reads)
        ClapModAudioParameterFloat* modTimeMs = nullptr;
        ClapModAudioParameterFloat* modFeedback = nullptr;
        ClapModAudioParameterFloat* modMix = nullptr;
        ClapModAudioParameterFloat* modTaper = nullptr;
        ClapModAudioParameterFloat* modDrag = nullptr;
        ClapModAudioParameterFloat* modPreampDrive = nullptr;
        ClapModAudioParameterFloat* modInputSwell = nullptr;
        ClapModAudioParameterFloat* modDuck = nullptr;
        ClapModAudioParameterFloat* modVstMacro = nullptr;
        ClapModAudioParameterFloat* modXoverFreq = nullptr;
        ClapModAudioParameterFloat* modStereoWidth = nullptr;
        ClapModAudioParameterFloat* modEchoDensity = nullptr;
        std::array<ClapModAudioParameterFloat*, 4> modRigMacros {};
        ClapModAudioParameterFloat* modFbInsertMix = nullptr;
        ClapModAudioParameterFloat* modMasterWetMix = nullptr;
        ClapModAudioParameterFloat* modOddInsertMix = nullptr;
        ClapModAudioParameterFloat* modEvenInsertMix = nullptr;
        ClapModAudioParameterFloat* modBassMonoHz = nullptr;
        ClapModAudioParameterFloat* modOutGainDb = nullptr;
    };

    struct RawTapParams
    {
        std::atomic<float>* subdiv = nullptr;
        std::atomic<float>* freeTime = nullptr;
        std::atomic<float>* freeRatio = nullptr;
        std::atomic<float>* bypass = nullptr;
        std::atomic<float>* loCut = nullptr;
        std::atomic<float>* hiCut = nullptr;
        std::atomic<float>* pan = nullptr;
        std::atomic<float>* phase = nullptr;
        std::atomic<float>* mute = nullptr;
        std::atomic<float>* solo = nullptr;
        std::atomic<float>* gain = nullptr;
        std::atomic<float>* autoSleep = nullptr;
        std::atomic<float>* serial = nullptr;

        // Zone B Per-Tap
        std::atomic<float>* reverse = nullptr;
        std::atomic<float>* pitch = nullptr;
        std::atomic<float>* fltMode = nullptr;
        std::atomic<float>* res = nullptr;
        std::atomic<float>* disp = nullptr;
        std::atomic<float>* attack = nullptr;
        std::atomic<float>* band = nullptr;
        std::atomic<float>* msMode = nullptr;
        std::atomic<float>* macroMin = nullptr;
        std::atomic<float>* macroMax = nullptr;
        std::atomic<float>* scaleDeg = nullptr;
        std::atomic<float>* detune = nullptr;
        std::atomic<float>* clkRate = nullptr;
        std::atomic<float>* transRev = nullptr;
        std::atomic<float>* modTarget = nullptr;
        std::atomic<float>* modWave = nullptr;
        std::atomic<float>* modRate = nullptr;
        std::atomic<float>* modDepth = nullptr;
        std::atomic<float>* vstMix = nullptr;

        ClapModAudioParameterFloat* modLoCut = nullptr;
        ClapModAudioParameterFloat* modHiCut = nullptr;
        ClapModAudioParameterFloat* modPan = nullptr;
        ClapModAudioParameterFloat* modGain = nullptr;
        ClapModAudioParameterFloat* modRes = nullptr;
        ClapModAudioParameterFloat* modDisp = nullptr;
        ClapModAudioParameterFloat* modAttack = nullptr;
        ClapModAudioParameterFloat* modVstMix = nullptr;
    };

    struct BlockParamsSnapshot
    {
        float baseTimeMs = 500.0f;
        float masterTimeMs = 500.0f;
        float baseFeedback = 0.0f;
        float mixAmt = 0.5f;
        bool killDry = false;
        bool fbAllTaps = false;
        int spacingMode = 0;
        float taperAmt = 0.0f;
        float baseDragAmt = 0.0f;
        float dragAmt = 0.0f;
        int preampModel = 0;
        float preampDrive = 0.0f;
        float inputSwell = 0.0f;
        int dacModel = 0;
        int clockMult = 0;
        float duckAmt = 0.0f;
        bool fbComp = false;
        bool freezeEnabled = false;
        bool delayOff = false;
        int xoverMode = 0;
        float xoverFreqHz = 350.0f;
        int stereoMode = 0;
        float stereoWidth = 1.0f;
        float grooveSwing = 0.0f;
        float grooveFeel = 0.0f;
        float tapSpread = 1.0f;
        float tapSkew = 0.0f;
        float tapRandom = 0.0f;
        int freezeMode = 0;
        bool loopHalfSpeed = false;
        bool loopReverse = false;
        int eraMode = 0;
        float baseDensity = 0.0f;

        bool tempoSync = false;
        int accentCurve = 0;
        float accentDepth = 0.5f;
        float delaySlewMs = 50.0f;
        float rubberSlewMs = 140.0f;
        float mashAmt = 0.0f;
        int scaleMode = 0;
        int scaleRoot = 0;
        float octSubMix = 0.0f;
        float octUp1Mix = 0.0f;
        float octUp2Mix = 0.0f;
        float fbEqFreq = 1000.0f;
        float fbEqQ = 1.0f;
        float fbEqGainDb = 0.0f;
        float tiltEqDb = 0.0f;
        float sweepRateHz = 0.8f;
        float baseSweepD = 0.0f;
        float autopanRateHz = 0.6f;
        float autopanDepth = 0.0f;
        float diffSize = 1.0f;
        float diffModRate = 0.51f;
        float diffModDepth = 0.25f;
        float slurmAmt = 0.0f;
        float recPanAmt = 0.0f;
        float stereoRatio = 1.0f;
        float stereoSpread = 0.0f;
        int wetPhaseMode = 0;
        int psModMode = 0;
        float psModRateHz = 0.4f;
        float psModDepth = 0.0f;
        bool directLoopTopo = false;
        float shThreshold = 0.15f;
        bool looperPostFx = false;
        float tapeAge = 0.0f;
        float driveNoise = 0.0f;
        bool companderOn = false;
        int envTarget = 0;
        float envDepth = 0.0f;
        float fbPolarity = 1.0f;
        float crossFb = 0.0f;
        float leftClkRate = 1.0f;
        float rightClkRate = 1.0f;
        bool fadeTimeMode = false;

        double effectiveBpm = 120.0;
        bool useHostSync = false;

        Layer1Clock::ClockModConfig clockModCfg;
        Layer1Clock::DegradeConfig degradeCfg;
        Layer4Safety::SpectralFxConfig spectralCfg;
        float runawayBoost = 0.0f;
        float netWarpAmt = 0.0f;
        float echorecSwellAmt = 0.0f;
        float brokenTapAmt = 0.0f;
        float masterFuzz = 0.0f;

        CombBbdSpringConfig combCfg;
        CircuitBentReelConfig bentCfg;
        MicroLoopSlicerConfig microCfg;

        int tapPitchResMode = 0;
        float tapPitchResMix = 0.0f;
        std::array<int, kNumPortals> pSrc {}, pDst {};
        std::array<float, kNumPortals> pLvl {};
        bool anyPortalActive = false;
        float fbGateThreshDb = -72.0f;
        float fbGateHoldMs = 45.0f;
        float fbGateRelMs = 120.0f;
        float fbReturnDelayMs = 0.0f;
        float fbReturnFeel = 0.0f;

        int playheadPitchMode = 0;
        int cooperMode = 0;
        float cooperMix = 0.0f;
        bool adtEnable = false;
        float adtOffsetMs = 0.0f;
        float adtRateHz = 0.45f;
        float adtDepth = 0.35f;
        float steedEqAmt = 0.0f;
        int satinIps = 0;
        float satinAzimuthMs = 0.0f;
        float satinCrosstalk = 0.0f;
        bool satinDolbyA = false;
        bool memScanEnable = false;
        float memScanPos = 0.25f;
        float memScanWander = 0.0f;
        float memScanMix = 0.0f;
        bool midiPitchEnable = false;
        int apvtsMidiNote = 60;
        int midiPitchRoot = 60;
        Layer1Clock::LoopMemoryConfig loopMemCfg;

        int activeTaps = kDefaultTaps;
        bool anySolo = false;
        bool anyRobotUsesEnv = false;

        bool fbInsertBypass = false;
        float fbInsertMix = 1.0f;
        bool fbInsertSleep = true;
        bool masterWetBypass = false;
        float masterWetMix = 1.0f;
        bool masterWetSleep = true;
        bool oddInsertBypass = false;
        float oddInsertMix = 1.0f;
        bool oddInsertSleep = true;
        bool evenInsertBypass = false;
        float evenInsertMix = 1.0f;
        bool evenInsertSleep = true;

        bool hqMode = false;
        float bassMonoHz = 0.0f;
        bool duckMidFocus = false;
        float outGainDb = 0.0f;

        struct TapParamsSnapshot
        {
            float subdivMult = 1.0f;
            float tapClk = 1.0f;
            bool hostBypass = false;
            bool muted = false;
            bool soloed = false;
            bool audible = true;
            float baseSb = 0.0f;
            float loCutHz = 20.0f;
            float hiCutHz = 20000.0f;
            float pan = 0.0f;
            bool phaseFlip = false;
            float taperedGain = 0.75f;
            bool autoSleep = true;
            bool revPlay = false;
            int scaleDeg = 0;
            int basePitchSemi = 0;
            float detuneCt = 0.0f;
            bool transRev = false;
            int fltMode = 0;
            float fltRes = 0.0f;
            float dispAmt = 0.0f;
            float atkAmt = 0.0f;
            int effXoverBand = 0;
            int effChanMode = 0;
            int tModTgt = 0;
            int tModWav = 0;
            float tModRt = 1.2f;
            float tModDep = 0.0f;
            float slotMix = 1.0f;
            float echorecWeight = 1.0f;
            float cachedStableBaseD = 0.0f;
            float cachedModBaseD = 0.0f;
        };
        std::array<TapParamsSnapshot, kNumTaps> taps {};
        bool tapDelaysValid = false;
        double tapDelaysBpm = 0.0;
        bool tapDelaysHostSync = false;
        double tapDelaysSr = 0.0;
    };
    struct PendingTapRestore
    {
        bool hasPlugin = false;
        juce::PluginDescription desc;
        juce::MemoryBlock stateChunk;
    };

    void processInternal (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi, bool isBypassed);
    void processMidiRange (const juce::MidiBuffer& midi, int startSample, int endSample, bool updatePerformanceState) noexcept;
    void processChunk (int chunkSamples, juce::AudioPlayHead* activePlayHead, bool isBypassed, const BlockParamsSnapshot& bp);
    void processGlobalSlotAudio (int slotIndex,
                                 juce::AudioBuffer<float>& ioView,
                                 int numSamples,
                                 bool bypassed,
                                 float wetMix,
                                 bool autoSleep,
                                 juce::AudioPlayHead* activePlayHead,
                                 bool sampleCpu,
                                 double sr,
                                 bool alignDryForLatency) noexcept;
    void clearAllDelayState (bool clearPdcRings) noexcept;
    int computeStablePdcSamples (int& outAdtLookahead) const noexcept;
    void applyFactoryPresetParamsOnly (int idx, bool preserveLockedCore = false);
    std::vector<std::pair<juce::String, float>> buildFactoryPresetSnapshotValues (int idx) const;
    void resetModulatorRuntimeTracking() noexcept;
    void requestModulatorRuntimeReset() noexcept;
    void applyTapRestores (std::array<PendingTapRestore, kNumTaps> restores,
                           std::array<PendingTapRestore, kNumGlobalSlots> globalRestores,
                           uint64_t expectedGen = 0u);
    std::unique_ptr<juce::XmlElement> createStateXml (const juce::String& presetNameAttr = {}) const;
    bool loadStateFromXml (const juce::XmlElement& root, bool preserveLockedCore = false);
    void bumpStateRevision() noexcept { stateRevision.fetch_add (1u, std::memory_order_release); }
    void bumpRigVersion() noexcept;
    void bumpMidiMapVersion() noexcept { midiMapVersion.fetch_add (1u, std::memory_order_release); }

    struct AtomicParamIndication
    {
        std::atomic<bool> hasMapping { false };
        std::atomic<uint32_t> mappingColourArgb { 0u };
        std::atomic<uint32_t> automationState { 0u };
        std::atomic<uint32_t> automationColourArgb { 0u };
        ClapModAudioParameterFloat* modParam = nullptr;
    };
    std::unordered_map<std::string, size_t> paramIndicationIndex;
    std::vector<std::unique_ptr<AtomicParamIndication>> paramIndications;
    std::vector<ClapModAudioParameterFloat*> allClapModParams;
    std::atomic<uint64_t> paramIndicationRevision { 0u };
    std::atomic<uint64_t> clapModRevision { 0u };
    std::atomic<int> activeClapModCount { 0 };
    std::atomic<bool> cachedAnyIndication { false };
    std::atomic<bool> modulatorResetPending { false };
    std::atomic<int> suppressParamSync { 0 };

    struct AsyncLifeGate
    {
        juce::CriticalSection lock;
        std::atomic<bool> alive { true };
    };
    struct ScopedPollSuppress
    {
        std::atomic<int>& counter;
        explicit ScopedPollSuppress (std::atomic<int>& c) noexcept : counter (c) { counter.fetch_add (1, std::memory_order_acq_rel); }
        ~ScopedPollSuppress() noexcept { counter.fetch_sub (1, std::memory_order_acq_rel); }
    };
    std::shared_ptr<AsyncLifeGate> asyncLifeGate = std::make_shared<AsyncLifeGate>();
    std::atomic<uint64_t> tapRestoreGen { 0u };
    mutable juce::CriticalSection pendingRestoreLock;
    uint64_t pendingAsyncRestoreGen = 0u;
    std::array<PendingTapRestore, kNumTaps> pendingAsyncTapRestores;
    std::array<PendingTapRestore, kNumGlobalSlots> pendingAsyncGlobalRestores;

    class AutomationPoller;
    std::unique_ptr<AutomationPoller> automationPoller;
    class ParamChangeWatcher;
    std::unique_ptr<ParamChangeWatcher> paramChangeWatcher;
    struct SharedEnvHolder;
    std::unique_ptr<SharedEnvHolder> sharedEnv;

    DeletionPool deletionPool;

    juce::AudioProcessorValueTreeState apvts;
    RawGlobalParams rawGlobal;
    std::array<RawTapParams, kNumTaps> rawTaps;

    Layer1Clock clock;
    Layer2Routing routing;
    std::array<Layer3TapStrip, kNumTaps> taps;
    std::array<HostedSlot, kNumGlobalSlots> globalSlots;
    Layer4Safety safety;

    // Zone C Lab DSP engines (#4, #5, #9, #10, #27, #28, #29)
    CooperTimeCubeWaveguide cooperCube;
    AbbeyRoadAdtSteed adtSteed;
    SatinTapeMechanics satinTape;
    RollingMemoryScanner rollingMemory;
    MicroLoopAndSlicerEngine microSlicer;
    EchorecSwellBus echorecSwell;
    KarplusModalCombEngine karplusComb;
    RawBbdStageEngine rawBbdStages;
    SpringTankAndEnsemble springEnsemble;
    CircuitBentReelEngine circuitBentReel;
    TapPitchResBank tapPitchBank;
    FeedbackGateAndReturnDelay fbGateReturn;
    std::array<juce::AudioBuffer<float>, kNumTaps> portalTapHistory;
    std::array<LazyAudioBuffer, kNumPortals> portalDelayRings;
    int portalRingSize = 96000;
    std::array<int, kNumPortals> portalRingWrite {};
    std::array<int, kNumPortals> portalValidSamples {};
    std::array<std::array<float, 2>, kNumPortals> portalDcX1 {};
    std::array<std::array<float, 2>, kNumPortals> portalDcY1 {};
    bool wasAdtEnabled = false;
    bool hostBpmEverSeen = false;
    int trailsSilentSamples = 0;
    bool trailsSleeping = false;
    std::atomic<int> liveMidiNote { 60 };
    std::atomic<bool> useLiveMidiNote { false };
    int lastApvtsMidiNote = 60;
    std::atomic<float> liveInputEnvPeak { 0.0f };
    std::atomic<float> inputPeakLinearL { 0.0f };
    std::atomic<float> inputPeakLinearR { 0.0f };

    static constexpr int kMaxPdcRingSamples = 65536;
    static constexpr int kMaxSerialAlignSamples = 65536;
    LazyAudioBuffer dryPdcRing;
    int dryPdcWritePos = 0;
    int dryPdcValidSamples = 0;
    int dryPdcLastDelay = 0;
    LazyAudioBuffer adtPdcRing;
    int adtPdcWritePos = 0;
    int adtPdcValidSamples = 0;
    int adtPdcLastDelay = 0;
    LazyAudioBuffer bypassPdcRing;
    int bypassPdcWritePos = 0;
    int bypassPdcValidSamples = 0;
    int bypassPdcLastDelay = 0;
    std::array<LazyAudioBuffer, kNumTaps> tapAlignRings;
    std::array<int, kNumTaps> tapAlignWritePos {};
    std::array<int, kNumTaps> tapAlignValidSamples {};
    std::array<int, kNumTaps> tapAlignLastDelay {};
    int lastReportedHostLatency = 0;
    juce::CriticalSection latencyReportLock;
    std::atomic<int> pendingReportedLatency { 0 };
    std::atomic<bool> latencySyncNeeded { false };
    std::atomic<bool> resetRequested { false };
    std::atomic<bool> resourcesReleased { false };
    std::atomic<bool> inProcessBlockFlag { false };
    juce::CriticalSection stateTreeLock;
    std::atomic<int> activeEditorCount { 0 };
    std::atomic<uint64_t> stateRevision { 1u };
    std::atomic<uint64_t> rigVersion { 1u };
    std::atomic<uint64_t> midiMapVersion { 1u };

    juce::AudioBuffer<float> dryBuf;
    juce::AudioBuffer<float> sidechainBuf;
    bool chunkHasExternalSidechain = false;
    juce::AudioBuffer<float> clockInBuf;
    juce::AudioBuffer<float> adtScratchBuf;
    juce::AudioBuffer<float> swellSumBuf;
    juce::AudioBuffer<float> tapBuf;
    juce::AudioBuffer<float> preVstTapBuf;
    juce::AudioBuffer<float> cleanWetAccum;
    juce::AudioBuffer<float> cleanLastTapBuf;
    juce::AudioBuffer<float> wetAccum;
    juce::AudioBuffer<float> lastTapBuf;
    juce::AudioBuffer<float> feedbackBuf;
    juce::AudioBuffer<float> serialPrevBuf;
    juce::AudioBuffer<float> outScratchBuf;
    juce::AudioBuffer<float> globalSlotPreBuf;
    juce::AudioBuffer<float> oddBusAccum;
    juce::AudioBuffer<float> evenBusAccum;
    std::array<LazyAudioBuffer, kNumGlobalSlots> globalSlotDryAlignRings;
    std::array<int, kNumGlobalSlots> globalSlotDryAlignWritePos {};
    std::array<int, kNumGlobalSlots> globalSlotDryAlignValidSamples {};
    std::array<int, kNumGlobalSlots> globalSlotDryAlignLastDelay {};
    std::array<LazyAudioBuffer, 2> oddEvenAlignRings;
    std::array<int, 2> oddEvenAlignWritePos {};
    std::array<int, 2> oddEvenAlignValidSamples {};
    std::array<int, 2> oddEvenAlignLastDelay {};
    juce::MidiBuffer scratchMidi;

    double psModLfoPhase = 0.0;
    float psModEnvState = 0.0f;

    // DAW host tempo state (lock-free)
    std::atomic<double> lastHostBpm { 120.0 };
    std::atomic<bool> hostBpmValid { false };
    std::atomic<int> selectedTapForTempo { 0 };

    // Manual Tap Tempo history (message thread)
    mutable juce::CriticalSection tapTempoLock;
    std::array<double, 5> tapTempoTimes {};
    int tapTempoCount = 0;

    // Lock-free audio-strummed onset pattern capture (atomic state machine, zero audio-thread races)
    enum class StrumState : int { Idle = 0, ArmRequested = 1, Armed = 2, DisarmRequested = 3, ReadyToCommit = 4, Committing = 5 };
    std::atomic<int> strumState { static_cast<int> (StrumState::Idle) };
    std::atomic<int> strumCount { 0 };
    int64_t strumSampleCounter = 0;
    int64_t strumFirstHitSample = -1;
    int64_t strumLastHitSample = -1000000;
    float strumSlowEnv = 0.0f;
    std::array<float, kMaxTaps + 1> strumHitTimeMs {};
    std::array<float, kMaxTaps + 1> strumHitVel {};

    // Tapographic velocity tap entry + 4 morphable banks
    struct TapographicBank
    {
        bool valid = false;
        int numHits = 0;
        std::array<float, kMaxTaps> delayMs {};
        std::array<float, kMaxTaps> gains {};
        std::array<float, kMaxTaps> hiCutHz {};
    };
    mutable juce::CriticalSection tapoLock;
    std::array<double, kMaxTaps + 1> tapoSessionTimes {};
    std::array<float, kMaxTaps + 1> tapoSessionVels {};
    int tapoSessionCount = 0;
    std::array<TapographicBank, kNumTapoBanks> tapoBanks;

    uint32_t psRandomState = 0x51a7f3c9u;

    juce::SmoothedValue<float> inputSendSmoother;
    bool inputSendNeedsSnap = true;
    std::array<juce::SmoothedValue<float>, kNumGlobalSlots> globalSlotMixSmoothers;
    std::array<bool, kNumGlobalSlots> globalSlotMixNeedsSnap { true, true, true, true };
    std::array<juce::SmoothedValue<float>, kNumPortals> portalLvlSmoothers;
    std::array<bool, kNumPortals> portalLvlNeedsSnap { true, true, true };
    juce::SmoothedValue<float> brokenTapSmoother;
    bool brokenTapNeedsSnap = true;
    BlockParamsSnapshot cachedBlockParams;
    uint64_t cachedBpStateRev = 0u;
    uint64_t cachedBpClapRev = 0u;
    bool cachedBpValid = false;
    bool wasBypassedLastBlock = false;

    int allocatedBlockSize = 0;
    std::atomic<double> preparedSampleRate { 44100.0 };
    std::atomic<int> preparedBlockSize { 512 };
    std::atomic<bool> stackVerticalPref { true };
    std::atomic<int> currentProgramIndex { 0 };
    std::atomic<int> activeRigIndex { -1 };
    mutable juce::CriticalSection rigLock;
    std::atomic<bool> hasCustomRigProfile { false };
    RigDefinition activeRigProfile;
    std::array<std::atomic<float>, 4> lastAppliedRigMacros {};
    std::atomic<int> suppressRigMacroPoll { 0 };

    std::atomic<bool> momentaryRubber  { false };
    std::atomic<bool> momentaryBrake   { false };
    std::atomic<bool> momentaryWarp    { false };
    std::atomic<bool> momentaryFsrDrop { false };
    std::atomic<float> lastAppliedVstMacro { 0.0f };
    std::atomic<float> lastAppliedAbMorph { 0.0f };
    std::atomic<int> suppressMorphPoll { 0 };
    std::array<std::atomic<int>, kNumTaps> tapMacroParamIndices {};
    std::array<std::atomic<int>, kNumGlobalSlots> globalSlotMacroParamIndices {};
    std::array<std::atomic<float>, kNumGlobalSlots> globalSlotCpuPct {};
    std::array<float, kNumGlobalSlots> globalSlotCpuSmoothed {};
    std::array<uint64_t, kNumGlobalSlots> globalSlotSeenTokens {};
    std::array<std::atomic<int>, kNumGlobalSlots> globalSlotSilenceSamples {};
    std::array<std::atomic<bool>, kNumGlobalSlots> globalSlotSleeping {};

    struct MorphSnapshot
    {
        bool valid = false;
        std::vector<std::pair<juce::String, float>> values;
    };
    mutable juce::CriticalSection morphLock;
    std::array<MorphSnapshot, 2> morphSnapshots;
    std::array<MorphSnapshot, kNumMetaSlots> metaSnapshots;
    std::atomic<float> lastAppliedMetaScan { 0.0f };
    std::atomic<int> suppressMetaPoll { 0 };

    // Zone C (#10): Clocked 8-Snapshot Sequencer & 2 Per-Knob Robots (message-thread evaluated, XML persisted)
    std::array<MorphSnapshot, kNumSeqSlots> seqSnapshots;
    std::atomic<int> seqCurrentStep { 0 };
    int seqPrevStep = 0;
    int seqDir = 1;
    double seqClockPhase = 0.0;
    float seqGlideAlpha = 1.0f;
    uint32_t seqRng = 0x73a19e2bu;
    std::array<juce::String, kNumRobots> robotCustomParamId;
    std::array<std::atomic<bool>, kNumRobots> robotHasCustomTarget {};
    std::array<juce::String, kNumRobots> robotActiveParamId;
    std::array<float, kNumRobots> robotBaseNorm { 0.5f, 0.5f };
    std::array<float, kNumRobots> robotLastWrittenNorm { -1.0f, -1.0f };
    std::array<double, kNumRobots> robotPhase { 0.0, 0.37 };

    std::array<std::atomic<float>, kNumTaps> tapCpuPct {};
    std::array<float, kNumTaps> tapCpuSmoothed {};
    uint32_t tapCpuMeterTick = 0;

    void clearTapeSignalHistory() noexcept;
    std::array<std::atomic<float>, kTapeVisBins> tapeVisEnv {};
    std::atomic<int> tapeVisWritePos { 0 };
    int tapeVisSampAccum = 0;
    float tapeVisBinPeak = 0.0f;

    struct TapStripClipboard
    {
        bool valid = false;
        std::vector<std::pair<juce::String, float>> normParams; // suffix -> normalized [0..1]
        juce::String customName;
        int macroParamIndex = -1;
        bool hasPlugin = false;
        juce::PluginDescription pluginDesc;
        juce::MemoryBlock pluginState;
    };

    TapStripClipboard captureTapStripData (int tapIndex, bool capturePluginState = true) const;
    void applyTapStripData (int tapIndex, const TapStripClipboard& data, bool includePlugin, bool includeMacroIndex = false);

    mutable juce::CriticalSection tapClipboardLock;
    TapStripClipboard tapClipboard;

    mutable juce::CriticalSection tapNamesLock;
    std::array<juce::String, kMaxTaps> customTapNames;

    struct QuickStateSnapshot
    {
        bool valid = false;
        juce::ValueTree params;
        int compareSlot = 0;
        int programIndex = 0;
        int rigIndex = -1;
        bool hasCustomRig = false;
        RigDefinition rigProfile;
        std::array<juce::String, kMaxTaps> tapNames;
        std::array<int, kNumTaps> tapMacroParamIndices {};
        std::array<int, kNumGlobalSlots> globalSlotMacroParamIndices {};
        std::array<juce::String, kNumRobots> robotCustomParamId;
        std::array<MorphSnapshot, 2> morphSnaps;
        std::array<MorphSnapshot, kNumMetaSlots> metaSnaps;
        std::array<MorphSnapshot, kNumSeqSlots> seqSnaps;
        std::array<uint64_t, kNumTaps> slotTokens {};
        juce::String userPresetName;
        juce::String userPresetPath;
    };

    QuickStateSnapshot captureQuickStateSnapshot() const;
    void restoreQuickStateSnapshot (const QuickStateSnapshot& snap);
    static bool quickSnapshotsEqual (const QuickStateSnapshot& a, const QuickStateSnapshot& b);

    mutable juce::CriticalSection historyLock;
    std::atomic<int> activeCompareSlot { 0 };
    std::array<QuickStateSnapshot, 2> compareSlots;
    static constexpr size_t kMaxUndoSnapshots = 64;
    std::vector<QuickStateSnapshot> undoStack;
    int undoCursor = -1;
    int undoQuietTicks = 0;
    uint64_t lastUndoObservedRevision = 0;
    uint64_t lastUndoCommittedRevision = 0;
    std::atomic<int> suppressUndoCapture { 0 };

    static constexpr int kMaxPolyVoices = 4;
    struct PolyMidiVoice
    {
        int note = -1;
        int channel = 0;
        float pitchBendSemis = 0.0f;
        float timbre = 0.0f;
        float pressure = 0.0f;
        uint32_t age = 0;
    };
    void clearPolyVoices() noexcept;
    std::array<PolyMidiVoice, kMaxPolyVoices> polyVoices {};
    std::array<float, 16> memberPitchBendSemis {};
    uint32_t polyVoiceSeq = 0;
    float globalPitchBendSemis = 0.0f;
    float globalTimbre = 0.0f;
    float globalPressure = 0.0f;
    std::atomic<int> activePolyVoiceCount { 0 };
    std::array<std::atomic<int>, kMaxPolyVoices> activePolyMidiNotes {};

    void syncMomentaryMidiCcAtomics();

    // Packed per-(channel, CC) atomic: bits 0..6 = raw 7-bit CC value, bits 7..31 = monotonic 25-bit sequence counter.
    std::array<std::array<std::atomic<uint32_t>, 128>, 16> midiCcPacked {};
    std::atomic<uint32_t> midiCcDirtyChMask { 0u };
    std::array<std::array<uint32_t, 128>, 16> lastProcessedMidiCcSeq {};
    std::atomic<int> lastMidiCcNumber { -1 };
    std::atomic<float> lastMidiCcValue { 0.0f };
    std::atomic<int> lastMidiCcChannel { 0 };
    std::atomic<uint32_t> lastMidiCcCounter { 0 };
    // Packed momentary CC specs: bit14=valid, bit15=invert, bits0..6=cc, bits7..11=ch(0=omni), bits16..23=minQ, bits24..31=maxQ.
    std::atomic<uint32_t> midiWarpCc { 0u };
    std::atomic<uint32_t> midiRubberCc { 0u };
    std::atomic<uint32_t> midiBrakeCc { 0u };
    std::atomic<bool> midiAbTriggerHigh { false };
    std::atomic<bool> midiTapTriggerHigh { false };
    mutable juce::CriticalSection midiMapLock;
    std::vector<MidiCcMapping> midiMappings;
    std::atomic<bool> midiLearnActive { false };
    juce::String midiLearnTargetId;
    uint32_t midiLearnStartCounter = 0;

    mutable juce::CriticalSection userPresetLock;
    juce::File userPresetsDirOverride;
    juce::File loadCrashPedalOverride;
    juce::StringArray sessionCrashSkippedPlugins;
    std::atomic<bool> safeLoadForceForTest { false };
    std::atomic<bool> safeLoadTriggered { false };
    juce::File activeUserPresetFile;
    juce::String activeUserPresetName;

    std::atomic<float> uiZoomFactor { 1.0f };

    JUCE_DECLARE_WEAK_REFERENCEABLE (MegaDelayProcessor)
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MegaDelayProcessor)
};
