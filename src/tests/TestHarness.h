#pragma once

#include "PluginProcessor.h"
#include "ProcessorHelpers.h"
#include "MultitapTimeline.h"
#include "RoutingDiagram.h"
#include "PluginEditor.h"
#include "PedalRigs.h"
#include "ClapHostFormat.h"
#include "ClapPresetDiscovery.h"
#include "OutOfProcessScanner.h"
#include <juce_graphics/juce_graphics.h>
#if HAS_CLAP_JUCE_EXTENSIONS
 #ifdef None
  #undef None
 #endif
 #include <clap/clap.h>
 #include <clap/factory/preset-discovery.h>
#endif
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <new>
#include <vector>
#if defined(_WIN32)
 #ifndef NOMINMAX
  #define NOMINMAX 1
 #endif
 #include <windows.h>
 #include <cstdio>
#endif

#if defined(__clang__) || defined(__GNUC__)
 #define MD_TEST_NOINLINE __attribute__ ((noinline))
#elif defined(_MSC_VER)
 #define MD_TEST_NOINLINE __declspec (noinline)
#else
 #define MD_TEST_NOINLINE
#endif

extern thread_local bool gTrackRtHeapAllocs;
extern thread_local int  gRtHeapAllocCount;
extern int gFailures;
extern const char* gCurrentTest;

void expect (bool cond, const char* expr, const char* file, int line);
#define EXPECT_TRUE(x) expect ((x), #x, __FILE__, __LINE__)
#define EXPECT_NEAR(a, b, tol) expect (std::abs (static_cast<double> (a) - static_cast<double> (b)) <= (tol), #a " ~= " #b, __FILE__, __LINE__)

inline void setBoolParam (MegaDelayProcessor& proc, const juce::String& id, bool value)
{
    if (auto* p = proc.getAPVTS().getParameter (id))
        p->setValueNotifyingHost (value ? 1.0f : 0.0f);
}

inline void setFloatParam (MegaDelayProcessor& proc, const juce::String& id, float plainVal)
{
    if (auto* p = proc.getAPVTS().getParameter (id))
        p->setValueNotifyingHost (p->convertTo0to1 (plainVal));
}

inline void setChoiceParam (MegaDelayProcessor& proc, const juce::String& id, int choiceIdx)
{
    if (auto* p = dynamic_cast<juce::AudioParameterChoice*> (proc.getAPVTS().getParameter (id)))
        p->setValueNotifyingHost (p->convertTo0to1 (static_cast<float> (choiceIdx)));
}

inline float getRawParam (MegaDelayProcessor& proc, const juce::String& id)
{
    if (auto* v = proc.getAPVTS().getRawParameterValue (id))
        return v->load();
    return -999.0f;
}

inline int findRigIndexByName (const MegaDelayProcessor& proc, const juce::String& name)
{
    const int n = proc.getNumPedalRigs();
    for (int i = 0; i < n; ++i)
        if (proc.getPedalRigName (i) == name)
            return i;
    return -1;
}

MultitapTimeline* findTimelineChild (juce::Component& root);
int countWords (const juce::String& text);
void collectLabelsAndCheckControlsRecursive (juce::Component& comp,
                                             bool expectHorizontalSliders,
                                             juce::StringArray& labelTexts,
                                             juce::StringArray& buttonTexts);
void verifyTopBarNoOverlap (juce::Component& ed, int topBarLimitY);
void collectComboBoxesRecursive (juce::Component& root, std::vector<juce::ComboBox*>& out);
double measureSingleBinMagnitude (const std::vector<float>& samples, double sampleRate, double targetHz, size_t skip = 0);
double measurePeakBandMagnitude (const std::vector<float>& samples,
                                 double sampleRate,
                                 double centerHz,
                                 double halfSpanHz,
                                 double stepHz,
                                 size_t skip = 0);

class MockTempoPlayHead : public juce::AudioPlayHead
{
public:
    bool reportBpm = true;
    double bpm = 150.0;

