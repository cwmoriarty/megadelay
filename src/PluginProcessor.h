#pragma once

#include "DelayEngine.h"
#include <juce_audio_processors/juce_audio_processors.h>
#include <array>
#include <atomic>
#include <memory>

class MegaDelayProcessor : public juce::AudioProcessor,
                           private juce::ChangeListener
{
public:
    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();

    MegaDelayProcessor();
    ~MegaDelayProcessor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;

    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlockBypassed (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override;

    int getNumPrograms() override;
    int getCurrentProgram() override;
    void setCurrentProgram (int index) override;
    const juce::String getProgramName (int index) override;
    void changeProgramName (int index, const juce::String& newName) override;

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState& getAPVTS() noexcept { return apvts; }
    juce::AudioPluginFormatManager& getFormatManager() noexcept { return formatManager; }
    juce::KnownPluginList& getKnownPlugins() noexcept { return knownPlugins; }
    juce::PropertiesFile* getScannerProperties() noexcept { return scannerProps.get(); }
    juce::File getDeadMansPedalFile() const { return appDataDir.getChildFile ("DeadMansPedal.txt"); }
    void saveKnownPluginsCache() const;

    bool isPluginEnabledForLoad (const juce::PluginDescription& desc) const;
    void setPluginEnabledForLoad (const juce::PluginDescription& desc, bool enabled);
    static bool pluginMatchesFilter (const juce::PluginDescription& desc, const juce::String& filterText);
    juce::Array<juce::PluginDescription> getFilteredKnownPlugins (const juce::String& filterText = {},
                                                                  bool onlyEnabled = true) const;

    Layer3TapStrip& getTap (int index) noexcept { return taps[static_cast<size_t> (index)]; }
    const Layer3TapStrip& getTap (int index) const noexcept { return taps[static_cast<size_t> (index)]; }
    HostedSlot& getSlot (int index) noexcept { return taps[static_cast<size_t> (index)].getSlot(); }
    DeletionPool& getDeletionPool() noexcept { return deletionPool; }

    bool loadPluginOnTap (int tapIndex, const juce::PluginDescription& desc, juce::String* errorOut = nullptr);
    void clearPluginOnTap (int tapIndex);
    void panic() noexcept { safety.triggerPanic(); }

    int getActiveTapCount() const noexcept;
    void setActiveTapCount (int count);
    bool isAutoScanning() const noexcept;

    float consumeOutputPeakLinear() noexcept { return safety.consumeOutputPeakLinear(); }
    float consumeGainReductionDb() noexcept { return safety.consumeGainReductionDb(); }

    void setAllTapsSerialBlend (float blend);
    bool areAllActiveTapsSerial() const noexcept;
    float getTapSerialBlend (int tapIndex) const noexcept;
    void setTapSerialBlendParam (int tapIndex, float blend);

    bool isFeedbackAllTaps() const noexcept;
    void setFeedbackAllTaps (bool allTaps);

    void setMomentaryRubber (bool held) noexcept { momentaryRubber.store (held, std::memory_order_relaxed); }
    void setMomentaryBrake (bool held) noexcept  { momentaryBrake.store (held, std::memory_order_relaxed); }
    void setMomentaryWarp (bool held) noexcept   { momentaryWarp.store (held, std::memory_order_relaxed); }
    bool isMomentaryRubber() const noexcept { return momentaryRubber.load (std::memory_order_relaxed); }
    bool isMomentaryBrake() const noexcept  { return momentaryBrake.load (std::memory_order_relaxed); }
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

    // A/B State Morph Snapshots
    void captureMorphSnapshot (int slotIndex);
    bool hasMorphSnapshot (int slotIndex) const;
    void applyMorphPosition (float morphNormalized);
    void pollMorphAutomation();

    // User Presets (.mdpreset) on disk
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

    bool getStackVerticalPref() const noexcept { return stackVerticalPref.load (std::memory_order_acquire); }
    void setStackVerticalPref (bool vertical) noexcept { stackVerticalPref.store (vertical, std::memory_order_release); }

    juce::String getTapCustomName (int tapIndex) const;
    void setTapCustomName (int tapIndex, const juce::String& newName);

    double getPreparedSampleRate() const noexcept { return preparedSampleRate.load (std::memory_order_acquire); }
    int getPreparedBlockSize() const noexcept { return preparedBlockSize.load (std::memory_order_acquire); }
    bool isTapUsingFreeTime (int index) const noexcept;
    void setTapFreeDelayMs (int index, float delayMs);
    void clearTapFreeTime (int index);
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
    };

    struct PendingTapRestore
    {
        bool hasPlugin = false;
        juce::PluginDescription desc;
        juce::MemoryBlock stateChunk;
    };

    void changeListenerCallback (juce::ChangeBroadcaster* source) override;
    void processInternal (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi, bool isBypassed);
    void processChunk (int chunkSamples, juce::AudioPlayHead* activePlayHead, bool isBypassed);
    void applyTapRestores (std::array<PendingTapRestore, kNumTaps> restores);
    std::unique_ptr<juce::XmlElement> createStateXml (const juce::String& presetNameAttr = {}) const;
    bool loadStateFromXml (const juce::XmlElement& root);
    void startDefaultPluginScanIfEmpty();

    class AutomationPoller;
    std::unique_ptr<AutomationPoller> automationPoller;
    class AutoPluginScanner;
    std::unique_ptr<AutoPluginScanner> autoScanner;

    DeletionPool deletionPool;

    juce::AudioPluginFormatManager formatManager;
    juce::KnownPluginList knownPlugins;
    std::unique_ptr<juce::PropertiesFile> scannerProps;
    juce::File appDataDir;
    juce::File knownPluginsXmlFile;

    juce::AudioProcessorValueTreeState apvts;
    RawGlobalParams rawGlobal;
    std::array<RawTapParams, kNumTaps> rawTaps;

    Layer1Clock clock;
    Layer2Routing routing;
    std::array<Layer3TapStrip, kNumTaps> taps;
    Layer4Safety safety;

    static constexpr int kMaxPdcRingSamples = 65536;
    juce::AudioBuffer<float> dryPdcRing;
    int dryPdcWritePos = 0;
    int lastReportedHostLatency = 0;

    juce::AudioBuffer<float> dryBuf;
    juce::AudioBuffer<float> tapBuf;
    juce::AudioBuffer<float> wetAccum;
    juce::AudioBuffer<float> lastTapBuf;
    juce::AudioBuffer<float> feedbackBuf;
    juce::AudioBuffer<float> serialPrevBuf;
    juce::AudioBuffer<float> outScratchBuf;
    juce::MidiBuffer scratchMidi;

    juce::SmoothedValue<float> inputSendSmoother;
    bool inputSendNeedsSnap = true;
    bool wasBypassedLastBlock = false;

    int allocatedBlockSize = 512;
    std::atomic<double> preparedSampleRate { 44100.0 };
    std::atomic<int> preparedBlockSize { 512 };
    std::atomic<bool> stackVerticalPref { true };
    std::atomic<int> currentProgramIndex { 0 };

    std::atomic<bool> momentaryRubber { false };
    std::atomic<bool> momentaryBrake  { false };
    std::atomic<bool> momentaryWarp   { false };
    float lastAppliedVstMacro = 0.0f;
    float lastAppliedAbMorph = 0.0f;
    bool suppressMorphPoll = false;
    std::array<std::atomic<int>, kNumTaps> tapMacroParamIndices {};

    struct MorphSnapshot
    {
        bool valid = false;
        std::vector<std::pair<juce::String, float>> values;
    };
    mutable juce::CriticalSection morphLock;
    std::array<MorphSnapshot, 2> morphSnapshots;

    std::array<std::atomic<float>, kNumTaps> tapCpuPct {};
    std::array<float, kNumTaps> tapCpuSmoothed {};

    mutable juce::CriticalSection tapNamesLock;
    std::array<juce::String, kMaxTaps> customTapNames;

    mutable juce::CriticalSection userPresetLock;
    juce::File userPresetsDirOverride;
    juce::File activeUserPresetFile;
    juce::String activeUserPresetName;

    mutable juce::CriticalSection disabledPluginsLock;
    juce::StringArray disabledPluginIds;

    JUCE_DECLARE_WEAK_REFERENCEABLE (MegaDelayProcessor)
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MegaDelayProcessor)
};
