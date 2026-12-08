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
        proc.pollMetaScanAutomation();
        proc.pollRigMacroAutomation();
        proc.commitPendingStrumCapture();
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
        juce::StringArray { "Subdiv", "Golden", "Bounce", "Euclid", "QuadSw" }, 0));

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
        juce::StringArray { "Clean", "Tape", "BBD", "12-Bit", "10-Bit", "ADM", "18-Bit", "8-Bit", "PT2399", "OilCan" }, 0));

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
        juce::NormalisableRange<float> (-1.0f, 2.0f, 0.01f), 1.0f));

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
        juce::StringArray { "Lock", "Overdub", "Replace", "S&H" }, 0));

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

    // Issue #3: DAW tempo sync, tap tempo mode, accents, WARP delay slew, rubberneck rate & MASH
    layout.add (std::make_unique<juce::AudioParameterBool> (
        juce::ParameterID { "tempoSync", 1 }, "Tempo Sync", false));

    layout.add (std::make_unique<juce::AudioParameterChoice> (
        juce::ParameterID { "tapTempoMode", 1 }, "Tap Tempo Mode",
        juce::StringArray { "Global", "Tap" }, 0));

    layout.add (std::make_unique<juce::AudioParameterChoice> (
        juce::ParameterID { "accentCurve", 1 }, "Accent Curve",
        juce::StringArray { "Flat", "Downbt", "Backbt", "RampUp", "RampDn", "Pulse3", "Syncop" }, 0));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "accentDepth", 1 }, "Accent Depth",
        juce::NormalisableRange<float> (0.0f, 1.0f, 0.01f), 0.5f));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "delaySlewMs", 1 }, "Delay Slew Ms",
        juce::NormalisableRange<float> (5.0f, 1000.0f, 0.5f, 0.4f), 50.0f));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "rubberSlewMs", 1 }, "Rubberneck Slew Ms",
        juce::NormalisableRange<float> (20.0f, 800.0f, 1.0f, 0.45f), 140.0f));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "mashAmount", 1 }, "MASH Expression",
        juce::NormalisableRange<float> (0.0f, 1.0f, 0.01f), 0.0f));

    // Issue #1: Scale-quantized harmony & multi-octave shimmer / anti-shimmer blend
    layout.add (std::make_unique<juce::AudioParameterChoice> (
        juce::ParameterID { "scaleMode", 1 }, "Harmony Scale",
        juce::StringArray { "Chrom", "Major", "Minor", "Dorian", "Phryg", "Lydian", "Mixolyd", "PentaM", "Pentam" }, 0));

    layout.add (std::make_unique<juce::AudioParameterChoice> (
        juce::ParameterID { "scaleRoot", 1 }, "Harmony Root",
        juce::StringArray { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" }, 0));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "octSubMix", 1 }, "Anti-Shimmer -1 Oct",
        juce::NormalisableRange<float> (0.0f, 1.0f, 0.01f), 0.0f));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "octUp1Mix", 1 }, "Shimmer +1 Oct",
        juce::NormalisableRange<float> (0.0f, 1.0f, 0.01f), 0.0f));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "octUp2Mix", 1 }, "Shimmer +2 Oct",
        juce::NormalisableRange<float> (0.0f, 1.0f, 0.01f), 0.0f));

    // Issue #2: High-Q Parametric EQ, Tilt EQ, Sweep, Autopan, Diffusion Size/Mod, Slurm, RecPan, Stereo Ratio/Spread/Phase
    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "fbEqFreq", 1 }, "Feedback EQ Freq",
        juce::NormalisableRange<float> (20.0f, 18000.0f, 1.0f, 0.28f), 1000.0f));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "fbEqQ", 1 }, "Feedback EQ Q",
        juce::NormalisableRange<float> (0.27f, 34.6f, 0.01f, 0.35f), 1.0f));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "fbEqGainDb", 1 }, "Feedback EQ Gain",
        juce::NormalisableRange<float> (-15.0f, 15.0f, 0.1f), 0.0f));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "tiltEqDb", 1 }, "Tilt EQ Gain",
        juce::NormalisableRange<float> (-12.0f, 12.0f, 0.1f), 0.0f));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "sweepRateHz", 1 }, "Sweep Filter Rate",
        juce::NormalisableRange<float> (0.05f, 8.0f, 0.01f, 0.4f), 0.8f));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "sweepDepth", 1 }, "Sweep Filter Depth",
        juce::NormalisableRange<float> (0.0f, 1.0f, 0.01f), 0.0f));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "autopanRateHz", 1 }, "Autopan Rate",
        juce::NormalisableRange<float> (0.05f, 8.0f, 0.01f, 0.4f), 0.6f));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "autopanDepth", 1 }, "Autopan Depth",
        juce::NormalisableRange<float> (0.0f, 1.0f, 0.01f), 0.0f));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "diffSize", 1 }, "Diffusion Size",
        juce::NormalisableRange<float> (0.25f, 2.0f, 0.01f), 1.0f));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "diffModRate", 1 }, "Diffusion Mod Rate",
        juce::NormalisableRange<float> (0.05f, 5.0f, 0.01f, 0.45f), 0.51f));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "diffModDepth", 1 }, "Diffusion Mod Depth",
        juce::NormalisableRange<float> (0.0f, 1.0f, 0.01f), 0.25f));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "slurmAmt", 1 }, "Slurm Smear",
        juce::NormalisableRange<float> (0.0f, 1.0f, 0.01f), 0.0f));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "recPanAmt", 1 }, "Recursive Feedback Pan",
        juce::NormalisableRange<float> (-1.0f, 1.0f, 0.01f), 0.0f));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "stereoRatio", 1 }, "Stereo R/L Ratio",
        juce::NormalisableRange<float> (0.25f, 1.75f, 0.001f), 1.0f));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "stereoSpreadMs", 1 }, "Stereo Spread Ms",
        juce::NormalisableRange<float> (-40.0f, 40.0f, 0.1f), 0.0f));

    layout.add (std::make_unique<juce::AudioParameterChoice> (
        juce::ParameterID { "wetPhaseMode", 1 }, "Wet Phase Mix",
        juce::StringArray { "Normal", "InvBoth", juce::String::fromUTF8 ("Dry\xc2\xb1Wet") }, 0));

    // Issue #11: Hybrid P/S modulation, loop topology, S&H freeze threshold, post-FX looper, tape age/noise & compander
    layout.add (std::make_unique<juce::AudioParameterChoice> (
        juce::ParameterID { "psModMode", 1 }, "P/S Mod Source",
        juce::StringArray { "Off", "LFO", "Env" }, 0));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "psModRateHz", 1 }, "P/S Mod Rate",
        juce::NormalisableRange<float> (0.05f, 6.0f, 0.01f, 0.4f), 0.4f));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "psModDepth", 1 }, "P/S Mod Depth",
        juce::NormalisableRange<float> (0.0f, 1.0f, 0.01f), 0.0f));

    layout.add (std::make_unique<juce::AudioParameterChoice> (
        juce::ParameterID { "loopTopology", 1 }, "FX Loop Topology",
        juce::StringArray { "Repeats", "Direct" }, 0));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "shThreshold", 1 }, "S&H Trigger Thresh",
        juce::NormalisableRange<float> (0.02f, 0.8f, 0.005f, 0.5f), 0.15f));

    layout.add (std::make_unique<juce::AudioParameterBool> (
        juce::ParameterID { "looperPostFx", 1 }, "Looper Post-FX", false));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "tapeAge", 1 }, "Tape Age & Crinkle",
        juce::NormalisableRange<float> (0.0f, 1.0f, 0.01f), 0.0f));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "driveNoise", 1 }, "Drive Noise Hiss",
        juce::NormalisableRange<float> (0.0f, 1.0f, 0.01f), 0.0f));

    layout.add (std::make_unique<juce::AudioParameterBool> (
        juce::ParameterID { "companderOn", 1 }, "Vintage Compander", false));

    // Issue #26: Eurorack envelope followers, bipolar feedback polarity, cross-feedback, L/R subdividers, Tape/Fade mode & Meta-Scan
    layout.add (std::make_unique<juce::AudioParameterChoice> (
        juce::ParameterID { "envFollowTarget", 1 }, "Env Follow Target",
        juce::StringArray { "Off", "Filter", "Pan", "FbSend", "Macro" }, 0));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "envFollowDepth", 1 }, "Env Follow Depth",
        juce::NormalisableRange<float> (-1.0f, 1.0f, 0.01f), 0.0f));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "fbPolarity", 1 }, "Feedback Polarity",
        juce::NormalisableRange<float> (-1.0f, 1.0f, 0.01f), 1.0f));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "crossFeedback", 1 }, "Cross Feedback",
        juce::NormalisableRange<float> (0.0f, 1.0f, 0.01f), 0.0f));

    juce::StringArray lrDivChoices;
    for (const auto& entry : kLrClockDivTable)
        lrDivChoices.add (entry.label);

    layout.add (std::make_unique<juce::AudioParameterChoice> (
        juce::ParameterID { "leftClockDiv", 1 }, "Left Clock Div", lrDivChoices, 3));

    layout.add (std::make_unique<juce::AudioParameterChoice> (
        juce::ParameterID { "rightClockDiv", 1 }, "Right Clock Div", lrDivChoices, 3));

    layout.add (std::make_unique<juce::AudioParameterChoice> (
        juce::ParameterID { "timeChangeMode", 1 }, "Time Change Mode",
        juce::StringArray { "Tape", "Fade" }, 0));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "metaScan", 1 }, "Meta Preset Scan",
        juce::NormalisableRange<float> (0.0f, 1.0f, 0.005f), 0.0f));

    // Zone C Wave 1 (#6): Chaos, Random-Walk, Morph, CrossLFO, Oil Can, OverMod, VCO Sweep & Audio-Rate Self-FM
    layout.add (std::make_unique<juce::AudioParameterChoice> (
        juce::ParameterID { "clockModWave", 1 }, "Clock Mod Wave",
        juce::StringArray { "Off", "Morph", "RandWalk", "Chaos", "CrossLFO", "OilCan" }, 0));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "clockModRate", 1 }, "Clock Mod Rate Hz",
        juce::NormalisableRange<float> (0.05f, 20.0f, 0.01f, 0.38f), 1.1f));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "clockModDepth", 1 }, "Clock Mod Depth",
        juce::NormalisableRange<float> (0.0f, 1.0f, 0.005f), 0.0f));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "clockModShape", 1 }, "Clock Mod Shape",
        juce::NormalisableRange<float> (0.0f, 1.0f, 0.01f), 0.0f));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "clockModRand", 1 }, "Clock Mod Random Ratio",
        juce::NormalisableRange<float> (0.0f, 1.0f, 0.01f), 0.0f));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "clockModGlide", 1 }, "Clock Mod Glide ms",
        juce::NormalisableRange<float> (1.0f, 400.0f, 0.5f, 0.42f), 40.0f));

    layout.add (std::make_unique<juce::AudioParameterChoice> (
        juce::ParameterID { "overModScale", 1 }, "OverMod Multiplier",
        juce::StringArray { "1X", "4X", "8X", "16X", "32X" }, 0));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "vcoFactor", 1 }, "VCO Clock Factor",
        juce::NormalisableRange<float> (0.25f, 1.25f, 0.005f), 1.0f));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "selfFmAmt", 1 }, "Audio-Rate Self-FM",
        juce::NormalisableRange<float> (0.0f, 1.0f, 0.005f), 0.0f));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "clockModStereoPhase", 1 }, "Clock Mod Stereo Phase",
        juce::NormalisableRange<float> (0.0f, 180.0f, 1.0f), 0.0f));

    // Hardware Pedal Rigs: core lock toggle + 4 host-automatable macro parameters
    layout.add (std::make_unique<juce::AudioParameterBool> (
        juce::ParameterID { "presetLockCore", 1 }, "Lock Time Mix Taps", false));

    for (int m = 0; m < kNumRigMacros; ++m)
    {
        layout.add (std::make_unique<juce::AudioParameterFloat> (
            juce::ParameterID { "rigMacro" + juce::String (m), 1 },
            "Rig Macro " + juce::String (m + 1),
            juce::NormalisableRange<float> (0.0f, 1.0f, 0.005f), 0.5f));
    }

    // Zone C Wave 1 (#7): Envelope Tape-Eating Warp, Lo-Fi Degrade, VHS Scrape, Burned Oxide, Rev Trem & Splice Clicks
    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "envWarpAmt", 1 }, "Env Tape Warp",
        juce::NormalisableRange<float> (0.0f, 1.0f, 0.01f), 0.0f));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "envWarpThresh", 1 }, "Env Warp Threshold",
        juce::NormalisableRange<float> (0.02f, 0.90f, 0.01f), 0.25f));

    layout.add (std::make_unique<juce::AudioParameterBool> (
        juce::ParameterID { "envWarpRunaway", 1 }, "Env Warp Runaway", false));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "degradeAmt", 1 }, "Downsample Degrade",
        juce::NormalisableRange<float> (0.0f, 1.0f, 0.01f), 0.0f));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "bitCrushBits", 1 }, "Bit Crush Depth",
        juce::NormalisableRange<float> (4.0f, 24.0f, 0.5f), 24.0f));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "vhsScrape", 1 }, "VHS Bandwidth Scrape",
        juce::NormalisableRange<float> (0.0f, 1.0f, 0.01f), 0.0f));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "burnTape", 1 }, "Burned Oxide Gate",
        juce::NormalisableRange<float> (0.0f, 1.0f, 0.01f), 0.0f));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "revTremAmt", 1 }, "Reverse Gain Tremolo",
        juce::NormalisableRange<float> (0.0f, 1.0f, 0.01f), 0.0f));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "spliceClick", 1 }, "Tape Splice Click",
        juce::NormalisableRange<float> (0.0f, 1.0f, 0.01f), 0.0f));

    // Zone C Wave 1 (#8): Linear Hz Frequency Shifter, Ghost Diffusion, Barberpole Phaser / Flanger & Magic
    juce::NormalisableRange<float> freqShiftRange (-2000.0f, 2000.0f, 0.1f);
    freqShiftRange.setSkewForCentre (0.0f);
    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "freqShiftHz", 1 }, "Freq Shift Hz",
        freqShiftRange, 0.0f));

    layout.add (std::make_unique<juce::AudioParameterChoice> (
        juce::ParameterID { "freqShiftMode", 1 }, "Freq Shift Mode",
        juce::StringArray { "Once", "Spiral" }, 0));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "freqShiftMix", 1 }, "Freq Shift Mix",
        juce::NormalisableRange<float> (0.0f, 1.0f, 0.01f), 1.0f));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "ghostAmt", 1 }, "Ghost Diffusion Mix",
        juce::NormalisableRange<float> (0.0f, 1.0f, 0.01f), 0.0f));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "ghostDetuneHz", 1 }, "Ghost Detune Hz",
        juce::NormalisableRange<float> (0.1f, 40.0f, 0.1f, 0.5f), 6.5f));

    layout.add (std::make_unique<juce::AudioParameterChoice> (
        juce::ParameterID { "spectralModMode", 1 }, "Spectral Mod Mode",
        juce::StringArray { "Off", "Barber", "DynFlng", "TZFlng", "VrtBBD" }, 0));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "spectralModRate", 1 }, "Spectral Mod Rate Hz",
        juce::NormalisableRange<float> (-5.0f, 5.0f, 0.01f), 0.35f));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "spectralModDepth", 1 }, "Spectral Mod Depth",
        juce::NormalisableRange<float> (0.0f, 1.0f, 0.01f), 0.0f));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "spectralModFb", 1 }, "Spectral Mod Feedback",
        juce::NormalisableRange<float> (-0.90f, 0.90f, 0.01f), 0.45f));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "magicAmt", 1 }, "Magic Halo Amount",
        juce::NormalisableRange<float> (0.0f, 1.0f, 0.01f), 0.0f));

    juce::StringArray subdivChoices;
    for (const auto& entry : kSubdivTable)
        subdivChoices.add (entry.label);

    const juce::StringArray pitchChoices   { "-12", "-7", "-5", "0", "+5", "+7", "+12" };
    const juce::StringArray fltModeChoices { "12DB", "24LP", "24BP", "24HP" };
    const juce::StringArray bandChoices    { "Auto", "Full", "Low", "High" };
    const juce::StringArray msModeChoices  { "Auto", "L/R", "Mid", "Side", "Ping" };
    juce::StringArray clkRateChoices;
    for (const auto& entry : kTapClockRateTable)
        clkRateChoices.add (entry.label);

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

        layout.add (std::make_unique<juce::AudioParameterInt> (
            juce::ParameterID { tapParamId (i, "scaleDeg"), 1 }, tapParamName (i, "Scale Degree"),
            -7, 7, 0));

        layout.add (std::make_unique<juce::AudioParameterFloat> (
            juce::ParameterID { tapParamId (i, "detune"), 1 }, tapParamName (i, "Detune Cents"),
            juce::NormalisableRange<float> (-50.0f, 50.0f, 0.1f), 0.0f));

        layout.add (std::make_unique<juce::AudioParameterChoice> (
            juce::ParameterID { tapParamId (i, "clkRate"), 1 }, tapParamName (i, "Clock Rate"),
            clkRateChoices, 3));

        layout.add (std::make_unique<juce::AudioParameterBool> (
            juce::ParameterID { tapParamId (i, "transRev"), 1 }, tapParamName (i, "Transient Reverse"), false));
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

    rawGlobal.tempoSync       = apvts.getRawParameterValue ("tempoSync");
    rawGlobal.tapTempoMode    = apvts.getRawParameterValue ("tapTempoMode");
    rawGlobal.accentCurve     = apvts.getRawParameterValue ("accentCurve");
    rawGlobal.accentDepth     = apvts.getRawParameterValue ("accentDepth");
    rawGlobal.delaySlewMs     = apvts.getRawParameterValue ("delaySlewMs");
    rawGlobal.rubberSlewMs    = apvts.getRawParameterValue ("rubberSlewMs");
    rawGlobal.mashAmount      = apvts.getRawParameterValue ("mashAmount");
    rawGlobal.scaleMode       = apvts.getRawParameterValue ("scaleMode");
    rawGlobal.scaleRoot       = apvts.getRawParameterValue ("scaleRoot");
    rawGlobal.octSubMix       = apvts.getRawParameterValue ("octSubMix");
    rawGlobal.octUp1Mix       = apvts.getRawParameterValue ("octUp1Mix");
    rawGlobal.octUp2Mix       = apvts.getRawParameterValue ("octUp2Mix");
    rawGlobal.fbEqFreq        = apvts.getRawParameterValue ("fbEqFreq");
    rawGlobal.fbEqQ           = apvts.getRawParameterValue ("fbEqQ");
    rawGlobal.fbEqGainDb      = apvts.getRawParameterValue ("fbEqGainDb");
    rawGlobal.tiltEqDb        = apvts.getRawParameterValue ("tiltEqDb");
    rawGlobal.sweepRateHz     = apvts.getRawParameterValue ("sweepRateHz");
    rawGlobal.sweepDepth      = apvts.getRawParameterValue ("sweepDepth");
    rawGlobal.autopanRateHz   = apvts.getRawParameterValue ("autopanRateHz");
    rawGlobal.autopanDepth    = apvts.getRawParameterValue ("autopanDepth");
    rawGlobal.diffSize        = apvts.getRawParameterValue ("diffSize");
    rawGlobal.diffModRate     = apvts.getRawParameterValue ("diffModRate");
    rawGlobal.diffModDepth    = apvts.getRawParameterValue ("diffModDepth");
    rawGlobal.slurmAmt        = apvts.getRawParameterValue ("slurmAmt");
    rawGlobal.recPanAmt       = apvts.getRawParameterValue ("recPanAmt");
    rawGlobal.stereoRatio     = apvts.getRawParameterValue ("stereoRatio");
    rawGlobal.stereoSpreadMs  = apvts.getRawParameterValue ("stereoSpreadMs");
    rawGlobal.wetPhaseMode    = apvts.getRawParameterValue ("wetPhaseMode");
    rawGlobal.psModMode       = apvts.getRawParameterValue ("psModMode");
    rawGlobal.psModRateHz     = apvts.getRawParameterValue ("psModRateHz");
    rawGlobal.psModDepth      = apvts.getRawParameterValue ("psModDepth");
    rawGlobal.loopTopology    = apvts.getRawParameterValue ("loopTopology");
    rawGlobal.shThreshold     = apvts.getRawParameterValue ("shThreshold");
    rawGlobal.looperPostFx    = apvts.getRawParameterValue ("looperPostFx");
    rawGlobal.tapeAge         = apvts.getRawParameterValue ("tapeAge");
    rawGlobal.driveNoise      = apvts.getRawParameterValue ("driveNoise");
    rawGlobal.companderOn     = apvts.getRawParameterValue ("companderOn");
    rawGlobal.envFollowTarget = apvts.getRawParameterValue ("envFollowTarget");
    rawGlobal.envFollowDepth  = apvts.getRawParameterValue ("envFollowDepth");
    rawGlobal.fbPolarity      = apvts.getRawParameterValue ("fbPolarity");
    rawGlobal.crossFeedback   = apvts.getRawParameterValue ("crossFeedback");
    rawGlobal.leftClockDiv    = apvts.getRawParameterValue ("leftClockDiv");
    rawGlobal.rightClockDiv   = apvts.getRawParameterValue ("rightClockDiv");
    rawGlobal.timeChangeMode  = apvts.getRawParameterValue ("timeChangeMode");
    rawGlobal.metaScan        = apvts.getRawParameterValue ("metaScan");

    rawGlobal.clockModWave     = apvts.getRawParameterValue ("clockModWave");
    rawGlobal.clockModRate     = apvts.getRawParameterValue ("clockModRate");
    rawGlobal.clockModDepth    = apvts.getRawParameterValue ("clockModDepth");
    rawGlobal.clockModShape    = apvts.getRawParameterValue ("clockModShape");
    rawGlobal.clockModRand     = apvts.getRawParameterValue ("clockModRand");
    rawGlobal.clockModGlide    = apvts.getRawParameterValue ("clockModGlide");
    rawGlobal.overModScale     = apvts.getRawParameterValue ("overModScale");
    rawGlobal.vcoFactor           = apvts.getRawParameterValue ("vcoFactor");
    rawGlobal.selfFmAmt           = apvts.getRawParameterValue ("selfFmAmt");
    rawGlobal.clockModStereoPhase = apvts.getRawParameterValue ("clockModStereoPhase");
    rawGlobal.presetLockCore      = apvts.getRawParameterValue ("presetLockCore");
    for (int m = 0; m < kNumRigMacros; ++m)
        rawGlobal.rigMacros[static_cast<size_t> (m)] = apvts.getRawParameterValue ("rigMacro" + juce::String (m));

    rawGlobal.envWarpAmt       = apvts.getRawParameterValue ("envWarpAmt");
    rawGlobal.envWarpThresh    = apvts.getRawParameterValue ("envWarpThresh");
    rawGlobal.envWarpRunaway   = apvts.getRawParameterValue ("envWarpRunaway");
    rawGlobal.degradeAmt       = apvts.getRawParameterValue ("degradeAmt");
    rawGlobal.bitCrushBits     = apvts.getRawParameterValue ("bitCrushBits");
    rawGlobal.vhsScrape        = apvts.getRawParameterValue ("vhsScrape");
    rawGlobal.burnTape         = apvts.getRawParameterValue ("burnTape");
    rawGlobal.revTremAmt       = apvts.getRawParameterValue ("revTremAmt");
    rawGlobal.spliceClick      = apvts.getRawParameterValue ("spliceClick");

    rawGlobal.freqShiftHz      = apvts.getRawParameterValue ("freqShiftHz");
    rawGlobal.freqShiftMode    = apvts.getRawParameterValue ("freqShiftMode");
    rawGlobal.freqShiftMix     = apvts.getRawParameterValue ("freqShiftMix");
    rawGlobal.ghostAmt         = apvts.getRawParameterValue ("ghostAmt");
    rawGlobal.ghostDetuneHz    = apvts.getRawParameterValue ("ghostDetuneHz");
    rawGlobal.spectralModMode  = apvts.getRawParameterValue ("spectralModMode");
    rawGlobal.spectralModRate  = apvts.getRawParameterValue ("spectralModRate");
    rawGlobal.spectralModDepth = apvts.getRawParameterValue ("spectralModDepth");
    rawGlobal.spectralModFb    = apvts.getRawParameterValue ("spectralModFb");
    rawGlobal.magicAmt         = apvts.getRawParameterValue ("magicAmt");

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
        rt.scaleDeg  = apvts.getRawParameterValue (tapParamId (i, "scaleDeg"));
        rt.detune    = apvts.getRawParameterValue (tapParamId (i, "detune"));
        rt.clkRate   = apvts.getRawParameterValue (tapParamId (i, "clkRate"));
        rt.transRev  = apvts.getRawParameterValue (tapParamId (i, "transRev"));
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