    juce::Optional<PositionInfo> getPosition() const override
    {
        PositionInfo info;
        if (reportBpm)
            info.setBpm (bpm);
        info.setIsPlaying (true);
        return info;
    }
};

class SignFlipTestPlugin : public juce::AudioPluginInstance
{
public:
    SignFlipTestPlugin()
        : AudioPluginInstance (BusesProperties()
                                   .withInput ("In", juce::AudioChannelSet::stereo(), true)
                                   .withOutput ("Out", juce::AudioChannelSet::stereo(), true))
    {}

    const juce::String getName() const override { return "SignFlip"; }
    void fillInPluginDescription (juce::PluginDescription& d) const override
    {
        d.name = "SignFlip";
        d.pluginFormatName = "Dummy";
        d.fileOrIdentifier = "dummy://signflip";
        d.uniqueId = 0x51a7f110;
    }
    void prepareToPlay (double, int) override {}
    void releaseResources() override {}
    void processBlock (juce::AudioBuffer<float>& b, juce::MidiBuffer&) override
    {
        for (int ch = 0; ch < b.getNumChannels(); ++ch)
            b.applyGain (ch, 0, b.getNumSamples(), -1.0f);
    }
    double getTailLengthSeconds() const override { return 0.0; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    juce::AudioProcessorEditor* createEditor() override { return nullptr; }
    bool hasEditor() const override { return false; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock&) override {}
    void setStateInformation (const void*, int) override {}
};

class DummyMacroTestPlugin : public juce::AudioPluginInstance
{
public:
    DummyMacroTestPlugin()
        : AudioPluginInstance (BusesProperties()
                                   .withInput ("Input", juce::AudioChannelSet::stereo(), true)
                                   .withOutput ("Output", juce::AudioChannelSet::stereo(), true))
    {
        static_cast<juce::AudioProcessor*> (this)->addParameter (driveParam = new juce::AudioParameterFloat (juce::ParameterID { "drive", 1 }, "Drive", 0.0f, 1.0f, 0.0f));
        static_cast<juce::AudioProcessor*> (this)->addParameter (depthParam = new juce::AudioParameterFloat (juce::ParameterID { "depth", 1 }, "Depth", 0.0f, 1.0f, 0.0f));
        static_cast<juce::AudioProcessor*> (this)->addParameter (mixParam   = new juce::AudioParameterFloat (juce::ParameterID { "mix",   1 }, "Mix",   0.0f, 1.0f, 0.5f));
    }

