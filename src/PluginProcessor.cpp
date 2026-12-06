#include "PluginProcessor.h"
#include "PluginEditor.h"
#include <chrono>

namespace
{
juce::String tapParamId (int tapIndex, const char* suffix)
{
    return "tap" + juce::String (tapIndex) + suffix;
}

juce::String tapParamName (int tapIndex, const char* suffix)
{
    return "Tap " + juce::String (tapIndex + 1) + " " + suffix;
}
} // namespace

class MegaDelayProcessor::AutoPluginScanner : private juce::Timer
{
public:
    AutoPluginScanner (MegaDelayProcessor& ownerProc)
        : proc (ownerProc)
    {
        for (int i = 0; i < proc.getFormatManager().getNumFormats(); ++i)
        {
            if (auto* fmt = proc.getFormatManager().getFormat (i))
            {
                if (fmt->canScanForPlugins())
                    formatsToScan.push_back (fmt);
            }
        }

        if (! formatsToScan.empty())
        {
            advanceFormat();
            if (scanner != nullptr)
                startTimer (15);
        }
    }

    ~AutoPluginScanner() override
    {
        stopTimer();
        scanner.reset();
    }

    bool isScanning() const noexcept { return scanner != nullptr; }

private:
    void advanceFormat()
    {
        scanner.reset();
        while (formatIndex < formatsToScan.size())
        {
            auto* fmt = formatsToScan[formatIndex++];
            auto searchPaths = fmt->getDefaultLocationsToSearch();
            if (searchPaths.getNumPaths() > 0)
            {
                scanner = std::make_unique<juce::PluginDirectoryScanner> (
                    proc.getKnownPlugins(),
                    *fmt,
                    searchPaths,
                    true,
                    proc.getDeadMansPedalFile(),
                    false);
                return;
            }
        }
    }

    void timerCallback() override
    {
        if (scanner == nullptr)
        {
            stopTimer();
            proc.saveKnownPluginsCache();
            return;
        }

        const auto nextFile = scanner->getNextPluginFileThatWillBeScanned();
        if (nextFile.containsIgnoreCase ("MegaDelay"))
        {
            scanner->skipNextFile();
            return;
        }

        juce::String pluginName;
        if (! scanner->scanNextFile (true, pluginName))
        {
            advanceFormat();
            if (scanner == nullptr)
            {
                stopTimer();
                proc.saveKnownPluginsCache();
            }
        }
    }

    MegaDelayProcessor& proc;
    std::vector<juce::AudioPluginFormat*> formatsToScan;
    size_t formatIndex = 0;
    std::unique_ptr<juce::PluginDirectoryScanner> scanner;
};