RigDefinition makeBuiltInRigDef (int rigIndex)
{
    RigDefinition r;
    switch (juce::jlimit (0, MegaDelayProcessor::kNumPedalRigs - 1, rigIndex))
    {
        case 0:
            r.name = "Dual MN3005 BBD";
            r.subtitle = "Walrus Meraki-inspired dual analog stereo BBD";
            r.defaultRouteMode = 1; // PingPong
            r.numTaps = 2;
            r.defaultTimeMs = 390.0f;
            r.defaultFeedback = 0.46f;
            r.defaultMix = 0.44f;
            r.macros[0] = { "Swirl", "%", 0.48f, {
                { "clockModDepth", 0.0f, 0.72f, 1.2f, false },
                { "clockModRate",  0.30f, 2.80f, 1.4f, false }
            } };
            r.macros[1] = { "Phase", "deg", 120.0f / 180.0f, {
                { "clockModStereoPhase", 0.0f, 180.0f, 1.0f, false }
            } };
            r.macros[2] = { "Tone", "%", 0.45f, {
                { "tap*hiCut", 1100.0f, 8800.0f, 1.8f, false },
                { "tiltEqDb", -5.5f, 3.0f, 1.0f, false }
            } };
            r.macros[3] = { "Drive", "%", 0.35f, {
                { "preampDrive", 0.0f, 0.82f, 1.0f, false },
                { "driveNoise",  0.0f, 0.22f, 1.3f, false }
            } };
            break;

        case 1:
            r.name = "Cross-BBD Chaos";
            r.subtitle = "Flower Dahlia-inspired dual cross-mod BBD";
            r.defaultRouteMode = 1; // PingPong / CrissX
            r.numTaps = 4;
            r.defaultTimeMs = 360.0f;
            r.defaultFeedback = 0.56f;
            r.defaultMix = 0.46f;
            r.macros[0] = { "Cross", "%", 0.55f, {
                { "crossFeedback", 0.0f, 0.96f, 1.0f, false },
                { "recPanAmt",     0.0f, 0.75f, 1.0f, false }
            } };
            r.macros[1] = { "Mod", "%", 0.48f, {
                { "clockModDepth", 0.0f, 0.80f, 1.1f, false },
                { "clockModRate",  0.35f, 5.20f, 1.6f, false }
            } };
            r.macros[2] = { "Chaos", "%", 0.36f, {
                { "clockModShape", 0.0f, 1.0f, 1.0f, false },
                { "selfFmAmt",     0.0f, 0.55f, 1.5f, false }
            } };
            r.macros[3] = { "Tone", "%", 0.46f, {
                { "tap*hiCut", 1200.0f, 9600.0f, 1.8f, false },
                { "tiltEqDb", -6.0f, 3.5f, 1.0f, false }
            } };
            break;

        case 2:
            r.name = "Dual Series Halo";
            r.subtitle = "Keeley Halo-inspired dual series Memory Man";
            r.defaultRouteMode = 2; // Ser (2xN)
            r.numTaps = 4;
            r.defaultTimeMs = 440.0f;
            r.defaultFeedback = 0.54f;
            r.defaultMix = 0.45f;
            r.macros[0] = { "Halo", "%", 0.50f, {
                { "echoDensity", 0.0f, 0.78f, 1.0f, false },
                { "slurmAmt",    0.0f, 0.88f, 1.0f, false },
                { "diffSize",    0.45f, 1.50f, 1.0f, false }
            } };
            r.macros[1] = { "Mod", "%", 0.44f, {
                { "clockModDepth", 0.0f, 0.65f, 1.1f, false },
                { "clockModRate",  0.25f, 2.40f, 1.3f, false }
            } };
            r.macros[2] = { "Tone", "%", 0.48f, {
                { "tap*hiCut", 1400.0f, 10500.0f, 1.8f, false },
                { "tiltEqDb", -6.5f, 2.5f, 1.0f, false }
            } };
            r.macros[3] = { "Drive", "%", 0.32f, {
                { "preampDrive", 0.0f, 0.78f, 1.0f, false },
                { "tapeAge",     0.0f, 0.45f, 1.2f, false }
            } };
            break;

        case 3:
            r.name = "Dark Oil Can";
            r.subtitle = "OBNE Black Fountain-inspired oil-can echo";
            r.defaultRouteMode = 0; // Par
            r.numTaps = 3;
            r.defaultTimeMs = 410.0f;
            r.defaultFeedback = 0.52f;
            r.defaultMix = 0.48f;
            r.macros[0] = { "Fluid", "%", 0.56f, {
                { "clockModDepth", 0.0f, 0.88f, 1.0f, false },
                { "clockModShape", 0.10f, 0.95f, 1.0f, false },
                { "clockModRate",  0.45f, 3.60f, 1.4f, false }
            } };
            r.macros[1] = { "Wah", "%", 0.42f, {
                { "sweepDepth",  0.0f, 0.78f, 1.0f, false },
                { "sweepRateHz", 0.40f, 3.80f, 1.4f, false },
                { "tap*res",     0.0f, 0.52f, 1.2f, false }
            } };
            r.macros[2] = { "Grit", "%", 0.38f, {
                { "preampDrive", 0.0f, 0.85f, 1.0f, false },
                { "tapeAge",     0.0f, 0.82f, 1.0f, false },
                { "burnTape",    0.0f, 0.30f, 1.5f, false }
            } };
            r.macros[3] = { "Tone", "%", 0.38f, {
                { "tap*hiCut", 850.0f, 5800.0f, 1.8f, false },
                { "tiltEqDb", -8.0f, 1.5f, 1.0f, false }
            } };
            break;

        case 4:
        default:
            r.name = "Multi-Tap Hazarai";
            r.subtitle = "EHX Hazarai-inspired multi-tap & reverse";
            r.defaultRouteMode = 0; // Par (Dim-W)
            r.numTaps = 6;
            r.defaultTimeMs = 520.0f;
            r.defaultFeedback = 0.48f;
            r.defaultMix = 0.46f;
            r.macros[0] = { "Decay", "%", 0.32f, {
                { "taper", -0.95f, 0.95f, 1.0f, false }
            } };
            r.macros[1] = { "Mod", "%", 0.42f, {
                { "tap*detune",    0.0f, 36.0f, 1.0f, true },
                { "clockModDepth", 0.0f, 0.55f, 1.1f, false }
            } };
            r.macros[2] = { "Reverse", "%", 0.50f, {
                { "tap*revGrad", 0.0f, 1.0f, 1.0f, false },
                { "tap*attack",  0.0f, 0.55f, 1.2f, false }
            } };
            r.macros[3] = { "Filter", "%", 0.62f, {
                { "tap*hiCut", 1100.0f, 18500.0f, 2.2f, false },
                { "tiltEqDb", -7.0f, 5.0f, 1.0f, false }
            } };
            break;
    }
    return r;
}

