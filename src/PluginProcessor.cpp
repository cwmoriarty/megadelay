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

// Applies A/B Morph and VST Macro automation on the message thread even when no editor is open.
class MegaDelayProcessor::AutomationPoller : private juce::Timer
{
public:
    explicit AutomationPoller (MegaDelayProcessor& ownerProc) : proc (ownerProc) { startTimerHz (30); }
    ~AutomationPoller() override { stopTimer(); }

private:
    void timerCallback() override
    {
        proc.pollVstMacroAutomation();
        proc.pollMorphAutomation();
    }

    MegaDelayProcessor& proc;
};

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

    // Zone B Global Parameters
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
        juce::StringArray { "Clean", "Tape", "BBD", "12-Bit", "10-Bit", "ADM" }, 0));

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

    layout.add (std::make_unique<juce::AudioParameterChoice> (
        juce::ParameterID { "xoverMode", 1 }, "Crossover Mode",
        juce::StringArray { "Off", "Split", "Odd/Ev" }, 0));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "xoverFreq", 1 }, "Crossover Frequency",
        juce::NormalisableRange<float> (60.0f, 4000.0f, 1.0f, 0.38f), 350.0f));

    layout.add (std::make_unique<juce::AudioParameterChoice> (
        juce::ParameterID { "stereoMode", 1 }, "Stereo Matrix",
        juce::StringArray { "Normal", "PingPong", "CrissX", "Mid/Side", "Haas", "Dim-W" }, 0));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "stereoWidth", 1 }, "Stereo Width",
        juce::NormalisableRange<float> (0.0f, 2.0f, 0.01f), 1.0f));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "grooveSwing", 1 }, "Groove Swing",
        juce::NormalisableRange<float> (-1.0f, 1.0f, 0.01f), 0.0f));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "grooveFeel", 1 }, "Groove Feel",
        juce::NormalisableRange<float> (-1.0f, 1.0f, 0.01f), 0.0f));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "tapSpread", 1 }, "Tap Spread",
        juce::NormalisableRange<float> (0.0f, 1.0f, 0.01f), 1.0f));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "tapSkew", 1 }, "Tap Skew",
        juce::NormalisableRange<float> (-1.0f, 1.0f, 0.01f), 0.0f));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "tapRandom", 1 }, "Tap Random",
        juce::NormalisableRange<float> (0.0f, 1.0f, 0.01f), 0.0f));

    layout.add (std::make_unique<juce::AudioParameterChoice> (
        juce::ParameterID { "freezeMode", 1 }, "Freeze Mode",
        juce::StringArray { "Lock", "Overdub", "Replace" }, 0));

    layout.add (std::make_unique<juce::AudioParameterBool> (
        juce::ParameterID { "loopHalfSpeed", 1 }, "Loop Half Speed", false));

    layout.add (std::make_unique<juce::AudioParameterBool> (
        juce::ParameterID { "loopReverse", 1 }, "Loop Reverse", false));

    layout.add (std::make_unique<juce::AudioParameterChoice> (
        juce::ParameterID { "eraMode", 1 }, "Era Voicing",
        juce::StringArray { "Present", "Past", "Future" }, 0));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "echoDensity", 1 }, "EchoVerb Density",
        juce::NormalisableRange<float> (0.0f, 1.0f, 0.01f), 0.0f));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "abMorph", 1 }, "A/B Morph",
        juce::NormalisableRange<float> (0.0f, 1.0f, 0.005f), 0.0f));

    juce::StringArray subdivChoices;
    for (const auto& entry : kSubdivTable)
        subdivChoices.add (entry.label);

    const juce::StringArray pitchChoices   { "-12", "-7", "-5", "0", "+5", "+7", "+12" };
    const juce::StringArray fltModeChoices { "12DB", "24LP", "24BP", "24HP" };
    const juce::StringArray bandChoices    { "Auto", "Full", "Low", "High" };
    const juce::StringArray msModeChoices  { "Auto", "L/R", "Mid", "Side", "Ping" };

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

        // Zone B Per-Tap Parameters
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

        layout.add (std::make_unique<juce::AudioParameterChoice> (
            juce::ParameterID { tapParamId (i, "band"), 1 }, tapParamName (i, "Crossover Band"),
            bandChoices, 0));

        layout.add (std::make_unique<juce::AudioParameterChoice> (
            juce::ParameterID { tapParamId (i, "msMode"), 1 }, tapParamName (i, "Channel Mode"),
            msModeChoices, 0));

        layout.add (std::make_unique<juce::AudioParameterFloat> (
            juce::ParameterID { tapParamId (i, "macroMin"), 1 }, tapParamName (i, "Macro Min"),
            juce::NormalisableRange<float> (0.0f, 1.0f, 0.01f), 0.0f));

        layout.add (std::make_unique<juce::AudioParameterFloat> (
            juce::ParameterID { tapParamId (i, "macroMax"), 1 }, tapParamName (i, "Macro Max"),
            juce::NormalisableRange<float> (0.0f, 1.0f, 0.01f), 1.0f));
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
    rawGlobal.xoverMode     = apvts.getRawParameterValue ("xoverMode");
    rawGlobal.xoverFreq     = apvts.getRawParameterValue ("xoverFreq");
    rawGlobal.stereoMode    = apvts.getRawParameterValue ("stereoMode");
    rawGlobal.stereoWidth   = apvts.getRawParameterValue ("stereoWidth");
    rawGlobal.grooveSwing   = apvts.getRawParameterValue ("grooveSwing");
    rawGlobal.grooveFeel    = apvts.getRawParameterValue ("grooveFeel");
    rawGlobal.tapSpread     = apvts.getRawParameterValue ("tapSpread");
    rawGlobal.tapSkew       = apvts.getRawParameterValue ("tapSkew");
    rawGlobal.tapRandom     = apvts.getRawParameterValue ("tapRandom");
    rawGlobal.freezeMode    = apvts.getRawParameterValue ("freezeMode");
    rawGlobal.loopHalfSpeed = apvts.getRawParameterValue ("loopHalfSpeed");
    rawGlobal.loopReverse   = apvts.getRawParameterValue ("loopReverse");
    rawGlobal.eraMode       = apvts.getRawParameterValue ("eraMode");
    rawGlobal.echoDensity   = apvts.getRawParameterValue ("echoDensity");
    rawGlobal.abMorph       = apvts.getRawParameterValue ("abMorph");

    for (int i = 0; i < kNumTaps; ++i)
    {
        tapMacroParamIndices[static_cast<size_t> (i)].store (-1, std::memory_order_relaxed);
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
        rt.band      = apvts.getRawParameterValue (tapParamId (i, "band"));
        rt.msMode    = apvts.getRawParameterValue (tapParamId (i, "msMode"));
        rt.macroMin  = apvts.getRawParameterValue (tapParamId (i, "macroMin"));
        rt.macroMax  = apvts.getRawParameterValue (tapParamId (i, "macroMax"));
    }

    juce::addDefaultFormatsToManager (formatManager);

    juce::PropertiesFile::Options propOpts;
    propOpts.applicationName = "MegaDelay";
    propOpts.filenameSuffix = ".settings";
    propOpts.folderName = "MegaDelay";
    propOpts.osxLibrarySubFolder = "Application Support";
    propOpts.storageFormat = juce::PropertiesFile::storeAsXML;
    scannerProps = std::make_unique<juce::PropertiesFile> (propOpts);

    if (scannerProps != nullptr)
    {
        const auto savedDisabled = scannerProps->getValue ("disabledPluginIds");
        if (savedDisabled.isNotEmpty())
        {
            disabledPluginIds.addTokens (savedDisabled, "|", "");
            disabledPluginIds.trim();
            disabledPluginIds.removeEmptyStrings();
        }
    }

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
    automationPoller = std::make_unique<AutomationPoller> (*this);
}