juce::AudioProcessorValueTreeState::ParameterLayout MegaDelayProcessor::createParameterLayout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout layout;

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "timeMs", 1 }, "Base Delay Time",
        juce::NormalisableRange<float> (1.0f, 9000.0f, 0.1f, 0.36f), 500.0f));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "feedback", 1 }, "Feedback Percent",
        juce::NormalisableRange<float> (0.0f, 1.2f, 0.01f), 0.35f));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "mix", 1 }, "Wet Mix Percent",
        juce::NormalisableRange<float> (0.0f, 1.0f, 0.01f), 0.5f));

    layout.add (std::make_unique<juce::AudioParameterBool> (
        juce::ParameterID { "killDry", 1 }, "Kill Dry", false));

    layout.add (std::make_unique<juce::AudioParameterBool> (
        juce::ParameterID { "trails", 1 }, "Trails", true));

    layout.add (std::make_unique<juce::AudioParameterBool> (
        juce::ParameterID { "fbAllTaps", 1 }, "Feedback All Taps", false));

    layout.add (std::make_unique<juce::AudioParameterInt> (
        juce::ParameterID { "numTaps", 1 }, "Active Taps", kMinTaps, kMaxTaps, kDefaultTaps));

    // Bucket B Global Parameters
    layout.add (std::make_unique<juce::AudioParameterChoice> (
        juce::ParameterID { "spacingMode", 1 }, "Tap Spacing",
        juce::StringArray { "Subdiv", "Golden", "Bounce", "Euclid" }, 0));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "taper", 1 }, "Tap Taper",
        juce::NormalisableRange<float> (-1.0f, 1.0f, 0.01f), 0.0f));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "drag", 1 }, "Drag Cluster",
        juce::NormalisableRange<float> (0.0f, 1.0f, 0.01f), 0.0f));

    layout.add (std::make_unique<juce::AudioParameterChoice> (
        juce::ParameterID { "preampModel", 1 }, "Preamp Model",
        juce::StringArray { "Clean", "EP-3", "DMM", "Tube", "Tape" }, 0));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "preampDrive", 1 }, "Preamp Drive",
        juce::NormalisableRange<float> (0.0f, 1.0f, 0.01f), 0.0f));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "inputSwell", 1 }, "Input Auto-Swell",
        juce::NormalisableRange<float> (0.0f, 1.0f, 0.01f), 0.0f));

    layout.add (std::make_unique<juce::AudioParameterChoice> (
        juce::ParameterID { "dacModel", 1 }, "Clock Voicing",
        juce::StringArray { "Clean", "Tape", "BBD", "12-Bit", "16-Bit", "ADM" }, 0));

    layout.add (std::make_unique<juce::AudioParameterChoice> (
        juce::ParameterID { "clockMult", 1 }, "Clock Multiply",
        juce::StringArray { "1X", "2X", "4X", "8X" }, 0));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "duck", 1 }, "Dynamic Ducking",
        juce::NormalisableRange<float> (0.0f, 1.0f, 0.01f), 0.0f));

    layout.add (std::make_unique<juce::AudioParameterBool> (
        juce::ParameterID { "fbComp", 1 }, "Feedback Compressor", false));

    layout.add (std::make_unique<juce::AudioParameterBool> (
        juce::ParameterID { "freeze", 1 }, "Freeze Buffer", false));

    layout.add (std::make_unique<juce::AudioParameterBool> (
        juce::ParameterID { "delayOff", 1 }, "Delay Off Mode", false));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "vstMacro", 1 }, "VST Macro Escalation",
        juce::NormalisableRange<float> (0.0f, 1.0f, 0.01f), 0.0f));

    juce::StringArray subdivChoices;
    for (const auto& entry : kSubdivTable)
        subdivChoices.add (entry.label);

    const juce::StringArray pitchChoices { "-12", "-7", "-5", "0", "+5", "+7", "+12" };
    const juce::StringArray fltModeChoices { "12DB", "24LP", "24BP", "24HP" };

    for (int i = 0; i < kNumTaps; ++i)
    {
        layout.add (std::make_unique<juce::AudioParameterChoice> (
            juce::ParameterID { tapParamId (i, "subdiv"), 1 }, tapParamName (i, "Subdiv"),
            subdivChoices, kDefaultTapSubdivIndices[static_cast<size_t> (i)]));

        layout.add (std::make_unique<juce::AudioParameterBool> (
            juce::ParameterID { tapParamId (i, "freeTime"), 1 }, tapParamName (i, "Free Time"), false));

        layout.add (std::make_unique<juce::AudioParameterFloat> (
            juce::ParameterID { tapParamId (i, "freeRatio"), 1 }, tapParamName (i, "Free Ratio"),
            juce::NormalisableRange<float> (0.0005f, 18.0f, 0.0001f),
            kSubdivTable[static_cast<size_t> (kDefaultTapSubdivIndices[static_cast<size_t> (i)])].multiplier));

        layout.add (std::make_unique<juce::AudioParameterBool> (
            juce::ParameterID { tapParamId (i, "bypass"), 1 }, tapParamName (i, "VST Bypass"), false));

        layout.add (std::make_unique<juce::AudioParameterFloat> (
            juce::ParameterID { tapParamId (i, "loCut"), 1 }, tapParamName (i, "Lo Cut"),
            juce::NormalisableRange<float> (20.0f, 20000.0f, 1.0f, 0.3f), 20.0f));

        layout.add (std::make_unique<juce::AudioParameterFloat> (
            juce::ParameterID { tapParamId (i, "hiCut"), 1 }, tapParamName (i, "Hi Cut"),
            juce::NormalisableRange<float> (20.0f, 20000.0f, 1.0f, 0.3f), 20000.0f));

        layout.add (std::make_unique<juce::AudioParameterFloat> (
            juce::ParameterID { tapParamId (i, "pan"), 1 }, tapParamName (i, "Pan"),
            juce::NormalisableRange<float> (-1.0f, 1.0f, 0.01f), 0.0f));

        layout.add (std::make_unique<juce::AudioParameterBool> (
            juce::ParameterID { tapParamId (i, "phase"), 1 }, tapParamName (i, "Phase"), false));

        layout.add (std::make_unique<juce::AudioParameterBool> (
            juce::ParameterID { tapParamId (i, "mute"), 1 }, tapParamName (i, "Mute"), false));

        layout.add (std::make_unique<juce::AudioParameterBool> (
            juce::ParameterID { tapParamId (i, "solo"), 1 }, tapParamName (i, "Solo"), false));

        layout.add (std::make_unique<juce::AudioParameterFloat> (
            juce::ParameterID { tapParamId (i, "gain"), 1 }, tapParamName (i, "Gain"),
            juce::NormalisableRange<float> (0.0f, 2.0f, 0.01f), 0.75f));

        layout.add (std::make_unique<juce::AudioParameterBool> (
            juce::ParameterID { tapParamId (i, "autoSleep"), 1 }, tapParamName (i, "Auto Sleep"), true));

        layout.add (std::make_unique<juce::AudioParameterFloat> (
            juce::ParameterID { tapParamId (i, "serial"), 1 }, tapParamName (i, "Serial Blend"),
            juce::NormalisableRange<float> (0.0f, 1.0f, 0.01f), 0.0f));

        // Bucket B Per-Tap Parameters
        layout.add (std::make_unique<juce::AudioParameterBool> (
            juce::ParameterID { tapParamId (i, "reverse"), 1 }, tapParamName (i, "Reverse"), false));

        layout.add (std::make_unique<juce::AudioParameterChoice> (
            juce::ParameterID { tapParamId (i, "pitch"), 1 }, tapParamName (i, "Pitch"),
            pitchChoices, 3));

        layout.add (std::make_unique<juce::AudioParameterChoice> (
            juce::ParameterID { tapParamId (i, "fltMode"), 1 }, tapParamName (i, "Filter Mode"),
            fltModeChoices, 0));

        layout.add (std::make_unique<juce::AudioParameterFloat> (
            juce::ParameterID { tapParamId (i, "res"), 1 }, tapParamName (i, "Resonance"),
            juce::NormalisableRange<float> (0.0f, 0.92f, 0.01f), 0.0f));

        layout.add (std::make_unique<juce::AudioParameterFloat> (
            juce::ParameterID { tapParamId (i, "disp"), 1 }, tapParamName (i, "Dispersion"),
            juce::NormalisableRange<float> (0.0f, 1.0f, 0.01f), 0.0f));

        layout.add (std::make_unique<juce::AudioParameterFloat> (
            juce::ParameterID { tapParamId (i, "attack"), 1 }, tapParamName (i, "Attack Swell"),
            juce::NormalisableRange<float> (0.0f, 1.0f, 0.01f), 0.0f));
    }

    return layout;
}