void writeRigProfileXml (juce::XmlElement& parent, const RigDefinition& def)
{
    auto* rp = parent.createNewChildElement ("RigProfile");
    rp->setAttribute ("name", def.name);
    rp->setAttribute ("subtitle", def.subtitle);
    rp->setAttribute ("defaultRouteMode", def.defaultRouteMode);
    rp->setAttribute ("numTaps", def.numTaps);
    rp->setAttribute ("defaultTimeMs", static_cast<double> (def.defaultTimeMs));
    rp->setAttribute ("defaultFeedback", static_cast<double> (def.defaultFeedback));
    rp->setAttribute ("defaultMix", static_cast<double> (def.defaultMix));
    for (int m = 0; m < MegaDelayProcessor::kNumRigMacros; ++m)
    {
        const auto& mac = def.macros[static_cast<size_t> (m)];
        auto* mElem = rp->createNewChildElement ("Macro");
        mElem->setAttribute ("index", m);
        mElem->setAttribute ("name", mac.name);
        mElem->setAttribute ("unit", mac.unit);
        mElem->setAttribute ("default", static_cast<double> (mac.defaultNorm));
        for (const auto& t : mac.targets)
        {
            auto* tElem = mElem->createNewChildElement ("Target");
            tElem->setAttribute ("param", t.paramId);
            tElem->setAttribute ("min", static_cast<double> (t.minVal));
            tElem->setAttribute ("max", static_cast<double> (t.maxVal));
            tElem->setAttribute ("curve", static_cast<double> (t.curveExp));
            if (t.alternateSign)
                tElem->setAttribute ("altSign", 1);
        }
    }
}

bool readRigProfileXml (const juce::XmlElement& rp, RigDefinition& outDef)
{
    const auto nm = rp.getStringAttribute ("name").trim();
    if (nm.isEmpty())
        return false;
    outDef = {};
    outDef.name = nm.substring (0, 48);
    outDef.subtitle = rp.getStringAttribute ("subtitle").trim().substring (0, 96);
    outDef.defaultRouteMode = juce::jlimit (0, 2, rp.getIntAttribute ("defaultRouteMode", 0));
    outDef.numTaps = juce::jlimit (kMinTaps, kMaxTaps, rp.getIntAttribute ("numTaps", kDefaultTaps));
    outDef.defaultTimeMs = juce::jlimit (1.0f, static_cast<float> (kMaxDelaySec * 1000.0),
                                         static_cast<float> (rp.getDoubleAttribute ("defaultTimeMs", 380.0)));
    outDef.defaultFeedback = juce::jlimit (0.0f, 1.0f, static_cast<float> (rp.getDoubleAttribute ("defaultFeedback", 0.45)));
    outDef.defaultMix = juce::jlimit (0.0f, 1.0f, static_cast<float> (rp.getDoubleAttribute ("defaultMix", 0.44)));
    for (int m = 0; m < MegaDelayProcessor::kNumRigMacros; ++m)
    {
        outDef.macros[static_cast<size_t> (m)].name = "Macro " + juce::String (m + 1);
        outDef.macros[static_cast<size_t> (m)].unit = "%";
        outDef.macros[static_cast<size_t> (m)].defaultNorm = 0.5f;
    }
    for (auto* mElem : rp.getChildWithTagNameIterator ("Macro"))
    {
        const int idx = mElem->getIntAttribute ("index", -1);
        if (idx < 0 || idx >= MegaDelayProcessor::kNumRigMacros)
            continue;
        auto& mac = outDef.macros[static_cast<size_t> (idx)];
        mac.name = mElem->getStringAttribute ("name", mac.name).trim().substring (0, 18);
        mac.unit = mElem->getStringAttribute ("unit", "%").trim().substring (0, 8);
        mac.defaultNorm = juce::jlimit (0.0f, 1.0f, static_cast<float> (mElem->getDoubleAttribute ("default", 0.5)));
        mac.targets.clear();
        for (auto* tElem : mElem->getChildWithTagNameIterator ("Target"))
        {
            RigMacroTarget t;
            t.paramId = tElem->getStringAttribute ("param").trim();
            if (t.paramId.isEmpty())
                continue;
            t.minVal = static_cast<float> (tElem->getDoubleAttribute ("min", 0.0));
            t.maxVal = static_cast<float> (tElem->getDoubleAttribute ("max", 1.0));
            t.curveExp = juce::jlimit (0.1f, 8.0f, static_cast<float> (tElem->getDoubleAttribute ("curve", 1.0)));
            t.alternateSign = tElem->getIntAttribute ("altSign", 0) != 0;
            mac.targets.push_back (std::move (t));
        }
    }
    return true;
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
    clearActiveRig();

    const bool lockCore = isPresetLockCoreEnabled();
    const float savedTimeMs = rawGlobal.timeMs != nullptr ? rawGlobal.timeMs->load (std::memory_order_relaxed) : 500.0f;
    const bool savedSync    = rawGlobal.tempoSync != nullptr && rawGlobal.tempoSync->load (std::memory_order_relaxed) > 0.5f;
    const float savedMix    = rawGlobal.mix != nullptr ? rawGlobal.mix->load (std::memory_order_relaxed) : 0.5f;
    const bool savedKillDry = rawGlobal.killDry != nullptr && rawGlobal.killDry->load (std::memory_order_relaxed) > 0.5f;
    const int savedTaps     = getActiveTapCount();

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
        for (auto& ms : metaSnapshots)
            ms = {};
        lastAppliedAbMorph = 0.0f;
        lastAppliedMetaScan = 0.0f;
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

    if (lockCore)
    {
        setPresetBool  (apvts, "presetLockCore", true);
        setPresetFloat (apvts, "timeMs", savedTimeMs);
        setPresetBool  (apvts, "tempoSync", savedSync);
        setPresetFloat (apvts, "mix", savedMix);
        setPresetBool  (apvts, "killDry", savedKillDry);
        setPresetInt   (apvts, "numTaps", savedTaps);
    }

    updateHostDisplay (ChangeDetails().withProgramChanged (true));
}

juce::String MegaDelayProcessor::getPedalRigName (int rigIndex) const
{
    if (rigIndex < 0 || rigIndex >= kNumPedalRigs)
        return {};
    return makeBuiltInRigDef (rigIndex).name;
}

juce::String MegaDelayProcessor::getPedalRigSubtitle (int rigIndex) const
{
    if (rigIndex < 0 || rigIndex >= kNumPedalRigs)
        return {};
    return makeBuiltInRigDef (rigIndex).subtitle;
}

RigDefinition MegaDelayProcessor::getPedalRigDefinition (int rigIndex) const
{
    return makeBuiltInRigDef (rigIndex);
}

RigDefinition MegaDelayProcessor::getActiveRigDefinition() const
{
    const juce::ScopedLock sl (rigLock);
    if (hasCustomRigProfile)
        return activeRigProfile;
    const int idx = activeRigIndex.load (std::memory_order_acquire);
    if (idx >= 0 && idx < kNumPedalRigs)
        return makeBuiltInRigDef (idx);
    return makeBuiltInRigDef (0);
}

bool MegaDelayProcessor::hasActiveRig() const
{
    if (activeRigIndex.load (std::memory_order_acquire) >= 0)
        return true;
    const juce::ScopedLock sl (rigLock);
    return hasCustomRigProfile;
}

void MegaDelayProcessor::clearActiveRig()
{
    activeRigIndex.store (-1, std::memory_order_release);
    const juce::ScopedLock sl (rigLock);
    hasCustomRigProfile = false;
    activeRigProfile = {};
}

void MegaDelayProcessor::setCustomRigProfile (const RigDefinition& profile)
{
    const juce::ScopedLock sl (rigLock);
    activeRigProfile = profile;
    hasCustomRigProfile = true;
    for (int m = 0; m < kNumRigMacros; ++m)
        if (auto* p = rawGlobal.rigMacros[static_cast<size_t> (m)])
            lastAppliedRigMacros[static_cast<size_t> (m)] = p->load (std::memory_order_relaxed);
}

bool MegaDelayProcessor::isPresetLockCoreEnabled() const noexcept
{
    return rawGlobal.presetLockCore != nullptr && rawGlobal.presetLockCore->load (std::memory_order_relaxed) > 0.5f;
}

void MegaDelayProcessor::setPresetLockCore (bool locked)
{
    setPresetBool (apvts, "presetLockCore", locked);
}

int MegaDelayProcessor::getRigQuickRoutingMode() const noexcept
{
    const int active = getActiveTapCount();
    bool anySerial = false;
    for (int t = 1; t < active; ++t)
        if (getTapSerialBlend (t) >= 0.5f)
            anySerial = true;
    if (anySerial)
        return 2; // Ser

    const int sMode = rawGlobal.stereoMode != nullptr ? juce::roundToInt (rawGlobal.stereoMode->load (std::memory_order_relaxed)) : 0;
    if (sMode == 1 || sMode == 2)
        return 1; // PingPong / CrissX
    return 0; // Par
}

void MegaDelayProcessor::setRigQuickRoutingMode (int mode)
{
    const int clamped = juce::jlimit (0, 2, mode);
    const int active = getActiveTapCount();
    if (clamped == 0)
    {
        setAllTapsSerialBlend (0.0f);
        const int curStereo = rawGlobal.stereoMode != nullptr ? juce::roundToInt (rawGlobal.stereoMode->load (std::memory_order_relaxed)) : 0;
        if (curStereo == 1 || curStereo == 2)
            setPresetInt (apvts, "stereoMode", 0); // Normal parallel
    }
    else if (clamped == 1)
    {
        setAllTapsSerialBlend (0.0f);
        const int rigIdx = activeRigIndex.load (std::memory_order_acquire);
        setPresetInt (apvts, "stereoMode", (rigIdx == 1) ? 2 : 1); // CrissX for Cross-BBD Chaos, PingPong otherwise
    }
    else
    {
        if (active >= 4)
            applyRoutingPattern (1); // 2xN dual-series pairs
        else
            setAllTapsSerialBlend (1.0f);
        const int curStereo = rawGlobal.stereoMode != nullptr ? juce::roundToInt (rawGlobal.stereoMode->load (std::memory_order_relaxed)) : 0;
        if (curStereo == 1 || curStereo == 2)
            setPresetInt (apvts, "stereoMode", 0);
    }
}

void MegaDelayProcessor::applySingleRigMacro (int macroIndex, float normVal)
{
    if (macroIndex < 0 || macroIndex >= kNumRigMacros)
        return;

    RigMacroDef macroCopy;
    {
        const juce::ScopedLock sl (rigLock);
        if (hasCustomRigProfile)
        {
            macroCopy = activeRigProfile.macros[static_cast<size_t> (macroIndex)];
        }
        else
        {
            const int idx = activeRigIndex.load (std::memory_order_acquire);
            if (idx < 0 || idx >= kNumPedalRigs)
                return;
            macroCopy = makeBuiltInRigDef (idx).macros[static_cast<size_t> (macroIndex)];
        }
    }

    const float u = juce::jlimit (0.0f, 1.0f, normVal);
    const int activeTaps = getActiveTapCount();

    for (const auto& tgt : macroCopy.targets)
    {
        const float expVal = juce::jlimit (0.1f, 8.0f, tgt.curveExp);
        const float shaped = (u <= 0.0f) ? 0.0f : ((u >= 1.0f) ? 1.0f : std::pow (u, expVal));
        const float plain = tgt.minVal + (tgt.maxVal - tgt.minVal) * shaped;

        if (tgt.paramId.startsWith ("tap*"))
        {
            const auto suffix = tgt.paramId.substring (4);
            if (suffix == "revGrad")
            {
                const int revCount = juce::roundToInt (juce::jlimit (0.0f, 1.0f, plain) * static_cast<float> (activeTaps));
                for (int t = 0; t < activeTaps; ++t)
                    setPresetBool (apvts, tapParamId (t, "reverse"), t >= (activeTaps - revCount));
            }
            else
            {
                for (int t = 0; t < activeTaps; ++t)
                {
                    const float sign = (tgt.alternateSign && (t % 2 == 1)) ? -1.0f : 1.0f;
                    setPresetFloat (apvts, tapParamId (t, suffix.toRawUTF8()), plain * sign);
                }
            }
        }
        else
        {
            setPresetFloat (apvts, tgt.paramId, plain);
        }
    }
}

void MegaDelayProcessor::applyRigMacros()
{
    for (int m = 0; m < kNumRigMacros; ++m)
    {
        const float val = rawGlobal.rigMacros[static_cast<size_t> (m)] != nullptr
                              ? rawGlobal.rigMacros[static_cast<size_t> (m)]->load (std::memory_order_relaxed)
                              : 0.5f;
        applySingleRigMacro (m, val);
        lastAppliedRigMacros[static_cast<size_t> (m)] = val;
    }
}

void MegaDelayProcessor::pollRigMacroAutomation()
{
    if (suppressRigMacroPoll || ! hasActiveRig())
        return;

    for (int m = 0; m < kNumRigMacros; ++m)
    {
        auto* raw = rawGlobal.rigMacros[static_cast<size_t> (m)];
        if (raw == nullptr)
            continue;
        const float cur = raw->load (std::memory_order_relaxed);
        if (std::abs (cur - lastAppliedRigMacros[static_cast<size_t> (m)]) > 0.0005f)
        {
            lastAppliedRigMacros[static_cast<size_t> (m)] = cur;
            applySingleRigMacro (m, cur);
        }
    }
}