MegaDelayProcessor::~MegaDelayProcessor()
{
    automationPoller.reset();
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

bool MegaDelayProcessor::isPluginEnabledForLoad (const juce::PluginDescription& desc) const
{
    const juce::ScopedLock sl (disabledPluginsLock);
    return ! disabledPluginIds.contains (desc.createIdentifierString());
}

void MegaDelayProcessor::setPluginEnabledForLoad (const juce::PluginDescription& desc, bool enabled)
{
    const auto id = desc.createIdentifierString();
    if (id.isEmpty())
        return;

    juce::String serialized;
    {
        const juce::ScopedLock sl (disabledPluginsLock);
        if (enabled)
            disabledPluginIds.removeString (id);
        else if (! disabledPluginIds.contains (id))
            disabledPluginIds.add (id);

        serialized = disabledPluginIds.joinIntoString ("|");
    }

    if (scannerProps != nullptr)
    {
        scannerProps->setValue ("disabledPluginIds", serialized);
        scannerProps->saveIfNeeded();
    }
}

bool MegaDelayProcessor::pluginMatchesFilter (const juce::PluginDescription& desc, const juce::String& filterText)
{
    const auto trimmed = filterText.trim();
    if (trimmed.isEmpty())
        return true;

    const auto haystack = (desc.name + " " + desc.manufacturerName + " " + desc.category + " " + desc.pluginFormatName).toLowerCase();
    juce::StringArray tokens;
    tokens.addTokens (trimmed.toLowerCase(), " \t", "");
    tokens.removeEmptyStrings();

    for (const auto& tok : tokens)
    {
        if (! haystack.contains (tok))
            return false;
    }
    return true;
}

juce::Array<juce::PluginDescription> MegaDelayProcessor::getFilteredKnownPlugins (const juce::String& filterText,
                                                                                  bool onlyEnabled) const
{
    auto allTypes = knownPlugins.getTypes();
    juce::Array<juce::PluginDescription> out;
    out.ensureStorageAllocated (allTypes.size());

    for (const auto& desc : allTypes)
    {
        if (desc.name.containsIgnoreCase ("MegaDelay"))
            continue;
        if (onlyEnabled && ! isPluginEnabledForLoad (desc))
            continue;
        if (! pluginMatchesFilter (desc, filterText))
            continue;
        out.add (desc);
    }

    std::sort (out.begin(), out.end(), [] (const juce::PluginDescription& a, const juce::PluginDescription& b)
    {
        const int cmp = a.name.compareIgnoreCase (b.name);
        if (cmp != 0)
            return cmp < 0;
        const int mCmp = a.manufacturerName.compareIgnoreCase (b.manufacturerName);
        if (mCmp != 0)
            return mCmp < 0;
        return a.pluginFormatName.compareIgnoreCase (b.pluginFormatName) < 0;
    });

    return out;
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
    // Longest tap delay, repeated until feedback decays below about -60 dB (capped at 60 s)
    double longestSec = 0.0;
    const int active = getActiveTapCount();
    for (int i = 0; i < active; ++i)
        longestSec = juce::jmax (longestSec, static_cast<double> (getTapEffectiveDelayMs (i)) * 0.001);

    const double fb = rawGlobal.feedback != nullptr ? static_cast<double> (rawGlobal.feedback->load (std::memory_order_relaxed)) : 0.0;
    double repeats = 1.0;
    if (fb >= 0.99)
        repeats = 60.0;
    else if (fb > 0.01)
        repeats = 1.0 + std::log (0.001) / std::log (fb);

    return juce::jlimit (0.0, 60.0, longestSec * repeats);
}

namespace
{
constexpr int kNumFactoryPresets = 10;

const char* const kFactoryPresetNames[kNumFactoryPresets] =
{
    "Clean 8-Tap",
    "Tape Slap & Echo",
    "Echorec 4-Head",
    "Golden Wash",
    "Bouncing Ball",
    "12-Bit Rack",
    "Reverse Shimmer",
    "Ducked Lead",
    "Resonant Cluster",
    "4-Slot FX Rack"
};

void setPresetFloat (juce::AudioProcessorValueTreeState& apvts, const juce::String& id, float plainVal)
{
    if (auto* p = apvts.getParameter (id))
        p->setValueNotifyingHost (p->convertTo0to1 (plainVal));
}

void setPresetBool (juce::AudioProcessorValueTreeState& apvts, const juce::String& id, bool val)
{
    if (auto* p = apvts.getParameter (id))
        p->setValueNotifyingHost (val ? 1.0f : 0.0f);
}

void setPresetInt (juce::AudioProcessorValueTreeState& apvts, const juce::String& id, int val)
{
    if (auto* p = apvts.getParameter (id))
        p->setValueNotifyingHost (p->convertTo0to1 (static_cast<float> (val)));
}
} // namespace

int MegaDelayProcessor::getNumPrograms()
{
    return kNumFactoryPresets;
}

int MegaDelayProcessor::getCurrentProgram()
{
    return juce::jlimit (0, kNumFactoryPresets - 1, currentProgramIndex.load (std::memory_order_acquire));
}

const juce::String MegaDelayProcessor::getProgramName (int index)
{
    if (index < 0 || index >= kNumFactoryPresets)
        return {};

    if (index == getCurrentProgram() && isUserPresetActive())
    {
        const juce::ScopedLock sl (userPresetLock);
        if (activeUserPresetName.isNotEmpty())
            return activeUserPresetName;
    }

    return kFactoryPresetNames[index];
}

void MegaDelayProcessor::changeProgramName (int, const juce::String&)
{
}

void MegaDelayProcessor::setCurrentProgram (int index)
{
    const int idx = juce::jlimit (0, kNumFactoryPresets - 1, index);
    currentProgramIndex.store (idx, std::memory_order_release);

    {
        const juce::ScopedLock sl (userPresetLock);
        activeUserPresetFile = juce::File();
        activeUserPresetName.clear();
    }

    for (auto& idxAtom : tapMacroParamIndices)
        idxAtom.store (-1, std::memory_order_release);

    {
        const juce::ScopedLock sl (morphLock);
        morphSnapshots[0] = {};
        morphSnapshots[1] = {};
        lastAppliedAbMorph = 0.0f;
    }

    // Reset all APVTS parameters cleanly to factory defaults while preserving hosted VST3/AU instances
    for (auto* param : getParameters())
    {
        if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (param))
            ranged->setValueNotifyingHost (ranged->getDefaultValue());
    }

    switch (idx)
    {
        case 0: // Clean 8-Tap (default rhythmic spread)
            break;

        case 1: // Tape Slap & Echo (3-head EP-3 tape machine)
            setPresetInt   (apvts, "numTaps", 3);
            setPresetFloat (apvts, "timeMs", 380.0f);
            setPresetFloat (apvts, "feedback", 0.42f);
            setPresetFloat (apvts, "mix", 0.38f);
            setPresetBool  (apvts, "fbAllTaps", false);
            setPresetInt   (apvts, "preampModel", 1); // EP-3
            setPresetFloat (apvts, "preampDrive", 0.45f);
            setPresetInt   (apvts, "dacModel", 1);    // Tape
            setPresetInt   (apvts, "tap0subdiv", 5);  // 1/8
            setPresetInt   (apvts, "tap1subdiv", 8);  // 1/4
            setPresetInt   (apvts, "tap2subdiv", 10); // 1/4.
            setPresetFloat (apvts, "tap0hiCut", 5200.0f);
            setPresetFloat (apvts, "tap1hiCut", 3800.0f);
            setPresetFloat (apvts, "tap2hiCut", 2600.0f);
            setPresetFloat (apvts, "tap0loCut", 95.0f);
            setPresetFloat (apvts, "tap1loCut", 120.0f);
            setPresetFloat (apvts, "tap2loCut", 150.0f);
            setPresetFloat (apvts, "tap0pan", -0.25f);
            setPresetFloat (apvts, "tap1pan",  0.0f);
            setPresetFloat (apvts, "tap2pan",  0.25f);
            break;

        case 2: // Echorec 4-Head (magnetic drum multi-head swell)
            setPresetInt   (apvts, "numTaps", 4);
            setPresetFloat (apvts, "timeMs", 420.0f);
            setPresetFloat (apvts, "feedback", 0.62f);
            setPresetFloat (apvts, "mix", 0.44f);
            setPresetBool  (apvts, "fbAllTaps", true);
            setPresetBool  (apvts, "fbComp", true);
            setPresetFloat (apvts, "taper", -0.22f);
            setPresetInt   (apvts, "preampModel", 3); // Tube
            setPresetFloat (apvts, "preampDrive", 0.35f);
            setPresetInt   (apvts, "dacModel", 1);    // Tape
            setPresetInt   (apvts, "tap0subdiv", 2);  // 1/16
            setPresetInt   (apvts, "tap1subdiv", 5);  // 1/8
            setPresetInt   (apvts, "tap2subdiv", 7);  // 1/8.
            setPresetInt   (apvts, "tap3subdiv", 8);  // 1/4
            for (int t = 0; t < 4; ++t)
            {
                setPresetFloat (apvts, tapParamId (t, "loCut"), 115.0f);
                setPresetFloat (apvts, tapParamId (t, "hiCut"), 4400.0f - static_cast<float> (t) * 450.0f);
                setPresetFloat (apvts, tapParamId (t, "pan"), (t % 2 == 0 ? -0.32f : 0.32f));
            }
            break;

        case 3: // Golden Wash (non-periodic diffused ambient pad)
            setPresetInt   (apvts, "numTaps", 8);
            setPresetInt   (apvts, "spacingMode", 1); // Golden
            setPresetFloat (apvts, "timeMs", 720.0f);
            setPresetFloat (apvts, "feedback", 0.58f);
            setPresetFloat (apvts, "mix", 0.46f);
            setPresetBool  (apvts, "fbAllTaps", true);
            setPresetBool  (apvts, "fbComp", true);
            setPresetFloat (apvts, "taper", -0.35f);
            setPresetFloat (apvts, "duck", 0.25f);
            setPresetInt   (apvts, "preampModel", 4); // Tape
            setPresetFloat (apvts, "preampDrive", 0.20f);
            for (int t = 0; t < 8; ++t)
            {
                setPresetFloat (apvts, tapParamId (t, "disp"), 0.55f);
                setPresetFloat (apvts, tapParamId (t, "attack"), 0.35f);
                setPresetFloat (apvts, tapParamId (t, "loCut"), 130.0f);
                setPresetFloat (apvts, tapParamId (t, "hiCut"), 6800.0f);
                const float spread = 0.25f + 0.09f * static_cast<float> (t);
                setPresetFloat (apvts, tapParamId (t, "pan"), (t % 2 == 0 ? -spread : spread));
            }
            break;

        case 4: // Bouncing Ball (accelerating stereo arc)
            setPresetInt   (apvts, "numTaps", 8);
            setPresetInt   (apvts, "spacingMode", 2); // Bounce
            setPresetFloat (apvts, "timeMs", 650.0f);
            setPresetFloat (apvts, "feedback", 0.18f);
            setPresetFloat (apvts, "mix", 0.48f);
            setPresetFloat (apvts, "taper", -0.45f);
            setPresetInt   (apvts, "dacModel", 2);    // BBD
            for (int t = 0; t < 8; ++t)
            {
                const float norm = static_cast<float> (t) / 7.0f;
                setPresetFloat (apvts, tapParamId (t, "pan"), -0.78f + 1.56f * norm);
                setPresetFloat (apvts, tapParamId (t, "hiCut"), 7500.0f - 3500.0f * norm);
            }
            break;

        case 5: // 12-Bit Rack (Euclidean early digital studio delay)
            setPresetInt   (apvts, "numTaps", 6);
            setPresetInt   (apvts, "spacingMode", 3); // Euclid
            setPresetFloat (apvts, "timeMs", 460.0f);
            setPresetFloat (apvts, "feedback", 0.40f);
            setPresetFloat (apvts, "mix", 0.42f);
            setPresetInt   (apvts, "preampModel", 2); // DMM
            setPresetFloat (apvts, "preampDrive", 0.25f);
            setPresetInt   (apvts, "dacModel", 3);    // 12-Bit
            setPresetFloat (apvts, "duck", 0.35f);
            for (int t = 0; t < 6; ++t)
            {
                setPresetFloat (apvts, tapParamId (t, "loCut"), 90.0f);
                setPresetFloat (apvts, tapParamId (t, "hiCut"), 6400.0f);
                setPresetFloat (apvts, tapParamId (t, "pan"), (t % 2 == 0 ? -0.45f : 0.45f));
            }
            break;

        case 6: // Reverse Shimmer (octave & fifth reverse crystal bed)
            setPresetInt   (apvts, "numTaps", 6);
            setPresetFloat (apvts, "timeMs", 840.0f);
            setPresetFloat (apvts, "feedback", 0.52f);
            setPresetFloat (apvts, "mix", 0.45f);
            setPresetBool  (apvts, "fbAllTaps", true);
            setPresetBool  (apvts, "fbComp", true);
            setPresetFloat (apvts, "taper", -0.20f);
            for (int t = 0; t < 6; ++t)
            {
                setPresetBool  (apvts, tapParamId (t, "reverse"), (t % 2 == 1) || t >= 2);
                const int pitchChoice = (t % 3 == 0) ? 3 : ((t % 3 == 1) ? 5 : 6); // 0, +7, +12
                setPresetInt   (apvts, tapParamId (t, "pitch"), pitchChoice);
                setPresetInt   (apvts, tapParamId (t, "fltMode"), 1); // 24LP
                setPresetFloat (apvts, tapParamId (t, "hiCut"), 5200.0f);
                setPresetFloat (apvts, tapParamId (t, "loCut"), 140.0f);
                setPresetFloat (apvts, tapParamId (t, "disp"), 0.45f);
                setPresetFloat (apvts, tapParamId (t, "attack"), 0.45f);
                setPresetFloat (apvts, tapParamId (t, "pan"), (t % 2 == 0 ? -0.55f : 0.55f));
            }
            break;

        case 7: // Ducked Lead (clean picking articulation + blooming phrase tails)
            setPresetInt   (apvts, "numTaps", 4);
            setPresetFloat (apvts, "timeMs", 520.0f);
            setPresetFloat (apvts, "feedback", 0.46f);
            setPresetFloat (apvts, "mix", 0.44f);
            setPresetBool  (apvts, "fbAllTaps", false);
            setPresetFloat (apvts, "duck", 0.58f);
            setPresetInt   (apvts, "preampModel", 1); // EP-3
            setPresetFloat (apvts, "preampDrive", 0.30f);
            setPresetInt   (apvts, "dacModel", 2);    // BBD
            setPresetInt   (apvts, "tap0subdiv", 5);  // 1/8
            setPresetInt   (apvts, "tap1subdiv", 7);  // 1/8.
            setPresetInt   (apvts, "tap2subdiv", 8);  // 1/4
            setPresetInt   (apvts, "tap3subdiv", 10); // 1/4.
            for (int t = 0; t < 4; ++t)
            {
                setPresetFloat (apvts, tapParamId (t, "loCut"), 140.0f);
                setPresetFloat (apvts, tapParamId (t, "hiCut"), 3600.0f);
                setPresetFloat (apvts, tapParamId (t, "pan"), (t % 2 == 0 ? -0.38f : 0.38f));
            }
            break;

        case 8: // Resonant Cluster (dragged bandpass filter cluster)
            setPresetInt   (apvts, "numTaps", 8);
            setPresetFloat (apvts, "timeMs", 340.0f);
            setPresetFloat (apvts, "drag", 0.72f);
            setPresetFloat (apvts, "feedback", 0.46f);
            setPresetFloat (apvts, "mix", 0.45f);
            setPresetBool  (apvts, "fbComp", true);
            setPresetInt   (apvts, "dacModel", 5); // ADM
            for (int t = 0; t < 8; ++t)
            {
                setPresetInt   (apvts, tapParamId (t, "fltMode"), 2); // 24BP
                setPresetFloat (apvts, tapParamId (t, "res"), 0.52f);
                setPresetFloat (apvts, tapParamId (t, "hiCut"), 480.0f + 330.0f * static_cast<float> (t));
                setPresetFloat (apvts, tapParamId (t, "pan"), (t % 2 == 0 ? -0.60f : 0.60f));
            }
            break;

        case 9: // 4-Slot FX Rack (zero-delay parallel plugin mixer)
            setPresetInt   (apvts, "numTaps", 4);
            setPresetBool  (apvts, "delayOff", true);
            setPresetFloat (apvts, "feedback", 0.0f);
            setPresetFloat (apvts, "mix", 0.50f);
            setPresetFloat (apvts, "tap0pan", -0.60f);
            setPresetFloat (apvts, "tap1pan", -0.20f);
            setPresetFloat (apvts, "tap2pan",  0.20f);
            setPresetFloat (apvts, "tap3pan",  0.60f);
            break;
    }

    updateHostDisplay (ChangeDetails().withProgramChanged (true));
}

void MegaDelayProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    const double sr = sampleRate > 0.0 ? sampleRate : 44100.0;
    const int safeBlock = juce::jmax (512, samplesPerBlock);

    preparedSampleRate.store (sr, std::memory_order_release);
    preparedBlockSize.store (samplesPerBlock > 0 ? samplesPerBlock : 512, std::memory_order_release);
    allocatedBlockSize = safeBlock;

    dryPdcRing.setSize (2, kMaxPdcRingSamples, false, true, false);
    dryPdcRing.clear();
    dryPdcWritePos = 0;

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
    dryPdcRing.clear();
    dryPdcWritePos = 0;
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
            dryPdcRing.clear();
            dryPdcWritePos = 0;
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
        return; // host bypass passes the input straight through
    }

    wasBypassedLastBlock = isBypassed;

    int offset = 0;
    while (offset < totalSamples)
    {
        const int chunk = juce::jmin (allocatedBlockSize, kMaxInternalChunk, totalSamples - offset);

        const float* inL = buffer.getReadPointer (0, offset);
        const float* inR = numHostCh >= 2 ? buffer.getReadPointer (1, offset) : inL;

        dryBuf.copyFrom (0, 0, inL, chunk);
        dryBuf.copyFrom (1, 0, inR, chunk);

        processChunk (chunk, getPlayHead(), isBypassed);

        buffer.copyFrom (0, offset, outScratchBuf, 0, 0, chunk);
        if (numHostCh >= 2)
        {
            buffer.copyFrom (1, offset, outScratchBuf, 1, 0, chunk);
        }
        else
        {
            // Mono host layout: fold the stereo wet/dry result instead of dropping the right channel
            buffer.addFrom (0, offset, outScratchBuf, 1, 0, chunk);
            buffer.applyGain (0, offset, chunk, 0.5f);
        }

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
        dryPdcRing.clear();
        dryPdcWritePos = 0;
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
    const int xoverMode       = rawGlobal.xoverMode != nullptr ? juce::roundToInt (rawGlobal.xoverMode->load (std::memory_order_relaxed)) : 0;
    const float xoverFreqHz   = rawGlobal.xoverFreq != nullptr ? rawGlobal.xoverFreq->load (std::memory_order_relaxed) : 350.0f;
    const int stereoMode      = rawGlobal.stereoMode != nullptr ? juce::roundToInt (rawGlobal.stereoMode->load (std::memory_order_relaxed)) : 0;
    const float stereoWidth   = rawGlobal.stereoWidth != nullptr ? rawGlobal.stereoWidth->load (std::memory_order_relaxed) : 1.0f;
    const float grooveSwing   = rawGlobal.grooveSwing != nullptr ? rawGlobal.grooveSwing->load (std::memory_order_relaxed) : 0.0f;
    const float grooveFeel    = rawGlobal.grooveFeel != nullptr ? rawGlobal.grooveFeel->load (std::memory_order_relaxed) : 0.0f;
    const float tapSpread     = rawGlobal.tapSpread != nullptr ? rawGlobal.tapSpread->load (std::memory_order_relaxed) : 1.0f;
    const float tapSkew       = rawGlobal.tapSkew != nullptr ? rawGlobal.tapSkew->load (std::memory_order_relaxed) : 0.0f;
    const float tapRandom     = rawGlobal.tapRandom != nullptr ? rawGlobal.tapRandom->load (std::memory_order_relaxed) : 0.0f;
    const int freezeMode      = rawGlobal.freezeMode != nullptr ? juce::roundToInt (rawGlobal.freezeMode->load (std::memory_order_relaxed)) : 0;
    const bool loopHalfSpeed  = rawGlobal.loopHalfSpeed != nullptr && rawGlobal.loopHalfSpeed->load (std::memory_order_relaxed) > 0.5f;
    const bool loopReverse    = rawGlobal.loopReverse != nullptr && rawGlobal.loopReverse->load (std::memory_order_relaxed) > 0.5f;
    const int eraMode         = rawGlobal.eraMode != nullptr ? juce::roundToInt (rawGlobal.eraMode->load (std::memory_order_relaxed)) : 0;
    const float echoDensity   = rawGlobal.echoDensity != nullptr ? rawGlobal.echoDensity->load (std::memory_order_relaxed) : 0.0f;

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
                clock.getMaxDelaySamples(), spacingMode, i, activeTaps, dragAmt, false, 1.0f,
                grooveSwing, grooveFeel, tapSpread, tapSkew, tapRandom);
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
                          dacModel, clockMult, freezeEnabled, rubHeld, brakeHeld, freezeLoopSamples,
                          stereoMode, freezeMode, loopHalfSpeed, loopReverse, eraMode);
    }
    else
    {
        const float sendGain = inputSendSmoother.getCurrentValue();
        inputSendSmoother.skip (n);
        clock.beginBlock (dryL, dryR, n, sendGain, preampModel, preampDrive, inputSwell,
                          dacModel, clockMult, freezeEnabled, rubHeld, brakeHeld, freezeLoopSamples,
                          stereoMode, freezeMode, loopHalfSpeed, loopReverse, eraMode);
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
    const float maxDelaySamp = clock.getMaxDelaySamples();

    // Pre-pass: compute raw tap delays and active hosted plugin latencies so uncompensated latency
    // (such as in Delay Off multi-FX mode) is reported to the host and aligned across dry and wet paths.
    std::array<float, kNumTaps> rawTapDelays {};
    std::array<float, kNumTaps> tapSerialBlends {};
    std::array<int, kNumTaps> tapPluginLats {};
    std::array<int, kNumTaps> chainTotalLat {};

    for (int i = 0; i < activeTaps; ++i)
    {
        const auto& rp = rawTaps[static_cast<size_t> (i)];
        const int subdivIdx = juce::jlimit (0, kNumSubdivs - 1, juce::roundToInt (rp.subdiv->load (std::memory_order_relaxed)));
        const bool useFree = rp.freeTime != nullptr && rp.freeTime->load (std::memory_order_relaxed) > 0.5f;
        const float subdivMult = (useFree && rp.freeRatio != nullptr)
                                     ? rp.freeRatio->load (std::memory_order_relaxed)
                                     : kSubdivTable[static_cast<size_t> (subdivIdx)].multiplier;
        const bool hostBypass = rp.bypass->load (std::memory_order_relaxed) > 0.5f;
        auto& tap = taps[static_cast<size_t> (i)];
        const bool pluginActive = tap.getSlot().hasInstance() && ! hostBypass;

        rawTapDelays[static_cast<size_t> (i)] = routing.computeTapDelaySamples (
            sr, masterTimeMs, false, 120.0, subdivMult,
            0, false, maxDelaySamp,
            spacingMode, i, activeTaps, dragAmt, delayOff, perfScale,
            grooveSwing, grooveFeel, tapSpread, tapSkew, tapRandom);

        tapSerialBlends[static_cast<size_t> (i)] = (i == 0 || rp.serial == nullptr)
                                                       ? 0.0f
                                                       : rp.serial->load (std::memory_order_relaxed);
        tapPluginLats[static_cast<size_t> (i)] = pluginActive ? juce::jmax (0, tap.getSlot().getLatencySamples()) : 0;
    }

    int hostPdcSamples = 0;
    {
        int i = 0;
        while (i < activeTaps)
        {
            const int root = i;
            int sumLat = tapPluginLats[static_cast<size_t> (root)];
            int end = root;
            while (end + 1 < activeTaps && tapSerialBlends[static_cast<size_t> (end + 1)] >= 0.5f)
            {
                ++end;
                sumLat += tapPluginLats[static_cast<size_t> (end)];
            }

            for (int k = root; k <= end; ++k)
                chainTotalLat[static_cast<size_t> (k)] = sumLat;

            bool chainAudible = false;
            for (int k = root; k <= end; ++k)
            {
                const auto& rpk = rawTaps[static_cast<size_t> (k)];
                const bool mk = rpk.mute->load (std::memory_order_relaxed) > 0.5f;
                const bool sk = rpk.solo->load (std::memory_order_relaxed) > 0.5f;
                if (! mk && (! anySolo || sk))
                    chainAudible = true;
            }

            if (chainAudible)
            {
                const int rawFloor = static_cast<int> (std::floor (rawTapDelays[static_cast<size_t> (root)]));
                hostPdcSamples = juce::jmax (hostPdcSamples, juce::jmax (0, sumLat - rawFloor));
            }
            i = end + 1;
        }
    }
    hostPdcSamples = juce::jlimit (0, kMaxPdcRingSamples - 8, hostPdcSamples);
    if (hostPdcSamples != lastReportedHostLatency)
    {
        lastReportedHostLatency = hostPdcSamples;
        setLatencySamples (hostPdcSamples);
    }

    float sumAudibleTapGain = 0.0f;

    for (int i = 0; i < activeTaps; ++i)
    {
        const auto tStart = std::chrono::steady_clock::now();

        const auto& rp = rawTaps[static_cast<size_t> (i)];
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
        const int bandChoice  = rp.band != nullptr ? juce::roundToInt (rp.band->load (std::memory_order_relaxed)) : 0;
        const int msChoice    = rp.msMode != nullptr ? juce::roundToInt (rp.msMode->load (std::memory_order_relaxed)) : 0;

        int effXoverBand = 0; // 0 = Full, 1 = Low, 2 = High
        if (bandChoice == 1)
            effXoverBand = 0;
        else if (bandChoice == 2)
            effXoverBand = 1;
        else if (bandChoice == 3)
            effXoverBand = 2;
        else if (xoverMode == 1) // Split: first half Low, second half High
            effXoverBand = (i < juce::jmax (1, activeTaps / 2)) ? 1 : 2;
        else if (xoverMode == 2) // Odd/Ev: odd taps Low, even taps High
            effXoverBand = (i % 2 == 0) ? 1 : 2;

        int effChanMode = 0; // 0 = Normal, 1 = Swap L/R, 2 = Mid, 3 = Side, 4 = Haas Lag-R, 5 = Haas Lag-L
        if (msChoice == 1)
            effChanMode = 0;
        else if (msChoice == 2)
            effChanMode = 2;
        else if (msChoice == 3)
            effChanMode = 3;
        else if (msChoice == 4)
            effChanMode = 1;
        else if (stereoMode == 1 || stereoMode == 2) // PingPong / CrissX
            effChanMode = (i % 2 == 1) ? 1 : 0;
        else if (stereoMode == 3) // Mid/Side
            effChanMode = (i % 2 == 0) ? 2 : 3;
        else if (stereoMode == 4) // Haas
            effChanMode = (i % 2 == 0) ? 4 : 5;

        const float taperedGain = juce::jlimit (0.0f, 2.0f, rawGain * Layer2Routing::computeTaperGain (taperAmt, i, activeTaps));

        auto& tap = taps[static_cast<size_t> (i)];
        const float targetDelaySamples = rawTapDelays[static_cast<size_t> (i)];
        const float serialBlend = tapSerialBlends[static_cast<size_t> (i)];
        const float pdcClockOffset = static_cast<float> (hostPdcSamples - chainTotalLat[static_cast<size_t> (i)]);
        routing.setTapSerialBlend (i, serialBlend);
        routing.fillTapInput (i, clock, targetDelaySamples, serialView, tapView, n, pdcClockOffset);

        tap.processBlock (tapView, scratchMidi, activePlayHead, hostBypass,
                          loCutHz, hiCutHz, phaseFlip, pan, taperedGain, muted, autoSleep,
                          revPlay, pitchSemi, fltMode, fltRes, dispAmt, atkAmt,
                          effXoverBand, xoverFreqHz, effChanMode);

        serialView.copyFrom (0, 0, tapView, 0, 0, n);
        serialView.copyFrom (1, 0, tapView, 1, 0, n);

        const bool audible = ! muted && (! anySolo || soloed);
        if (audible)
        {
            sumAudibleTapGain += taperedGain;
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

    // Keep dry PDC ring warm and delay dryView by hostPdcSamples when uncompensated hosted latency is active
    if (dryPdcRing.getNumSamples() >= kMaxPdcRingSamples)
    {
        float* ringL = dryPdcRing.getWritePointer (0);
        float* ringR = dryPdcRing.getWritePointer (1);
        float* dViewL = dryView.getWritePointer (0);
        float* dViewR = dryView.getWritePointer (1);
        for (int s = 0; s < n; ++s)
        {
            const float inL = dViewL[s];
            const float inR = dViewR[s];
            ringL[dryPdcWritePos] = inL;
            ringR[dryPdcWritePos] = inR;
            if (hostPdcSamples > 0)
            {
                int rd = dryPdcWritePos - hostPdcSamples;
                if (rd < 0)
                    rd += kMaxPdcRingSamples;
                dViewL[s] = ringL[rd];
                dViewR[s] = ringR[rd];
            }
            if (++dryPdcWritePos >= kMaxPdcRingSamples)
                dryPdcWritePos = 0;
        }
    }

    safety.processEchoVerbDiffusion (wetView, n, echoDensity);

    const float allTapsNorm = 1.0f / juce::jmax (1.0f, sumAudibleTapGain);
    if (fbAllTaps)
    {
        fbView.copyFrom (0, 0, wetView, 0, 0, n);
        fbView.copyFrom (1, 0, wetView, 1, 0, n);
        fbView.applyGain (0, n, allTapsNorm);
    }
    else
    {
        fbView.copyFrom (0, 0, lastView, 0, 0, n);
        fbView.copyFrom (1, 0, lastView, 1, 0, n);
        if (echoDensity > 0.001f)
        {
            const float fdnFeed = 0.62f * echoDensity * allTapsNorm;
            fbView.addFrom (0, 0, wetView, 0, 0, n, fdnFeed);
            fbView.addFrom (1, 0, wetView, 1, 0, n, fdnFeed);
        }
    }
    safety.processFeedbackReturn (fbView, n, feedbackAmt, fbComp, stereoMode);
    clock.pushFeedback (fbView.getReadPointer (0), fbView.getReadPointer (1), n, freezeEnabled);

    safety.processMasterOutput (outView, dryView, wetView, n, mixAmt, killDry, duckAmt, stereoMode, stereoWidth);
}

bool MegaDelayProcessor::loadPluginOnTap (int tapIndex, const juce::PluginDescription& desc, juce::String* errorOut)
{
    if (tapIndex < 0 || tapIndex >= kNumTaps)
        return false;

    tapMacroParamIndices[static_cast<size_t> (tapIndex)].store (-1, std::memory_order_release);
    return taps[static_cast<size_t> (tapIndex)].getSlot().loadPlugin (
        desc, formatManager, getPreparedSampleRate(), getPreparedBlockSize(),
        &deletionPool, nullptr, errorOut);
}

void MegaDelayProcessor::clearPluginOnTap (int tapIndex)
{
    if (tapIndex < 0 || tapIndex >= kNumTaps)
        return;

    tapMacroParamIndices[static_cast<size_t> (tapIndex)].store (-1, std::memory_order_release);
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
    {
        param->beginChangeGesture();
        param->setValueNotifyingHost (param->convertTo0to1 (static_cast<float> (clamped)));
        param->endChangeGesture();
    }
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
    {
        param->beginChangeGesture();
        param->setValueNotifyingHost (param->convertTo0to1 (clamped));
        param->endChangeGesture();
    }
}

bool MegaDelayProcessor::isFeedbackAllTaps() const noexcept
{
    return rawGlobal.fbAllTaps != nullptr && rawGlobal.fbAllTaps->load (std::memory_order_relaxed) > 0.5f;
}

void MegaDelayProcessor::setFeedbackAllTaps (bool allTaps)
{
    if (auto* param = apvts.getParameter ("fbAllTaps"))
    {
        param->beginChangeGesture();
        param->setValueNotifyingHost (allTaps ? 1.0f : 0.0f);
        param->endChangeGesture();
    }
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
        taps[static_cast<size_t> (i)].getSlot().applyMacroToParameter (
            getTapMacroParamIndex (i),
            clamped * ramp,
            getTapMacroMin (i),
            getTapMacroMax (i));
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

int MegaDelayProcessor::getTapMacroParamIndex (int tapIndex) const noexcept
{
    if (tapIndex < 0 || tapIndex >= kNumTaps)
        return -1;
    return tapMacroParamIndices[static_cast<size_t> (tapIndex)].load (std::memory_order_acquire);
}

void MegaDelayProcessor::setTapMacroParamIndex (int tapIndex, int paramIndex) noexcept
{
    if (tapIndex < 0 || tapIndex >= kNumTaps)
        return;
    tapMacroParamIndices[static_cast<size_t> (tapIndex)].store (juce::jmax (-1, paramIndex), std::memory_order_release);
}

float MegaDelayProcessor::getTapMacroMin (int tapIndex) const noexcept
{
    if (tapIndex < 0 || tapIndex >= kNumTaps)
        return 0.0f;
    const auto* ptr = rawTaps[static_cast<size_t> (tapIndex)].macroMin;
    return ptr != nullptr ? juce::jlimit (0.0f, 1.0f, ptr->load (std::memory_order_relaxed)) : 0.0f;
}

float MegaDelayProcessor::getTapMacroMax (int tapIndex) const noexcept
{
    if (tapIndex < 0 || tapIndex >= kNumTaps)
        return 1.0f;
    const auto* ptr = rawTaps[static_cast<size_t> (tapIndex)].macroMax;
    return ptr != nullptr ? juce::jlimit (0.0f, 1.0f, ptr->load (std::memory_order_relaxed)) : 1.0f;
}

bool MegaDelayProcessor::hasActiveTapZoneBEffects (int tapIndex) const noexcept
{
    if (tapIndex < 0 || tapIndex >= kNumTaps)
        return false;

    const auto& rp = rawTaps[static_cast<size_t> (tapIndex)];
    const bool rev   = rp.reverse != nullptr && rp.reverse->load (std::memory_order_relaxed) > 0.5f;
    const int pitch  = rp.pitch != nullptr ? juce::roundToInt (rp.pitch->load (std::memory_order_relaxed)) : 3;
    const int flt    = rp.fltMode != nullptr ? juce::roundToInt (rp.fltMode->load (std::memory_order_relaxed)) : 0;
    const float disp = rp.disp != nullptr ? rp.disp->load (std::memory_order_relaxed) : 0.0f;
    const float atk  = rp.attack != nullptr ? rp.attack->load (std::memory_order_relaxed) : 0.0f;
    const int band   = rp.band != nullptr ? juce::roundToInt (rp.band->load (std::memory_order_relaxed)) : 0;
    const int msMode = rp.msMode != nullptr ? juce::roundToInt (rp.msMode->load (std::memory_order_relaxed)) : 0;

    return rev || (pitch != 3) || (flt != 0) || (disp > 0.01f) || (atk > 0.01f)
        || (band != 0) || (msMode != 0) || (getTapMacroParamIndex (tapIndex) >= 0)
        || (getTapMacroMin (tapIndex) > 0.005f) || (getTapMacroMax (tapIndex) < 0.995f);
}

bool MegaDelayProcessor::hasActiveGlobalZoneBEffects() const
{
    const int sp     = rawGlobal.spacingMode != nullptr ? juce::roundToInt (rawGlobal.spacingMode->load (std::memory_order_relaxed)) : 0;
    const float tapr = rawGlobal.taper != nullptr ? rawGlobal.taper->load (std::memory_order_relaxed) : 0.0f;
    const float drg  = rawGlobal.drag != nullptr ? rawGlobal.drag->load (std::memory_order_relaxed) : 0.0f;
    const int pre    = rawGlobal.preampModel != nullptr ? juce::roundToInt (rawGlobal.preampModel->load (std::memory_order_relaxed)) : 0;
    const float swl  = rawGlobal.inputSwell != nullptr ? rawGlobal.inputSwell->load (std::memory_order_relaxed) : 0.0f;
    const int dac    = rawGlobal.dacModel != nullptr ? juce::roundToInt (rawGlobal.dacModel->load (std::memory_order_relaxed)) : 0;
    const int clk    = rawGlobal.clockMult != nullptr ? juce::roundToInt (rawGlobal.clockMult->load (std::memory_order_relaxed)) : 0;
    const float dck  = rawGlobal.duck != nullptr ? rawGlobal.duck->load (std::memory_order_relaxed) : 0.0f;
    const bool fbc   = rawGlobal.fbComp != nullptr && rawGlobal.fbComp->load (std::memory_order_relaxed) > 0.5f;
    const bool frz   = rawGlobal.freeze != nullptr && rawGlobal.freeze->load (std::memory_order_relaxed) > 0.5f;
    const bool doff  = rawGlobal.delayOff != nullptr && rawGlobal.delayOff->load (std::memory_order_relaxed) > 0.5f;
    const int xov    = rawGlobal.xoverMode != nullptr ? juce::roundToInt (rawGlobal.xoverMode->load (std::memory_order_relaxed)) : 0;
    const int st     = rawGlobal.stereoMode != nullptr ? juce::roundToInt (rawGlobal.stereoMode->load (std::memory_order_relaxed)) : 0;
    const float wid  = rawGlobal.stereoWidth != nullptr ? rawGlobal.stereoWidth->load (std::memory_order_relaxed) : 1.0f;
    const int era    = rawGlobal.eraMode != nullptr ? juce::roundToInt (rawGlobal.eraMode->load (std::memory_order_relaxed)) : 0;
    const float dens = rawGlobal.echoDensity != nullptr ? rawGlobal.echoDensity->load (std::memory_order_relaxed) : 0.0f;

    return (sp != 0) || (std::abs (tapr) > 0.005f) || (drg > 0.005f) || (pre != 0)
        || (swl > 0.005f) || (dac != 0) || (clk != 0) || (dck > 0.005f)
        || fbc || frz || doff || (xov != 0) || (st != 0) || (std::abs (wid - 1.0f) > 0.005f)
        || (era != 0) || (dens > 0.005f)
        || hasActiveTapShapeSettings() || hasActiveLooperSettings()
        || hasMorphSnapshot (0) || hasMorphSnapshot (1);
}

bool MegaDelayProcessor::hasActiveTapShapeSettings() const noexcept
{
    const float sw = rawGlobal.grooveSwing != nullptr ? rawGlobal.grooveSwing->load (std::memory_order_relaxed) : 0.0f;
    const float fl = rawGlobal.grooveFeel != nullptr ? rawGlobal.grooveFeel->load (std::memory_order_relaxed) : 0.0f;
    const float sp = rawGlobal.tapSpread != nullptr ? rawGlobal.tapSpread->load (std::memory_order_relaxed) : 1.0f;
    const float sk = rawGlobal.tapSkew != nullptr ? rawGlobal.tapSkew->load (std::memory_order_relaxed) : 0.0f;
    const float rn = rawGlobal.tapRandom != nullptr ? rawGlobal.tapRandom->load (std::memory_order_relaxed) : 0.0f;
    return (std::abs (sw) > 0.005f) || (std::abs (fl) > 0.005f)
        || (sp < 0.995f) || (std::abs (sk) > 0.005f) || (rn > 0.005f);
}

bool MegaDelayProcessor::hasActiveLooperSettings() const noexcept
{
    const int fm   = rawGlobal.freezeMode != nullptr ? juce::roundToInt (rawGlobal.freezeMode->load (std::memory_order_relaxed)) : 0;
    const bool hs  = rawGlobal.loopHalfSpeed != nullptr && rawGlobal.loopHalfSpeed->load (std::memory_order_relaxed) > 0.5f;
    const bool rev = rawGlobal.loopReverse != nullptr && rawGlobal.loopReverse->load (std::memory_order_relaxed) > 0.5f;
    return (fm != 0) || hs || rev;
}

namespace
{
bool isMorphExcludedParamId (const juce::String& id)
{
    return id == "abMorph" || id == "numTaps" || id == "killDry" || id == "trails" || id == "freeze";
}
} // namespace

void MegaDelayProcessor::captureMorphSnapshot (int slotIndex)
{
    if (slotIndex < 0 || slotIndex > 1)
        return;

    std::vector<std::pair<juce::String, float>> captured;
    for (auto* p : getParameters())
    {
        if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (p))
        {
            const auto id = ranged->getParameterID();
            if (! isMorphExcludedParamId (id))
                captured.emplace_back (id, ranged->convertFrom0to1 (ranged->getValue()));
        }
    }

    const int otherIdx = 1 - slotIndex;
    {
        const juce::ScopedLock sl (morphLock);
        morphSnapshots[static_cast<size_t> (slotIndex)].valid = true;
        morphSnapshots[static_cast<size_t> (slotIndex)].values = captured;
        if (! morphSnapshots[static_cast<size_t> (otherIdx)].valid)
        {
            morphSnapshots[static_cast<size_t> (otherIdx)].valid = true;
            morphSnapshots[static_cast<size_t> (otherIdx)].values = captured;
        }
    }

    suppressMorphPoll = true;
    const float targetPos = (slotIndex == 0) ? 0.0f : 1.0f;
    lastAppliedAbMorph = targetPos;
    if (auto* morphParam = apvts.getParameter ("abMorph"))
        morphParam->setValueNotifyingHost (targetPos);
    suppressMorphPoll = false;
}

bool MegaDelayProcessor::hasMorphSnapshot (int slotIndex) const
{
    if (slotIndex < 0 || slotIndex > 1)
        return false;
    const juce::ScopedLock sl (morphLock);
    return morphSnapshots[static_cast<size_t> (slotIndex)].valid;
}

void MegaDelayProcessor::applyMorphPosition (float morphNormalized)
{
    const float t = juce::jlimit (0.0f, 1.0f, morphNormalized);

    MorphSnapshot snapA, snapB;
    {
        const juce::ScopedLock sl (morphLock);
        snapA = morphSnapshots[0];
        snapB = morphSnapshots[1];
    }

    suppressMorphPoll = true;
    lastAppliedAbMorph = t;
    if (auto* morphParam = apvts.getParameter ("abMorph"))
        morphParam->setValueNotifyingHost (t);
    suppressMorphPoll = false;

    if (! snapA.valid || ! snapB.valid || snapA.values.size() != snapB.values.size())
        return;

    for (size_t i = 0; i < snapA.values.size(); ++i)
    {
        const auto& id = snapA.values[i].first;
        const float valA = snapA.values[i].second;
        const float valB = snapB.values[i].second;
        if (auto* ranged = apvts.getParameter (id))
        {
            float targetPlain = valA;
            if (dynamic_cast<juce::AudioParameterFloat*> (ranged) != nullptr)
                targetPlain = valA + t * (valB - valA);
            else
                targetPlain = (t < 0.5f) ? valA : valB;

            ranged->setValueNotifyingHost (ranged->convertTo0to1 (targetPlain));
        }
    }

    if (rawGlobal.vstMacro != nullptr)
        applyVstMacroEscalation (rawGlobal.vstMacro->load (std::memory_order_relaxed));
}

void MegaDelayProcessor::pollMorphAutomation()
{
    if (suppressMorphPoll || rawGlobal.abMorph == nullptr)
        return;

    const float val = rawGlobal.abMorph->load (std::memory_order_relaxed);
    if (std::abs (val - lastAppliedAbMorph) > 1.0e-4f)
    {
        if (hasMorphSnapshot (0) && hasMorphSnapshot (1))
            applyMorphPosition (val);
        else
            lastAppliedAbMorph = val;
    }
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
    const float grooveSwing = rawGlobal.grooveSwing != nullptr ? rawGlobal.grooveSwing->load (std::memory_order_relaxed) : 0.0f;
    const float grooveFeel  = rawGlobal.grooveFeel != nullptr ? rawGlobal.grooveFeel->load (std::memory_order_relaxed) : 0.0f;
    const float tapSpread   = rawGlobal.tapSpread != nullptr ? rawGlobal.tapSpread->load (std::memory_order_relaxed) : 1.0f;
    const float tapSkew     = rawGlobal.tapSkew != nullptr ? rawGlobal.tapSkew->load (std::memory_order_relaxed) : 0.0f;
    const float tapRandom   = rawGlobal.tapRandom != nullptr ? rawGlobal.tapRandom->load (std::memory_order_relaxed) : 0.0f;
    const int activeTaps = getActiveTapCount();

    const auto& slot = taps[static_cast<size_t> (index)].getSlot();
    const bool pluginActive = slot.hasInstance() && ! hostBypass;
    const int pluginLatency = slot.getLatencySamples();

    const float delaySamples = routing.computeTapDelaySamples (
        sr, masterTimeMs, false, 120.0, subdivMult,
        pluginLatency, pluginActive, clock.getMaxDelaySamples(),
        spacingMode, index, activeTaps, dragAmt, delayOff, clock.getPerformanceTimeScale(),
        grooveSwing, grooveFeel, tapSpread, tapSkew, tapRandom);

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

uint64_t MegaDelayProcessor::getVisualStateHash (bool includeStats) const noexcept
{
    uint64_t h = 1469598103934665603ull;
    const auto mix = [&h] (uint64_t v)
    {
        h ^= v;
        h *= 1099511628211ull;
    };

    for (auto* p : apvts.processor.getParameters())
        mix (static_cast<uint64_t> (std::lround (p->getValue() * 1.0e6f)));

    const int active = getActiveTapCount();
    mix (static_cast<uint64_t> (active));

    for (int i = 0; i < active; ++i)
    {
        mix (static_cast<uint64_t> (std::lround (getTapEffectiveDelayMs (i) * 100.0f)));
        mix (static_cast<uint64_t> (std::lround (getTapTaperedGain (i) * 1.0e5f)));
        mix (static_cast<uint64_t> (taps[static_cast<size_t> (i)].isSleeping()));
        mix (static_cast<uint64_t> (taps[static_cast<size_t> (i)].getSlot().hasInstance()));
        mix (static_cast<uint64_t> (getTapCustomName (i).hashCode64()));
        mix (static_cast<uint64_t> (taps[static_cast<size_t> (i)].getSlot().getPluginName().hashCode64()));

        if (includeStats)
        {
            mix (static_cast<uint64_t> (std::lround (getTapCpuPercent (i))));
            mix (static_cast<uint64_t> (getTapMemoryBytes (i) >> 18));
        }
    }

    return h;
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

std::unique_ptr<juce::XmlElement> MegaDelayProcessor::createStateXml (const juce::String& presetNameAttr) const
{
    auto root = std::make_unique<juce::XmlElement> ("MegaDelayState");
    root->setAttribute ("version", 2);

    juce::String effectivePresetName = presetNameAttr.trim();
    if (effectivePresetName.isEmpty())
    {
        const juce::ScopedLock sl (userPresetLock);
        effectivePresetName = activeUserPresetName;
    }
    if (effectivePresetName.isNotEmpty())
        root->setAttribute ("presetName", effectivePresetName);

    if (auto paramsXml = const_cast<juce::AudioProcessorValueTreeState&> (apvts).copyState().createXml())
        root->addChildElement (paramsXml.release());

    auto* metaElem = root->createNewChildElement ("EngineMeta");
    metaElem->setAttribute ("stackVertical", stackVerticalPref.load (std::memory_order_acquire) ? 1 : 0);
    metaElem->setAttribute ("programIndex", currentProgramIndex.load (std::memory_order_acquire));

    {
        const juce::ScopedLock sl (tapNamesLock);
        auto* namesElem = root->createNewChildElement ("TapNames");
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

    {
        auto* macrosElem = root->createNewChildElement ("TapMacros");
        for (int i = 0; i < kNumTaps; ++i)
        {
            const int pIdx = getTapMacroParamIndex (i);
            if (pIdx >= 0)
            {
                auto* t = macrosElem->createNewChildElement ("Tap");
                t->setAttribute ("index", i);
                t->setAttribute ("paramIndex", pIdx);
            }
        }
    }

    {
        const juce::ScopedLock sl (morphLock);
        if (morphSnapshots[0].valid || morphSnapshots[1].valid)
        {
            auto* morphElem = root->createNewChildElement ("MorphSnapshots");
            for (int s = 0; s < 2; ++s)
            {
                const auto& snap = morphSnapshots[static_cast<size_t> (s)];
                if (! snap.valid)
                    continue;
                auto* sElem = morphElem->createNewChildElement (s == 0 ? "SnapA" : "SnapB");
                for (const auto& kv : snap.values)
                {
                    auto* pElem = sElem->createNewChildElement ("P");
                    pElem->setAttribute ("id", kv.first);
                    pElem->setAttribute ("val", static_cast<double> (kv.second));
                }
            }
        }
    }

    auto* pluginsElem = root->createNewChildElement ("HostedPlugins");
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

    return root;
}

void MegaDelayProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    if (auto root = createStateXml())
        copyXmlToBinary (*root, destData);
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

bool MegaDelayProcessor::loadStateFromXml (const juce::XmlElement& root)
{
    if (root.hasTagName (apvts.state.getType()))
    {
        apvts.replaceState (juce::ValueTree::fromXml (root));
        return true;
    }

    if (! root.hasTagName ("MegaDelayState"))
        return false;

    const int stateVersion = root.getIntAttribute ("version", 1);

    if (const auto* paramsOrig = root.getChildByName (apvts.state.getType()))
    {
        juce::XmlElement paramsCopy (*paramsOrig);
        if (stateVersion <= 1)
        {
            bool hasPerTapSerialInXml = false;
            bool legacySerial = false;
            for (auto* child : paramsCopy.getChildIterator())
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
                    auto* pElem = paramsCopy.createNewChildElement ("PARAM");
                    pElem->setAttribute ("id", tapParamId (i, "serial"));
                    pElem->setAttribute ("value", (i > 0 && legacySerial) ? 1.0 : 0.0);
                }
            }
        }

        apvts.replaceState (juce::ValueTree::fromXml (paramsCopy));
    }

    if (const auto* metaElem = root.getChildByName ("EngineMeta"))
    {
        stackVerticalPref.store (metaElem->getIntAttribute ("stackVertical", 1) != 0, std::memory_order_release);
        currentProgramIndex.store (juce::jlimit (0, kNumFactoryPresets - 1, metaElem->getIntAttribute ("programIndex", 0)),
                                   std::memory_order_release);
    }

    {
        const juce::ScopedLock sl (userPresetLock);
        activeUserPresetName = root.getStringAttribute ("presetName").trim();
        if (activeUserPresetName.isEmpty())
            activeUserPresetFile = juce::File();
    }

    {
        const juce::ScopedLock sl (tapNamesLock);
        for (auto& n : customTapNames)
            n.clear();

        if (const auto* namesElem = root.getChildByName ("TapNames"))
        {
            for (auto* t : namesElem->getChildWithTagNameIterator ("Tap"))
            {
                const int idx = t->getIntAttribute ("index", -1);
                if (idx >= 0 && idx < kNumTaps)
                    customTapNames[static_cast<size_t> (idx)] = t->getStringAttribute ("name").trim().substring (0, 32);
            }
        }
    }

    for (auto& idxAtom : tapMacroParamIndices)
        idxAtom.store (-1, std::memory_order_release);

    {
        const juce::ScopedLock sl (morphLock);
        morphSnapshots[0] = {};
        morphSnapshots[1] = {};
        lastAppliedAbMorph = rawGlobal.abMorph != nullptr ? rawGlobal.abMorph->load (std::memory_order_relaxed) : 0.0f;

        if (const auto* morphElem = root.getChildByName ("MorphSnapshots"))
        {
            for (int s = 0; s < 2; ++s)
            {
                if (const auto* sElem = morphElem->getChildByName (s == 0 ? "SnapA" : "SnapB"))
                {
                    MorphSnapshot snap;
                    for (auto* pElem : sElem->getChildWithTagNameIterator ("P"))
                    {
                        const auto id = pElem->getStringAttribute ("id");
                        if (id.isNotEmpty() && apvts.getParameter (id) != nullptr)
                            snap.values.emplace_back (id, static_cast<float> (pElem->getDoubleAttribute ("val", 0.0)));
                    }
                    snap.valid = ! snap.values.empty();
                    morphSnapshots[static_cast<size_t> (s)] = std::move (snap);
                }
            }
        }
    }

    if (const auto* macrosElem = root.getChildByName ("TapMacros"))
    {
        for (auto* t : macrosElem->getChildWithTagNameIterator ("Tap"))
        {
            const int idx = t->getIntAttribute ("index", -1);
            if (idx >= 0 && idx < kNumTaps)
                tapMacroParamIndices[static_cast<size_t> (idx)].store (juce::jmax (-1, t->getIntAttribute ("paramIndex", -1)),
                                                                        std::memory_order_release);
        }
    }

    std::array<PendingTapRestore, kNumTaps> restores;
    if (const auto* pluginsElem = root.getChildByName ("HostedPlugins"))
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
    return true;
}

void MegaDelayProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    constexpr int kMaxStateBytes = 64 * 1024 * 1024;
    if (data == nullptr || sizeInBytes <= 0 || sizeInBytes > kMaxStateBytes)
        return;

    if (auto root = getXmlFromBinary (data, sizeInBytes))
    {
        if (loadStateFromXml (*root))
        {
            // Host recall replaces whatever user preset was active
            const juce::ScopedLock sl (userPresetLock);
            activeUserPresetFile = juce::File();
            activeUserPresetName.clear();
        }
    }
}

juce::File MegaDelayProcessor::getUserPresetsDirectory() const
{
    juce::File dir;
    {
        const juce::ScopedLock sl (userPresetLock);
        dir = userPresetsDirOverride.getFullPathName().isNotEmpty()
                  ? userPresetsDirOverride
                  : appDataDir.getChildFile ("Presets");
    }
    if (! dir.exists())
        dir.createDirectory();
    return dir;
}

void MegaDelayProcessor::setUserPresetsDirectoryForTest (const juce::File& dir)
{
    const juce::ScopedLock sl (userPresetLock);
    userPresetsDirOverride = dir;
}

juce::Array<juce::File> MegaDelayProcessor::getUserPresetFiles() const
{
    const auto dir = getUserPresetsDirectory();
    auto files = dir.findChildFiles (juce::File::findFiles, false, "*.mdpreset");
    std::sort (files.begin(), files.end(), [] (const juce::File& a, const juce::File& b)
    {
        return a.getFileNameWithoutExtension().compareIgnoreCase (b.getFileNameWithoutExtension()) < 0;
    });
    return files;
}

bool MegaDelayProcessor::saveUserPresetToFile (const juce::File& file, const juce::String& displayNameOverride)
{
    if (file == juce::File())
        return false;

    file.getParentDirectory().createDirectory();
    const auto dispName = displayNameOverride.trim().isNotEmpty()
                              ? displayNameOverride.trim()
                              : file.getFileNameWithoutExtension().trim();

    auto xml = createStateXml (dispName);
    if (xml == nullptr || ! xml->writeTo (file))
        return false;

    {
        const juce::ScopedLock sl (userPresetLock);
        activeUserPresetFile = file;
        activeUserPresetName = dispName;
    }
    return true;
}

bool MegaDelayProcessor::saveUserPreset (const juce::String& presetName, juce::File* outFile)
{
    auto cleanName = presetName.trim().substring (0, 64);
    if (cleanName.isEmpty())
        return false;

    const auto safeStem = juce::File::createLegalFileName (cleanName).trim();
    if (safeStem.isEmpty())
        return false;

    // Different names can map to the same legal file name, so never overwrite another preset's file
    const auto dir = getUserPresetsDirectory();
    auto target = dir.getChildFile (safeStem + ".mdpreset");
    for (int n = 2; n < 1000 && target.existsAsFile(); ++n)
    {
        bool sameName = false;
        if (auto existing = juce::parseXML (target))
        {
            const auto stored = existing->getStringAttribute ("presetName").trim();
            sameName = stored.isEmpty() ? (target.getFileNameWithoutExtension() == cleanName) : (stored == cleanName);
        }
        if (sameName)
            break;
        target = dir.getChildFile (safeStem + " (" + juce::String (n) + ").mdpreset");
    }
    if (! saveUserPresetToFile (target, cleanName))
        return false;

    if (outFile != nullptr)
        *outFile = target;
    return true;
}

bool MegaDelayProcessor::loadUserPresetFromFile (const juce::File& file)
{
    constexpr juce::int64 kMaxPresetFileBytes = 64LL * 1024LL * 1024LL;
    if (! file.existsAsFile())
        return false;

    const auto fileBytes = file.getSize();
    if (fileBytes <= 0 || fileBytes > kMaxPresetFileBytes)
        return false;

    auto xml = juce::parseXML (file);
    if (xml == nullptr)
    {
        juce::MemoryBlock mb;
        if (file.loadFileAsData (mb) && mb.getSize() > 0)
            xml = getXmlFromBinary (mb.getData(), static_cast<int> (mb.getSize()));
    }
    if (xml == nullptr)
        return false;

    if (! loadStateFromXml (*xml))
        return false;

    {
        const juce::ScopedLock sl (userPresetLock);
        activeUserPresetFile = file;
        const auto attrName = xml->getStringAttribute ("presetName").trim();
        activeUserPresetName = attrName.isNotEmpty() ? attrName : file.getFileNameWithoutExtension();
    }

    updateHostDisplay (ChangeDetails().withProgramChanged (true));
    return true;
}

bool MegaDelayProcessor::deleteUserPreset (const juce::File& file)
{
    if (! file.existsAsFile())
        return false;

    const bool ok = file.deleteFile();
    if (ok)
    {
        const juce::ScopedLock sl (userPresetLock);
        if (activeUserPresetFile == file)
        {
            activeUserPresetFile = juce::File();
            activeUserPresetName.clear();
        }
    }
    return ok;
}

bool MegaDelayProcessor::isUserPresetActive() const
{
    const juce::ScopedLock sl (userPresetLock);
    return activeUserPresetName.isNotEmpty();
}

juce::File MegaDelayProcessor::getActiveUserPresetFile() const
{
    const juce::ScopedLock sl (userPresetLock);
    return activeUserPresetFile;
}

juce::String MegaDelayProcessor::getActivePresetDisplayName() const
{
    {
        const juce::ScopedLock sl (userPresetLock);
        if (activeUserPresetName.isNotEmpty())
            return activeUserPresetName;
    }
    const int idx = juce::jlimit (0, kNumFactoryPresets - 1, currentProgramIndex.load (std::memory_order_acquire));
    return kFactoryPresetNames[idx];
}

juce::AudioProcessorEditor* MegaDelayProcessor::createEditor()
{
    return new MegaDelayEditor (*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new MegaDelayProcessor();
}