MegaDelayProcessor::MegaDelayProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput ("Input", juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, juce::Identifier ("Params"), createParameterLayout())
{
    rawGlobal.timeMs      = apvts.getRawParameterValue ("timeMs");
    rawGlobal.feedback    = apvts.getRawParameterValue ("feedback");
    rawGlobal.mix         = apvts.getRawParameterValue ("mix");
    rawGlobal.killDry     = apvts.getRawParameterValue ("killDry");
    rawGlobal.trails      = apvts.getRawParameterValue ("trails");
    rawGlobal.fbAllTaps   = apvts.getRawParameterValue ("fbAllTaps");
    rawGlobal.numTaps     = apvts.getRawParameterValue ("numTaps");
    rawGlobal.spacingMode = apvts.getRawParameterValue ("spacingMode");
    rawGlobal.taper       = apvts.getRawParameterValue ("taper");
    rawGlobal.drag        = apvts.getRawParameterValue ("drag");
    rawGlobal.preampModel = apvts.getRawParameterValue ("preampModel");
    rawGlobal.preampDrive = apvts.getRawParameterValue ("preampDrive");
    rawGlobal.inputSwell  = apvts.getRawParameterValue ("inputSwell");
    rawGlobal.dacModel    = apvts.getRawParameterValue ("dacModel");
    rawGlobal.clockMult   = apvts.getRawParameterValue ("clockMult");
    rawGlobal.duck        = apvts.getRawParameterValue ("duck");
    rawGlobal.fbComp      = apvts.getRawParameterValue ("fbComp");
    rawGlobal.freeze      = apvts.getRawParameterValue ("freeze");
    rawGlobal.delayOff    = apvts.getRawParameterValue ("delayOff");
    rawGlobal.vstMacro    = apvts.getRawParameterValue ("vstMacro");

    for (int i = 0; i < kNumTaps; ++i)
    {
        auto& rt = rawTaps[static_cast<size_t> (i)];
        rt.subdiv    = apvts.getRawParameterValue (tapParamId (i, "subdiv"));
        rt.freeTime  = apvts.getRawParameterValue (tapParamId (i, "freeTime"));
        rt.freeRatio = apvts.getRawParameterValue (tapParamId (i, "freeRatio"));
        rt.bypass    = apvts.getRawParameterValue (tapParamId (i, "bypass"));
        rt.loCut     = apvts.getRawParameterValue (tapParamId (i, "loCut"));
        rt.hiCut     = apvts.getRawParameterValue (tapParamId (i, "hiCut"));
        rt.pan       = apvts.getRawParameterValue (tapParamId (i, "pan"));
        rt.phase     = apvts.getRawParameterValue (tapParamId (i, "phase"));
        rt.mute      = apvts.getRawParameterValue (tapParamId (i, "mute"));
        rt.solo      = apvts.getRawParameterValue (tapParamId (i, "solo"));
        rt.gain      = apvts.getRawParameterValue (tapParamId (i, "gain"));
        rt.autoSleep = apvts.getRawParameterValue (tapParamId (i, "autoSleep"));
        rt.serial    = apvts.getRawParameterValue (tapParamId (i, "serial"));
        rt.reverse   = apvts.getRawParameterValue (tapParamId (i, "reverse"));
        rt.pitch     = apvts.getRawParameterValue (tapParamId (i, "pitch"));
        rt.fltMode   = apvts.getRawParameterValue (tapParamId (i, "fltMode"));
        rt.res       = apvts.getRawParameterValue (tapParamId (i, "res"));
        rt.disp      = apvts.getRawParameterValue (tapParamId (i, "disp"));
        rt.attack    = apvts.getRawParameterValue (tapParamId (i, "attack"));
    }

    juce::addDefaultFormatsToManager (formatManager);

    juce::PropertiesFile::Options propOpts;
    propOpts.applicationName = "MegaDelay";
    propOpts.filenameSuffix = ".settings";
    propOpts.folderName = "MegaDelay";
    propOpts.osxLibrarySubFolder = "Application Support";
    propOpts.storageFormat = juce::PropertiesFile::storeAsXML;
    scannerProps = std::make_unique<juce::PropertiesFile> (propOpts);

    appDataDir = propOpts.getDefaultFile().getParentDirectory();
    appDataDir.createDirectory();
    knownPluginsXmlFile = appDataDir.getChildFile ("KnownPlugins.xml");

    if (knownPluginsXmlFile.existsAsFile())
    {
        if (auto xml = juce::parseXML (knownPluginsXmlFile))
            knownPlugins.recreateFromXml (*xml);
    }

    knownPlugins.addChangeListener (this);

    prepareToPlay (44100.0, 512);
    startDefaultPluginScanIfEmpty();
}

MegaDelayProcessor::~MegaDelayProcessor()
{
    autoScanner.reset();
    knownPlugins.removeChangeListener (this);
    saveKnownPluginsCache();

    for (auto& tap : taps)
        tap.getSlot().unload (nullptr);

    deletionPool.flushAll();
}

void MegaDelayProcessor::changeListenerCallback (juce::ChangeBroadcaster* source)
{
    if (source == &knownPlugins)
        saveKnownPluginsCache();
}

void MegaDelayProcessor::saveKnownPluginsCache() const
{
    if (! appDataDir.exists())
        appDataDir.createDirectory();

    if (auto xml = knownPlugins.createXml())
        xml->writeTo (knownPluginsXmlFile);
}

bool MegaDelayProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto& in = layouts.getMainInputChannelSet();
    const auto& out = layouts.getMainOutputChannelSet();
    if (in != out)
        return false;

    return in == juce::AudioChannelSet::mono() || in == juce::AudioChannelSet::stereo();
}

double MegaDelayProcessor::getTailLengthSeconds() const
{
    const bool trailsEnabled = rawGlobal.trails != nullptr && rawGlobal.trails->load (std::memory_order_relaxed) > 0.5f;
    return trailsEnabled ? kMaxDelaySec : 0.0;
}

void MegaDelayProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    const double sr = sampleRate > 0.0 ? sampleRate : 44100.0;
    const int safeBlock = juce::jmax (512, samplesPerBlock);

    preparedSampleRate.store (sr, std::memory_order_release);
    preparedBlockSize.store (samplesPerBlock > 0 ? samplesPerBlock : 512, std::memory_order_release);
    allocatedBlockSize = safeBlock;

    dryBuf.setSize (2, allocatedBlockSize, false, true, false);
    tapBuf.setSize (2, allocatedBlockSize, false, true, false);
    wetAccum.setSize (2, allocatedBlockSize, false, true, false);
    lastTapBuf.setSize (2, allocatedBlockSize, false, true, false);
    feedbackBuf.setSize (2, allocatedBlockSize, false, true, false);
    serialPrevBuf.setSize (2, allocatedBlockSize, false, true, false);
    outScratchBuf.setSize (2, allocatedBlockSize, false, true, false);

    dryBuf.clear();
    tapBuf.clear();
    wetAccum.clear();
    lastTapBuf.clear();
    feedbackBuf.clear();
    serialPrevBuf.clear();
    outScratchBuf.clear();

    clock.prepare (sr, allocatedBlockSize);
    routing.prepare (sr);
    safety.prepare (sr, allocatedBlockSize);
    for (auto& tap : taps)
        tap.prepare (sr, allocatedBlockSize);
    for (size_t i = 0; i < kNumTaps; ++i)
    {
        tapCpuSmoothed[i] = 0.0f;
        tapCpuPct[i].store (0.0f, std::memory_order_relaxed);
    }

    inputSendSmoother.reset (sr, 0.015);
    inputSendNeedsSnap = true;
    wasBypassedLastBlock = false;
}

void MegaDelayProcessor::releaseResources()
{
    clock.clear();
    for (auto& tap : taps)
    {
        tap.reset();
        tap.getSlot().releaseResources();
    }
    safety.reset();
}

void MegaDelayProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    processInternal (buffer, midi, false);
}

void MegaDelayProcessor::processBlockBypassed (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    processInternal (buffer, midi, true);
}