void MegaDelayProcessor::loadPedalRig (int rigIndex)
{
    const int idx = juce::jlimit (0, kNumPedalRigs - 1, rigIndex);
    const auto def = makeBuiltInRigDef (idx);

    const bool lockCore = isPresetLockCoreEnabled();
    const float savedTimeMs = rawGlobal.timeMs != nullptr ? rawGlobal.timeMs->load (std::memory_order_relaxed) : def.defaultTimeMs;
    const bool savedSync    = rawGlobal.tempoSync != nullptr && rawGlobal.tempoSync->load (std::memory_order_relaxed) > 0.5f;
    const float savedMix    = rawGlobal.mix != nullptr ? rawGlobal.mix->load (std::memory_order_relaxed) : def.defaultMix;
    const bool savedKillDry = rawGlobal.killDry != nullptr && rawGlobal.killDry->load (std::memory_order_relaxed) > 0.5f;
    const int savedTaps     = getActiveTapCount();

    suppressRigMacroPoll = true;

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
        for (auto& ms : metaSnapshots)
            ms = {};
        lastAppliedAbMorph = 0.0f;
        lastAppliedMetaScan = 0.0f;
    }

    // Reset all APVTS parameters cleanly while preserving user-loaded hosted VST3/AU plugins
    for (auto* param : getParameters())
    {
        if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (param))
            ranged->setValueNotifyingHost (ranged->getDefaultValue());
    }

    setPresetInt   (apvts, "numTaps", def.numTaps);
    setPresetFloat (apvts, "timeMs", def.defaultTimeMs);
    setPresetFloat (apvts, "feedback", def.defaultFeedback);
    setPresetFloat (apvts, "mix", def.defaultMix);

    switch (idx)
    {
        case 0: // Dual MN3005 BBD (Walrus Meraki-inspired true stereo 8xMN3005 analog BBD)
            setPresetBool  (apvts, "fbAllTaps", false);
            setPresetBool  (apvts, "fbComp", true);
            setPresetInt   (apvts, "preampModel", 2); // DMM
            setPresetInt   (apvts, "dacModel", 2);    // BBD
            setPresetBool  (apvts, "companderOn", true);
            setPresetInt   (apvts, "stereoMode", 1);  // PingPong
            setPresetFloat (apvts, "stereoWidth", 1.35f);
            setPresetFloat (apvts, "stereoRatio", 0.985f);
            setPresetFloat (apvts, "stereoSpreadMs", 9.0f);
            setPresetInt   (apvts, "clockModWave", 1); // Morph
            setPresetFloat (apvts, "clockModShape", 0.20f);
            setPresetInt   (apvts, "tap0subdiv", 7); // 1/8.
            setPresetInt   (apvts, "tap1subdiv", 8); // 1/4
            setPresetFloat (apvts, "tap0pan", -0.78f);
            setPresetFloat (apvts, "tap1pan",  0.78f);
            for (int t = 0; t < kMaxTaps; ++t)
                setPresetFloat (apvts, tapParamId (t, "loCut"), 95.0f);
            break;

        case 1: // Cross-BBD Chaos (Flower Dahlia-inspired dual analog cross-mod BBD)
            setPresetBool  (apvts, "fbAllTaps", true);
            setPresetBool  (apvts, "fbComp", true);
            setPresetInt   (apvts, "preampModel", 2); // DMM
            setPresetFloat (apvts, "preampDrive", 0.34f);
            setPresetInt   (apvts, "dacModel", 2);    // BBD
            setPresetBool  (apvts, "companderOn", true);
            setPresetInt   (apvts, "stereoMode", 2);  // CrissX
            setPresetFloat (apvts, "stereoWidth", 1.45f);
            setPresetInt   (apvts, "clockModWave", 4); // CrossLFO
            setPresetFloat (apvts, "clockModStereoPhase", 180.0f);
            setPresetInt   (apvts, "tap0subdiv", 5);  // 1/8
            setPresetInt   (apvts, "tap1subdiv", 7);  // 1/8.
            setPresetInt   (apvts, "tap2subdiv", 8);  // 1/4
            setPresetInt   (apvts, "tap3subdiv", 10); // 1/4.
            setPresetFloat (apvts, "tap0pan", -0.82f);
            setPresetFloat (apvts, "tap1pan",  0.82f);
            setPresetFloat (apvts, "tap2pan", -0.52f);
            setPresetFloat (apvts, "tap3pan",  0.52f);
            for (int t = 0; t < kMaxTaps; ++t)
                setPresetFloat (apvts, tapParamId (t, "loCut"), 105.0f);
            break;

        case 2: // Dual Series Halo (Keeley Halo-inspired dual Memory Men in series)
            setPresetBool  (apvts, "fbAllTaps", true);
            setPresetBool  (apvts, "fbComp", true);
            setPresetInt   (apvts, "preampModel", 2); // DMM
            setPresetInt   (apvts, "dacModel", 2);    // BBD
            setPresetInt   (apvts, "eraMode", 1);     // Past
            setPresetBool  (apvts, "companderOn", true);
            setPresetInt   (apvts, "stereoMode", 0);  // Normal
            setPresetFloat (apvts, "stereoWidth", 1.38f);
            setPresetFloat (apvts, "stereoSpreadMs", 8.5f);
            setPresetInt   (apvts, "clockModWave", 1); // Morph
            setPresetFloat (apvts, "clockModShape", 0.10f);
            setPresetFloat (apvts, "clockModStereoPhase", 90.0f);
            setPresetInt   (apvts, "tap0subdiv", 7);  // 1/8.
            setPresetInt   (apvts, "tap1subdiv", 8);  // 1/4 (serial off tap 0)
            setPresetInt   (apvts, "tap2subdiv", 7);  // 1/8.
            setPresetInt   (apvts, "tap3subdiv", 8);  // 1/4 (serial off tap 2)
            setPresetFloat (apvts, "tap0pan", -0.60f);
            setPresetFloat (apvts, "tap1pan",  0.60f);
            setPresetFloat (apvts, "tap2pan",  0.34f);
            setPresetFloat (apvts, "tap3pan", -0.34f);
            for (int t = 0; t < kMaxTaps; ++t)
            {
                setPresetFloat (apvts, tapParamId (t, "loCut"), 120.0f);
                setPresetFloat (apvts, tapParamId (t, "serial"), (t % 2 == 1) ? 1.0f : 0.0f);
            }
            break;

        case 3: // Dark Oil Can (OBNE Black Fountain-inspired dark pulsing oil-can delay)
            setPresetBool  (apvts, "fbAllTaps", true);
            setPresetBool  (apvts, "fbComp", true);
            setPresetInt   (apvts, "preampModel", 3); // Tube
            setPresetInt   (apvts, "dacModel", 9);    // OilCan
            setPresetInt   (apvts, "eraMode", 1);     // Past
            setPresetInt   (apvts, "stereoMode", 0);
            setPresetFloat (apvts, "stereoWidth", 1.12f);
            setPresetInt   (apvts, "clockModWave", 5); // OilCan flywheel + tremolo
            setPresetFloat (apvts, "clockModStereoPhase", 45.0f);
            setPresetInt   (apvts, "tap0subdiv", 5);  // 1/8
            setPresetInt   (apvts, "tap1subdiv", 8);  // 1/4
            setPresetInt   (apvts, "tap2subdiv", 10); // 1/4.
            setPresetFloat (apvts, "tap0pan", -0.26f);
            setPresetFloat (apvts, "tap1pan",  0.26f);
            setPresetFloat (apvts, "tap2pan",  0.0f);
            for (int t = 0; t < kMaxTaps; ++t)
                setPresetFloat (apvts, tapParamId (t, "loCut"), 140.0f);
            break;

        case 4: // Multi-Tap Hazarai (EHX Stereo Memory Man w/ Hazarai-inspired)
        default:
            setPresetInt   (apvts, "spacingMode", 1); // Golden
            setPresetBool  (apvts, "fbAllTaps", true);
            setPresetBool  (apvts, "fbComp", true);
            setPresetInt   (apvts, "preampModel", 0); // Clean
            setPresetFloat (apvts, "preampDrive", 0.08f);
            setPresetInt   (apvts, "dacModel", 6);    // 18-Bit
            setPresetInt   (apvts, "stereoMode", 5);  // Dim-W
            setPresetFloat (apvts, "stereoWidth", 1.48f);
            setPresetInt   (apvts, "clockModWave", 1); // Morph
            setPresetFloat (apvts, "clockModRate", 0.65f);
            setPresetFloat (apvts, "clockModStereoPhase", 135.0f);
            for (int t = 0; t < kMaxTaps; ++t)
            {
                const float spread = juce::jmax (0.24f, 0.84f - 0.10f * static_cast<float> (t / 2));
                setPresetFloat (apvts, tapParamId (t, "pan"), (t % 2 == 0) ? -spread : spread);
                setPresetFloat (apvts, tapParamId (t, "loCut"), 85.0f);
            }
            break;
    }

    if (lockCore)
    {
        setPresetBool  (apvts, "presetLockCore", true);
        setPresetFloat (apvts, "timeMs", savedTimeMs);
        setPresetBool  (apvts, "tempoSync", savedSync);
        setPresetFloat (apvts, "mix", savedMix);
        setPresetBool  (apvts, "killDry", savedKillDry);
        setPresetInt   (apvts, "numTaps", savedTaps);
    }

    activeRigIndex.store (idx, std::memory_order_release);
    {
        const juce::ScopedLock sl (rigLock);
        hasCustomRigProfile = false;
        activeRigProfile = def;
    }

    for (int m = 0; m < kNumRigMacros; ++m)
    {
        const float defNorm = def.macros[static_cast<size_t> (m)].defaultNorm;
        setPresetFloat (apvts, "rigMacro" + juce::String (m), defNorm);
        lastAppliedRigMacros[static_cast<size_t> (m)] = defNorm;
    }

    applyRigMacros();
    suppressRigMacroPoll = false;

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
    preVstTapBuf.setSize (2, allocatedBlockSize, false, true, false);
    cleanWetAccum.setSize (2, allocatedBlockSize, false, true, false);
    cleanLastTapBuf.setSize (2, allocatedBlockSize, false, true, false);
    wetAccum.setSize (2, allocatedBlockSize, false, true, false);
    lastTapBuf.setSize (2, allocatedBlockSize, false, true, false);
    feedbackBuf.setSize (2, allocatedBlockSize, false, true, false);
    serialPrevBuf.setSize (2, allocatedBlockSize, false, true, false);
    outScratchBuf.setSize (2, allocatedBlockSize, false, true, false);

    dryBuf.clear();
    tapBuf.clear();
    preVstTapBuf.clear();
    cleanWetAccum.clear();
    cleanLastTapBuf.clear();
    wetAccum.clear();
    lastTapBuf.clear();
    feedbackBuf.clear();
    serialPrevBuf.clear();
    outScratchBuf.clear();
    psModLfoPhase = 0.0;
    psModEnvState = 0.0f;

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
        preVstTapBuf.clear();
        cleanWetAccum.clear();
        cleanLastTapBuf.clear();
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
    const float baseDensity   = rawGlobal.echoDensity != nullptr ? rawGlobal.echoDensity->load (std::memory_order_relaxed) : 0.0f;

    // Zone B expansion parameters (#1, #2, #3, #11, #26)
    const bool tempoSync      = rawGlobal.tempoSync != nullptr && rawGlobal.tempoSync->load (std::memory_order_relaxed) > 0.5f;
    const int accentCurve     = rawGlobal.accentCurve != nullptr ? juce::roundToInt (rawGlobal.accentCurve->load (std::memory_order_relaxed)) : 0;
    const float accentDepth   = rawGlobal.accentDepth != nullptr ? rawGlobal.accentDepth->load (std::memory_order_relaxed) : 0.5f;
    const float delaySlewMs   = rawGlobal.delaySlewMs != nullptr ? rawGlobal.delaySlewMs->load (std::memory_order_relaxed) : 50.0f;
    const float rubberSlewMs  = rawGlobal.rubberSlewMs != nullptr ? rawGlobal.rubberSlewMs->load (std::memory_order_relaxed) : 140.0f;
    const float mashAmt       = rawGlobal.mashAmount != nullptr ? juce::jlimit (0.0f, 1.0f, rawGlobal.mashAmount->load (std::memory_order_relaxed)) : 0.0f;

    const int scaleMode       = rawGlobal.scaleMode != nullptr ? juce::roundToInt (rawGlobal.scaleMode->load (std::memory_order_relaxed)) : 0;
    const int scaleRoot       = rawGlobal.scaleRoot != nullptr ? juce::roundToInt (rawGlobal.scaleRoot->load (std::memory_order_relaxed)) : 0;
    const float octSubMix     = rawGlobal.octSubMix != nullptr ? rawGlobal.octSubMix->load (std::memory_order_relaxed) : 0.0f;
    const float octUp1Mix     = rawGlobal.octUp1Mix != nullptr ? rawGlobal.octUp1Mix->load (std::memory_order_relaxed) : 0.0f;
    const float octUp2Mix     = rawGlobal.octUp2Mix != nullptr ? rawGlobal.octUp2Mix->load (std::memory_order_relaxed) : 0.0f;

    const float fbEqFreq      = rawGlobal.fbEqFreq != nullptr ? rawGlobal.fbEqFreq->load (std::memory_order_relaxed) : 1000.0f;
    const float fbEqQ         = rawGlobal.fbEqQ != nullptr ? rawGlobal.fbEqQ->load (std::memory_order_relaxed) : 1.0f;
    const float fbEqGainDb    = rawGlobal.fbEqGainDb != nullptr ? rawGlobal.fbEqGainDb->load (std::memory_order_relaxed) : 0.0f;
    const float tiltEqDb      = rawGlobal.tiltEqDb != nullptr ? rawGlobal.tiltEqDb->load (std::memory_order_relaxed) : 0.0f;
    const float sweepRateHz   = rawGlobal.sweepRateHz != nullptr ? rawGlobal.sweepRateHz->load (std::memory_order_relaxed) : 0.8f;
    const float baseSweepD    = rawGlobal.sweepDepth != nullptr ? rawGlobal.sweepDepth->load (std::memory_order_relaxed) : 0.0f;
    const float autopanRateHz = rawGlobal.autopanRateHz != nullptr ? rawGlobal.autopanRateHz->load (std::memory_order_relaxed) : 0.6f;
    const float autopanDepth  = rawGlobal.autopanDepth != nullptr ? rawGlobal.autopanDepth->load (std::memory_order_relaxed) : 0.0f;
    const float diffSize      = rawGlobal.diffSize != nullptr ? rawGlobal.diffSize->load (std::memory_order_relaxed) : 1.0f;
    const float diffModRate   = rawGlobal.diffModRate != nullptr ? rawGlobal.diffModRate->load (std::memory_order_relaxed) : 0.51f;
    const float diffModDepth  = rawGlobal.diffModDepth != nullptr ? rawGlobal.diffModDepth->load (std::memory_order_relaxed) : 0.25f;
    const float slurmAmt      = rawGlobal.slurmAmt != nullptr ? rawGlobal.slurmAmt->load (std::memory_order_relaxed) : 0.0f;
    const float recPanAmt     = rawGlobal.recPanAmt != nullptr ? rawGlobal.recPanAmt->load (std::memory_order_relaxed) : 0.0f;
    const float stereoRatio   = rawGlobal.stereoRatio != nullptr ? rawGlobal.stereoRatio->load (std::memory_order_relaxed) : 1.0f;
    const float stereoSpread  = rawGlobal.stereoSpreadMs != nullptr ? rawGlobal.stereoSpreadMs->load (std::memory_order_relaxed) : 0.0f;
    const int wetPhaseMode    = rawGlobal.wetPhaseMode != nullptr ? juce::roundToInt (rawGlobal.wetPhaseMode->load (std::memory_order_relaxed)) : 0;

    const int psModMode       = rawGlobal.psModMode != nullptr ? juce::roundToInt (rawGlobal.psModMode->load (std::memory_order_relaxed)) : 0;
    const float psModRateHz   = rawGlobal.psModRateHz != nullptr ? rawGlobal.psModRateHz->load (std::memory_order_relaxed) : 0.4f;
    const float psModDepth    = rawGlobal.psModDepth != nullptr ? rawGlobal.psModDepth->load (std::memory_order_relaxed) : 0.0f;
    const bool directLoopTopo = rawGlobal.loopTopology != nullptr && juce::roundToInt (rawGlobal.loopTopology->load (std::memory_order_relaxed)) == 1;
    const float shThreshold   = rawGlobal.shThreshold != nullptr ? rawGlobal.shThreshold->load (std::memory_order_relaxed) : 0.15f;
    const bool looperPostFx   = rawGlobal.looperPostFx != nullptr && rawGlobal.looperPostFx->load (std::memory_order_relaxed) > 0.5f;
    const float tapeAge       = rawGlobal.tapeAge != nullptr ? rawGlobal.tapeAge->load (std::memory_order_relaxed) : 0.0f;
    const float driveNoise    = rawGlobal.driveNoise != nullptr ? rawGlobal.driveNoise->load (std::memory_order_relaxed) : 0.0f;
    const bool companderOn    = rawGlobal.companderOn != nullptr && rawGlobal.companderOn->load (std::memory_order_relaxed) > 0.5f;

    const int envTarget       = rawGlobal.envFollowTarget != nullptr ? juce::roundToInt (rawGlobal.envFollowTarget->load (std::memory_order_relaxed)) : 0;
    const float envDepth      = rawGlobal.envFollowDepth != nullptr ? rawGlobal.envFollowDepth->load (std::memory_order_relaxed) : 0.0f;
    const float fbPolarity    = rawGlobal.fbPolarity != nullptr ? rawGlobal.fbPolarity->load (std::memory_order_relaxed) : 1.0f;
    const float crossFb       = rawGlobal.crossFeedback != nullptr ? rawGlobal.crossFeedback->load (std::memory_order_relaxed) : 0.0f;
    const int leftDivIdx      = rawGlobal.leftClockDiv != nullptr ? juce::jlimit (0, kNumLrClockDivs - 1, juce::roundToInt (rawGlobal.leftClockDiv->load (std::memory_order_relaxed))) : 3;
    const int rightDivIdx     = rawGlobal.rightClockDiv != nullptr ? juce::jlimit (0, kNumLrClockDivs - 1, juce::roundToInt (rawGlobal.rightClockDiv->load (std::memory_order_relaxed))) : 3;
    const float leftClkRate   = kLrClockDivTable[static_cast<size_t> (leftDivIdx)].multiplier;
    const float rightClkRate  = kLrClockDivTable[static_cast<size_t> (rightDivIdx)].multiplier;
    const bool fadeTimeMode   = rawGlobal.timeChangeMode != nullptr && juce::roundToInt (rawGlobal.timeChangeMode->load (std::memory_order_relaxed)) == 1;

    // DAW BPM Transport Sync with clean fallback to timeMs when host does not report BPM
    double effectiveBpm = 120.0;
    bool useHostSync = false;
    if (activePlayHead != nullptr)
    {
        if (const auto pos = activePlayHead->getPosition())
        {
            if (const auto bpmOpt = pos->getBpm())
            {
                if (std::isfinite (*bpmOpt) && *bpmOpt >= 20.0 && *bpmOpt <= 400.0)
                {
                    effectiveBpm = *bpmOpt;
                    lastHostBpm.store (effectiveBpm, std::memory_order_relaxed);
                    hostBpmValid.store (true, std::memory_order_relaxed);
                    useHostSync = tempoSync;
                }
                else
                {
                    hostBpmValid.store (false, std::memory_order_relaxed);
                }
            }
            else
            {
                hostBpmValid.store (false, std::memory_order_relaxed);
            }
        }
        else
        {
            hostBpmValid.store (false, std::memory_order_relaxed);
        }
    }
    else
    {
        hostBpmValid.store (false, std::memory_order_relaxed);
    }

    const bool rubHeld   = momentaryRubber.load (std::memory_order_relaxed);
    const bool brakeHeld = momentaryBrake.load (std::memory_order_relaxed);
    const bool warpHeld  = momentaryWarp.load (std::memory_order_relaxed);
    const bool fsrHeld   = momentaryFsrDrop.load (std::memory_order_relaxed);

    // Zone C Wave 1 (#6, #7, #8) POD configs
    Layer1Clock::ClockModConfig clockModCfg;
    clockModCfg.waveMode   = rawGlobal.clockModWave != nullptr ? juce::roundToInt (rawGlobal.clockModWave->load (std::memory_order_relaxed)) : 0;
    clockModCfg.rateHz     = rawGlobal.clockModRate != nullptr ? rawGlobal.clockModRate->load (std::memory_order_relaxed) : 1.1f;
    clockModCfg.depth      = rawGlobal.clockModDepth != nullptr ? rawGlobal.clockModDepth->load (std::memory_order_relaxed) : 0.0f;
    clockModCfg.shape      = rawGlobal.clockModShape != nullptr ? rawGlobal.clockModShape->load (std::memory_order_relaxed) : 0.0f;
    clockModCfg.randRatio  = rawGlobal.clockModRand != nullptr ? rawGlobal.clockModRand->load (std::memory_order_relaxed) : 0.0f;
    clockModCfg.glideMs    = rawGlobal.clockModGlide != nullptr ? rawGlobal.clockModGlide->load (std::memory_order_relaxed) : 40.0f;
    clockModCfg.overModIdx = rawGlobal.overModScale != nullptr ? juce::roundToInt (rawGlobal.overModScale->load (std::memory_order_relaxed)) : 0;
    clockModCfg.vcoFactor      = rawGlobal.vcoFactor != nullptr ? rawGlobal.vcoFactor->load (std::memory_order_relaxed) : 1.0f;
    clockModCfg.selfFmAmt      = rawGlobal.selfFmAmt != nullptr ? rawGlobal.selfFmAmt->load (std::memory_order_relaxed) : 0.0f;
    clockModCfg.stereoPhaseDeg = rawGlobal.clockModStereoPhase != nullptr ? rawGlobal.clockModStereoPhase->load (std::memory_order_relaxed) : 0.0f;

    Layer1Clock::DegradeConfig degradeCfg;
    degradeCfg.envWarpAmt     = rawGlobal.envWarpAmt != nullptr ? rawGlobal.envWarpAmt->load (std::memory_order_relaxed) : 0.0f;
    degradeCfg.envWarpThresh  = rawGlobal.envWarpThresh != nullptr ? rawGlobal.envWarpThresh->load (std::memory_order_relaxed) : 0.25f;
    degradeCfg.envWarpRunaway = rawGlobal.envWarpRunaway != nullptr && rawGlobal.envWarpRunaway->load (std::memory_order_relaxed) > 0.5f;
    degradeCfg.degradeAmt     = rawGlobal.degradeAmt != nullptr ? rawGlobal.degradeAmt->load (std::memory_order_relaxed) : 0.0f;
    degradeCfg.bitCrushBits   = rawGlobal.bitCrushBits != nullptr ? rawGlobal.bitCrushBits->load (std::memory_order_relaxed) : 24.0f;
    degradeCfg.vhsScrape      = rawGlobal.vhsScrape != nullptr ? rawGlobal.vhsScrape->load (std::memory_order_relaxed) : 0.0f;
    degradeCfg.burnTape       = rawGlobal.burnTape != nullptr ? rawGlobal.burnTape->load (std::memory_order_relaxed) : 0.0f;
    degradeCfg.revTremAmt     = rawGlobal.revTremAmt != nullptr ? rawGlobal.revTremAmt->load (std::memory_order_relaxed) : 0.0f;
    degradeCfg.spliceClick    = rawGlobal.spliceClick != nullptr ? rawGlobal.spliceClick->load (std::memory_order_relaxed) : 0.0f;
    degradeCfg.fsrClockDrop   = fsrHeld;

    Layer4Safety::SpectralFxConfig spectralCfg;
    spectralCfg.freqShiftHz   = rawGlobal.freqShiftHz != nullptr ? rawGlobal.freqShiftHz->load (std::memory_order_relaxed) : 0.0f;
    spectralCfg.freqShiftMode = rawGlobal.freqShiftMode != nullptr ? juce::roundToInt (rawGlobal.freqShiftMode->load (std::memory_order_relaxed)) : 0;
    spectralCfg.freqShiftMix  = rawGlobal.freqShiftMix != nullptr ? rawGlobal.freqShiftMix->load (std::memory_order_relaxed) : 1.0f;
    spectralCfg.ghostAmt      = rawGlobal.ghostAmt != nullptr ? rawGlobal.ghostAmt->load (std::memory_order_relaxed) : 0.0f;
    spectralCfg.ghostDetuneHz = rawGlobal.ghostDetuneHz != nullptr ? rawGlobal.ghostDetuneHz->load (std::memory_order_relaxed) : 6.5f;
    spectralCfg.modMode       = rawGlobal.spectralModMode != nullptr ? juce::roundToInt (rawGlobal.spectralModMode->load (std::memory_order_relaxed)) : 0;
    spectralCfg.modRateHz     = rawGlobal.spectralModRate != nullptr ? rawGlobal.spectralModRate->load (std::memory_order_relaxed) : 0.35f;
    spectralCfg.modDepth      = rawGlobal.spectralModDepth != nullptr ? rawGlobal.spectralModDepth->load (std::memory_order_relaxed) : 0.0f;
    spectralCfg.modFeedback   = rawGlobal.spectralModFb != nullptr ? rawGlobal.spectralModFb->load (std::memory_order_relaxed) : 0.45f;
    spectralCfg.magicAmt      = rawGlobal.magicAmt != nullptr ? rawGlobal.magicAmt->load (std::memory_order_relaxed) : 0.0f;

    const float runawayBoost = (degradeCfg.envWarpRunaway && degradeCfg.envWarpAmt > 0.01f) ? (0.18f * degradeCfg.envWarpAmt) : 0.0f;
    const float mashFb   = juce::jlimit (0.0f, 1.18f, baseFeedback + 0.35f * mashAmt + runawayBoost);
    const float feedbackAmt = warpHeld ? juce::jmax (mashFb, 1.12f) : mashFb;
    const float echoDensity = juce::jlimit (0.0f, 1.0f, juce::jmax (baseDensity + 0.30f * mashAmt, spectralCfg.ghostAmt * 0.55f));
    const float sweepDepth  = juce::jlimit (0.0f, 1.0f, baseSweepD + 0.25f * mashAmt);

    const double sr = clock.getSampleRate();
    const int activeTaps = getActiveTapCount();
    routing.setDelaySlewMs (delaySlewMs);

    float* dryL = dryBuf.getWritePointer (0);
    float* dryR = dryBuf.getWritePointer (1);

    // Audio-Strummed Tap Pattern Capture (zero-allocation transient onset detector)
    if (strumArmed.load (std::memory_order_acquire) && ! isBypassed && sr > 0.0)
    {
        const int64_t refractory = juce::jmax<int64_t> (64, static_cast<int64_t> (std::round (0.042 * sr)));
        const int64_t silenceEnd = static_cast<int64_t> (std::round (1.20 * sr));
        const int64_t maxWindow  = static_cast<int64_t> (std::round (5.00 * sr));
        const float slowDecay = static_cast<float> (std::exp (-1.0 / (0.030 * sr)));
        const int maxHits = juce::jmin (kMaxTaps + 1, activeTaps + 1);

        int count = strumCount.load (std::memory_order_relaxed);
        for (int s = 0; s < n; ++s)
        {
            const float pk = juce::jmax (std::abs (dryL[s]), std::abs (dryR[s]));
            if (count < maxHits && (strumSampleCounter - strumLastHitSample) >= refractory
                && pk > strumSlowEnv * 2.8f + 0.045f)
            {
                const float ms = static_cast<float> ((static_cast<double> (strumSampleCounter) / sr) * 1000.0);
                strumHitTimeMs[static_cast<size_t> (count)] = ms;
                strumHitVel[static_cast<size_t> (count)] = juce::jlimit (0.15f, 1.0f, pk);
                strumLastHitSample = strumSampleCounter;
                ++count;
                strumCount.store (count, std::memory_order_release);
                if (count >= maxHits)
                {
                    strumArmed.store (false, std::memory_order_release);
                    strumReadyToCommit.store (true, std::memory_order_release);
                    break;
                }
            }
            strumSlowEnv = slowDecay * strumSlowEnv + (1.0f - slowDecay) * pk;
            ++strumSampleCounter;

            if (count >= 2 && ((strumSampleCounter - strumLastHitSample) >= silenceEnd || strumSampleCounter >= maxWindow))
            {
                strumArmed.store (false, std::memory_order_release);
                strumReadyToCommit.store (true, std::memory_order_release);
                break;
            }
        }
    }

    // Update hybrid P/S blend modulator (LFO or input transient envelope)
    float psModOffset = 0.0f;
    if (psModMode > 0 && psModDepth > 0.001f && sr > 0.0)
    {
        if (psModMode == 1) // LFO
        {
            psModLfoPhase += juce::MathConstants<double>::twoPi * juce::jlimit (0.05, 6.0, static_cast<double> (psModRateHz)) * static_cast<double> (n) / sr;
            psModLfoPhase = std::fmod (psModLfoPhase, juce::MathConstants<double>::twoPi);
            psModOffset = psModDepth * static_cast<float> (std::sin (psModLfoPhase));
        }
        else // Envelope follower on dry input
        {
            float pk = 0.0f;
            for (int s = 0; s < n; ++s)
                pk = juce::jmax (pk, std::abs (dryL[s]), std::abs (dryR[s]));
            const float att = static_cast<float> (std::exp (-static_cast<double> (n) / (0.008 * sr)));
            const float rel = static_cast<float> (std::exp (-static_cast<double> (n) / (0.140 * sr)));
            psModEnvState = (pk > psModEnvState) ? (att * psModEnvState + (1.0f - att) * pk) : (rel * psModEnvState + (1.0f - rel) * pk);
            psModOffset = juce::jlimit (0.0f, 1.0f, psModEnvState * 1.8f) * psModDepth;
        }
    }

    const float effBaseMs = useHostSync ? static_cast<float> (60000.0 / effectiveBpm) : masterTimeMs;
    float freezeLoopSamples = static_cast<float> (effBaseMs * 0.001 * sr);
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
            const int clkIdx = rp.clkRate != nullptr ? juce::jlimit (0, kNumTapClockRates - 1, juce::roundToInt (rp.clkRate->load (std::memory_order_relaxed))) : 3;
            const float tapClk = kTapClockRateTable[static_cast<size_t> (clkIdx)].multiplier;
            const float s = routing.computeTapDelaySamples (
                sr, masterTimeMs, useHostSync, effectiveBpm, subdivMult, 0, false,
                clock.getMaxDelaySamples(), spacingMode, i, activeTaps, dragAmt, false, 1.0f,
                grooveSwing, grooveFeel, tapSpread, tapSkew, tapRandom, tapClk);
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

    // Smooth input send for click-free Trails soft-bypass + Layer 1 Preamp/DAC/Freeze/Wear/ClockMod/Degrade
    degradeCfg.loopPeriodSamples = juce::jmax (256.0f, static_cast<float> (effBaseMs * 0.001 * sr));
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
                          stereoMode, freezeMode, loopHalfSpeed, loopReverse, eraMode,
                          tapeAge, driveNoise, companderOn, shThreshold, rubberSlewMs, mashAmt, looperPostFx,
                          clockModCfg, degradeCfg);
    }
    else
    {
        const float sendGain = inputSendSmoother.getCurrentValue();
        inputSendSmoother.skip (n);
        clock.beginBlock (dryL, dryR, n, sendGain, preampModel, preampDrive, inputSwell,
                          dacModel, clockMult, freezeEnabled, rubHeld, brakeHeld, freezeLoopSamples,
                          stereoMode, freezeMode, loopHalfSpeed, loopReverse, eraMode,
                          tapeAge, driveNoise, companderOn, shThreshold, rubberSlewMs, mashAmt, looperPostFx,
                          clockModCfg, degradeCfg);
    }

    juce::AudioBuffer<float> tapView (tapBuf.getArrayOfWritePointers(), 2, n);
    juce::AudioBuffer<float> preVstView (preVstTapBuf.getArrayOfWritePointers(), 2, n);
    juce::AudioBuffer<float> cleanWetView (cleanWetAccum.getArrayOfWritePointers(), 2, n);
    juce::AudioBuffer<float> cleanLastView (cleanLastTapBuf.getArrayOfWritePointers(), 2, n);
    juce::AudioBuffer<float> serialView (serialPrevBuf.getArrayOfWritePointers(), 2, n);
    juce::AudioBuffer<float> wetView (wetAccum.getArrayOfWritePointers(), 2, n);
    juce::AudioBuffer<float> lastView (lastTapBuf.getArrayOfWritePointers(), 2, n);
    juce::AudioBuffer<float> fbView (feedbackBuf.getArrayOfWritePointers(), 2, n);
    juce::AudioBuffer<float> dryView (dryBuf.getArrayOfWritePointers(), 2, n);
    juce::AudioBuffer<float> outView (outScratchBuf.getArrayOfWritePointers(), 2, n);

    wetView.clear();
    lastView.clear();
    if (directLoopTopo || envTarget == 3)
    {
        cleanWetView.clear();
        cleanLastView.clear();
    }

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
    const float halfSpreadSamp = static_cast<float> (0.5 * static_cast<double> (stereoSpread) * 0.001 * sr);

    // Pre-pass: compute raw tap delays and active hosted plugin latencies so uncompensated latency
    // is reported to the host and aligned across dry and wet paths.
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
        const int clkIdx = rp.clkRate != nullptr ? juce::jlimit (0, kNumTapClockRates - 1, juce::roundToInt (rp.clkRate->load (std::memory_order_relaxed))) : 3;
        const float tapClk = kTapClockRateTable[static_cast<size_t> (clkIdx)].multiplier;
        const bool hostBypass = rp.bypass->load (std::memory_order_relaxed) > 0.5f;
        auto& tap = taps[static_cast<size_t> (i)];
        const bool pluginActive = tap.getSlot().hasInstance() && ! hostBypass;

        rawTapDelays[static_cast<size_t> (i)] = routing.computeTapDelaySamples (
            sr, masterTimeMs, useHostSync, effectiveBpm, subdivMult,
            0, false, maxDelaySamp,
            spacingMode, i, activeTaps, dragAmt, delayOff, perfScale,
            grooveSwing, grooveFeel, tapSpread, tapSkew, tapRandom, tapClk);

        const float baseSb = (i == 0 || rp.serial == nullptr) ? 0.0f : rp.serial->load (std::memory_order_relaxed);
        tapSerialBlends[static_cast<size_t> (i)] = (i == 0) ? 0.0f : juce::jlimit (0.0f, 1.0f, baseSb + psModOffset);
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
        const int chromSemi   = kPitchSemitoneTable[static_cast<size_t> (pitchIdx)];
        const int scaleDeg    = rp.scaleDeg != nullptr ? juce::jlimit (-7, 7, juce::roundToInt (rp.scaleDeg->load (std::memory_order_relaxed))) : 0;
        const int pitchSemi   = (scaleMode > 0)
                                    ? ((scaleDeg != 0)
                                           ? juce::jlimit (-24, 24, chromSemi + Layer3TapStrip::computeScaleDegreeSemitones (scaleMode, scaleRoot, scaleDeg))
                                           : Layer3TapStrip::quantizeSemitoneToScale (chromSemi, scaleMode, scaleRoot))
                                    : chromSemi;
        const float detuneCt  = rp.detune != nullptr ? rp.detune->load (std::memory_order_relaxed) : 0.0f;
        const bool transRev   = rp.transRev != nullptr && rp.transRev->load (std::memory_order_relaxed) > 0.5f;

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
        else if (xoverMode == 1)
            effXoverBand = (i < juce::jmax (1, activeTaps / 2)) ? 1 : 2;
        else if (xoverMode == 2)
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
        else if (stereoMode == 1 || stereoMode == 2)
            effChanMode = (i % 2 == 1) ? 1 : 0;
        else if (stereoMode == 3)
            effChanMode = (i % 2 == 0) ? 2 : 3;
        else if (stereoMode == 4)
            effChanMode = (i % 2 == 0) ? 4 : 5;

        const float taperG = Layer2Routing::computeTaperGain (taperAmt, i, activeTaps);
        const float accentG = Layer2Routing::computeAccentGain (accentCurve, accentDepth, i, activeTaps);
        const float taperedGain = juce::jlimit (0.0f, 2.0f, rawGain * taperG * accentG);

        auto& tap = taps[static_cast<size_t> (i)];
        const float baseDelay = rawTapDelays[static_cast<size_t> (i)];
        float targetDelayL = baseDelay;
        float targetDelayR = baseDelay;
        if (! delayOff)
        {
            targetDelayL = juce::jlimit (0.0f, maxDelaySamp, (baseDelay / leftClkRate) - halfSpreadSamp);
            targetDelayR = juce::jlimit (0.0f, maxDelaySamp, ((baseDelay * stereoRatio) / rightClkRate) + halfSpreadSamp);
        }

        const float serialBlend = tapSerialBlends[static_cast<size_t> (i)];
        const float pdcClockOffset = static_cast<float> (hostPdcSamples - chainTotalLat[static_cast<size_t> (i)]);
        routing.setTapSerialBlend (i, serialBlend);
        routing.fillTapInputStereo (i, clock, targetDelayL, targetDelayR, serialView, tapView, n, pdcClockOffset, fadeTimeMode);

        tap.processBlock (tapView, scratchMidi, activePlayHead, hostBypass,
                          loCutHz, hiCutHz, phaseFlip, pan, taperedGain, muted, autoSleep,
                          revPlay, pitchSemi, fltMode, fltRes, dispAmt, atkAmt,
                          effXoverBand, xoverFreqHz, effChanMode,
                          detuneCt, transRev, envTarget, envDepth, (i % 2 == 0) ? -1.0f : 1.0f,
                          directLoopTopo ? &preVstView : nullptr);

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

            if (directLoopTopo || envTarget == 3)
            {
                const auto& fbSrc = directLoopTopo ? preVstView : tapView;
                const float envFbW = (envTarget == 3)
                                         ? juce::jlimit (0.1f, 2.0f, 1.0f + envDepth * (tap.getEnvelopeLevel() - 0.30f) * 1.8f)
                                         : 1.0f;
                cleanWetView.addFrom (0, 0, fbSrc, 0, 0, n, envFbW);
                cleanWetView.addFrom (1, 0, fbSrc, 1, 0, n, envFbW);
                cleanLastView.copyFrom (0, 0, fbSrc, 0, 0, n);
                cleanLastView.copyFrom (1, 0, fbSrc, 1, 0, n);
                if (std::abs (envFbW - 1.0f) > 1.0e-4f)
                    cleanLastView.applyGain (0, n, envFbW);
            }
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

    safety.processWetToneAndOctaves (wetView, n, fbEqFreq, fbEqQ, fbEqGainDb, tiltEqDb,
                                     sweepRateHz, sweepDepth, octSubMix, octUp1Mix, octUp2Mix, slurmAmt);
    safety.processEchoVerbDiffusion (wetView, n, echoDensity, diffSize, diffModRate, diffModDepth);

    const float allTapsNorm = 1.0f / juce::jmax (1.0f, sumAudibleTapGain);
    const bool separateFbBuf = directLoopTopo || envTarget == 3;
    if (fbAllTaps)
    {
        // Grab feedback before wet Shift-Once SSB shift so Shift-Once does not compound across repeats
        const auto& src = separateFbBuf ? cleanWetView : wetView;
        fbView.copyFrom (0, 0, src, 0, 0, n);
        fbView.copyFrom (1, 0, src, 1, 0, n);
        fbView.applyGain (0, n, allTapsNorm);
        if (separateFbBuf)
            safety.processFeedbackTone (fbView, n, fbEqFreq, fbEqQ, fbEqGainDb, tiltEqDb, sweepRateHz, sweepDepth);
    }
    else
    {
        const auto& src = separateFbBuf ? cleanLastView : lastView;
        fbView.copyFrom (0, 0, src, 0, 0, n);
        fbView.copyFrom (1, 0, src, 1, 0, n);
        safety.processFeedbackTone (fbView, n, fbEqFreq, fbEqQ, fbEqGainDb, tiltEqDb, sweepRateHz, sweepDepth);

        const float maxOct = juce::jmax (octSubMix, octUp1Mix, octUp2Mix);
        if (! directLoopTopo && (echoDensity > 0.001f || maxOct > 0.001f))
        {
            const float fdnFeed = juce::jlimit (0.0f, 0.72f, 0.62f * echoDensity + 0.35f * maxOct) * allTapsNorm;
            fbView.addFrom (0, 0, wetView, 0, 0, n, fdnFeed);
            fbView.addFrom (1, 0, wetView, 1, 0, n, fdnFeed);
        }
    }
    // Apply Continuous spiral frequency shifting inside the feedback loop (#8)
    safety.processFeedbackSpectralFx (fbView, n, spectralCfg);
    safety.processFeedbackReturn (fbView, n, feedbackAmt, fbComp, stereoMode, fbPolarity, crossFb, recPanAmt);
    clock.pushFeedback (fbView.getReadPointer (0), fbView.getReadPointer (1), n, freezeEnabled && ! looperPostFx);

    // Apply Shift-Once SSB shift, Ghost detuned diffusion, Barberpole phaser, Dynamic/TZ/VrtBBD flanger & Magic to wet bus (#8)
    safety.processSpectralFx (wetView, n, spectralCfg);

    if (looperPostFx)
    {
        clock.processPostFxLooper (wetView, dryView.getReadPointer (0), dryView.getReadPointer (1),
                                   n, freezeEnabled, freezeMode, loopHalfSpeed, loopReverse,
                                   freezeLoopSamples, shThreshold);
    }

    safety.processMasterOutput (outView, dryView, wetView, n, mixAmt, killDry, duckAmt,
                                stereoMode, stereoWidth, wetPhaseMode, autopanRateHz, autopanDepth, companderOn);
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
    const int envTarget = rawGlobal.envFollowTarget != nullptr ? juce::roundToInt (rawGlobal.envFollowTarget->load (std::memory_order_relaxed)) : 0;
    const float envDepth = rawGlobal.envFollowDepth != nullptr ? rawGlobal.envFollowDepth->load (std::memory_order_relaxed) : 0.0f;

    if (envTarget == 4 && std::abs (envDepth) > 0.005f)
    {
        lastAppliedVstMacro = val;
        const int active = getActiveTapCount();
        for (int i = 0; i < active; ++i)
        {
            const float ramp = (active > 1)
                                   ? (0.35f + 0.65f * (static_cast<float> (i) / static_cast<float> (active - 1)))
                                   : 1.0f;
            const float env = taps[static_cast<size_t> (i)].getEnvelopeLevel();
            const float eff = juce::jlimit (0.0f, 1.0f, val * ramp + env * envDepth);
            taps[static_cast<size_t> (i)].getSlot().applyMacroToParameter (
                getTapMacroParamIndex (i), eff, getTapMacroMin (i), getTapMacroMax (i));
        }
        return;
    }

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
    const int sDeg   = rp.scaleDeg != nullptr ? juce::roundToInt (rp.scaleDeg->load (std::memory_order_relaxed)) : 0;
    const float det  = rp.detune != nullptr ? rp.detune->load (std::memory_order_relaxed) : 0.0f;
    const int clkR   = rp.clkRate != nullptr ? juce::roundToInt (rp.clkRate->load (std::memory_order_relaxed)) : 3;
    const bool tRev  = rp.transRev != nullptr && rp.transRev->load (std::memory_order_relaxed) > 0.5f;

    return rev || (pitch != 3) || (flt != 0) || (disp > 0.01f) || (atk > 0.01f)
        || (band != 0) || (msMode != 0) || (sDeg != 0) || (std::abs (det) > 0.1f)
        || (clkR != 3) || tRev
        || (getTapMacroParamIndex (tapIndex) >= 0)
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
        || hasActiveTempoSettings() || hasActiveToneSettings()
        || hasActiveWearSettings() || hasActiveHarmonySettings()
        || hasActiveClockModSettings() || hasActiveSpectralFxSettings()
        || hasMorphSnapshot (0) || hasMorphSnapshot (1);
}

