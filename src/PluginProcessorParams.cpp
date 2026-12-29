#include "PluginProcessor.h"
#include "ProcessorHelpers.h"
#include "ClapModParameter.h"

juce::AudioProcessorValueTreeState::ParameterLayout MegaDelayProcessor::createParameterLayout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout layout;

    layout.add (std::make_unique<ClapModAudioParameterFloat> (
        juce::ParameterID { "timeMs", 1 }, "Base Delay Time",
        juce::NormalisableRange<float> (1.0f, 9000.0f, 0.1f, 0.36f), 500.0f));

    layout.add (std::make_unique<ClapModAudioParameterFloat> (
        juce::ParameterID { "feedback", 1 }, "Feedback Percent",
        juce::NormalisableRange<float> (0.0f, 1.2f, 0.01f), 0.35f));

    layout.add (std::make_unique<ClapModAudioParameterFloat> (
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

    // Zone B Global Parameters (+ #10 Prime Drift & Ursa Major SST-282 16-tap cluster)
    layout.add (std::make_unique<juce::AudioParameterChoice> (
        juce::ParameterID { "spacingMode", 1 }, "Tap Spacing",
        juce::StringArray { "Subdiv", "Golden", "Bounce", "Euclid", "QuadTap", "Prime", "Cluster16" }, 0));

    layout.add (std::make_unique<ClapModAudioParameterFloat> (
        juce::ParameterID { "taper", 1 }, "Tap Taper",
        juce::NormalisableRange<float> (-1.0f, 1.0f, 0.01f), 0.0f));

    layout.add (std::make_unique<ClapModAudioParameterFloat> (
        juce::ParameterID { "drag", 1 }, "Drag Cluster",
        juce::NormalisableRange<float> (0.0f, 1.0f, 0.01f), 0.0f));

    layout.add (std::make_unique<juce::AudioParameterChoice> (
        juce::ParameterID { "preampModel", 1 }, "Preamp Model",
        juce::StringArray { "Clean", "FET", "Analog", "Tube", "Tape" }, 0));

    layout.add (std::make_unique<ClapModAudioParameterFloat> (
        juce::ParameterID { "preampDrive", 1 }, "Preamp Drive",
        juce::NormalisableRange<float> (0.0f, 1.0f, 0.01f), 0.0f));

    layout.add (std::make_unique<ClapModAudioParameterFloat> (
        juce::ParameterID { "inputSwell", 1 }, "Input Auto-Swell",
        juce::NormalisableRange<float> (0.0f, 1.0f, 0.01f), 0.0f));

    layout.add (std::make_unique<juce::AudioParameterChoice> (
        juce::ParameterID { "dacModel", 1 }, "Clock Voicing",
        juce::StringArray { "Clean", "Tape", "BBD", "12-Bit", "10-Bit", "ADM", "18-Bit", "8-Bit", "PT2399", "OilCan" }, 0));

    layout.add (std::make_unique<juce::AudioParameterChoice> (
        juce::ParameterID { "clockMult", 1 }, "Clock Multiply",
        juce::StringArray { "1X", "2X", "4X", "8X" }, 0));

    layout.add (std::make_unique<ClapModAudioParameterFloat> (
        juce::ParameterID { "duck", 1 }, "Dynamic Ducking",
        juce::NormalisableRange<float> (0.0f, 1.0f, 0.01f), 0.0f));

    layout.add (std::make_unique<juce::AudioParameterBool> (
        juce::ParameterID { "sidechainExt", 1 }, "Sidechain Ext", false));

    layout.add (std::make_unique<juce::AudioParameterBool> (
        juce::ParameterID { "fbComp", 1 }, "Feedback Compressor", false));

    layout.add (std::make_unique<juce::AudioParameterBool> (
        juce::ParameterID { "freeze", 1 }, "Freeze Buffer", false));

    layout.add (std::make_unique<juce::AudioParameterBool> (
        juce::ParameterID { "delayOff", 1 }, "Delay Off Mode", false));

    layout.add (std::make_unique<ClapModAudioParameterFloat> (
        juce::ParameterID { "vstMacro", 1 }, "VST Macro Escalation",
        juce::NormalisableRange<float> (0.0f, 1.0f, 0.01f), 0.0f));

    layout.add (std::make_unique<juce::AudioParameterChoice> (
        juce::ParameterID { "xoverMode", 1 }, "Crossover Mode",
        juce::StringArray { "Off", "Split", "Odd/Ev" }, 0));

    layout.add (std::make_unique<ClapModAudioParameterFloat> (
        juce::ParameterID { "xoverFreq", 1 }, "Crossover Frequency",
        juce::NormalisableRange<float> (60.0f, 4000.0f, 1.0f, 0.38f), 350.0f));

    layout.add (std::make_unique<juce::AudioParameterChoice> (
        juce::ParameterID { "stereoMode", 1 }, "Stereo Matrix",
        juce::StringArray { "Normal", "PingPong", "CrissX", "Mid/Side", "Haas", "Wide-D" }, 0));

    layout.add (std::make_unique<ClapModAudioParameterFloat> (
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

    layout.add (std::make_unique<ClapModAudioParameterFloat> (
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
        juce::ParameterID { "rubberSlewMs", 1 }, "Octave Glide Ms",
        juce::NormalisableRange<float> (20.0f, 800.0f, 1.0f, 0.45f), 140.0f));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "mashAmount", 1 }, "Pressure Macro",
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
        juce::StringArray { "Normal", "InvBoth", "Dry+-Wet" }, 0));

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
        layout.add (std::make_unique<ClapModAudioParameterFloat> (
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

    // Zone C (#4): Experimental Physics Lab (Eltro/Xing/Smooth/PSOLA Pitch, Cooper Time Cube, Abbey Road ADT/STEED, Satin Tape)
    layout.add (std::make_unique<juce::AudioParameterChoice> (
        juce::ParameterID { "playheadPitchMode", 1 }, "Pitch Engine Mode",
        juce::StringArray { "Grain", "Rotary", "Xing", "Smooth", "PSOLA" }, 0));

    layout.add (std::make_unique<juce::AudioParameterChoice> (
        juce::ParameterID { "cooperMode", 1 }, "Acoustic Waveguide",
        juce::StringArray { "Off", "14ms", "16ms", "30ms", "Dual" }, 0));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "cooperMix", 1 }, "Waveguide Tube Mix",
        juce::NormalisableRange<float> (0.0f, 1.0f, 0.01f), 0.0f));

    layout.add (std::make_unique<juce::AudioParameterBool> (
        juce::ParameterID { "adtEnable", 1 }, "Studio Reel ADT", false));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "adtOffsetMs", 1 }, "ADT Offset Ms",
        juce::NormalisableRange<float> (-24.0f, 24.0f, 0.1f), 0.0f));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "adtRateHz", 1 }, "ADT Varispeed Rate",
        juce::NormalisableRange<float> (0.05f, 5.0f, 0.01f, 0.45f), 0.45f));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "adtDepth", 1 }, "ADT Varispeed Depth",
        juce::NormalisableRange<float> (0.0f, 1.0f, 0.01f), 0.35f));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "steedEqAmt", 1 }, "Chamber Presence EQ",
        juce::NormalisableRange<float> (0.0f, 1.0f, 0.01f), 0.0f));

    layout.add (std::make_unique<juce::AudioParameterChoice> (
        juce::ParameterID { "satinIps", 1 }, "Tape Deck Speed",
        juce::StringArray { "Off", "30", "15", "7.5", "3.75", "1.875" }, 0));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "satinAzimuthMs", 1 }, "Tape Head Azimuth",
        juce::NormalisableRange<float> (-0.5f, 0.5f, 0.01f), 0.0f));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "satinCrosstalk", 1 }, "Tape Deck Crosstalk",
        juce::NormalisableRange<float> (0.0f, 0.35f, 0.005f), 0.0f));

    layout.add (std::make_unique<juce::AudioParameterBool> (
        juce::ParameterID { "satinDolbyA", 1 }, "A-Type Air Exciter", false));

    // Zone C (#5): 3-Min Memory Scan, 300ms Loop Edit Window, MIDI 1V/Oct Pitch & Click-Free Buffer Jumps
    layout.add (std::make_unique<juce::AudioParameterBool> (
        juce::ParameterID { "memScanEnable", 1 }, "Memory Scan Enable", false));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "memScanPos", 1 }, "Memory Scan Pos",
        juce::NormalisableRange<float> (0.0f, 1.0f, 0.005f), 0.25f));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "memScanWander", 1 }, "Memory Scan Wander",
        juce::NormalisableRange<float> (0.0f, 1.0f, 0.01f), 0.0f));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "memScanMix", 1 }, "Memory Scan Mix",
        juce::NormalisableRange<float> (0.0f, 1.0f, 0.01f), 0.0f));

    layout.add (std::make_unique<juce::AudioParameterBool> (
        juce::ParameterID { "loopEditWindow", 1 }, "Loop Edit 300ms", false));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "loopStartTrimMs", 1 }, "Loop Start Trim Ms",
        juce::NormalisableRange<float> (0.0f, 300.0f, 1.0f), 0.0f));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "loopEndTrimMs", 1 }, "Loop End Trim Ms",
        juce::NormalisableRange<float> (0.0f, 300.0f, 1.0f), 0.0f));

    layout.add (std::make_unique<juce::AudioParameterBool> (
        juce::ParameterID { "midiPitchEnable", 1 }, "MIDI 1V/Oct Pitch", false));

    layout.add (std::make_unique<juce::AudioParameterInt> (
        juce::ParameterID { "midiPitchNote", 1 }, "MIDI Pitch Note", 24, 96, 60));

    layout.add (std::make_unique<juce::AudioParameterInt> (
        juce::ParameterID { "midiPitchRoot", 1 }, "MIDI Pitch Root", 24, 96, 60));

    layout.add (std::make_unique<juce::AudioParameterChoice> (
        juce::ParameterID { "bufJumpMode", 1 }, "Buffer Jump Mode",
        juce::StringArray { "Off", "Quant", "Rand", "RevJmp" }, 0));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "bufJumpRate", 1 }, "Buffer Jump Rate",
        juce::NormalisableRange<float> (0.25f, 16.0f, 0.05f, 0.45f), 2.0f));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "bufJumpProb", 1 }, "Buffer Jump Prob",
        juce::NormalisableRange<float> (0.0f, 1.0f, 0.01f), 0.5f));

    // Zone C (#9): Granular Micro-Loops (15-150ms), Dropper/Trimmer, Cross-Tap Stretch Weave, 16-Step Slicer & Tap Scanner
    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "microLoopMs", 1 }, "Micro-Loop Size Ms",
        juce::NormalisableRange<float> (15.0f, 150.0f, 0.5f, 0.55f), 60.0f));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "microLoopMix", 1 }, "Micro-Loop Mix",
        juce::NormalisableRange<float> (0.0f, 1.0f, 0.01f), 0.0f));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "dropperProb", 1 }, "Micro-Loop Dropper",
        juce::NormalisableRange<float> (0.0f, 1.0f, 0.01f), 0.0f));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "trimmerAmt", 1 }, "Tail Trimmer",
        juce::NormalisableRange<float> (0.0f, 1.0f, 0.01f), 0.0f));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "stretchWeaveAmt", 1 }, "Stretch Weave",
        juce::NormalisableRange<float> (0.0f, 1.0f, 0.01f), 0.0f));

    layout.add (std::make_unique<juce::AudioParameterChoice> (
        juce::ParameterID { "slicerMode", 1 }, "16-Step Slicer",
        juce::StringArray { "Off", "Pulse", "Trance", "Syncop", "Triplet", "Altern", "Ramp", "Random" }, 0));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "slicerDepth", 1 }, "Slicer Depth",
        juce::NormalisableRange<float> (0.0f, 1.0f, 0.01f), 0.0f));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "slicerRateHz", 1 }, "Slicer Rate Hz",
        juce::NormalisableRange<float> (0.5f, 32.0f, 0.1f, 0.42f), 4.0f));

    layout.add (std::make_unique<juce::AudioParameterChoice> (
        juce::ParameterID { "tapScannerMode", 1 }, "Tap Scanner Mode",
        juce::StringArray { "Off", "Fwd", "Pend", "Rand" }, 0));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "tapScannerRateHz", 1 }, "Tap Scanner Rate",
        juce::NormalisableRange<float> (0.25f, 16.0f, 0.05f, 0.42f), 2.0f));

    // Zone C (#10): 8-Snapshot Sequencer, 2 Per-Knob Robots, Network Warp, Echorec Swell Bus, Broken Tap & Master Fuzz
    layout.add (std::make_unique<juce::AudioParameterChoice> (
        juce::ParameterID { "seqMode", 1 }, "Snapshot Sequencer",
        juce::StringArray { "Off", "Fwd", "Pend", "Rand" }, 0));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "seqRateHz", 1 }, "Sequencer Rate Hz",
        juce::NormalisableRange<float> (0.1f, 8.0f, 0.05f, 0.45f), 1.0f));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "seqSmooth", 1 }, "Sequencer Glide",
        juce::NormalisableRange<float> (0.0f, 1.0f, 0.01f), 0.15f));

    const juce::StringArray robotTargets { "Off", "Time", "Feedback", "Mix", "Drive", "Density", "Width", "ModDepth", "FreqShft", "Fuzz", "Tap1Cut", "NetWarp" };
    const juce::StringArray robotWaves   { "LFO", "Env", "RevEnv", "Ramp" };
    for (int r = 0; r < kNumRobots; ++r)
    {
        const auto pfx = "robot" + juce::String (r);
        const auto nm  = "Robot " + juce::String (r + 1) + " ";
        layout.add (std::make_unique<juce::AudioParameterChoice> (
            juce::ParameterID { pfx + "Target", 1 }, nm + "Target", robotTargets, 0));
        layout.add (std::make_unique<juce::AudioParameterChoice> (
            juce::ParameterID { pfx + "Wave", 1 }, nm + "Wave", robotWaves, 0));
        layout.add (std::make_unique<juce::AudioParameterFloat> (
            juce::ParameterID { pfx + "Rate", 1 }, nm + "Rate Hz",
            juce::NormalisableRange<float> (0.05f, 10.0f, 0.01f, 0.40f), 0.75f));
        layout.add (std::make_unique<juce::AudioParameterFloat> (
            juce::ParameterID { pfx + "Depth", 1 }, nm + "Depth",
            juce::NormalisableRange<float> (-1.0f, 1.0f, 0.01f), 0.0f));
    }

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "netWarpAmt", 1 }, "Network Warp",
        juce::NormalisableRange<float> (0.0f, 1.0f, 0.01f), 0.0f));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "echorecSwellAmt", 1 }, "Drum Swell Bus",
        juce::NormalisableRange<float> (0.0f, 1.0f, 0.01f), 0.0f));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "brokenTapAmt", 1 }, "Broken Tap Aging",
        juce::NormalisableRange<float> (0.0f, 1.0f, 0.01f), 0.0f));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "masterFuzz", 1 }, "Post-Sum Fuzz",
        juce::NormalisableRange<float> (0.0f, 1.0f, 0.01f), 0.0f));

    // Zone C (#27): Karplus-Strong 1V/Oct & 16-Tap Modal Comb, Raw BBD Stages, Spring Tank & Tube Ensemble
    layout.add (std::make_unique<juce::AudioParameterBool> (
        juce::ParameterID { "combEnable", 1 }, "Karplus Comb Enable", false));

    layout.add (std::make_unique<juce::AudioParameterInt> (
        juce::ParameterID { "combMidiNote", 1 }, "Comb MIDI Note", 24, 96, 69));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "combDecay", 1 }, "Comb Decay",
        juce::NormalisableRange<float> (0.0f, 0.985f, 0.005f), 0.84f));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "combColor", 1 }, "Comb Color",
        juce::NormalisableRange<float> (0.0f, 1.0f, 0.01f), 0.55f));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "combGlimmer", 1 }, "Comb Glimmer",
        juce::NormalisableRange<float> (0.0f, 1.0f, 0.01f), 0.0f));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "combModalAmt", 1 }, "Modal Comb Bank",
        juce::NormalisableRange<float> (0.0f, 1.0f, 0.01f), 0.0f));

    layout.add (std::make_unique<juce::AudioParameterChoice> (
        juce::ParameterID { "bbdStages", 1 }, "BBD Stage Count",
        juce::StringArray { "Off", "128", "256", "512", "1024", "2048", "4096" }, 0));

    layout.add (std::make_unique<juce::AudioParameterBool> (
        juce::ParameterID { "bbdAaBypass", 1 }, "BBD AA Bypass", false));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "bbdClockBleed", 1 }, "BBD Clock Bleed",
        juce::NormalisableRange<float> (0.0f, 1.0f, 0.01f), 0.0f));

    layout.add (std::make_unique<juce::AudioParameterChoice> (
        juce::ParameterID { "springMode", 1 }, "Spring Tank Mode",
        juce::StringArray { "Off", "Pre", "Post" }, 0));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "springAmt", 1 }, "Spring Tank Mix",
        juce::NormalisableRange<float> (0.0f, 1.0f, 0.01f), 0.0f));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "tubeEnsembleAmt", 1 }, "Tube Ensemble",
        juce::NormalisableRange<float> (0.0f, 1.0f, 0.01f), 0.0f));

    // Zone C (#28): CD-Skip, CMOS Bend, Reel Splices/Genes/Spar, A-Law RAM/Blur, Overdub Wear/Inertia & Dual-PT2399/Chroma
    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "cdSkipAmt", 1 }, "CD Skip Amount",
        juce::NormalisableRange<float> (0.0f, 1.0f, 0.01f), 0.0f));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "cdSkipRateHz", 1 }, "CD Skip Rate Hz",
        juce::NormalisableRange<float> (1.0f, 32.0f, 0.1f, 0.45f), 8.0f));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "cmosBendAmt", 1 }, "CMOS Bend Hash",
        juce::NormalisableRange<float> (0.0f, 1.0f, 0.01f), 0.0f));

    layout.add (std::make_unique<juce::AudioParameterInt> (
        juce::ParameterID { "reelSplices", 1 }, "Reel Splices", 1, 8, 1));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "geneSize", 1 }, "Reel Gene Size",
        juce::NormalisableRange<float> (0.05f, 1.0f, 0.01f), 0.45f));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "geneSlide", 1 }, "Reel Gene Slide",
        juce::NormalisableRange<float> (0.0f, 1.0f, 0.01f), 0.0f));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "sparScatter", 1 }, "Reel Spar Scatter",
        juce::NormalisableRange<float> (0.0f, 1.0f, 0.01f), 0.0f));

    layout.add (std::make_unique<juce::AudioParameterChoice> (
        juce::ParameterID { "ramMode", 1 }, "RAM Compand Mode",
        juce::StringArray { "Off", "8-Bit", "A-Law" }, 0));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "ramScrub", 1 }, "RAM Address Scrub",
        juce::NormalisableRange<float> (0.0f, 1.0f, 0.01f), 0.0f));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "ramBend", 1 }, "RAM Bit-Flip Bend",
        juce::NormalisableRange<float> (0.0f, 1.0f, 0.01f), 0.0f));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "halfSpeedBlur", 1 }, "2x Half-Speed Blur",
        juce::NormalisableRange<float> (0.0f, 1.0f, 0.01f), 0.0f));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "overdubWear", 1 }, "Overdub Tape Wear",
        juce::NormalisableRange<float> (0.0f, 1.0f, 0.01f), 0.0f));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "motorInertia", 1 }, "Motor Inertia",
        juce::NormalisableRange<float> (0.0f, 1.0f, 0.01f), 0.0f));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "dualPtChaos", 1 }, "Dual-PT2399 Chaos",
        juce::NormalisableRange<float> (0.0f, 1.0f, 0.01f), 0.0f));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "chromaAmt", 1 }, "Chroma Wavefold",
        juce::NormalisableRange<float> (0.0f, 1.0f, 0.01f), 0.0f));

    // Zone C (#29): Lunacy Taps & Portals (5-Mode Note-Tuned Pitch Bank, 3x Nested Portals, FB Gate, Return Delay, Dropouts & Dust)
    layout.add (std::make_unique<juce::AudioParameterChoice> (
        juce::ParameterID { "tapPitchResMode", 1 }, "Tap Pitch Res Mode",
        juce::StringArray { "Off", "WideBPF", "NarrowBPF", "Comb", "FreqShft", "ToneGen" }, 0));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "tapPitchResMix", 1 }, "Tap Pitch Res Mix",
        juce::NormalisableRange<float> (0.0f, 1.0f, 0.01f), 0.0f));

    constexpr std::array<int, 3> kDefPortalSrc { 3, 5, 7 };
    constexpr std::array<int, 3> kDefPortalDst { 0, 1, 2 };
    for (int p = 0; p < kNumPortals; ++p)
    {
        const auto pfx = "portal" + juce::String (p);
        const auto nm  = "Portal " + juce::String (p + 1) + " ";
        layout.add (std::make_unique<juce::AudioParameterInt> (
            juce::ParameterID { pfx + "Src", 1 }, nm + "Source Tap", 0, kMaxTaps - 1, kDefPortalSrc[static_cast<size_t> (p)]));
        layout.add (std::make_unique<juce::AudioParameterInt> (
            juce::ParameterID { pfx + "Dst", 1 }, nm + "Dest Tap", 0, kMaxTaps - 1, kDefPortalDst[static_cast<size_t> (p)]));
        layout.add (std::make_unique<juce::AudioParameterFloat> (
            juce::ParameterID { pfx + "Lvl", 1 }, nm + "Level",
            juce::NormalisableRange<float> (0.0f, 0.95f, 0.01f), 0.0f));
    }

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "fbGateThreshDb", 1 }, "Feedback Gate Thresh",
        juce::NormalisableRange<float> (-72.0f, 0.0f, 0.5f), -72.0f));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "fbGateHoldMs", 1 }, "Feedback Gate Hold",
        juce::NormalisableRange<float> (5.0f, 500.0f, 1.0f, 0.5f), 45.0f));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "fbGateRelMs", 1 }, "Feedback Gate Release",
        juce::NormalisableRange<float> (10.0f, 800.0f, 1.0f, 0.5f), 120.0f));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "fbReturnDelayMs", 1 }, "FB Return Delay Ms",
        juce::NormalisableRange<float> (0.0f, 1000.0f, 1.0f, 0.45f), 0.0f));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "fbReturnFeel", 1 }, "FB Return Feel",
        juce::NormalisableRange<float> (-1.0f, 1.0f, 0.01f), 0.0f));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "tapeDropouts", 1 }, "Tape Dropouts",
        juce::NormalisableRange<float> (0.0f, 1.0f, 0.01f), 0.0f));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "tapeDust", 1 }, "Tape Dust Crackle",
        juce::NormalisableRange<float> (0.0f, 1.0f, 0.01f), 0.0f));

    // Global Feedback-Loop & Master-Wet Plugin Slots (v1.12.0)
    layout.add (std::make_unique<juce::AudioParameterBool> (
        juce::ParameterID { "fbInsertBypass", 1 }, "Feedback Insert Bypass", false));
    layout.add (std::make_unique<ClapModAudioParameterFloat> (
        juce::ParameterID { "fbInsertMix", 1 }, "Feedback Insert Mix",
        juce::NormalisableRange<float> (0.0f, 1.0f, 0.01f), 1.0f));
    layout.add (std::make_unique<juce::AudioParameterBool> (
        juce::ParameterID { "fbInsertSleep", 1 }, "Feedback Insert Auto Sleep", true));
    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "fbInsertMacroMin", 1 }, "Feedback Insert Macro Min",
        juce::NormalisableRange<float> (0.0f, 1.0f, 0.01f), 0.0f));
    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "fbInsertMacroMax", 1 }, "Feedback Insert Macro Max",
        juce::NormalisableRange<float> (0.0f, 1.0f, 0.01f), 1.0f));

    layout.add (std::make_unique<juce::AudioParameterBool> (
        juce::ParameterID { "masterWetBypass", 1 }, "Master Wet Insert Bypass", false));
    layout.add (std::make_unique<ClapModAudioParameterFloat> (
        juce::ParameterID { "masterWetMix", 1 }, "Master Wet Insert Mix",
        juce::NormalisableRange<float> (0.0f, 1.0f, 0.01f), 1.0f));
    layout.add (std::make_unique<juce::AudioParameterBool> (
        juce::ParameterID { "masterWetSleep", 1 }, "Master Wet Insert Auto Sleep", true));
    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "masterWetMacroMin", 1 }, "Master Wet Insert Macro Min",
        juce::NormalisableRange<float> (0.0f, 1.0f, 0.01f), 0.0f));
    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "masterWetMacroMax", 1 }, "Master Wet Insert Macro Max",
        juce::NormalisableRange<float> (0.0f, 1.0f, 0.01f), 1.0f));

    // Verbos-style Odd (T1, T3, T5...) and Even (T2, T4, T6...) tap bus inserts
    layout.add (std::make_unique<juce::AudioParameterBool> (
        juce::ParameterID { "oddInsertBypass", 1 }, "Odd Tap Insert Bypass", false));
    layout.add (std::make_unique<ClapModAudioParameterFloat> (
        juce::ParameterID { "oddInsertMix", 1 }, "Odd Tap Insert Mix",
        juce::NormalisableRange<float> (0.0f, 1.0f, 0.01f), 1.0f));
    layout.add (std::make_unique<juce::AudioParameterBool> (
        juce::ParameterID { "oddInsertSleep", 1 }, "Odd Tap Insert Auto Sleep", true));
    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "oddInsertMacroMin", 1 }, "Odd Tap Insert Macro Min",
        juce::NormalisableRange<float> (0.0f, 1.0f, 0.01f), 0.0f));
    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "oddInsertMacroMax", 1 }, "Odd Tap Insert Macro Max",
        juce::NormalisableRange<float> (0.0f, 1.0f, 0.01f), 1.0f));

    layout.add (std::make_unique<juce::AudioParameterBool> (
        juce::ParameterID { "evenInsertBypass", 1 }, "Even Tap Insert Bypass", false));
    layout.add (std::make_unique<ClapModAudioParameterFloat> (
        juce::ParameterID { "evenInsertMix", 1 }, "Even Tap Insert Mix",
        juce::NormalisableRange<float> (0.0f, 1.0f, 0.01f), 1.0f));
    layout.add (std::make_unique<juce::AudioParameterBool> (
        juce::ParameterID { "evenInsertSleep", 1 }, "Even Tap Insert Auto Sleep", true));
    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "evenInsertMacroMin", 1 }, "Even Tap Insert Macro Min",
        juce::NormalisableRange<float> (0.0f, 1.0f, 0.01f), 0.0f));
    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "evenInsertMacroMax", 1 }, "Even Tap Insert Macro Max",
        juce::NormalisableRange<float> (0.0f, 1.0f, 0.01f), 1.0f));

    // Sonic Fidelity & Mix-Ready Wet Dynamics (v1.13.0)
    layout.add (std::make_unique<juce::AudioParameterBool> (
        juce::ParameterID { "hqMode", 1 }, "HQ 2x Oversampling", false));
    layout.add (std::make_unique<ClapModAudioParameterFloat> (
        juce::ParameterID { "bassMonoHz", 1 }, "Bass Mono Hz",
        juce::NormalisableRange<float> (0.0f, 300.0f, 1.0f, 0.6f), 0.0f));
    layout.add (std::make_unique<juce::AudioParameterBool> (
        juce::ParameterID { "duckMidFocus", 1 }, "Duck Mid Focus", false));
    layout.add (std::make_unique<ClapModAudioParameterFloat> (
        juce::ParameterID { "outGainDb", 1 }, "Output Trim dB",
        juce::NormalisableRange<float> (-24.0f, 12.0f, 0.1f), 0.0f));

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

        layout.add (std::make_unique<ClapModAudioParameterFloat> (
            juce::ParameterID { tapParamId (i, "loCut"), 1 }, tapParamName (i, "Lo Cut"),
            juce::NormalisableRange<float> (20.0f, 20000.0f, 1.0f, 0.3f), 20.0f));

        layout.add (std::make_unique<ClapModAudioParameterFloat> (
            juce::ParameterID { tapParamId (i, "hiCut"), 1 }, tapParamName (i, "Hi Cut"),
            juce::NormalisableRange<float> (20.0f, 20000.0f, 1.0f, 0.3f), 20000.0f));

        layout.add (std::make_unique<ClapModAudioParameterFloat> (
            juce::ParameterID { tapParamId (i, "pan"), 1 }, tapParamName (i, "Pan"),
            juce::NormalisableRange<float> (-1.0f, 1.0f, 0.01f), 0.0f));

        layout.add (std::make_unique<juce::AudioParameterBool> (
            juce::ParameterID { tapParamId (i, "phase"), 1 }, tapParamName (i, "Phase"), false));

        layout.add (std::make_unique<juce::AudioParameterBool> (
            juce::ParameterID { tapParamId (i, "mute"), 1 }, tapParamName (i, "Mute"), false));

        layout.add (std::make_unique<juce::AudioParameterBool> (
            juce::ParameterID { tapParamId (i, "solo"), 1 }, tapParamName (i, "Solo"), false));

        layout.add (std::make_unique<ClapModAudioParameterFloat> (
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

        layout.add (std::make_unique<ClapModAudioParameterFloat> (
            juce::ParameterID { tapParamId (i, "res"), 1 }, tapParamName (i, "Resonance"),
            juce::NormalisableRange<float> (0.0f, 0.92f, 0.01f), 0.0f));

        layout.add (std::make_unique<ClapModAudioParameterFloat> (
            juce::ParameterID { tapParamId (i, "disp"), 1 }, tapParamName (i, "Dispersion"),
            juce::NormalisableRange<float> (0.0f, 1.0f, 0.01f), 0.0f));

        layout.add (std::make_unique<ClapModAudioParameterFloat> (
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

        layout.add (std::make_unique<juce::AudioParameterChoice> (
            juce::ParameterID { tapParamId (i, "modTarget"), 1 }, tapParamName (i, "Mod Target"),
            juce::StringArray { "Off", "LPF", "Pan", "Gain", "Pitch", "Disp" }, 0));

        layout.add (std::make_unique<juce::AudioParameterChoice> (
            juce::ParameterID { tapParamId (i, "modWave"), 1 }, tapParamName (i, "Mod Wave"),
            juce::StringArray { "Sine", "Tri", "Env", "S&H" }, 0));

        layout.add (std::make_unique<juce::AudioParameterFloat> (
            juce::ParameterID { tapParamId (i, "modRate"), 1 }, tapParamName (i, "Mod Rate"),
            juce::NormalisableRange<float> (0.05f, 12.0f, 0.01f, 0.42f), 1.2f));

        layout.add (std::make_unique<juce::AudioParameterFloat> (
            juce::ParameterID { tapParamId (i, "modDepth"), 1 }, tapParamName (i, "Mod Depth"),
            juce::NormalisableRange<float> (0.0f, 1.0f, 0.01f), 0.0f));

        layout.add (std::make_unique<ClapModAudioParameterFloat> (
            juce::ParameterID { tapParamId (i, "vstMix"), 1 }, tapParamName (i, "Plugin Mix"),
            juce::NormalisableRange<float> (0.0f, 1.0f, 0.01f), 1.0f));
    }

    return layout;
}