void MegaDelayProcessor::processInternal (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&, bool isBypassed)
{
    const int totalSamples = buffer.getNumSamples();
    const int numHostCh = buffer.getNumChannels();
    if (totalSamples <= 0 || numHostCh <= 0 || allocatedBlockSize <= 0)
        return;

    const bool trailsEnabled = rawGlobal.trails->load (std::memory_order_relaxed) > 0.5f;

    if (isBypassed && ! trailsEnabled)
    {
        if (! wasBypassedLastBlock)
        {
            clock.clear();
            lastTapBuf.clear();
            feedbackBuf.clear();
            serialPrevBuf.clear();
            wetAccum.clear();
            routing.reset();
            safety.reset();
            for (auto& tap : taps)
                tap.reset();
            for (size_t i = 0; i < kNumTaps; ++i)
            {
                tapCpuSmoothed[i] = 0.0f;
                tapCpuPct[i].store (0.0f, std::memory_order_relaxed);
            }
        }
        wasBypassedLastBlock = true;
        inputSendNeedsSnap = true;

        const bool killDry = rawGlobal.killDry->load (std::memory_order_relaxed) > 0.5f;
        if (killDry)
            buffer.clear();
        return;
    }

    wasBypassedLastBlock = isBypassed;

    int offset = 0;
    while (offset < totalSamples)
    {
        const int chunk = juce::jmin (allocatedBlockSize, totalSamples - offset);

        const float* inL = buffer.getReadPointer (0, offset);
        const float* inR = numHostCh >= 2 ? buffer.getReadPointer (1, offset) : inL;

        dryBuf.copyFrom (0, 0, inL, chunk);
        dryBuf.copyFrom (1, 0, inR, chunk);

        processChunk (chunk, getPlayHead(), isBypassed);

        buffer.copyFrom (0, offset, outScratchBuf, 0, 0, chunk);
        if (numHostCh >= 2)
            buffer.copyFrom (1, offset, outScratchBuf, 1, 0, chunk);

        for (int ch = 2; ch < numHostCh; ++ch)
            buffer.clear (ch, offset, chunk);

        offset += chunk;
    }
}