bool MegaDelayProcessor::hasActiveTapShapeSettings() const noexcept
{
    const float sw = rawGlobal.grooveSwing != nullptr ? rawGlobal.grooveSwing->load (std::memory_order_relaxed) : 0.0f;
    const float fl = rawGlobal.grooveFeel != nullptr ? rawGlobal.grooveFeel->load (std::memory_order_relaxed) : 0.0f;
    const float sp = rawGlobal.tapSpread != nullptr ? rawGlobal.tapSpread->load (std::memory_order_relaxed) : 1.0f;
    const float sk = rawGlobal.tapSkew != nullptr ? rawGlobal.tapSkew->load (std::memory_order_relaxed) : 0.0f;
    const float rn = rawGlobal.tapRandom != nullptr ? rawGlobal.tapRandom->load (std::memory_order_relaxed) : 0.0f;
    const int acc  = rawGlobal.accentCurve != nullptr ? juce::roundToInt (rawGlobal.accentCurve->load (std::memory_order_relaxed)) : 0;
    const int psm  = rawGlobal.psModMode != nullptr ? juce::roundToInt (rawGlobal.psModMode->load (std::memory_order_relaxed)) : 0;
    const int topo = rawGlobal.loopTopology != nullptr ? juce::roundToInt (rawGlobal.loopTopology->load (std::memory_order_relaxed)) : 0;
    return (std::abs (sw) > 0.005f) || (std::abs (fl) > 0.005f)
        || (sp < 0.995f) || (std::abs (sk) > 0.005f) || (rn > 0.005f)
        || (acc != 0) || (psm != 0) || (topo != 0);
}