    const juce::String getName() const override { return "DummyMacroTestPlugin"; }
    void fillInPluginDescription (juce::PluginDescription& d) const override
    {
        d.name = "DummyMacroTestPlugin";
        d.pluginFormatName = "Internal";
        d.manufacturerName = "CWMFX";
    }
    void prepareToPlay (double, int) override {}
    void releaseResources() override {}
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override {}
    double getTailLengthSeconds() const override { return 0.0; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    juce::AudioProcessorEditor* createEditor() override { return nullptr; }
    bool hasEditor() const override { return false; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock&) override {}
    void setStateInformation (const void*, int) override {}

    juce::AudioParameterFloat* driveParam = nullptr;
    juce::AudioParameterFloat* depthParam = nullptr;
    juce::AudioParameterFloat* mixParam   = nullptr;
};

class DummyLatencyTestPlugin : public juce::AudioPluginInstance
{
public:
    explicit DummyLatencyTestPlugin (int fixedLatencySamples)
        : AudioPluginInstance (BusesProperties()
                                   .withInput ("Input", juce::AudioChannelSet::stereo(), true)
                                   .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
          latency (fixedLatencySamples)
    {
        setLatencySamples (latency);
    }

    const juce::String getName() const override { return "DummyLatencyTestPlugin"; }
    void fillInPluginDescription (juce::PluginDescription& d) const override
    {
        d.name = "DummyLatencyTestPlugin";
        d.pluginFormatName = "Internal";
        d.manufacturerName = "CWMFX";
    }
    void prepareToPlay (double sr, int bs) override
    {
        lastPreparedRate = sr;
        lastPreparedBlock = bs;
        ring.setSize (2, juce::jmax (16, latency + 1), false, true, false);
        ring.clear();
        wPos = 0;
    }
    void releaseResources() override {}
    void processBlock (juce::AudioBuffer<float>& buf, juce::MidiBuffer&) override
    {
        if (latency <= 0 || ring.getNumSamples() <= latency)
            return;

        const int ringLen = ring.getNumSamples();
        const int n = buf.getNumSamples();
        for (int s = 0; s < n; ++s)
        {
            int rPos = wPos - latency;
            if (rPos < 0)
                rPos += ringLen;
            for (int ch = 0; ch < juce::jmin (2, buf.getNumChannels()); ++ch)
            {
                const float inVal = buf.getSample (ch, s);
                const float outVal = ring.getSample (ch, rPos);
                ring.setSample (ch, wPos, inVal);
                buf.setSample (ch, s, outVal);
            }
            if (++wPos >= ringLen)
                wPos = 0;
        }
    }
    double getTailLengthSeconds() const override { return 0.0; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    juce::AudioProcessorEditor* createEditor() override { return nullptr; }
    bool hasEditor() const override { return false; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock&) override {}
    void setStateInformation (const void*, int) override {}

    int latency = 0;
    double lastPreparedRate = 0.0;
    int lastPreparedBlock = 0;
    juce::AudioBuffer<float> ring;
    int wPos = 0;
};

// Modular test suite entrypoints
void testPerTapSerialRouting();
void testRemovedSyncAndInertParams();
void testSafetyMeterHotAndNaN();
void testStateV2AndV1Migration();
void testIdleViewsSkipRepaint();
void testMultitapTimeline();
void testEditorDynamicShrinkLinearSlidersAndLabels();
void testNaNAndInfDoNotPoisonTapFilters();
void testTimelineDragThresholdAndGestures();
void testRoutingViewToggleSchematicCircularAndInteraction();
void testFeedbackSourceAndZoneB();
void testVoiceDrawerAndPerTapFxUi();
void testFactoryPresetsAndUiMenu();
void testMacroParameterPickerAndUserPresets();
void testFrequencyCrossoverAndStereoMatrix();
void testGrooveSkewAndTapShaping();
void testLooperOverdubHalfReverseAndMorph();
void testEchoVerbDensityAndEraVoicing();
void testUiPolishAndPresetSizeGuard();
void testAuditFixes();
void testRemainingAuditFixes17To25();
void testCopicatBottomHeadsAndHeadTimeDrag();
void testZoneBCompleteAndCrashSafety();
void testZoneCWave1ClockDegradeAndSpectral();
void testPedalRigsAndStereoModPhase();
void testZoneCPhysicsAndMemoryLab();
void testZoneCMicroLoopSequencerAndRobots();
void testZoneCCombCircuitAndPortals();
void testRealTimeSafetyAndRigLoudnessBounds();
void testExternalSidechainBus();
void testAbCompareAndUndoRedo();
void testMidiLearnAndExpressionMapping();
void testPresetBrowserAndFavorites();
void testV182ModVisualizersAndPolyMpe();
void testV190WorkflowZoomTheme();
void testV110AuditFixesAndDSeed();
void testPostV110DeepAuditFixes();
void testV111ClapHostingDiscoveryAndRigs();
void testV112ScannerGlobalSlotsClapModAndWorkflow();
void testV113SonicFidelityUpgrades();
void testOddEvenGlobalVstChannels();
void testV114ProductionReadinessAndDspPolish();
void testCurated64EraRigsAndLazyBuffersAndThreeViews();
void testV201AuditHardening();
void testV202PerfAndParityFixes();
void testProduction10kReadiness();