void MegaDelayProcessor::processChunk (int n, juce::AudioPlayHead* activePlayHead, bool isBypassed)
{
    if (safety.consumePanic())
    {
        clock.clear();
        lastTapBuf.clear();
        feedbackBuf.clear();
        serialPrevBuf.clear();
        wetAccum.clear();
        routing.reset();
        safety.reset();
        for (auto& tap : taps)
            tap.reset();
    }

    const float masterTimeMs  = rawGlobal.timeMs->load (std::memory_order_relaxed);
    const float baseFeedback  = rawGlobal.feedback->load (std::memory_order_relaxed);
    const float mixAmt        = rawGlobal.mix->load (std::memory_order_relaxed);
    const bool killDry        = rawGlobal.killDry->load (std::memory_order_relaxed) > 0.5f;
    const bool fbAllTaps      = rawGlobal.fbAllTaps != nullptr && rawGlobal.fbAllTaps->load (std::memory_order_relaxed) > 0.5f;

    const int spacingMode     = rawGlobal.spacingMode != nullptr ? juce::roundToInt (rawGlobal.spacingMode->load (std::memory_order_relaxed)) : 0;
    const float taperAmt      = rawGlobal.taper != nullptr ? rawGlobal.taper->load (std::memory_order_relaxed) : 0.0f;
    const float dragAmt       = rawGlobal.drag != nullptr ? rawGlobal.drag->load (std::memory_order_relaxed) : 0.0f;
    const int preampModel     = rawGlobal.preampModel != nullptr ? juce::roundToInt (rawGlobal.preampModel->load (std::memory_order_relaxed)) : 0;
    const float preampDrive   = rawGlobal.preampDrive != nullptr ? rawGlobal.preampDrive->load (std::memory_order_relaxed) : 0.0f;
    const float inputSwell    = rawGlobal.inputSwell != nullptr ? rawGlobal.inputSwell->load (std::memory_order_relaxed) : 0.0f;
    const int dacModel        = rawGlobal.dacModel != nullptr ? juce::roundToInt (rawGlobal.dacModel->load (std::memory_order_relaxed)) : 0;
    const int clockMult       = rawGlobal.clockMult != nullptr ? juce::roundToInt (rawGlobal.clockMult->load (std::memory_order_relaxed)) : 0;
    const float duckAmt       = rawGlobal.duck != nullptr ? rawGlobal.duck->load (std::memory_order_relaxed) : 0.0f;
    const bool fbComp         = rawGlobal.fbComp != nullptr && rawGlobal.fbComp->load (std::memory_order_relaxed) > 0.5f;
    const bool freezeEnabled  = rawGlobal.freeze != nullptr && rawGlobal.freeze->load (std::memory_order_relaxed) > 0.5f;
    const bool delayOff       = rawGlobal.delayOff != nullptr && rawGlobal.delayOff->load (std::memory_order_relaxed) > 0.5f;

    const bool rubHeld   = momentaryRubber.load (std::memory_order_relaxed);
    const bool brakeHeld = momentaryBrake.load (std::memory_order_relaxed);
    const bool warpHeld  = momentaryWarp.load (std::memory_order_relaxed);
    const float feedbackAmt = warpHeld ? juce::jmax (baseFeedback, 1.12f) : baseFeedback;

    const double sr = clock.getSampleRate();
    const int activeTaps = getActiveTapCount();
    float freezeLoopSamples = static_cast<float> (masterTimeMs * 0.001 * sr);
    if (freezeEnabled)
    {
        float maxTapSamples = 0.0f;
        for (int i = 0; i < activeTaps; ++i)
        {
            const auto& rp = rawTaps[static_cast<size_t> (i)];
            const int subdivIdx = juce::jlimit (0, kNumSubdivs - 1, juce::roundToInt (rp.subdiv->load (std::memory_order_relaxed)));
            const bool useFree = rp.freeTime != nullptr && rp.freeTime->load (std::memory_order_relaxed) > 0.5f;
            const float subdivMult = (useFree && rp.freeRatio != nullptr)
                                         ? rp.freeRatio->load (std::memory_order_relaxed)
                                         : kSubdivTable[static_cast<size_t> (subdivIdx)].multiplier;
            const float s = routing.computeTapDelaySamples (
                sr, masterTimeMs, false, 120.0, subdivMult, 0, false,
                clock.getMaxDelaySamples(), spacingMode, i, activeTaps, dragAmt, false, 1.0f);
            maxTapSamples = juce::jmax (maxTapSamples, s);
        }
        if (maxTapSamples >= 64.0f)
            freezeLoopSamples = maxTapSamples;
    }

    const float targetInputSend = isBypassed ? 0.0f : 1.0f;
    if (inputSendNeedsSnap)
    {
        inputSendSmoother.setCurrentAndTargetValue (targetInputSend);
        inputSendNeedsSnap = false;
    }
    else
    {
        inputSendSmoother.setTargetValue (targetInputSend);
    }

    // Smooth input send for click-free Trails soft-bypass + Layer 1 Preamp/DAC/Freeze/Performance
    float* dryL = dryBuf.getWritePointer (0);
    float* dryR = dryBuf.getWritePointer (1);
    if (inputSendSmoother.isSmoothing())
    {
        float* sendL = tapBuf.getWritePointer (0);
        float* sendR = tapBuf.getWritePointer (1);
        for (int i = 0; i < n; ++i)
        {
            const float s = inputSendSmoother.getNextValue();
            sendL[i] = dryL[i] * s;
            sendR[i] = dryR[i] * s;
        }
        clock.beginBlock (sendL, sendR, n, 1.0f, preampModel, preampDrive, inputSwell,
                          dacModel, clockMult, freezeEnabled, rubHeld, brakeHeld, freezeLoopSamples);
    }
    else
    {
        const float sendGain = inputSendSmoother.getCurrentValue();
        inputSendSmoother.skip (n);
        clock.beginBlock (dryL, dryR, n, sendGain, preampModel, preampDrive, inputSwell,
                          dacModel, clockMult, freezeEnabled, rubHeld, brakeHeld, freezeLoopSamples);
    }

    juce::AudioBuffer<float> tapView (tapBuf.getArrayOfWritePointers(), 2, n);
    juce::AudioBuffer<float> serialView (serialPrevBuf.getArrayOfWritePointers(), 2, n);
    juce::AudioBuffer<float> wetView (wetAccum.getArrayOfWritePointers(), 2, n);
    juce::AudioBuffer<float> lastView (lastTapBuf.getArrayOfWritePointers(), 2, n);
    juce::AudioBuffer<float> fbView (feedbackBuf.getArrayOfWritePointers(), 2, n);
    juce::AudioBuffer<float> dryView (dryBuf.getArrayOfWritePointers(), 2, n);
    juce::AudioBuffer<float> outView (outScratchBuf.getArrayOfWritePointers(), 2, n);

    wetView.clear();
    lastView.clear();

    const float perfScale = clock.getPerformanceTimeScale();

    bool anySolo = false;
    for (int i = 0; i < activeTaps; ++i)
    {
        if (rawTaps[static_cast<size_t> (i)].solo->load (std::memory_order_relaxed) > 0.5f)
        {
            anySolo = true;
            break;
        }
    }

    const double invBlockBudgetPct = (n > 0 && sr > 0.0) ? (100.0 * sr / static_cast<double> (n)) : 0.0;

    for (int i = 0; i < activeTaps; ++i)
    {
        const auto tStart = std::chrono::steady_clock::now();

        const auto& rp = rawTaps[static_cast<size_t> (i)];
        const int subdivIdx = juce::jlimit (0, kNumSubdivs - 1, juce::roundToInt (rp.subdiv->load (std::memory_order_relaxed)));
        const bool useFree = rp.freeTime != nullptr && rp.freeTime->load (std::memory_order_relaxed) > 0.5f;
        const float subdivMult = (useFree && rp.freeRatio != nullptr)
                                     ? rp.freeRatio->load (std::memory_order_relaxed)
                                     : kSubdivTable[static_cast<size_t> (subdivIdx)].multiplier;

        const bool hostBypass = rp.bypass->load (std::memory_order_relaxed) > 0.5f;
        const float loCutHz   = rp.loCut->load (std::memory_order_relaxed);
        const float hiCutHz   = rp.hiCut->load (std::memory_order_relaxed);
        const float pan       = rp.pan->load (std::memory_order_relaxed);
        const bool phaseFlip  = rp.phase->load (std::memory_order_relaxed) > 0.5f;
        const bool muted      = rp.mute->load (std::memory_order_relaxed) > 0.5f;
        const bool soloed     = rp.solo->load (std::memory_order_relaxed) > 0.5f;
        const float rawGain   = rp.gain->load (std::memory_order_relaxed);
        const bool autoSleep  = rp.autoSleep->load (std::memory_order_relaxed) > 0.5f;

        const bool revPlay    = rp.reverse != nullptr && rp.reverse->load (std::memory_order_relaxed) > 0.5f;
        const int pitchIdx    = rp.pitch != nullptr ? juce::jlimit (0, kNumPitchChoices - 1, juce::roundToInt (rp.pitch->load (std::memory_order_relaxed))) : 3;
        const int pitchSemi   = kPitchSemitoneTable[static_cast<size_t> (pitchIdx)];
        const int fltMode     = rp.fltMode != nullptr ? juce::roundToInt (rp.fltMode->load (std::memory_order_relaxed)) : 0;
        const float fltRes    = rp.res != nullptr ? rp.res->load (std::memory_order_relaxed) : 0.0f;
        const float dispAmt   = rp.disp != nullptr ? rp.disp->load (std::memory_order_relaxed) : 0.0f;
        const float atkAmt    = rp.attack != nullptr ? rp.attack->load (std::memory_order_relaxed) : 0.0f;

        const float taperedGain = juce::jlimit (0.0f, 2.0f, rawGain * Layer2Routing::computeTaperGain (taperAmt, i, activeTaps));

        auto& tap = taps[static_cast<size_t> (i)];
        const bool pluginActive = tap.getSlot().hasInstance() && ! hostBypass;
        const int pluginLatency = tap.getSlot().getLatencySamples();

        const float targetDelaySamples = routing.computeTapDelaySamples (
            sr, masterTimeMs, false, 120.0, subdivMult,
            pluginLatency, pluginActive, clock.getMaxDelaySamples(),
            spacingMode, i, activeTaps, dragAmt, delayOff, perfScale);

        const float serialBlend = (i == 0 || rp.serial == nullptr)
                                    ? 0.0f
                                    : rp.serial->load (std::memory_order_relaxed);
        routing.setTapSerialBlend (i, serialBlend);
        routing.fillTapInput (i, clock, targetDelaySamples, serialView, tapView, n);

        tap.processBlock (tapView, scratchMidi, activePlayHead, hostBypass,
                          loCutHz, hiCutHz, phaseFlip, pan, taperedGain, muted, autoSleep,
                          revPlay, pitchSemi, fltMode, fltRes, dispAmt, atkAmt);

        serialView.copyFrom (0, 0, tapView, 0, 0, n);
        serialView.copyFrom (1, 0, tapView, 1, 0, n);

        const bool audible = ! muted && (! anySolo || soloed);
        if (audible)
        {
            wetView.addFrom (0, 0, tapView, 0, 0, n);
            wetView.addFrom (1, 0, tapView, 1, 0, n);
            lastView.copyFrom (0, 0, tapView, 0, 0, n);
            lastView.copyFrom (1, 0, tapView, 1, 0, n);
        }
        else
        {
            (void) tap.consumeOutputPeak();
        }

        const auto tEnd = std::chrono::steady_clock::now();
        const double elapsedSec = std::chrono::duration<double> (tEnd - tStart).count();
        const float instPct = juce::jlimit (0.0f, 999.0f, static_cast<float> (elapsedSec * invBlockBudgetPct));
        auto& sm = tapCpuSmoothed[static_cast<size_t> (i)];
        sm = sm * 0.88f + instPct * 0.12f;
        tapCpuPct[static_cast<size_t> (i)].store (sm, std::memory_order_relaxed);
    }

    for (int i = activeTaps; i < kNumTaps; ++i)
    {
        tapCpuSmoothed[static_cast<size_t> (i)] = 0.0f;
        tapCpuPct[static_cast<size_t> (i)].store (0.0f, std::memory_order_relaxed);
    }

    const auto& fbSrc = fbAllTaps ? wetView : lastView;
    fbView.copyFrom (0, 0, fbSrc, 0, 0, n);
    fbView.copyFrom (1, 0, fbSrc, 1, 0, n);
    safety.processFeedbackReturn (fbView, n, feedbackAmt, fbComp);
    clock.pushFeedback (fbView.getReadPointer (0), fbView.getReadPointer (1), n, freezeEnabled);

    safety.processMasterOutput (outView, dryView, wetView, n, mixAmt, killDry, duckAmt);
}