bool MegaDelayProcessor::hasActiveLooperSettings() const noexcept
{
    const int fm    = rawGlobal.freezeMode != nullptr ? juce::roundToInt (rawGlobal.freezeMode->load (std::memory_order_relaxed)) : 0;
    const bool hs   = rawGlobal.loopHalfSpeed != nullptr && rawGlobal.loopHalfSpeed->load (std::memory_order_relaxed) > 0.5f;
    const bool rev  = rawGlobal.loopReverse != nullptr && rawGlobal.loopReverse->load (std::memory_order_relaxed) > 0.5f;
    const bool post = rawGlobal.looperPostFx != nullptr && rawGlobal.looperPostFx->load (std::memory_order_relaxed) > 0.5f;
    return (fm != 0) || hs || rev || post;
}

bool MegaDelayProcessor::hasActiveTempoSettings() const noexcept
{
    const bool sync  = rawGlobal.tempoSync != nullptr && rawGlobal.tempoSync->load (std::memory_order_relaxed) > 0.5f;
    const float slew = rawGlobal.delaySlewMs != nullptr ? rawGlobal.delaySlewMs->load (std::memory_order_relaxed) : 50.0f;
    const float rub  = rawGlobal.rubberSlewMs != nullptr ? rawGlobal.rubberSlewMs->load (std::memory_order_relaxed) : 140.0f;
    const float mash = rawGlobal.mashAmount != nullptr ? rawGlobal.mashAmount->load (std::memory_order_relaxed) : 0.0f;
    const int tcm    = rawGlobal.timeChangeMode != nullptr ? juce::roundToInt (rawGlobal.timeChangeMode->load (std::memory_order_relaxed)) : 0;
    return sync || strumArmed.load (std::memory_order_relaxed)
        || std::abs (slew - 50.0f) > 1.0f || std::abs (rub - 140.0f) > 2.0f
        || mash > 0.005f || (tcm != 0);
}

bool MegaDelayProcessor::hasActiveToneSettings() const noexcept
{
    const float eqG  = rawGlobal.fbEqGainDb != nullptr ? rawGlobal.fbEqGainDb->load (std::memory_order_relaxed) : 0.0f;
    const float tilt = rawGlobal.tiltEqDb != nullptr ? rawGlobal.tiltEqDb->load (std::memory_order_relaxed) : 0.0f;
    const float swp  = rawGlobal.sweepDepth != nullptr ? rawGlobal.sweepDepth->load (std::memory_order_relaxed) : 0.0f;
    const float ap   = rawGlobal.autopanDepth != nullptr ? rawGlobal.autopanDepth->load (std::memory_order_relaxed) : 0.0f;
    const float rat  = rawGlobal.stereoRatio != nullptr ? rawGlobal.stereoRatio->load (std::memory_order_relaxed) : 1.0f;
    const float spr  = rawGlobal.stereoSpreadMs != nullptr ? rawGlobal.stereoSpreadMs->load (std::memory_order_relaxed) : 0.0f;
    const int phm    = rawGlobal.wetPhaseMode != nullptr ? juce::roundToInt (rawGlobal.wetPhaseMode->load (std::memory_order_relaxed)) : 0;
    const float pol  = rawGlobal.fbPolarity != nullptr ? rawGlobal.fbPolarity->load (std::memory_order_relaxed) : 1.0f;
    const float xfb  = rawGlobal.crossFeedback != nullptr ? rawGlobal.crossFeedback->load (std::memory_order_relaxed) : 0.0f;
    const int lDiv   = rawGlobal.leftClockDiv != nullptr ? juce::roundToInt (rawGlobal.leftClockDiv->load (std::memory_order_relaxed)) : 3;
    const int rDiv   = rawGlobal.rightClockDiv != nullptr ? juce::roundToInt (rawGlobal.rightClockDiv->load (std::memory_order_relaxed)) : 3;
    return std::abs (eqG) > 0.05f || std::abs (tilt) > 0.05f || swp > 0.005f || ap > 0.005f
        || std::abs (rat - 1.0f) > 0.005f || std::abs (spr) > 0.05f || phm != 0
        || std::abs (pol - 1.0f) > 0.01f || xfb > 0.005f || lDiv != 3 || rDiv != 3;
}

bool MegaDelayProcessor::hasActiveWearSettings() const noexcept
{
    const float age  = rawGlobal.tapeAge != nullptr ? rawGlobal.tapeAge->load (std::memory_order_relaxed) : 0.0f;
    const float nse  = rawGlobal.driveNoise != nullptr ? rawGlobal.driveNoise->load (std::memory_order_relaxed) : 0.0f;
    const bool comp  = rawGlobal.companderOn != nullptr && rawGlobal.companderOn->load (std::memory_order_relaxed) > 0.5f;
    const float ew   = rawGlobal.envWarpAmt != nullptr ? rawGlobal.envWarpAmt->load (std::memory_order_relaxed) : 0.0f;
    const float deg  = rawGlobal.degradeAmt != nullptr ? rawGlobal.degradeAmt->load (std::memory_order_relaxed) : 0.0f;
    const float bits = rawGlobal.bitCrushBits != nullptr ? rawGlobal.bitCrushBits->load (std::memory_order_relaxed) : 24.0f;
    const float vhs  = rawGlobal.vhsScrape != nullptr ? rawGlobal.vhsScrape->load (std::memory_order_relaxed) : 0.0f;
    const float burn = rawGlobal.burnTape != nullptr ? rawGlobal.burnTape->load (std::memory_order_relaxed) : 0.0f;
    const float rtr  = rawGlobal.revTremAmt != nullptr ? rawGlobal.revTremAmt->load (std::memory_order_relaxed) : 0.0f;
    const float spl  = rawGlobal.spliceClick != nullptr ? rawGlobal.spliceClick->load (std::memory_order_relaxed) : 0.0f;
    return age > 0.005f || nse > 0.005f || comp
        || ew > 0.005f || deg > 0.005f || bits < 23.5f
        || vhs > 0.005f || burn > 0.005f || rtr > 0.005f || spl > 0.005f
        || momentaryFsrDrop.load (std::memory_order_relaxed);
}