bool MegaDelayProcessor::loadPluginOnTap (int tapIndex, const juce::PluginDescription& desc, juce::String* errorOut)
{
    if (tapIndex < 0 || tapIndex >= kNumTaps)
        return false;

    return taps[static_cast<size_t> (tapIndex)].getSlot().loadPlugin (
        desc, formatManager, getPreparedSampleRate(), getPreparedBlockSize(),
        &deletionPool, nullptr, errorOut);
}

void MegaDelayProcessor::clearPluginOnTap (int tapIndex)
{
    if (tapIndex < 0 || tapIndex >= kNumTaps)
        return;

    taps[static_cast<size_t> (tapIndex)].getSlot().unload (&deletionPool);
}

int MegaDelayProcessor::getActiveTapCount() const noexcept
{
    if (rawGlobal.numTaps == nullptr)
        return kDefaultTaps;

    return juce::jlimit (kMinTaps, kMaxTaps, juce::roundToInt (rawGlobal.numTaps->load (std::memory_order_relaxed)));
}

void MegaDelayProcessor::setActiveTapCount (int count)
{
    const int clamped = juce::jlimit (kMinTaps, kMaxTaps, count);
    if (auto* param = apvts.getParameter ("numTaps"))
        param->setValueNotifyingHost (param->convertTo0to1 (static_cast<float> (clamped)));
}

bool MegaDelayProcessor::isAutoScanning() const noexcept
{
    return autoScanner != nullptr && autoScanner->isScanning();
}

void MegaDelayProcessor::startDefaultPluginScanIfEmpty()
{
    if (knownPlugins.getNumTypes() > 0)
        return;

    juce::WeakReference<MegaDelayProcessor> safeThis (this);
    juce::MessageManager::callAsync ([safeThis]
    {
        if (safeThis != nullptr && safeThis->knownPlugins.getNumTypes() == 0 && safeThis->autoScanner == nullptr)
            safeThis->autoScanner = std::make_unique<AutoPluginScanner> (*safeThis);
    });
}

void MegaDelayProcessor::setAllTapsSerialBlend (float blend)
{
    const float clamped = juce::jlimit (0.0f, 1.0f, blend);
    for (int i = 1; i < kNumTaps; ++i)
        setTapSerialBlendParam (i, clamped);
}

bool MegaDelayProcessor::areAllActiveTapsSerial() const noexcept
{
    const int active = getActiveTapCount();
    if (active <= 1)
        return false;

    for (int i = 1; i < active; ++i)
    {
        if (getTapSerialBlend (i) < 0.5f)
            return false;
    }
    return true;
}

float MegaDelayProcessor::getTapSerialBlend (int tapIndex) const noexcept
{
    if (tapIndex <= 0 || tapIndex >= kNumTaps)
        return 0.0f;

    const auto* ptr = rawTaps[static_cast<size_t> (tapIndex)].serial;
    return ptr != nullptr ? juce::jlimit (0.0f, 1.0f, ptr->load (std::memory_order_relaxed)) : 0.0f;
}

void MegaDelayProcessor::setTapSerialBlendParam (int tapIndex, float blend)
{
    if (tapIndex <= 0 || tapIndex >= kNumTaps)
        return;

    const float clamped = juce::jlimit (0.0f, 1.0f, blend);
    if (auto* param = apvts.getParameter (tapParamId (tapIndex, "serial")))
        param->setValueNotifyingHost (param->convertTo0to1 (clamped));
}

bool MegaDelayProcessor::isFeedbackAllTaps() const noexcept
{
    return rawGlobal.fbAllTaps != nullptr && rawGlobal.fbAllTaps->load (std::memory_order_relaxed) > 0.5f;
}

void MegaDelayProcessor::setFeedbackAllTaps (bool allTaps)
{
    if (auto* param = apvts.getParameter ("fbAllTaps"))
        param->setValueNotifyingHost (allTaps ? 1.0f : 0.0f);
}

void MegaDelayProcessor::applyVstMacroEscalation (float macroNormalized)
{
    const float clamped = juce::jlimit (0.0f, 1.0f, macroNormalized);
    lastAppliedVstMacro = clamped;
    const int active = getActiveTapCount();
    for (int i = 0; i < active; ++i)
    {
        const float ramp = (active > 1)
                               ? (0.35f + 0.65f * (static_cast<float> (i) / static_cast<float> (active - 1)))
                               : 1.0f;
        taps[static_cast<size_t> (i)].getSlot().applyMacroToPrimaryParameter (clamped * ramp);
    }
}

void MegaDelayProcessor::pollVstMacroAutomation()
{
    if (rawGlobal.vstMacro == nullptr)
        return;

    const float val = rawGlobal.vstMacro->load (std::memory_order_relaxed);
    if (std::abs (val - lastAppliedVstMacro) > 1.0e-4f)
        applyVstMacroEscalation (val);
}

bool MegaDelayProcessor::hasActiveTapBucketBEffects (int tapIndex) const noexcept
{
    if (tapIndex < 0 || tapIndex >= kNumTaps)
        return false;

    const auto& rp = rawTaps[static_cast<size_t> (tapIndex)];
    const bool rev   = rp.reverse != nullptr && rp.reverse->load (std::memory_order_relaxed) > 0.5f;
    const int pitch  = rp.pitch != nullptr ? juce::roundToInt (rp.pitch->load (std::memory_order_relaxed)) : 3;
    const int flt    = rp.fltMode != nullptr ? juce::roundToInt (rp.fltMode->load (std::memory_order_relaxed)) : 0;
    const float res  = rp.res != nullptr ? rp.res->load (std::memory_order_relaxed) : 0.0f;
    const float disp = rp.disp != nullptr ? rp.disp->load (std::memory_order_relaxed) : 0.0f;
    const float atk  = rp.attack != nullptr ? rp.attack->load (std::memory_order_relaxed) : 0.0f;

    return rev || (pitch != 3) || (flt != 0) || (res > 0.01f) || (disp > 0.01f) || (atk > 0.01f);
}

juce::String MegaDelayProcessor::getTapCustomName (int tapIndex) const
{
    if (tapIndex < 0 || tapIndex >= kNumTaps)
        return {};

    const juce::ScopedLock sl (tapNamesLock);
    return customTapNames[static_cast<size_t> (tapIndex)];
}

void MegaDelayProcessor::setTapCustomName (int tapIndex, const juce::String& newName)
{
    if (tapIndex < 0 || tapIndex >= kNumTaps)
        return;

    auto trimmed = newName.trim().substring (0, 32);
    if (trimmed == juce::String (tapIndex + 1)
        || trimmed.equalsIgnoreCase ("T" + juce::String (tapIndex + 1))
        || trimmed.equalsIgnoreCase ("Tap " + juce::String (tapIndex + 1)))
    {
        trimmed.clear();
    }

    const juce::ScopedLock sl (tapNamesLock);
    customTapNames[static_cast<size_t> (tapIndex)] = trimmed;
}

bool MegaDelayProcessor::isTapUsingFreeTime (int index) const noexcept
{
    if (index < 0 || index >= kNumTaps)
        return false;
    const auto* ptr = rawTaps[static_cast<size_t> (index)].freeTime;
    return ptr != nullptr && ptr->load (std::memory_order_relaxed) > 0.5f;
}

void MegaDelayProcessor::setTapFreeDelayMs (int index, float delayMs)
{
    if (index < 0 || index >= kNumTaps)
        return;

    const float masterMs = rawGlobal.timeMs != nullptr
                               ? juce::jmax (1.0f, rawGlobal.timeMs->load (std::memory_order_relaxed))
                               : 500.0f;
    const float clampedMs = juce::jlimit (0.5f, static_cast<float> (kMaxDelaySec * 1000.0), delayMs);
    const float ratio = juce::jlimit (0.0005f, 18.0f, clampedMs / masterMs);

    if (auto* ft = apvts.getParameter (tapParamId (index, "freeTime")))
        ft->setValueNotifyingHost (1.0f);
    if (auto* fr = apvts.getParameter (tapParamId (index, "freeRatio")))
        fr->setValueNotifyingHost (fr->convertTo0to1 (ratio));
}

void MegaDelayProcessor::clearTapFreeTime (int index)
{
    if (index < 0 || index >= kNumTaps)
        return;

    if (auto* ft = apvts.getParameter (tapParamId (index, "freeTime")))
        ft->setValueNotifyingHost (0.0f);
}

float MegaDelayProcessor::getTapEffectiveDelayMs (int index) const noexcept
{
    if (index < 0 || index >= kNumTaps)
        return 0.0f;

    const double sr = preparedSampleRate.load (std::memory_order_acquire);
    if (sr <= 0.0)
        return 0.0f;

    const auto& rp = rawTaps[static_cast<size_t> (index)];
    const int subdivIdx = juce::jlimit (0, kNumSubdivs - 1, juce::roundToInt (rp.subdiv->load (std::memory_order_relaxed)));
    const bool useFree = rp.freeTime != nullptr && rp.freeTime->load (std::memory_order_relaxed) > 0.5f;
    const float subdivMult = (useFree && rp.freeRatio != nullptr)
                                 ? rp.freeRatio->load (std::memory_order_relaxed)
                                 : kSubdivTable[static_cast<size_t> (subdivIdx)].multiplier;

    const float masterTimeMs = rawGlobal.timeMs->load (std::memory_order_relaxed);
    const bool hostBypass = rp.bypass->load (std::memory_order_relaxed) > 0.5f;
    const int spacingMode = rawGlobal.spacingMode != nullptr ? juce::roundToInt (rawGlobal.spacingMode->load (std::memory_order_relaxed)) : 0;
    const float dragAmt = rawGlobal.drag != nullptr ? rawGlobal.drag->load (std::memory_order_relaxed) : 0.0f;
    const bool delayOff = rawGlobal.delayOff != nullptr && rawGlobal.delayOff->load (std::memory_order_relaxed) > 0.5f;
    const int activeTaps = getActiveTapCount();

    const auto& slot = taps[static_cast<size_t> (index)].getSlot();
    const bool pluginActive = slot.hasInstance() && ! hostBypass;
    const int pluginLatency = slot.getLatencySamples();

    const float delaySamples = routing.computeTapDelaySamples (
        sr, masterTimeMs, false, 120.0, subdivMult,
        pluginLatency, pluginActive, clock.getMaxDelaySamples(),
        spacingMode, index, activeTaps, dragAmt, delayOff, clock.getPerformanceTimeScale());

    return static_cast<float> ((static_cast<double> (delaySamples) / sr) * 1000.0);
}

float MegaDelayProcessor::getTapTaperedGain (int index) const noexcept
{
    if (index < 0 || index >= kNumTaps)
        return 0.75f;

    const auto* gPtr = rawTaps[static_cast<size_t> (index)].gain;
    const float rawGain = gPtr != nullptr ? gPtr->load (std::memory_order_relaxed) : 0.75f;
    const float taperAmt = rawGlobal.taper != nullptr ? rawGlobal.taper->load (std::memory_order_relaxed) : 0.0f;
    return juce::jlimit (0.0f, 2.0f, rawGain * Layer2Routing::computeTaperGain (taperAmt, index, getActiveTapCount()));
}

float MegaDelayProcessor::getTapCpuPercent (int index) const noexcept
{
    if (index < 0 || index >= kNumTaps)
        return 0.0f;

    return juce::jlimit (0.0f, 999.0f, tapCpuPct[static_cast<size_t> (index)].load (std::memory_order_relaxed));
}