bool MegaDelayProcessor::hasActiveClockModSettings() const noexcept
{
    const int wave  = rawGlobal.clockModWave != nullptr ? juce::roundToInt (rawGlobal.clockModWave->load (std::memory_order_relaxed)) : 0;
    const float dep = rawGlobal.clockModDepth != nullptr ? rawGlobal.clockModDepth->load (std::memory_order_relaxed) : 0.0f;
    const int om    = rawGlobal.overModScale != nullptr ? juce::roundToInt (rawGlobal.overModScale->load (std::memory_order_relaxed)) : 0;
    const float vco = rawGlobal.vcoFactor != nullptr ? rawGlobal.vcoFactor->load (std::memory_order_relaxed) : 1.0f;
    const float sfm = rawGlobal.selfFmAmt != nullptr ? rawGlobal.selfFmAmt->load (std::memory_order_relaxed) : 0.0f;
    return (wave != 0 && dep > 0.005f) || om != 0 || std::abs (vco - 1.0f) > 0.005f || sfm > 0.005f;
}

bool MegaDelayProcessor::hasActiveSpectralFxSettings() const noexcept
{
    const float hz  = rawGlobal.freqShiftHz != nullptr ? rawGlobal.freqShiftHz->load (std::memory_order_relaxed) : 0.0f;
    const float mix = rawGlobal.freqShiftMix != nullptr ? rawGlobal.freqShiftMix->load (std::memory_order_relaxed) : 1.0f;
    const float gh  = rawGlobal.ghostAmt != nullptr ? rawGlobal.ghostAmt->load (std::memory_order_relaxed) : 0.0f;
    const int mm    = rawGlobal.spectralModMode != nullptr ? juce::roundToInt (rawGlobal.spectralModMode->load (std::memory_order_relaxed)) : 0;
    const float md  = rawGlobal.spectralModDepth != nullptr ? rawGlobal.spectralModDepth->load (std::memory_order_relaxed) : 0.0f;
    const float mg  = rawGlobal.magicAmt != nullptr ? rawGlobal.magicAmt->load (std::memory_order_relaxed) : 0.0f;
    return (std::abs (hz) > 0.05f && mix > 0.005f) || gh > 0.005f || (mm != 0 && md > 0.005f) || mg > 0.005f;
}

bool MegaDelayProcessor::hasActiveHarmonySettings() const
{
    const int sm     = rawGlobal.scaleMode != nullptr ? juce::roundToInt (rawGlobal.scaleMode->load (std::memory_order_relaxed)) : 0;
    const float oSub = rawGlobal.octSubMix != nullptr ? rawGlobal.octSubMix->load (std::memory_order_relaxed) : 0.0f;
    const float oUp1 = rawGlobal.octUp1Mix != nullptr ? rawGlobal.octUp1Mix->load (std::memory_order_relaxed) : 0.0f;
    const float oUp2 = rawGlobal.octUp2Mix != nullptr ? rawGlobal.octUp2Mix->load (std::memory_order_relaxed) : 0.0f;
    const float dSz  = rawGlobal.diffSize != nullptr ? rawGlobal.diffSize->load (std::memory_order_relaxed) : 1.0f;
    const float slm  = rawGlobal.slurmAmt != nullptr ? rawGlobal.slurmAmt->load (std::memory_order_relaxed) : 0.0f;
    const float rpn  = rawGlobal.recPanAmt != nullptr ? rawGlobal.recPanAmt->load (std::memory_order_relaxed) : 0.0f;
    const int envT   = rawGlobal.envFollowTarget != nullptr ? juce::roundToInt (rawGlobal.envFollowTarget->load (std::memory_order_relaxed)) : 0;
    const float envD = rawGlobal.envFollowDepth != nullptr ? rawGlobal.envFollowDepth->load (std::memory_order_relaxed) : 0.0f;
    bool anyMeta = false;
    for (int s = 0; s < kNumMetaSlots; ++s)
        if (hasMetaSnapshot (s))
            anyMeta = true;
    return sm != 0 || oSub > 0.005f || oUp1 > 0.005f || oUp2 > 0.005f
        || std::abs (dSz - 1.0f) > 0.01f || slm > 0.005f || std::abs (rpn) > 0.005f
        || (envT != 0 && std::abs (envD) > 0.005f) || anyMeta;
}

//==============================================================================
// Zone B Performance: Tempo Sync, Tap Tempo, Strum Capture, Tapography, Patterns
//==============================================================================
bool MegaDelayProcessor::isTempoSyncEnabled() const noexcept
{
    return rawGlobal.tempoSync != nullptr && rawGlobal.tempoSync->load (std::memory_order_relaxed) > 0.5f;
}

float MegaDelayProcessor::getEffectiveBaseTimeMs() const noexcept
{
    const float masterMs = rawGlobal.timeMs != nullptr
                               ? juce::jmax (1.0f, rawGlobal.timeMs->load (std::memory_order_relaxed))
                               : 500.0f;
    if (isTempoSyncEnabled() && hostBpmValid.load (std::memory_order_relaxed))
    {
        const double bpm = juce::jlimit (20.0, 400.0, lastHostBpm.load (std::memory_order_relaxed));
        return static_cast<float> (60000.0 / bpm);
    }
    return masterMs;
}

void MegaDelayProcessor::resetTapTempoHistory() noexcept
{
    const juce::ScopedLock sl (tapTempoLock);
    tapTempoCount = 0;
}

float MegaDelayProcessor::recordTapTempo (double timestampSec, int localTapIndex)
{
    double avgIntervalSec = 0.0;
    {
        const juce::ScopedLock sl (tapTempoLock);
        if (tapTempoCount > 0)
        {
            const double dt = timestampSec - tapTempoTimes[static_cast<size_t> (tapTempoCount - 1)];
            if (dt <= 0.02 || dt > 3.2)
                tapTempoCount = 0;
        }

        if (tapTempoCount < static_cast<int> (tapTempoTimes.size()))
        {
            tapTempoTimes[static_cast<size_t> (tapTempoCount++)] = timestampSec;
        }
        else
        {
            for (size_t k = 1; k < tapTempoTimes.size(); ++k)
                tapTempoTimes[k - 1] = tapTempoTimes[k];
            tapTempoTimes.back() = timestampSec;
        }

        if (tapTempoCount >= 2)
        {
            const double span = tapTempoTimes[static_cast<size_t> (tapTempoCount - 1)] - tapTempoTimes[0];
            avgIntervalSec = span / static_cast<double> (tapTempoCount - 1);
        }
    }

    if (avgIntervalSec <= 0.0)
        return getEffectiveBaseTimeMs();

    const float newMs = juce::jlimit (20.0f, 9000.0f, static_cast<float> (avgIntervalSec * 1000.0));
    const bool localMode = rawGlobal.tapTempoMode != nullptr
                        && juce::roundToInt (rawGlobal.tapTempoMode->load (std::memory_order_relaxed)) == 1;
    if (localMode)
    {
        const int targetTap = juce::jlimit (0, getActiveTapCount() - 1, localTapIndex);
        if (auto* ft = apvts.getParameter (tapParamId (targetTap, "freeTime")))
            ft->beginChangeGesture();
        if (auto* fr = apvts.getParameter (tapParamId (targetTap, "freeRatio")))
            fr->beginChangeGesture();
        setTapFreeDelayMs (targetTap, newMs);
        if (auto* fr = apvts.getParameter (tapParamId (targetTap, "freeRatio")))
            fr->endChangeGesture();
        if (auto* ft = apvts.getParameter (tapParamId (targetTap, "freeTime")))
            ft->endChangeGesture();
    }
    else if (auto* timeParam = apvts.getParameter ("timeMs"))
    {
        timeParam->beginChangeGesture();
        timeParam->setValueNotifyingHost (timeParam->convertTo0to1 (newMs));
        timeParam->endChangeGesture();
    }
    return newMs;
}

float MegaDelayProcessor::triggerTapTempo (int localTapIndex)
{
    return recordTapTempo (juce::Time::getMillisecondCounterHiRes() * 0.001, localTapIndex);
}

void MegaDelayProcessor::armStrumCapture (bool armed) noexcept
{
    if (armed)
    {
        strumReadyToCommit.store (false, std::memory_order_release);
        strumCount.store (0, std::memory_order_release);
        strumSampleCounter = 0;
        strumLastHitSample = -1000000;
        strumSlowEnv = 0.0f;
        strumArmed.store (true, std::memory_order_release);
    }
    else
    {
        strumArmed.store (false, std::memory_order_release);
        if (strumCount.load (std::memory_order_acquire) >= 2)
            strumReadyToCommit.store (true, std::memory_order_release);
    }
}

bool MegaDelayProcessor::commitPendingStrumCapture()
{
    if (! strumReadyToCommit.exchange (false, std::memory_order_acq_rel))
        return false;

    const int count = juce::jlimit (0, kMaxTaps + 1, strumCount.load (std::memory_order_acquire));
    if (count < 2)
        return false;

    const int numTapsCaptured = juce::jlimit (kMinTaps, kMaxTaps, count - 1);
    const float t0 = strumHitTimeMs[0];
    if (auto* sp = apvts.getParameter ("spacingMode"))
    {
        sp->beginChangeGesture();
        sp->setValueNotifyingHost (sp->convertTo0to1 (0.0f)); // Subdiv so freeRatio governs exact captured times
        sp->endChangeGesture();
    }

    const int active = getActiveTapCount();
    const int mapCount = juce::jmin (active, count - 1);
    for (int i = 0; i < mapCount; ++i)
    {
        const float relMs = juce::jlimit (10.0f, 9000.0f, strumHitTimeMs[static_cast<size_t> (i + 1)] - t0);
        setTapFreeDelayMs (i, relMs);
        const float vel = juce::jlimit (0.15f, 1.0f, strumHitVel[static_cast<size_t> (i + 1)]);
        const float g = juce::jlimit (0.25f, 1.45f, 0.25f + vel * 1.05f);
        if (auto* gp = apvts.getParameter (tapParamId (i, "gain")))
        {
            gp->beginChangeGesture();
            gp->setValueNotifyingHost (gp->convertTo0to1 (g));
            gp->endChangeGesture();
        }
    }

    if (numTapsCaptured < active && mapCount >= kMinTaps)
        setActiveTapCount (mapCount);

    return true;
}

void MegaDelayProcessor::clearTapographicSession() noexcept
{
    const juce::ScopedLock sl (tapoLock);
    tapoSessionCount = 0;
}

int MegaDelayProcessor::getTapographicHitCount() const noexcept
{
    const juce::ScopedLock sl (tapoLock);
    return tapoSessionCount;
}

int MegaDelayProcessor::recordTapographicHit (float velocity01, double timestampSec)
{
    const float vel = juce::jlimit (0.05f, 1.0f, velocity01);
    int recordedTaps = 0;
    std::array<float, kMaxTaps> relMs {};
    std::array<float, kMaxTaps> vels {};

    {
        const juce::ScopedLock sl (tapoLock);
        if (tapoSessionCount > 0)
        {
            const double dt = timestampSec - tapoSessionTimes[static_cast<size_t> (tapoSessionCount - 1)];
            if (dt < 0.005 || dt > 4.0)
                tapoSessionCount = 0;
        }
        if (tapoSessionCount >= static_cast<int> (tapoSessionTimes.size()))
            tapoSessionCount = 0;

        tapoSessionTimes[static_cast<size_t> (tapoSessionCount)] = timestampSec;
        tapoSessionVels[static_cast<size_t> (tapoSessionCount)] = vel;
        ++tapoSessionCount;

        if (tapoSessionCount >= 2)
        {
            const double t0 = tapoSessionTimes[0];
            recordedTaps = juce::jmin (kMaxTaps, tapoSessionCount - 1);
            for (int i = 0; i < recordedTaps; ++i)
            {
                relMs[static_cast<size_t> (i)] = juce::jlimit (
                    10.0f, 9000.0f, static_cast<float> ((tapoSessionTimes[static_cast<size_t> (i + 1)] - t0) * 1000.0));
                vels[static_cast<size_t> (i)] = tapoSessionVels[static_cast<size_t> (i + 1)];
            }
        }
    }

    if (recordedTaps >= 1)
    {
        if (auto* sp = apvts.getParameter ("spacingMode"))
            sp->setValueNotifyingHost (sp->convertTo0to1 (0.0f));

        const int targetActive = juce::jlimit (kMinTaps, kMaxTaps, recordedTaps);
        if (recordedTaps > getActiveTapCount())
            setActiveTapCount (targetActive);

        const int i = recordedTaps - 1;
        setTapFreeDelayMs (i, relMs[static_cast<size_t> (i)]);
        const float v = vels[static_cast<size_t> (i)];
        const float tapGain = juce::jlimit (0.20f, 1.50f, 0.20f + v * 1.25f);
        const float tapCut  = juce::jlimit (1600.0f, 18000.0f, 1600.0f * std::pow (18000.0f / 1600.0f, v));
        if (auto* gp = apvts.getParameter (tapParamId (i, "gain")))
        {
            gp->beginChangeGesture();
            gp->setValueNotifyingHost (gp->convertTo0to1 (tapGain));
            gp->endChangeGesture();
        }
        if (auto* hp = apvts.getParameter (tapParamId (i, "hiCut")))
        {
            hp->beginChangeGesture();
            hp->setValueNotifyingHost (hp->convertTo0to1 (tapCut));
            hp->endChangeGesture();
        }
    }

    return recordedTaps;
}

void MegaDelayProcessor::storeTapographicBank (int bankIndex)
{
    if (bankIndex < 0 || bankIndex >= kNumTapoBanks)
        return;

    TapographicBank bank;
    bank.valid = true;
    bank.numHits = getActiveTapCount();
    for (int i = 0; i < kMaxTaps; ++i)
    {
        bank.delayMs[static_cast<size_t> (i)] = juce::jmax (1.0f, getTapEffectiveDelayMs (i));
        bank.gains[static_cast<size_t> (i)] = rawTaps[static_cast<size_t> (i)].gain->load (std::memory_order_relaxed);
        bank.hiCutHz[static_cast<size_t> (i)] = rawTaps[static_cast<size_t> (i)].hiCut->load (std::memory_order_relaxed);
    }
    const juce::ScopedLock sl (tapoLock);
    tapoBanks[static_cast<size_t> (bankIndex)] = bank;
}

bool MegaDelayProcessor::recallTapographicBank (int bankIndex)
{
    if (bankIndex < 0 || bankIndex >= kNumTapoBanks)
        return false;

    TapographicBank bank;
    {
        const juce::ScopedLock sl (tapoLock);
        bank = tapoBanks[static_cast<size_t> (bankIndex)];
    }
    if (! bank.valid || bank.numHits < kMinTaps)
        return false;

    setActiveTapCount (bank.numHits);
    if (auto* sp = apvts.getParameter ("spacingMode"))
        sp->setValueNotifyingHost (sp->convertTo0to1 (0.0f));
    for (int i = 0; i < bank.numHits; ++i)
    {
        setTapFreeDelayMs (i, bank.delayMs[static_cast<size_t> (i)]);
        setPresetFloat (apvts, tapParamId (i, "gain"), bank.gains[static_cast<size_t> (i)]);
        setPresetFloat (apvts, tapParamId (i, "hiCut"), bank.hiCutHz[static_cast<size_t> (i)]);
    }
    return true;
}

bool MegaDelayProcessor::hasTapographicBank (int bankIndex) const
{
    if (bankIndex < 0 || bankIndex >= kNumTapoBanks)
        return false;
    const juce::ScopedLock sl (tapoLock);
    return tapoBanks[static_cast<size_t> (bankIndex)].valid;
}

void MegaDelayProcessor::applyRoutingPattern (int patternIndex)
{
    const int active = getActiveTapCount();
    for (int i = 1; i < active; ++i)
    {
        float blend = 0.0f;
        switch (patternIndex)
        {
            case 0: // All Parallel
                blend = 0.0f;
                break;
            case 1: // All Serial
                blend = 1.0f;
                break;
            case 2: // Pairs (2xN: 0->1, 2->3, 4->5...)
                blend = (i % 2 == 1) ? 1.0f : 0.0f;
                break;
            case 3: // Quads (4x4 cascades: roots at 0, 4, 8, 12)
                blend = (i % 4 == 0) ? 0.0f : 1.0f;
                break;
            case 4: // Pyramid (growing serial runs: 1, 2, 3, 4...)
                blend = (i == 1 || i == 3 || i == 6 || i == 10 || i == 15) ? 0.0f : 1.0f;
                break;
            case 5: // Dual Split (two equal serial chains)
                blend = (i == juce::jmax (1, active / 2)) ? 0.0f : 1.0f;
                break;
            case 6: // Progressive 50/50 Hybrid Ramp
                blend = static_cast<float> (i) / static_cast<float> (juce::jmax (1, active - 1));
                break;
            default:
                blend = 0.0f;
                break;
        }
        setTapSerialBlendParam (i, blend);
    }
}