size_t MegaDelayProcessor::getTapMemoryBytes (int index) const noexcept
{
    if (index < 0 || index >= kNumTaps)
        return 0;

    const double sr = juce::jmax (1.0, preparedSampleRate.load (std::memory_order_acquire));
    const double delaySec = static_cast<double> (getTapEffectiveDelayMs (index)) * 0.001;
    const size_t delayWindowBytes = static_cast<size_t> (std::ceil (delaySec * sr)) * 2u * sizeof (float);
    const auto& tap = taps[static_cast<size_t> (index)];

    return tap.getBufferBytes() + tap.getSlot().getEstimatedRamBytes() + delayWindowBytes;
}

void MegaDelayProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    juce::XmlElement root ("MegaDelayState");
    root.setAttribute ("version", 2);

    if (auto paramsXml = apvts.copyState().createXml())
        root.addChildElement (paramsXml.release());

    auto* metaElem = root.createNewChildElement ("EngineMeta");
    metaElem->setAttribute ("stackVertical", stackVerticalPref.load (std::memory_order_acquire) ? 1 : 0);

    {
        const juce::ScopedLock sl (tapNamesLock);
        auto* namesElem = root.createNewChildElement ("TapNames");
        for (int i = 0; i < kNumTaps; ++i)
        {
            const auto& custom = customTapNames[static_cast<size_t> (i)];
            if (custom.isNotEmpty())
            {
                auto* t = namesElem->createNewChildElement ("Tap");
                t->setAttribute ("index", i);
                t->setAttribute ("name", custom);
            }
        }
    }

    auto* pluginsElem = root.createNewChildElement ("HostedPlugins");
    for (int i = 0; i < kNumTaps; ++i)
    {
        juce::PluginDescription desc;
        juce::MemoryBlock chunk;
        if (taps[static_cast<size_t> (i)].getSlot().getState (desc, chunk))
        {
            auto* tapElem = pluginsElem->createNewChildElement ("Tap");
            tapElem->setAttribute ("index", i);

            if (auto descXml = desc.createXml())
                tapElem->addChildElement (descXml.release());

            if (chunk.getSize() > 0)
            {
                auto* stateElem = tapElem->createNewChildElement ("PluginState");
                stateElem->addTextElement (chunk.toBase64Encoding());
            }
        }
    }

    copyXmlToBinary (root, destData);
}

void MegaDelayProcessor::applyTapRestores (std::array<PendingTapRestore, kNumTaps> restores)
{
    const double sr = getPreparedSampleRate();
    const int bs = getPreparedBlockSize();

    for (int i = 0; i < kNumTaps; ++i)
    {
        auto& item = restores[static_cast<size_t> (i)];
        auto& slot = taps[static_cast<size_t> (i)].getSlot();

        if (item.hasPlugin)
        {
            const juce::MemoryBlock* statePtr = item.stateChunk.getSize() > 0 ? &item.stateChunk : nullptr;
            slot.loadPlugin (item.desc, formatManager, sr, bs, &deletionPool, statePtr, nullptr);
        }
        else
        {
            slot.unload (&deletionPool);
        }
    }
}

void MegaDelayProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    auto root = getXmlFromBinary (data, sizeInBytes);
    if (root == nullptr)
        return;

    if (root->hasTagName (apvts.state.getType()))
    {
        apvts.replaceState (juce::ValueTree::fromXml (*root));
        return;
    }

    if (! root->hasTagName ("MegaDelayState"))
        return;

    const int stateVersion = root->getIntAttribute ("version", 1);

    if (auto* paramsXml = root->getChildByName (apvts.state.getType()))
    {
        if (stateVersion <= 1)
        {
            bool hasPerTapSerialInXml = false;
            bool legacySerial = false;
            for (auto* child : paramsXml->getChildIterator())
            {
                const auto id = child->getStringAttribute ("id");
                if (id.endsWith ("serial") && id != "parallelSerial")
                    hasPerTapSerialInXml = true;
                else if (id == "parallelSerial")
                    legacySerial = child->getDoubleAttribute ("value", 0.0) > 0.5;
            }

            if (! hasPerTapSerialInXml)
            {
                for (int i = 0; i < kNumTaps; ++i)
                {
                    auto* pElem = paramsXml->createNewChildElement ("PARAM");
                    pElem->setAttribute ("id", tapParamId (i, "serial"));
                    pElem->setAttribute ("value", (i > 0 && legacySerial) ? 1.0 : 0.0);
                }
            }
        }

        apvts.replaceState (juce::ValueTree::fromXml (*paramsXml));
    }

    if (auto* metaElem = root->getChildByName ("EngineMeta"))
        stackVerticalPref.store (metaElem->getIntAttribute ("stackVertical", 1) != 0, std::memory_order_release);

    {
        const juce::ScopedLock sl (tapNamesLock);
        for (auto& n : customTapNames)
            n.clear();

        if (auto* namesElem = root->getChildByName ("TapNames"))
        {
            for (auto* t : namesElem->getChildWithTagNameIterator ("Tap"))
            {
                const int idx = t->getIntAttribute ("index", -1);
                if (idx >= 0 && idx < kNumTaps)
                    customTapNames[static_cast<size_t> (idx)] = t->getStringAttribute ("name").trim().substring (0, 32);
            }
        }
    }

    std::array<PendingTapRestore, kNumTaps> restores;
    if (auto* pluginsElem = root->getChildByName ("HostedPlugins"))
    {
        for (auto* tapElem : pluginsElem->getChildWithTagNameIterator ("Tap"))
        {
            const int idx = tapElem->getIntAttribute ("index", -1);
            if (idx < 0 || idx >= kNumTaps)
                continue;

            if (auto* descXml = tapElem->getChildByName ("PLUGIN"))
            {
                juce::PluginDescription parsedDesc;
                if (parsedDesc.loadFromXml (*descXml))
                {
                    auto& dst = restores[static_cast<size_t> (idx)];
                    dst.hasPlugin = true;
                    dst.desc = parsedDesc;

                    if (auto* stateElem = tapElem->getChildByName ("PluginState"))
                    {
                        const auto b64 = stateElem->getAllSubText().trim();
                        if (b64.isNotEmpty())
                            dst.stateChunk.fromBase64Encoding (b64);
                    }
                }
            }
        }
    }

    if (juce::MessageManager::getInstance()->isThisTheMessageThread())
    {
        applyTapRestores (std::move (restores));
    }
    else
    {
        juce::WeakReference<MegaDelayProcessor> safeThis (this);
        juce::MessageManager::callAsync ([safeThis, r = std::move (restores)]() mutable
        {
            if (safeThis != nullptr)
                safeThis->applyTapRestores (std::move (r));
        });
    }
}

juce::AudioProcessorEditor* MegaDelayProcessor::createEditor()
{
    return new MegaDelayEditor (*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new MegaDelayProcessor();
}