void MegaDelayProcessor::randomizeSerialPattern (uint32_t seed)
{
    if (seed != 0u)
        psRandomState = seed;
    const int active = getActiveTapCount();
    for (int i = 1; i < active; ++i)
    {
        uint32_t x = psRandomState;
        x ^= x << 13;
        x ^= x >> 17;
        x ^= x << 5;
        psRandomState = x != 0u ? x : 0x51a7f3c9u;
        const float r = static_cast<float> (psRandomState & 0xffffu) / 65535.0f;
        // Quantize to crisp 0 / 0.5 / 1.0 musical routing nodes
        const float blend = (r < 0.38f) ? 0.0f : ((r < 0.62f) ? 0.5f : 1.0f);
        setTapSerialBlendParam (i, blend);
    }
}

void MegaDelayProcessor::applyTapPolarityPreset (int presetIndex)
{
    const int active = getActiveTapCount();
    for (int i = 0; i < active; ++i)
    {
        bool inv = false;
        switch (presetIndex)
        {
            case 0: inv = false; break;                       // All +
            case 1: inv = (i % 2 == 1); break;                // Alt +-+-
            case 2: inv = ((i / 2) % 2 == 1); break;          // Pairs ++--
            case 3: inv = (i >= juce::jmax (1, active / 2)); break; // Split ++--
            case 4: inv = true; break;                        // Invert All
            default: inv = false; break;
        }
        if (auto* p = apvts.getParameter (tapParamId (i, "phase")))
        {
            p->beginChangeGesture();
            p->setValueNotifyingHost (inv ? 1.0f : 0.0f);
            p->endChangeGesture();
        }
    }
}

namespace
{
bool isMorphExcludedParamId (const juce::String& id)
{
    return id == "abMorph" || id == "metaScan" || id == "numTaps" || id == "killDry" || id == "trails" || id == "freeze";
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

void MegaDelayProcessor::captureMetaSnapshot (int slotIndex)
{
    if (slotIndex < 0 || slotIndex >= kNumMetaSlots)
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

    const juce::ScopedLock sl (morphLock);
    metaSnapshots[static_cast<size_t> (slotIndex)].valid = true;
    metaSnapshots[static_cast<size_t> (slotIndex)].values = std::move (captured);
}

bool MegaDelayProcessor::hasMetaSnapshot (int slotIndex) const
{
    if (slotIndex < 0 || slotIndex >= kNumMetaSlots)
        return false;
    const juce::ScopedLock sl (morphLock);
    return metaSnapshots[static_cast<size_t> (slotIndex)].valid;
}

void MegaDelayProcessor::populateDefaultMetaSnapshots()
{
    // Save current state, capture 4 distinct factory voicings (Clean, Tape, Golden Wash, Reverse Shimmer), then restore
    auto backup = createStateXml();
    constexpr std::array<int, kNumMetaSlots> kSrcPrograms { 0, 1, 3, 6 };
    std::array<MorphSnapshot, kNumMetaSlots> built;
    for (int s = 0; s < kNumMetaSlots; ++s)
    {
        setCurrentProgram (kSrcPrograms[static_cast<size_t> (s)]);
        MorphSnapshot snap;
        snap.valid = true;
        for (auto* p : getParameters())
        {
            if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (p))
            {
                const auto id = ranged->getParameterID();
                if (! isMorphExcludedParamId (id))
                    snap.values.emplace_back (id, ranged->convertFrom0to1 (ranged->getValue()));
            }
        }
        built[static_cast<size_t> (s)] = std::move (snap);
    }
    if (backup != nullptr)
        loadStateFromXml (*backup);
    const juce::ScopedLock sl (morphLock);
    metaSnapshots = std::move (built);
}

void MegaDelayProcessor::applyMetaScanPosition (float scanNormalized)
{
    const float pos = juce::jlimit (0.0f, 1.0f, scanNormalized);

    std::vector<MorphSnapshot> activeSnaps;
    {
        const juce::ScopedLock sl (morphLock);
        for (const auto& ms : metaSnapshots)
            if (ms.valid && ! ms.values.empty())
                activeSnaps.push_back (ms);
    }

    suppressMetaPoll = true;
    lastAppliedMetaScan = pos;
    if (auto* scanParam = apvts.getParameter ("metaScan"))
        scanParam->setValueNotifyingHost (pos);
    suppressMetaPoll = false;

    if (activeSnaps.size() < 2)
        return;

    const float scaled = pos * static_cast<float> (activeSnaps.size() - 1);
    const size_t i0 = juce::jmin (activeSnaps.size() - 2, static_cast<size_t> (std::floor (scaled)));
    const size_t i1 = i0 + 1;
    const float localT = juce::jlimit (0.0f, 1.0f, scaled - static_cast<float> (i0));

    const auto& s0 = activeSnaps[i0];
    const auto& s1 = activeSnaps[i1];
    if (s0.values.size() != s1.values.size())
        return;

    suppressMorphPoll = true;
    for (size_t i = 0; i < s0.values.size(); ++i)
    {
        const auto& id = s0.values[i].first;
        const float v0 = s0.values[i].second;
        const float v1 = s1.values[i].second;
        if (auto* ranged = apvts.getParameter (id))
        {
            const float outVal = (dynamic_cast<juce::AudioParameterFloat*> (ranged) != nullptr)
                                     ? (v0 + localT * (v1 - v0))
                                     : ((localT < 0.5f) ? v0 : v1);
            ranged->setValueNotifyingHost (ranged->convertTo0to1 (outVal));
        }
    }
    suppressMorphPoll = false;

    if (rawGlobal.vstMacro != nullptr)
        applyVstMacroEscalation (rawGlobal.vstMacro->load (std::memory_order_relaxed));
}

void MegaDelayProcessor::pollMetaScanAutomation()
{
    if (suppressMetaPoll || rawGlobal.metaScan == nullptr)
        return;

    const float val = rawGlobal.metaScan->load (std::memory_order_relaxed);
    if (std::abs (val - lastAppliedMetaScan) > 1.0e-4f)
    {
        int validCount = 0;
        for (int s = 0; s < kNumMetaSlots; ++s)
            if (hasMetaSnapshot (s))
                ++validCount;
        if (validCount >= 2)
            applyMetaScanPosition (val);
        else
            lastAppliedMetaScan = val;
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

    const float baseMs = juce::jmax (1.0f, getEffectiveBaseTimeMs());
    const float clampedMs = juce::jlimit (0.5f, static_cast<float> (kMaxDelaySec * 1000.0), delayMs);
    const auto& rp = rawTaps[static_cast<size_t> (index)];
    const int clkIdx = rp.clkRate != nullptr ? juce::jlimit (0, kNumTapClockRates - 1, juce::roundToInt (rp.clkRate->load (std::memory_order_relaxed))) : 3;
    const float tapClk = kTapClockRateTable[static_cast<size_t> (clkIdx)].multiplier;
    const float ratio = juce::jlimit (0.0005f, 18.0f, (clampedMs * tapClk) / baseMs);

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
    const bool useHostSync = isTempoSyncEnabled() && hostBpmValid.load (std::memory_order_relaxed);
    const double hostBpm = lastHostBpm.load (std::memory_order_relaxed);
    const int clkIdx = rp.clkRate != nullptr ? juce::jlimit (0, kNumTapClockRates - 1, juce::roundToInt (rp.clkRate->load (std::memory_order_relaxed))) : 3;
    const float tapClk = kTapClockRateTable[static_cast<size_t> (clkIdx)].multiplier;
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
        sr, masterTimeMs, useHostSync, hostBpm, subdivMult,
        pluginLatency, pluginActive, clock.getMaxDelaySamples(),
        spacingMode, index, activeTaps, dragAmt, delayOff, clock.getPerformanceTimeScale(),
        grooveSwing, grooveFeel, tapSpread, tapSkew, tapRandom, tapClk);

    return static_cast<float> ((static_cast<double> (delaySamples) / sr) * 1000.0);
}

float MegaDelayProcessor::getTapTaperedGain (int index) const noexcept
{
    if (index < 0 || index >= kNumTaps)
        return 0.75f;

    const auto* gPtr = rawTaps[static_cast<size_t> (index)].gain;
    const float rawGain = gPtr != nullptr ? gPtr->load (std::memory_order_relaxed) : 0.75f;
    const float taperAmt = rawGlobal.taper != nullptr ? rawGlobal.taper->load (std::memory_order_relaxed) : 0.0f;
    const int accCurve = rawGlobal.accentCurve != nullptr ? juce::roundToInt (rawGlobal.accentCurve->load (std::memory_order_relaxed)) : 0;
    const float accDepth = rawGlobal.accentDepth != nullptr ? rawGlobal.accentDepth->load (std::memory_order_relaxed) : 0.5f;
    const int active = getActiveTapCount();
    return juce::jlimit (0.0f, 2.0f, rawGain * Layer2Routing::computeTaperGain (taperAmt, index, active)
                                             * Layer2Routing::computeAccentGain (accCurve, accDepth, index, active));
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
    const int savedRigIdx = activeRigIndex.load (std::memory_order_acquire);
    metaElem->setAttribute ("activeRigIndex", savedRigIdx);

    {
        const juce::ScopedLock sl (rigLock);
        if (hasCustomRigProfile)
            writeRigProfileXml (*root, activeRigProfile);
        else if (savedRigIdx >= 0 && savedRigIdx < kNumPedalRigs)
            writeRigProfileXml (*root, makeBuiltInRigDef (savedRigIdx));
    }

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

        bool anyMeta = false;
        for (const auto& ms : metaSnapshots)
            if (ms.valid) anyMeta = true;
        if (anyMeta)
        {
            auto* metaSnapsElem = root->createNewChildElement ("MetaSnapshots");
            for (int s = 0; s < kNumMetaSlots; ++s)
            {
                const auto& snap = metaSnapshots[static_cast<size_t> (s)];
                if (! snap.valid)
                    continue;
                auto* sElem = metaSnapsElem->createNewChildElement ("Slot" + juce::String (s));
                for (const auto& kv : snap.values)
                {
                    auto* pElem = sElem->createNewChildElement ("P");
                    pElem->setAttribute ("id", kv.first);
                    pElem->setAttribute ("val", static_cast<double> (kv.second));
                }
            }
        }
    }

    {
        const juce::ScopedLock sl (tapoLock);
        bool anyBank = false;
        for (const auto& bk : tapoBanks)
            if (bk.valid) anyBank = true;
        if (anyBank)
        {
            auto* banksElem = root->createNewChildElement ("TapographicBanks");
            for (int b = 0; b < kNumTapoBanks; ++b)
            {
                const auto& bk = tapoBanks[static_cast<size_t> (b)];
                if (! bk.valid)
                    continue;
                auto* bElem = banksElem->createNewChildElement ("Bank" + juce::String (b));
                bElem->setAttribute ("numHits", bk.numHits);
                for (int i = 0; i < kMaxTaps; ++i)
                {
                    auto* tElem = bElem->createNewChildElement ("T");
                    tElem->setAttribute ("i", i);
                    tElem->setAttribute ("ms", static_cast<double> (bk.delayMs[static_cast<size_t> (i)]));
                    tElem->setAttribute ("g", static_cast<double> (bk.gains[static_cast<size_t> (i)]));
                    tElem->setAttribute ("hc", static_cast<double> (bk.hiCutHz[static_cast<size_t> (i)]));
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

    suppressRigMacroPoll = true;
    int restoredRigIdx = -1;
    if (const auto* metaElem = root.getChildByName ("EngineMeta"))
    {
        stackVerticalPref.store (metaElem->getIntAttribute ("stackVertical", 1) != 0, std::memory_order_release);
        currentProgramIndex.store (juce::jlimit (0, kNumFactoryPresets - 1, metaElem->getIntAttribute ("programIndex", 0)),
                                   std::memory_order_release);
        restoredRigIdx = metaElem->getIntAttribute ("activeRigIndex", -1);
        if (restoredRigIdx < -1 || restoredRigIdx >= kNumPedalRigs)
            restoredRigIdx = -1;
    }

    activeRigIndex.store (restoredRigIdx, std::memory_order_release);
    {
        const juce::ScopedLock sl (rigLock);
        hasCustomRigProfile = false;
        activeRigProfile = {};
        if (const auto* rpElem = root.getChildByName ("RigProfile"))
        {
            RigDefinition parsed;
            if (readRigProfileXml (*rpElem, parsed))
            {
                activeRigProfile = std::move (parsed);
                hasCustomRigProfile = (restoredRigIdx < 0)
                                   || (activeRigProfile.name != makeBuiltInRigDef (restoredRigIdx).name);
            }
        }
        else if (restoredRigIdx >= 0 && restoredRigIdx < kNumPedalRigs)
        {
            activeRigProfile = makeBuiltInRigDef (restoredRigIdx);
        }
    }
    for (int m = 0; m < kNumRigMacros; ++m)
    {
        lastAppliedRigMacros[static_cast<size_t> (m)] = rawGlobal.rigMacros[static_cast<size_t> (m)] != nullptr
                                                            ? rawGlobal.rigMacros[static_cast<size_t> (m)]->load (std::memory_order_relaxed)
                                                            : 0.5f;
    }
    suppressRigMacroPoll = false;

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

        for (auto& ms : metaSnapshots)
            ms = {};
        lastAppliedMetaScan = rawGlobal.metaScan != nullptr ? rawGlobal.metaScan->load (std::memory_order_relaxed) : 0.0f;
        if (const auto* metaSnapsElem = root.getChildByName ("MetaSnapshots"))
        {
            for (int s = 0; s < kNumMetaSlots; ++s)
            {
                if (const auto* sElem = metaSnapsElem->getChildByName ("Slot" + juce::String (s)))
                {
                    MorphSnapshot snap;
                    for (auto* pElem : sElem->getChildWithTagNameIterator ("P"))
                    {
                        const auto id = pElem->getStringAttribute ("id");
                        if (id.isNotEmpty() && apvts.getParameter (id) != nullptr)
                            snap.values.emplace_back (id, static_cast<float> (pElem->getDoubleAttribute ("val", 0.0)));
                    }
                    snap.valid = ! snap.values.empty();
                    metaSnapshots[static_cast<size_t> (s)] = std::move (snap);
                }
            }
        }
    }

    {
        const juce::ScopedLock sl (tapoLock);
        for (auto& bk : tapoBanks)
            bk = {};
        if (const auto* banksElem = root.getChildByName ("TapographicBanks"))
        {
            for (int b = 0; b < kNumTapoBanks; ++b)
            {
                if (const auto* bElem = banksElem->getChildByName ("Bank" + juce::String (b)))
                {
                    TapographicBank bk;
                    bk.numHits = juce::jlimit (kMinTaps, kMaxTaps, bElem->getIntAttribute ("numHits", kDefaultTaps));
                    bk.valid = true;
                    for (auto* tElem : bElem->getChildWithTagNameIterator ("T"))
                    {
                        const int idx = tElem->getIntAttribute ("i", -1);
                        if (idx >= 0 && idx < kMaxTaps)
                        {
                            bk.delayMs[static_cast<size_t> (idx)] = static_cast<float> (tElem->getDoubleAttribute ("ms", 250.0));
                            bk.gains[static_cast<size_t> (idx)] = static_cast<float> (tElem->getDoubleAttribute ("g", 0.75));
                            bk.hiCutHz[static_cast<size_t> (idx)] = static_cast<float> (tElem->getDoubleAttribute ("hc", 20000.0));
                        }
                    }
                    tapoBanks[static_cast<size_t> (b)] = bk;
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
    const int rigIdx = activeRigIndex.load (std::memory_order_acquire);
    {
        const juce::ScopedLock sl (rigLock);
        if (hasCustomRigProfile && activeRigProfile.name.isNotEmpty())
            return activeRigProfile.name;
    }
    if (rigIdx >= 0 && rigIdx < kNumPedalRigs)
        return makeBuiltInRigDef (rigIdx).name;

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
