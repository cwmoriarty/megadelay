#include "PedalRigs.h"
#include <juce_core/juce_core.h>

namespace PedalRigs
{
namespace
{
// Helper to build a RigDefinition concisely with full parameter & macro specs.
RigDefinition makeRig (const char* name,
                       const char* subtitle,
                       const char* category,
                       int routeMode,
                       int numTaps,
                       float timeMs,
                       float feedback,
                       float mix,
                       std::vector<RigParamInit> params,
                       RigMacroDef m0,
                       RigMacroDef m1,
                       RigMacroDef m2,
                       RigMacroDef m3)
{
    RigDefinition r;
    r.name = name;
    r.subtitle = subtitle;
    r.category = category;
    r.defaultRouteMode = routeMode;
    r.numTaps = numTaps;
    r.defaultTimeMs = timeMs;
    r.defaultFeedback = feedback;
    r.defaultMix = mix;
    r.params = std::move (params);
    r.macros = { std::move (m0), std::move (m1), std::move (m2), std::move (m3) };
    return r;
}

std::vector<RigDefinition> buildAllRigs()
{
    std::vector<RigDefinition> rigs;
    rigs.reserve (121);

    // =========================================================================
    // Indices 0..4: Original v1.6.1 Pedal Rigs (preserve order for compatibility)
    // =========================================================================

    // 0: Dual MN3005 BBD (Walrus Meraki-inspired)
    rigs.push_back (makeRig (
        "Dual MN3005 BBD",
        "Walrus Meraki-inspired dual analog stereo BBD",
        "Analog & BBD", 1, 2, 390.0f, 0.46f, 0.44f,
        {
            { "fbAllTaps", 0.0f }, { "fbComp", 1.0f },
            { "preampModel", 2.0f }, { "dacModel", 2.0f }, { "companderOn", 1.0f },
            { "stereoMode", 1.0f }, { "stereoWidth", 1.35f }, { "stereoRatio", 0.985f }, { "stereoSpreadMs", 9.0f },
            { "clockModWave", 1.0f }, { "clockModShape", 0.20f },
            { "tap0subdiv", 7.0f }, { "tap1subdiv", 8.0f },
            { "tap0pan", -0.78f }, { "tap1pan", 0.78f }, { "tap*loCut", 95.0f }
        },
        { "Swirl", "%", 0.48f, { { "clockModDepth", 0.0f, 0.72f, 1.2f, false }, { "clockModRate", 0.30f, 2.80f, 1.4f, false } } },
        { "Phase", "deg", 120.0f / 180.0f, { { "clockModStereoPhase", 0.0f, 180.0f, 1.0f, false } } },
        { "Tone", "%", 0.45f, { { "tap*hiCut", 1100.0f, 8800.0f, 1.8f, false }, { "tiltEqDb", -5.5f, 3.0f, 1.0f, false } } },
        { "Drive", "%", 0.35f, { { "preampDrive", 0.0f, 0.82f, 1.0f, false }, { "driveNoise", 0.0f, 0.22f, 1.3f, false } } }
    ));

    // 1: Cross-BBD Chaos (Flower Dahlia-inspired)
    rigs.push_back (makeRig (
        "Cross-BBD Chaos",
        "Flower Dahlia-inspired dual cross-mod BBD",
        "Analog & BBD", 1, 4, 360.0f, 0.56f, 0.46f,
        {
            { "fbAllTaps", 1.0f }, { "fbComp", 1.0f },
            { "preampModel", 2.0f }, { "preampDrive", 0.34f }, { "dacModel", 2.0f }, { "companderOn", 1.0f },
            { "stereoMode", 2.0f }, { "stereoWidth", 1.45f },
            { "clockModWave", 4.0f }, { "clockModStereoPhase", 180.0f },
            { "tap0subdiv", 5.0f }, { "tap1subdiv", 7.0f }, { "tap2subdiv", 8.0f }, { "tap3subdiv", 10.0f },
            { "tap0pan", -0.82f }, { "tap1pan", 0.82f }, { "tap2pan", -0.52f }, { "tap3pan", 0.52f },
            { "tap*loCut", 105.0f }
        },
        { "Cross", "%", 0.55f, { { "crossFeedback", 0.0f, 0.96f, 1.0f, false }, { "recPanAmt", 0.0f, 0.75f, 1.0f, false } } },
        { "Mod", "%", 0.48f, { { "clockModDepth", 0.0f, 0.80f, 1.1f, false }, { "clockModRate", 0.35f, 5.20f, 1.6f, false } } },
        { "Chaos", "%", 0.36f, { { "clockModShape", 0.0f, 1.0f, 1.0f, false }, { "selfFmAmt", 0.0f, 0.55f, 1.5f, false } } },
        { "Tone", "%", 0.46f, { { "tap*hiCut", 1200.0f, 9600.0f, 1.8f, false }, { "tiltEqDb", -6.0f, 3.5f, 1.0f, false } } }
    ));

    // 2: Dual Series Halo (Keeley Halo-inspired)
    rigs.push_back (makeRig (
        "Dual Series Halo",
        "Keeley Halo-inspired dual series Memory Man",
        "Analog & BBD", 2, 4, 440.0f, 0.54f, 0.45f,
        {
            { "fbAllTaps", 1.0f }, { "fbComp", 1.0f },
            { "preampModel", 2.0f }, { "dacModel", 2.0f }, { "eraMode", 1.0f }, { "companderOn", 1.0f },
            { "stereoMode", 0.0f }, { "stereoWidth", 1.38f }, { "stereoSpreadMs", 8.5f },
            { "clockModWave", 1.0f }, { "clockModShape", 0.10f }, { "clockModStereoPhase", 90.0f },
            { "tap0subdiv", 7.0f }, { "tap1subdiv", 8.0f }, { "tap2subdiv", 7.0f }, { "tap3subdiv", 8.0f },
            { "tap0pan", -0.60f }, { "tap1pan", 0.60f }, { "tap2pan", 0.34f }, { "tap3pan", -0.34f },
            { "tap*loCut", 120.0f }, { "tap*serial2xN", 1.0f }
        },
        { "Halo", "%", 0.50f, { { "echoDensity", 0.0f, 0.78f, 1.0f, false }, { "slurmAmt", 0.0f, 0.88f, 1.0f, false }, { "diffSize", 0.45f, 1.50f, 1.0f, false } } },
        { "Mod", "%", 0.44f, { { "clockModDepth", 0.0f, 0.65f, 1.1f, false }, { "clockModRate", 0.25f, 2.40f, 1.3f, false } } },
        { "Tone", "%", 0.48f, { { "tap*hiCut", 1400.0f, 10500.0f, 1.8f, false }, { "tiltEqDb", -6.5f, 2.5f, 1.0f, false } } },
        { "Drive", "%", 0.32f, { { "preampDrive", 0.0f, 0.78f, 1.0f, false }, { "tapeAge", 0.0f, 0.45f, 1.2f, false } } }
    ));

    // 3: Dark Oil Can (OBNE Black Fountain / Tel-Ray Oil Can-inspired)
    rigs.push_back (makeRig (
        "Dark Oil Can",
        "OBNE Black Fountain & Tel-Ray oil-can echo",
        "Modulation & Chaos", 0, 3, 410.0f, 0.52f, 0.48f,
        {
            { "fbAllTaps", 1.0f }, { "fbComp", 1.0f },
            { "preampModel", 3.0f }, { "dacModel", 9.0f }, { "eraMode", 1.0f },
            { "stereoMode", 0.0f }, { "stereoWidth", 1.12f },
            { "clockModWave", 5.0f }, { "clockModStereoPhase", 45.0f },
            { "tap0subdiv", 5.0f }, { "tap1subdiv", 8.0f }, { "tap2subdiv", 10.0f },
            { "tap0pan", -0.26f }, { "tap1pan", 0.26f }, { "tap2pan", 0.0f },
            { "tap*loCut", 140.0f }
        },
        { "Fluid", "%", 0.56f, { { "clockModDepth", 0.0f, 0.88f, 1.0f, false }, { "clockModShape", 0.10f, 0.95f, 1.0f, false }, { "clockModRate", 0.45f, 3.60f, 1.4f, false } } },
        { "Wah", "%", 0.42f, { { "sweepDepth", 0.0f, 0.78f, 1.0f, false }, { "sweepRateHz", 0.40f, 3.80f, 1.4f, false }, { "tap*res", 0.0f, 0.52f, 1.2f, false } } },
        { "Grit", "%", 0.38f, { { "preampDrive", 0.0f, 0.85f, 1.0f, false }, { "tapeAge", 0.0f, 0.82f, 1.0f, false }, { "burnTape", 0.0f, 0.30f, 1.5f, false } } },
        { "Tone", "%", 0.38f, { { "tap*hiCut", 850.0f, 5800.0f, 1.8f, false }, { "tiltEqDb", -8.0f, 1.5f, 1.0f, false } } }
    ));

    // 4: Multi-Tap Hazarai (EHX Stereo Memory Man w/ Hazarai-inspired)
    rigs.push_back (makeRig (
        "Multi-Tap Hazarai",
        "EHX Hazarai-inspired multi-tap & reverse",
        "Ambient, Pitch & Multi-Tap", 0, 6, 520.0f, 0.48f, 0.46f,
        {
            { "spacingMode", 1.0f }, { "fbAllTaps", 1.0f }, { "fbComp", 1.0f },
            { "preampModel", 0.0f }, { "preampDrive", 0.08f }, { "dacModel", 6.0f },
            { "stereoMode", 5.0f }, { "stereoWidth", 1.48f },
            { "clockModWave", 1.0f }, { "clockModRate", 0.65f }, { "clockModStereoPhase", 135.0f },
            { "tap*panAlt", 0.84f }, { "tap*loCut", 85.0f }
        },
        { "Decay", "%", 0.32f, { { "taper", -0.95f, 0.95f, 1.0f, false } } },
        { "Mod", "%", 0.42f, { { "tap*detune", 0.0f, 36.0f, 1.0f, true }, { "clockModDepth", 0.0f, 0.55f, 1.1f, false } } },
        { "Reverse", "%", 0.50f, { { "tap*revGrad", 0.0f, 1.0f, 1.0f, false }, { "tap*attack", 0.0f, 0.55f, 1.2f, false } } },
        { "Filter", "%", 0.62f, { { "tap*hiCut", 1100.0f, 18500.0f, 2.2f, false }, { "tiltEqDb", -7.0f, 5.0f, 1.0f, false } } }
    ));

    // =========================================================================
    // Phase 1: 41 Ready-Now README.md Platform Rigs (indices 5..45)
    // =========================================================================

    // --- Analog & BBD (5..13) ---

    // 5: DOD Rubberneck
    rigs.push_back (makeRig (
        "Rubberneck Analog",
        "DOD Rubberneck-inspired BBD with FX loop",
        "Analog & BBD", 0, 2, 370.0f, 0.48f, 0.42f,
        {
            { "fbAllTaps", 0.0f }, { "fbComp", 1.0f }, { "loopTopology", 0.0f },
            { "preampModel", 2.0f }, { "dacModel", 2.0f }, { "companderOn", 1.0f },
            { "clockModWave", 1.0f }, { "clockModShape", 0.12f }, { "clockModStereoPhase", 35.0f },
            { "tap0subdiv", 5.0f }, { "tap1subdiv", 8.0f },
            { "tap0pan", -0.20f }, { "tap1pan", 0.20f }, { "tap*loCut", 110.0f }
        },
        { "Gain", "%", 0.42f, { { "preampDrive", 0.0f, 0.90f, 1.0f, false }, { "driveNoise", 0.0f, 0.25f, 1.4f, false } } },
        { "Tone", "%", 0.40f, { { "tap*hiCut", 900.0f, 6800.0f, 1.8f, false }, { "tiltEqDb", -6.0f, 3.0f, 1.0f, false } } },
        { "Mod", "%", 0.36f, { { "clockModDepth", 0.0f, 0.72f, 1.1f, false }, { "clockModRate", 0.25f, 3.40f, 1.5f, false } } },
        { "Rubber", "%", 0.45f, { { "rubberSlewMs", 25.0f, 750.0f, 1.3f, false }, { "delaySlewMs", 15.0f, 420.0f, 1.4f, false } } }
    ));

    // 6: Electro-Harmonix Deluxe Memory Man / 16-Sec
    rigs.push_back (makeRig (
        "Vintage DMM Chorus",
        "EHX Deluxe Memory Man-inspired BBD chorus",
        "Analog & BBD", 0, 2, 420.0f, 0.44f, 0.44f,
        {
            { "fbAllTaps", 0.0f }, { "fbComp", 1.0f },
            { "preampModel", 2.0f }, { "dacModel", 2.0f }, { "companderOn", 1.0f }, { "eraMode", 1.0f },
            { "clockModWave", 1.0f }, { "clockModShape", 0.05f }, { "clockModStereoPhase", 60.0f },
            { "tap0subdiv", 8.0f }, { "tap1subdiv", 8.0f },
            { "tap0pan", -0.30f }, { "tap1pan", 0.30f }, { "stereoSpreadMs", 4.5f }, { "tap*loCut", 100.0f }
        },
        { "Chorus", "%", 0.46f, { { "clockModDepth", 0.0f, 0.65f, 1.1f, false }, { "clockModRate", 0.35f, 4.50f, 1.7f, false } } },
        { "Drive", "%", 0.38f, { { "preampDrive", 0.0f, 0.88f, 1.0f, false } } },
        { "Tone", "%", 0.42f, { { "tap*hiCut", 1000.0f, 7200.0f, 1.8f, false }, { "tiltEqDb", -5.0f, 2.0f, 1.0f, false } } },
        { "Age", "%", 0.28f, { { "tapeAge", 0.0f, 0.65f, 1.1f, false }, { "driveNoise", 0.0f, 0.32f, 1.2f, false } } }
    ));

    // 7: Fairfield Circuitry Meet Maude
    rigs.push_back (makeRig (
        "Meet Maude Dark BBD",
        "Fairfield Meet Maude-inspired dark random BBD",
        "Analog & BBD", 0, 2, 430.0f, 0.48f, 0.42f,
        {
            { "fbAllTaps", 0.0f }, { "fbComp", 1.0f },
            { "preampModel", 3.0f }, { "dacModel", 2.0f }, { "eraMode", 1.0f }, { "companderOn", 1.0f },
            { "clockModWave", 2.0f }, { "clockModGlide", 90.0f }, { "clockModStereoPhase", 40.0f },
            { "tap0subdiv", 8.0f }, { "tap1subdiv", 8.0f },
            { "tap0pan", -0.18f }, { "tap1pan", 0.18f }, { "tap*loCut", 130.0f }, { "tap*gain", 0.65f }
        },
        { "Drift", "%", 0.52f, { { "clockModDepth", 0.0f, 0.85f, 1.1f, false }, { "clockModRate", 0.20f, 4.80f, 1.6f, false } } },
        { "Random", "%", 0.45f, { { "clockModRand", 0.0f, 0.85f, 1.0f, false }, { "clockModGlide", 18.0f, 260.0f, 1.2f, false } } },
        { "Tone", "%", 0.28f, { { "tap*hiCut", 650.0f, 4800.0f, 1.8f, false }, { "tiltEqDb", -8.0f, 1.0f, 1.0f, false } } },
        { "Grit", "%", 0.32f, { { "preampDrive", 0.0f, 0.85f, 1.0f, false }, { "driveNoise", 0.0f, 0.35f, 1.2f, false } } }
    ));

    // 8: Electronic Audio Experiments Sending V2
    rigs.push_back (makeRig (
        "Sending V2 Chaos",
        "EAE Sending V2-inspired preamp & Lorenz BBD",
        "Analog & BBD", 0, 3, 400.0f, 0.52f, 0.44f,
        {
            { "fbAllTaps", 1.0f }, { "fbComp", 1.0f },
            { "preampModel", 2.0f }, { "dacModel", 2.0f }, { "companderOn", 1.0f },
            { "clockModWave", 3.0f }, { "clockModStereoPhase", 75.0f },
            { "tap0subdiv", 5.0f }, { "tap1subdiv", 8.0f }, { "tap2subdiv", 10.0f },
            { "tap*panAlt", 0.55f }, { "tap*loCut", 95.0f }
        },
        { "Preamp", "%", 0.45f, { { "preampDrive", 0.0f, 0.92f, 1.0f, false } } },
        { "Chaos", "%", 0.48f, { { "clockModDepth", 0.0f, 0.82f, 1.1f, false }, { "clockModRate", 0.25f, 6.00f, 1.7f, false } } },
        { "HiCut", "%", 0.48f, { { "tap*hiCut", 1000.0f, 9200.0f, 1.9f, false } } },
        { "LoCut", "%", 0.24f, { { "tap*loCut", 35.0f, 650.0f, 1.8f, false }, { "tiltEqDb", -4.0f, 4.0f, 1.0f, false } } }
    ));

    // 9: T-Rex Replica
    rigs.push_back (makeRig (
        "Replica Warm Tap",
        "T-Rex Replica-inspired warm brown-tone tap",
        "Analog & BBD", 0, 2, 410.0f, 0.42f, 0.40f,
        {
            { "fbAllTaps", 0.0f }, { "fbComp", 1.0f },
            { "preampModel", 3.0f }, { "dacModel", 2.0f }, { "eraMode", 1.0f },
            { "clockModWave", 1.0f },
            { "tap0subdiv", 7.0f }, { "tap1subdiv", 8.0f },
            { "tap0pan", -0.22f }, { "tap1pan", 0.22f }, { "tap*loCut", 115.0f }
        },
        { "Brown", "%", 0.36f, { { "tap*hiCut", 950.0f, 7800.0f, 1.8f, false }, { "tiltEqDb", -6.0f, 2.0f, 1.0f, false } } },
        { "Warmth", "%", 0.42f, { { "preampDrive", 0.0f, 0.72f, 1.0f, false }, { "tapeAge", 0.0f, 0.45f, 1.2f, false } } },
        { "Spread", "%", 0.35f, { { "stereoSpreadMs", 0.0f, 22.0f, 1.0f, false }, { "stereoWidth", 0.6f, 1.5f, 1.0f, false } } },
        { "Mod", "%", 0.22f, { { "clockModDepth", 0.0f, 0.45f, 1.1f, false } } }
    ));

    // 10: Erica Synths Zen Delay
    rigs.push_back (makeRig (
        "Zen Tube Filter",
        "Erica Zen Delay-inspired tube & 24dB filter",
        "Analog & BBD", 1, 3, 350.0f, 0.44f, 0.44f,
        {
            { "fbAllTaps", 1.0f }, { "fbComp", 1.0f },
            { "preampModel", 3.0f }, { "dacModel", 1.0f }, { "stereoMode", 1.0f },
            { "tap0subdiv", 5.0f }, { "tap1subdiv", 7.0f }, { "tap2subdiv", 8.0f },
            { "tap*fltMode", 1.0f }, { "tap*panAlt", 0.65f }, { "tap*loCut", 80.0f }, { "tap*gain", 0.64f }
        },
        { "Tube", "%", 0.36f, { { "preampDrive", 0.0f, 0.96f, 1.0f, false } } },
        { "Cutoff", "%", 0.50f, { { "tap*hiCut", 320.0f, 14000.0f, 2.2f, false } } },
        { "Res", "%", 0.26f, { { "tap*res", 0.0f, 0.78f, 1.1f, false } } },
        { "Dub", "%", 0.25f, { { "crossFeedback", 0.0f, 0.85f, 1.0f, false }, { "stereoWidth", 0.8f, 1.75f, 1.0f, false } } }
    ));

    // 11: Dynacord VRS23 / TAM21
    rigs.push_back (makeRig (
        "VRS23 Matrix Flange",
        "Dynacord VRS23/TAM21-inspired vertical BBD",
        "Analog & BBD", 0, 4, 240.0f, 0.52f, 0.48f,
        {
            { "fbAllTaps", 1.0f }, { "fbComp", 1.0f },
            { "preampModel", 2.0f }, { "dacModel", 2.0f }, { "companderOn", 1.0f },
            { "spectralModMode", 4.0f }, // VrtBBD
            { "tap0subdiv", 2.0f }, { "tap1subdiv", 5.0f }, { "tap2subdiv", 7.0f }, { "tap3subdiv", 8.0f },
            { "tap*panAlt", 0.72f }, { "tap*loCut", 110.0f }
        },
        { "Matrix", "%", 0.62f, { { "spectralModDepth", 0.0f, 1.0f, 1.0f, false }, { "spectralModFb", -0.75f, 0.78f, 1.0f, false } } },
        { "Rate", "%", 0.42f, { { "spectralModRate", 0.08f, 3.20f, 1.6f, false } } },
        { "Smear", "%", 0.35f, { { "echoDensity", 0.0f, 0.65f, 1.0f, false }, { "slurmAmt", 0.0f, 0.60f, 1.0f, false } } },
        { "Tone", "%", 0.44f, { { "tap*hiCut", 1200.0f, 9500.0f, 1.8f, false } } }
    ));

    // 12: Marshall Electronic Time Modulator 5002
    rigs.push_back (makeRig (
        "Time Modulator TZ",
        "Marshall 5002-inspired through-zero BBD flange",
        "Analog & BBD", 0, 2, 180.0f, 0.46f, 0.50f,
        {
            { "fbAllTaps", 0.0f }, { "fbComp", 1.0f },
            { "preampModel", 2.0f }, { "dacModel", 2.0f },
            { "spectralModMode", 3.0f }, // TZFlng
            { "tap0subdiv", 5.0f }, { "tap1subdiv", 8.0f },
            { "tap0pan", -0.60f }, { "tap1pan", 0.60f }, { "tap*loCut", 85.0f }, { "tap*gain", 1.25f }
        },
        { "Depth", "%", 0.68f, { { "spectralModDepth", 0.0f, 1.0f, 1.0f, false } } },
        { "Rate", "%", 0.36f, { { "spectralModRate", 0.05f, 3.80f, 1.8f, false } } },
        { "Regen", "bipolar", 0.72f, { { "spectralModFb", -0.88f, 0.88f, 1.0f, false }, { "fbPolarity", -1.0f, 1.0f, 1.0f, false } } },
        { "Width", "%", 0.65f, { { "stereoWidth", 0.2f, 1.85f, 1.0f, false }, { "tap*hiCut", 1800.0f, 14000.0f, 1.8f, false } } }
    ));

    // 13: Roland Dimension D SDD-320
    rigs.push_back (makeRig (
        "Dimension D Space",
        "Roland SDD-320-inspired motionless BBD chorus",
        "Analog & BBD", 0, 2, 42.0f, 0.14f, 0.48f,
        {
            { "fbAllTaps", 0.0f }, { "preampModel", 0.0f }, { "dacModel", 2.0f }, { "companderOn", 1.0f },
            { "stereoMode", 5.0f }, // Dim-W
            { "clockModWave", 1.0f }, { "clockModRate", 0.48f }, { "clockModStereoPhase", 180.0f },
            { "tap0subdiv", 8.0f }, { "tap1subdiv", 8.0f },
            { "tap0pan", -0.85f }, { "tap1pan", 0.85f }, { "tap*loCut", 70.0f }, { "tap*gain", 1.20f }
        },
        { "Mode", "%", 0.58f, { { "stereoWidth", 0.40f, 1.95f, 1.0f, false }, { "clockModDepth", 0.05f, 0.42f, 1.0f, false } } },
        { "Spread", "%", 0.42f, { { "stereoSpreadMs", 0.0f, 24.0f, 1.0f, false } } },
        { "Detune", "%", 0.30f, { { "tap*detune", 0.0f, 18.0f, 1.0f, true } } },
        { "Tone", "%", 0.65f, { { "tap*hiCut", 2200.0f, 16000.0f, 1.9f, false }, { "tiltEqDb", -4.0f, 4.0f, 1.0f, false } } }
    ));

    // --- Tape & Drum (14..21) ---

    // 14: Binson Echorec
    rigs.push_back (makeRig (
        "Echorec 4-Head Drum",
        "Binson Echorec-inspired 4-head magnetic drum",
        "Tape & Drum", 0, 4, 420.0f, 0.62f, 0.46f,
        {
            { "fbAllTaps", 1.0f }, { "fbComp", 1.0f },
            { "preampModel", 3.0f }, { "dacModel", 1.0f }, { "eraMode", 1.0f }, { "clockModWave", 1.0f },
            { "tap0subdiv", 2.0f }, { "tap1subdiv", 5.0f }, { "tap2subdiv", 7.0f }, { "tap3subdiv", 8.0f },
            { "tap*panAlt", 0.42f }, { "tap*loCut", 125.0f }
        },
        { "Swell", "%", 0.54f, { { "echorecSwellAmt", 0.0f, 0.92f, 1.0f, false }, { "echoDensity", 0.0f, 0.72f, 1.0f, false }, { "taper", -0.60f, 0.40f, 1.0f, false } } },
        { "Tube", "%", 0.42f, { { "preampDrive", 0.0f, 0.85f, 1.0f, false }, { "tapeAge", 0.0f, 0.55f, 1.1f, false } } },
        { "Tone", "%", 0.42f, { { "tap*hiCutDarken", 1200.0f, 7500.0f, 1.8f, false }, { "tiltEqDb", -6.0f, 2.5f, 1.0f, false } } },
        { "Wow", "%", 0.28f, { { "clockModDepth", 0.0f, 0.48f, 1.2f, false }, { "clockModRate", 0.35f, 2.10f, 1.2f, false } } }
    ));

    // 15: Watkins / WEM Copicat
    rigs.push_back (makeRig (
        "Copicat 3-Head Loop",
        "Watkins WEM Copicat-inspired endless tape loop",
        "Tape & Drum", 0, 3, 380.0f, 0.54f, 0.44f,
        {
            { "fbAllTaps", 1.0f }, { "fbComp", 1.0f },
            { "preampModel", 3.0f }, { "dacModel", 1.0f }, { "eraMode", 1.0f }, { "clockModWave", 2.0f },
            { "tap0subdiv", 2.0f }, { "tap1subdiv", 5.0f }, { "tap2subdiv", 8.0f },
            { "tap0pan", -0.20f }, { "tap1pan", 0.0f }, { "tap2pan", 0.20f }, { "tap*loCut", 130.0f }
        },
        { "Splice", "%", 0.44f, { { "spliceClick", 0.0f, 0.90f, 1.0f, false }, { "tapeAge", 0.05f, 0.78f, 1.0f, false } } },
        { "Drive", "%", 0.38f, { { "preampDrive", 0.0f, 0.82f, 1.0f, false }, { "driveNoise", 0.0f, 0.35f, 1.2f, false } } },
        { "Flutter", "%", 0.36f, { { "clockModDepth", 0.0f, 0.55f, 1.1f, false }, { "clockModRate", 0.60f, 5.00f, 1.5f, false } } },
        { "Tone", "%", 0.38f, { { "tap*hiCutDarken", 1100.0f, 6500.0f, 1.8f, false } } }
    ));

    // 16: Universal Audio Starlight / Echoplex EP-III
    rigs.push_back (makeRig (
        "Echoplex EP-3 Tape",
        "Echoplex EP-3-inspired FET preamp tape echo",
        "Tape & Drum", 0, 2, 340.0f, 0.44f, 0.40f,
        {
            { "fbAllTaps", 0.0f }, { "fbComp", 1.0f },
            { "preampModel", 1.0f }, { "dacModel", 1.0f }, { "eraMode", 1.0f }, { "clockModWave", 1.0f },
            { "tap0subdiv", 5.0f }, { "tap1subdiv", 8.0f },
            { "tap0pan", -0.15f }, { "tap1pan", 0.15f }, { "tap*loCut", 105.0f }
        },
        { "Preamp", "%", 0.48f, { { "preampDrive", 0.0f, 0.90f, 1.0f, false } } },
        { "Age", "%", 0.40f, { { "tapeAge", 0.0f, 0.88f, 1.0f, false }, { "driveNoise", 0.0f, 0.32f, 1.2f, false } } },
        { "Wow", "%", 0.30f, { { "clockModDepth", 0.0f, 0.52f, 1.1f, false }, { "clockModRate", 0.35f, 2.60f, 1.4f, false } } },
        { "Tone", "%", 0.46f, { { "tap*hiCutDarken", 1200.0f, 8200.0f, 1.8f, false }, { "tiltEqDb", -5.0f, 3.0f, 1.0f, false } } }
    ));

    // 17: Strymon Volante / El Capistan / DIG
    rigs.push_back (makeRig (
        "Volante Drum & Tape",
        "Strymon Volante/El Capistan-inspired 4-head",
        "Tape & Drum", 0, 4, 460.0f, 0.54f, 0.45f,
        {
            { "fbAllTaps", 1.0f }, { "fbComp", 1.0f },
            { "preampModel", 4.0f }, { "dacModel", 1.0f }, { "clockModWave", 2.0f },
            { "stereoMode", 0.0f }, { "stereoWidth", 1.32f },
            { "tap0subdiv", 2.0f }, { "tap1subdiv", 5.0f }, { "tap2subdiv", 7.0f }, { "tap3subdiv", 8.0f },
            { "tap*panAlt", 0.72f }, { "tap*loCut", 95.0f }
        },
        { "Mech", "%", 0.38f, { { "tapeAge", 0.0f, 0.85f, 1.0f, false }, { "clockModDepth", 0.0f, 0.48f, 1.1f, false } } },
        { "Wear", "%", 0.42f, { { "tap*hiCutDarken", 1100.0f, 9200.0f, 1.9f, false }, { "preampDrive", 0.05f, 0.78f, 1.0f, false } } },
        { "Spring", "%", 0.34f, { { "echoDensity", 0.0f, 0.72f, 1.0f, false }, { "diffSize", 0.45f, 1.35f, 1.0f, false } } },
        { "Spacing", "%", 0.50f, { { "tapSkew", -0.75f, 0.75f, 1.0f, false }, { "stereoRatio", 0.618f, 1.0f, 1.0f, false } } }
    ));

    // 18: Demedash Effects T-120 Videotape Echo
    rigs.push_back (makeRig (
        "T-120 Videotape",
        "Demedash T-120-inspired VHS scrape & glide",
        "Tape & Drum", 0, 2, 390.0f, 0.50f, 0.46f,
        {
            { "fbAllTaps", 0.0f }, { "fbComp", 1.0f },
            { "preampModel", 4.0f }, { "dacModel", 1.0f }, { "wetPhaseMode", 2.0f }, // Dry+-Wet
            { "clockModWave", 1.0f }, { "clockModStereoPhase", 90.0f },
            { "tap0subdiv", 8.0f }, { "tap1subdiv", 10.0f },
            { "tap0pan", -0.35f }, { "tap1pan", 0.35f }, { "tap*loCut", 110.0f }
        },
        { "Tape", "%", 0.54f, { { "vhsScrape", 0.0f, 0.92f, 1.0f, false }, { "tapeAge", 0.0f, 0.75f, 1.1f, false } } },
        { "Glide", "%", 0.48f, { { "clockModDepth", 0.0f, 0.78f, 1.1f, false }, { "clockModGlide", 12.0f, 340.0f, 1.3f, false } } },
        { "Random", "%", 0.52f, { { "clockModRand", 0.0f, 1.0f, 1.0f, false }, { "clockModShape", 0.0f, 1.0f, 1.0f, false } } },
        { "Quality", "%", 0.40f, { { "tap*hiCut", 900.0f, 7600.0f, 1.8f, false }, { "driveNoise", 0.0f, 0.38f, 1.2f, false } } }
    ));

    // 19: Soundtoys EchoBoy / Ampex ATR-102
    rigs.push_back (makeRig (
        "EchoBoy Studio Tape",
        "Soundtoys EchoBoy/ATR-102-inspired groove tape",
        "Tape & Drum", 0, 4, 440.0f, 0.46f, 0.42f,
        {
            { "fbAllTaps", 1.0f }, { "fbComp", 1.0f },
            { "preampModel", 4.0f }, { "dacModel", 1.0f }, { "accentCurve", 1.0f }, // Downbt
            { "tap0subdiv", 2.0f }, { "tap1subdiv", 5.0f }, { "tap2subdiv", 7.0f }, { "tap3subdiv", 8.0f },
            { "tap*panAlt", 0.58f }, { "tap*loCut", 90.0f }
        },
        { "Groove", "bipolar", 0.64f, { { "grooveSwing", -0.80f, 0.80f, 1.0f, false } } },
        { "Feel", "bipolar", 0.58f, { { "grooveFeel", -0.75f, 0.75f, 1.0f, false } } },
        { "Accent", "%", 0.45f, { { "accentDepth", 0.0f, 0.90f, 1.0f, false } } },
        { "Sat", "%", 0.44f, { { "preampDrive", 0.0f, 0.85f, 1.0f, false }, { "tap*hiCut", 1500.0f, 11500.0f, 1.8f, false } } }
    ));

    // 20: Ezhi & Aka Tape T / Moomindrone T
    rigs.push_back (makeRig (
        "Tape T Burned Oxide",
        "Ezhi & Aka Tape T-inspired burned oxide & trem",
        "Tape & Drum", 0, 3, 410.0f, 0.56f, 0.48f,
        {
            { "fbAllTaps", 1.0f }, { "fbComp", 1.0f },
            { "preampModel", 4.0f }, { "dacModel", 1.0f }, { "eraMode", 1.0f },
            { "clockModWave", 4.0f }, { "clockModStereoPhase", 110.0f },
            { "tap0subdiv", 5.0f }, { "tap1subdiv", 8.0f }, { "tap2subdiv", 10.0f },
            { "tap*panAlt", 0.48f }, { "tap*loCut", 120.0f }, { "tap*gain", 1.22f }
        },
        { "Burn", "%", 0.56f, { { "burnTape", 0.0f, 0.96f, 1.0f, false }, { "tapeAge", 0.10f, 0.88f, 1.0f, false } } },
        { "RevTrem", "%", 0.48f, { { "revTremAmt", 0.0f, 0.95f, 1.0f, false } } },
        { "Wobble", "%", 0.52f, { { "clockModDepth", 0.0f, 0.85f, 1.0f, false }, { "clockModShape", 0.0f, 1.0f, 1.0f, false } } },
        { "Tone", "%", 0.34f, { { "tap*hiCut", 850.0f, 5800.0f, 1.8f, false }, { "vhsScrape", 0.0f, 0.55f, 1.2f, false } } }
    ));

    // 21: Pladask Elektrisk Tåken
    rigs.push_back (makeRig (
        "Taken Direct Loop",
        "Pladask Taken-inspired direct loop & warble",
        "Tape & Drum", 0, 2, 460.0f, 0.54f, 0.46f,
        {
            { "fbAllTaps", 0.0f }, { "fbComp", 1.0f }, { "loopTopology", 1.0f }, // Direct loop
            { "preampModel", 4.0f }, { "dacModel", 8.0f }, // PT2399
            { "clockModWave", 2.0f }, { "overModScale", 1.0f }, // 4X OverMod
            { "tap0subdiv", 7.0f }, { "tap1subdiv", 8.0f },
            { "tap0pan", -0.45f }, { "tap1pan", 0.45f }, { "tap*loCut", 110.0f }
        },
        { "Warble", "%", 0.50f, { { "clockModDepth", 0.0f, 0.78f, 1.2f, false }, { "clockModRate", 0.25f, 5.50f, 1.6f, false } } },
        { "Random", "%", 0.54f, { { "clockModRand", 0.0f, 0.95f, 1.0f, false }, { "clockModGlide", 15.0f, 260.0f, 1.3f, false } } },
        { "Tone", "%", 0.40f, { { "tap*hiCut", 900.0f, 7000.0f, 1.8f, false } } },
        { "Grit", "%", 0.36f, { { "preampDrive", 0.0f, 0.75f, 1.0f, false }, { "degradeAmt", 0.0f, 0.42f, 1.4f, false } } }
    ));

    // --- Digital & Studio Rack (22..32) ---

    // 22: Lexicon Prime Time / PCM 70 / 224 / 480L
    rigs.push_back (makeRig (
        "Prime Time 12-Bit",
        "Lexicon Prime Time/PCM 70-inspired 12-bit rack",
        "Digital & Studio Rack", 0, 4, 480.0f, 0.48f, 0.44f,
        {
            { "fbAllTaps", 1.0f }, { "fbComp", 1.0f },
            { "preampModel", 0.0f }, { "dacModel", 3.0f }, { "clockMult", 1.0f }, // 12-Bit + 2X
            { "stereoWidth", 1.35f },
            { "tap0subdiv", 5.0f }, { "tap1subdiv", 7.0f }, { "tap2subdiv", 8.0f }, { "tap3subdiv", 10.0f },
            { "tap*panAlt", 0.78f }, { "tap1phase", 1.0f }, { "tap*loCut", 80.0f }
        },
        { "VCO", "%", 0.75f, { { "vcoFactor", 0.25f, 1.25f, 1.0f, false } } },
        { "Diffuse", "%", 0.44f, { { "echoDensity", 0.0f, 0.85f, 1.0f, false }, { "diffSize", 0.40f, 1.65f, 1.0f, false } } },
        { "RecPan", "bipolar", 0.65f, { { "recPanAmt", -0.85f, 0.85f, 1.0f, false } } },
        { "Filter", "%", 0.56f, { { "tap*hiCut", 1400.0f, 13000.0f, 1.9f, false } } }
    ));

    // 23: Korg SDD-3000
    rigs.push_back (makeRig (
        "SDD-3000 Preamp",
        "Korg SDD-3000-inspired hot preamp & sweep mod",
        "Digital & Studio Rack", 1, 2, 375.0f, 0.46f, 0.44f,
        {
            { "fbAllTaps", 0.0f }, { "fbComp", 1.0f },
            { "preampModel", 1.0f }, { "dacModel", 3.0f }, { "stereoMode", 1.0f },
            { "clockModWave", 1.0f }, { "clockModStereoPhase", 90.0f },
            { "tap0subdiv", 7.0f }, { "tap1subdiv", 8.0f },
            { "tap0pan", -0.75f }, { "tap1pan", 0.75f }, { "tap*loCut", 120.0f }
        },
        { "Preamp", "%", 0.52f, { { "preampDrive", 0.0f, 0.92f, 1.0f, false } } },
        { "Mod", "%", 0.44f, { { "clockModDepth", 0.0f, 0.72f, 1.1f, false }, { "clockModRate", 0.20f, 4.00f, 1.5f, false } } },
        { "Sweep", "%", 0.34f, { { "sweepDepth", 0.0f, 0.75f, 1.0f, false }, { "sweepRateHz", 0.25f, 3.20f, 1.5f, false } } },
        { "HiCut", "%", 0.58f, { { "tap*hiCut", 1600.0f, 14500.0f, 1.9f, false } } }
    ));

    // 24: TC Electronic 2290 / Flashback
    rigs.push_back (makeRig (
        "2290 Dynamic Duck",
        "TC 2290/Flashback-inspired ducked stereo rack",
        "Digital & Studio Rack", 0, 2, 400.0f, 0.46f, 0.44f,
        {
            { "fbAllTaps", 0.0f }, { "fbComp", 1.0f },
            { "preampModel", 0.0f }, { "dacModel", 6.0f }, // 18-Bit
            { "stereoMode", 4.0f }, { "stereoWidth", 1.40f }, // Haas
            { "tap0subdiv", 7.0f }, { "tap1subdiv", 8.0f },
            { "tap0pan", -0.72f }, { "tap1pan", 0.72f }, { "tap1phase", 1.0f }, { "tap*loCut", 85.0f }, { "tap*gain", 1.15f }
        },
        { "Duck", "%", 0.58f, { { "duck", 0.0f, 0.95f, 1.0f, false } } },
        { "PanMod", "%", 0.36f, { { "autopanDepth", 0.0f, 0.85f, 1.0f, false }, { "autopanRateHz", 0.20f, 3.50f, 1.5f, false } } },
        { "Mash", "%", 0.0f, { { "mashAmount", 0.0f, 1.0f, 1.0f, false } } },
        { "Tone", "%", 0.72f, { { "tap*hiCut", 2200.0f, 18000.0f, 2.0f, false } } }
    ));

    // 25: Boss TE-2 / SDE-3000
    rigs.push_back (makeRig (
        "SDE-3000 & Tera",
        "Boss SDE-3000 & TE-2-inspired warm dispersion",
        "Digital & Studio Rack", 1, 4, 420.0f, 0.50f, 0.44f,
        {
            { "fbAllTaps", 1.0f }, { "fbComp", 1.0f },
            { "preampModel", 0.0f }, { "dacModel", 3.0f }, { "stereoMode", 1.0f }, { "stereoWidth", 1.38f }, { "clockModWave", 1.0f },
            { "tap0subdiv", 5.0f }, { "tap1subdiv", 7.0f }, { "tap2subdiv", 8.0f }, { "tap3subdiv", 10.0f },
            { "tap*panAlt", 0.76f }, { "tap*loCut", 90.0f }
        },
        { "Spread", "%", 0.56f, { { "tap*disp", 0.0f, 0.92f, 1.0f, false }, { "stereoSpreadMs", 0.0f, 24.0f, 1.0f, false } } },
        { "Mod", "%", 0.36f, { { "clockModDepth", 0.0f, 0.55f, 1.1f, false }, { "clockModStereoPhase", 0.0f, 150.0f, 1.0f, false } } },
        { "Tone", "%", 0.52f, { { "tap*hiCut", 1500.0f, 12500.0f, 1.8f, false } } },
        { "Swell", "%", 0.25f, { { "tap*attack", 0.0f, 0.75f, 1.2f, false } } }
    ));

    // 26: Sony DPS-D7 Digital Delay
    rigs.push_back (makeRig (
        "DPS-D7 Surgical EQ",
        "Sony DPS-D7-inspired high-Q EQ & autopan rack",
        "Digital & Studio Rack", 0, 4, 430.0f, 0.54f, 0.46f,
        {
            { "fbAllTaps", 1.0f }, { "fbComp", 1.0f },
            { "preampModel", 0.0f }, { "dacModel", 6.0f },
            { "fbEqGainDb", 7.5f },
            { "tap0subdiv", 5.0f }, { "tap1subdiv", 7.0f }, { "tap2subdiv", 8.0f }, { "tap3subdiv", 10.0f },
            { "tap*panAlt", 0.68f }, { "tap*loCut", 80.0f }
        },
        { "EqFreq", "%", 0.44f, { { "fbEqFreq", 120.0f, 8500.0f, 2.2f, false } } },
        { "EqQ", "%", 0.52f, { { "fbEqQ", 0.6f, 22.0f, 2.2f, false } } },
        { "EqGain", "bipolar", 0.74f, { { "fbEqGainDb", -14.0f, 14.0f, 1.0f, false } } },
        { "AutoPan", "%", 0.55f, { { "autopanDepth", 0.0f, 0.95f, 1.0f, false }, { "autopanRateHz", 0.20f, 4.50f, 1.5f, false } } }
    ));

    // 27: Alesis Quadraverb / Midiverb
    rigs.push_back (makeRig (
        "Quadraverb 10-Bit",
        "Alesis Quadraverb-inspired 10-bit swell echo",
        "Digital & Studio Rack", 0, 6, 480.0f, 0.52f, 0.48f,
        {
            { "spacingMode", 1.0f }, { "fbAllTaps", 1.0f }, { "fbComp", 1.0f },
            { "preampModel", 0.0f }, { "dacModel", 4.0f }, // 10-Bit
            { "stereoWidth", 1.42f },
            { "tap*panAlt", 0.80f }, { "tap*loCut", 110.0f }
        },
        { "Swell", "%", 0.52f, { { "tap*attack", 0.0f, 0.88f, 1.1f, false }, { "inputSwell", 0.0f, 0.65f, 1.1f, false } } },
        { "AutoPan", "%", 0.46f, { { "autopanDepth", 0.0f, 0.90f, 1.0f, false }, { "autopanRateHz", 0.25f, 3.80f, 1.5f, false } } },
        { "Diffuse", "%", 0.42f, { { "echoDensity", 0.0f, 0.78f, 1.0f, false } } },
        { "Tone", "%", 0.48f, { { "tap*hiCut", 1200.0f, 10500.0f, 1.9f, false } } }
    ));

    // 28: DeltaLab Effectron II (ADM)
    rigs.push_back (makeRig (
        "Effectron II ADM",
        "DeltaLab Effectron II-inspired 1-bit ADM rack",
        "Digital & Studio Rack", 0, 2, 340.0f, 0.50f, 0.46f,
        {
            { "fbAllTaps", 0.0f }, { "fbComp", 1.0f },
            { "preampModel", 0.0f }, { "dacModel", 5.0f }, // ADM 1-bit
            { "wetPhaseMode", 1.0f }, // InvBoth
            { "clockModWave", 1.0f }, { "clockModStereoPhase", 90.0f },
            { "tap0subdiv", 5.0f }, { "tap1subdiv", 8.0f },
            { "tap0pan", -0.55f }, { "tap1pan", 0.55f }, { "tap*loCut", 95.0f }
        },
        { "VCO", "%", 0.72f, { { "vcoFactor", 0.25f, 1.25f, 1.0f, false } } },
        { "Mod", "%", 0.44f, { { "clockModDepth", 0.0f, 0.78f, 1.1f, false }, { "clockModRate", 0.25f, 5.50f, 1.6f, false } } },
        { "Crunch", "%", 0.36f, { { "degradeAmt", 0.0f, 0.65f, 1.3f, false }, { "preampDrive", 0.0f, 0.65f, 1.0f, false } } },
        { "Filter", "%", 0.50f, { { "tap*hiCut", 1000.0f, 11000.0f, 1.9f, false } } }
    ));

    // 29: Eventide H910/H949 / H3000 / UltraTap
    rigs.push_back (makeRig (
        "H3000 UltraTap",
        "Eventide H3000/UltraTap-inspired micro-pitch",
        "Digital & Studio Rack", 0, 8, 500.0f, 0.44f, 0.48f,
        {
            { "fbAllTaps", 1.0f }, { "fbComp", 1.0f },
            { "preampModel", 0.0f }, { "dacModel", 6.0f }, { "stereoWidth", 1.50f },
            { "tap*panAlt", 0.88f }, { "tap*loCut", 90.0f }
        },
        { "Detune", "%", 0.44f, { { "tap*detune", 0.0f, 38.0f, 1.0f, true } } },
        { "Taper", "bipolar", 0.38f, { { "taper", -0.95f, 0.95f, 1.0f, false } } },
        { "Slurm", "%", 0.48f, { { "slurmAmt", 0.0f, 0.92f, 1.0f, false }, { "echoDensity", 0.0f, 0.68f, 1.0f, false } } },
        { "Spread", "%", 0.60f, { { "tapSpread", 0.15f, 1.0f, 1.0f, false }, { "tapSkew", -0.65f, 0.65f, 1.0f, false } } }
    ));

    // 30: Empress Effects Echosystem
    rigs.push_back (makeRig (
        "Echosystem Dual",
        "Empress Echosystem-inspired dual-engine 2xN",
        "Digital & Studio Rack", 2, 4, 420.0f, 0.52f, 0.45f,
        {
            { "fbAllTaps", 1.0f }, { "fbComp", 1.0f },
            { "preampModel", 4.0f }, { "dacModel", 1.0f }, { "clockModWave", 1.0f },
            { "stereoWidth", 1.38f }, { "stereoRatio", 0.75f },
            { "tap0subdiv", 5.0f }, { "tap1subdiv", 7.0f }, { "tap2subdiv", 8.0f }, { "tap3subdiv", 10.0f },
            { "tap*panAlt", 0.76f }, { "tap*serial2xN", 1.0f }, { "tap*loCut", 95.0f }
        },
        { "Thing1", "%", 0.42f, { { "clockModDepth", 0.0f, 0.65f, 1.1f, false }, { "clockModStereoPhase", 0.0f, 160.0f, 1.0f, false } } },
        { "Thing2", "%", 0.40f, { { "echoDensity", 0.0f, 0.75f, 1.0f, false }, { "slurmAmt", 0.0f, 0.70f, 1.0f, false } } },
        { "Tone", "%", 0.52f, { { "tap*hiCut", 1300.0f, 14000.0f, 1.9f, false }, { "tiltEqDb", -6.0f, 4.0f, 1.0f, false } } },
        { "Drive", "%", 0.30f, { { "preampDrive", 0.0f, 0.78f, 1.0f, false }, { "tapeAge", 0.0f, 0.55f, 1.1f, false } } }
    ));

    // 31: Line 6 DL4 / Echo Pro
    rigs.push_back (makeRig (
        "DL4 Sweep & Euclid",
        "Line 6 DL4/Echo Pro-inspired CrissX sweep",
        "Digital & Studio Rack", 1, 4, 410.0f, 0.52f, 0.46f,
        {
            { "spacingMode", 3.0f }, { "fbAllTaps", 1.0f }, { "fbComp", 1.0f }, // Euclid
            { "preampModel", 0.0f }, { "dacModel", 3.0f }, { "stereoMode", 2.0f }, // CrissX
            { "tap*panAlt", 0.78f }, { "tap*loCut", 100.0f }
        },
        { "Sweep", "%", 0.56f, { { "sweepDepth", 0.0f, 0.90f, 1.0f, false }, { "sweepRateHz", 0.25f, 4.80f, 1.5f, false } } },
        { "LoRes", "%", 0.26f, { { "bitCrushBits", 24.0f, 6.0f, 1.0f, false }, { "degradeAmt", 0.0f, 0.55f, 1.3f, false } } },
        { "Tweak", "%", 0.50f, { { "tapSpread", 0.25f, 1.0f, 1.0f, false }, { "crossFeedback", 0.0f, 0.85f, 1.0f, false } } },
        { "Tone", "%", 0.52f, { { "tap*hiCut", 1200.0f, 13000.0f, 1.9f, false }, { "tap*res", 0.0f, 0.52f, 1.2f, false } } }
    ));

    // 32: 4ms Dual Looping Delay
    rigs.push_back (makeRig (
        "4ms Dual Looper",
        "4ms DLD-inspired dual clock-ratio looping delay",
        "Digital & Studio Rack", 0, 2, 500.0f, 0.62f, 0.48f,
        {
            { "fbAllTaps", 1.0f }, { "fbComp", 1.0f },
            { "preampModel", 0.0f }, { "dacModel", 0.0f }, { "clockModWave", 1.0f },
            { "freezeMode", 1.0f }, // Overdub
            { "leftClockDiv", 2.0f }, { "rightClockDiv", 4.0f }, // 3/4 vs 4/3 polyrhythm
            { "tap0subdiv", 8.0f }, { "tap1subdiv", 8.0f },
            { "tap0clkRate", 2.0f }, { "tap1clkRate", 5.0f }, // /2 vs 2x
            { "tap0pan", -0.80f }, { "tap1pan", 0.80f }, { "tap*loCut", 70.0f }, { "tap*gain", 1.22f }
        },
        { "Cross", "%", 0.35f, { { "crossFeedback", 0.0f, 0.90f, 1.0f, false } } },
        { "Reverse", "%", 0.50f, { { "tap*revGrad", 0.0f, 1.0f, 1.0f, false } } },
        { "Filter", "%", 0.68f, { { "tap*hiCut", 1400.0f, 18000.0f, 2.0f, false } } },
        { "Drift", "%", 0.22f, { { "clockModDepth", 0.0f, 0.42f, 1.2f, false } } }
    ));

    // --- Ambient, Pitch & Multi-Tap (33..41) ---

    // 33: EarthQuaker Devices Afterneath / Rainbow Machine / Space Spiral
    rigs.push_back (makeRig (
        "Afterneath Cluster",
        "EQD Afterneath/Rainbow-inspired cavern cluster",
        "Ambient, Pitch & Multi-Tap", 0, 10, 480.0f, 0.58f, 0.52f,
        {
            { "spacingMode", 1.0f }, { "fbAllTaps", 1.0f }, { "fbComp", 1.0f },
            { "preampModel", 0.0f }, { "dacModel", 6.0f }, { "stereoWidth", 1.48f },
            { "clockModWave", 1.0f }, { "clockModStereoPhase", 120.0f },
            { "tap*panAlt", 0.86f }, { "tap*loCut", 115.0f }
        },
        { "Drag", "%", 0.64f, { { "drag", 0.0f, 0.96f, 1.0f, false } } },
        { "Diffuse", "%", 0.58f, { { "echoDensity", 0.0f, 0.92f, 1.0f, false }, { "diffSize", 0.45f, 1.80f, 1.0f, false } } },
        { "Magic", "%", 0.36f, { { "magicAmt", 0.0f, 0.90f, 1.0f, false }, { "clockModDepth", 0.0f, 0.55f, 1.1f, false } } },
        { "Damp", "%", 0.48f, { { "tap*hiCut", 1200.0f, 14500.0f, 2.0f, false }, { "inputSwell", 0.0f, 0.72f, 1.2f, false } } }
    ));

    // 34: Meris Polymoon / Barberpole Phaser
    rigs.push_back (makeRig (
        "Polymoon Barber Wash",
        "Meris Polymoon-inspired barberpole & dimension",
        "Ambient, Pitch & Multi-Tap", 0, 6, 460.0f, 0.56f, 0.50f,
        {
            { "spacingMode", 1.0f }, { "fbAllTaps", 1.0f }, { "fbComp", 1.0f },
            { "preampModel", 0.0f }, { "dacModel", 6.0f }, { "stereoMode", 5.0f }, // Dim-W
            { "spectralModMode", 1.0f }, // Barber
            { "tap*panAlt", 0.84f }, { "tap*loCut", 95.0f }, { "tap*gain", 1.22f }
        },
        { "Dim", "%", 0.56f, { { "echoDensity", 0.0f, 0.88f, 1.0f, false }, { "stereoWidth", 0.8f, 1.85f, 1.0f, false } } },
        { "Barber", "%", 0.58f, { { "spectralModDepth", 0.0f, 1.0f, 1.0f, false }, { "spectralModFb", -0.60f, 0.78f, 1.0f, false } } },
        { "Rate", "bipolar", 0.68f, { { "spectralModRate", -3.20f, 3.20f, 1.0f, false } } },
        { "Flange", "%", 0.42f, { { "tap*detune", 0.0f, 32.0f, 1.0f, true }, { "tap*hiCut", 1500.0f, 16500.0f, 2.0f, false } } }
    ));

    // 35: GFI System Solis Ventus
    rigs.push_back (makeRig (
        "Solis Crossover",
        "GFI Solis Ventus-inspired split-band shimmer",
        "Ambient, Pitch & Multi-Tap", 0, 6, 520.0f, 0.56f, 0.48f,
        {
            { "fbAllTaps", 1.0f }, { "fbComp", 1.0f },
            { "xoverMode", 1.0f }, { "xoverFreq", 420.0f }, // Split 24dB crossover
            { "preampModel", 0.0f }, { "dacModel", 6.0f }, { "stereoWidth", 1.44f },
            { "tap*panAlt", 0.80f }, { "tap*loCut", 75.0f }, { "tap*gain", 1.15f }
        },
        { "Xover", "%", 0.44f, { { "xoverFreq", 110.0f, 2800.0f, 2.0f, false } } },
        { "SubOct", "%", 0.36f, { { "octSubMix", 0.0f, 0.85f, 1.0f, false } } },
        { "Shim", "%", 0.44f, { { "octUp1Mix", 0.0f, 0.85f, 1.0f, false }, { "echoDensity", 0.0f, 0.68f, 1.0f, false } } },
        { "Tone", "%", 0.58f, { { "tap*hiCut", 1600.0f, 16000.0f, 1.9f, false }, { "tiltEqDb", -5.0f, 5.0f, 1.0f, false } } }
    ));

    // 36: MXR Joshua Ambient Echo
    rigs.push_back (makeRig (
        "Joshua Triple Octave",
        "MXR Joshua-inspired dark BBD & 3-octave choir",
        "Ambient, Pitch & Multi-Tap", 0, 4, 460.0f, 0.54f, 0.48f,
        {
            { "fbAllTaps", 1.0f }, { "fbComp", 1.0f },
            { "preampModel", 2.0f }, { "dacModel", 2.0f }, { "eraMode", 1.0f },
            { "clockModWave", 1.0f }, { "clockModRate", 0.62f }, { "clockModDepth", 0.24f }, { "clockModStereoPhase", 90.0f },
            { "tap0subdiv", 5.0f }, { "tap1subdiv", 7.0f }, { "tap2subdiv", 8.0f }, { "tap3subdiv", 10.0f },
            { "tap*panAlt", 0.70f }, { "tap*loCut", 95.0f }, { "tap*hiCut", 4400.0f }
        },
        { "SubOct", "%", 0.34f, { { "octSubMix", 0.0f, 0.90f, 1.0f, false } } },
        { "Up1Oct", "%", 0.48f, { { "octUp1Mix", 0.0f, 0.90f, 1.0f, false } } },
        { "Up2Oct", "%", 0.30f, { { "octUp2Mix", 0.0f, 0.85f, 1.0f, false } } },
        { "Mod", "%", 0.40f, { { "clockModDepth", 0.0f, 0.62f, 1.1f, false }, { "echoDensity", 0.0f, 0.62f, 1.0f, false } } }
    ));

    // 37: DigiTech TimeBender
    rigs.push_back (makeRig (
        "TimeBender Harmony",
        "DigiTech TimeBender-inspired diatonic repeats",
        "Ambient, Pitch & Multi-Tap", 0, 4, 420.0f, 0.46f, 0.48f,
        {
            { "fbAllTaps", 0.0f }, { "fbComp", 1.0f },
            { "scaleMode", 1.0f }, { "scaleRoot", 0.0f }, // C Major
            { "preampModel", 0.0f }, { "dacModel", 6.0f }, { "clockModWave", 1.0f },
            { "tap0subdiv", 2.0f }, { "tap1subdiv", 5.0f }, { "tap2subdiv", 7.0f }, { "tap3subdiv", 8.0f },
            { "tap0scaleDeg", 0.0f }, { "tap1scaleDeg", 2.0f }, { "tap2scaleDeg", 4.0f }, { "tap3scaleDeg", 7.0f },
            { "tap*panAlt", 0.72f }, { "tap*loCut", 90.0f }
        },
        { "Voice", "%", 0.56f, { { "octUp1Mix", 0.0f, 0.55f, 1.1f, false }, { "tap*hiCut", 1800.0f, 16500.0f, 1.9f, false } } },
        { "Spread", "%", 0.65f, { { "tapSpread", 0.25f, 1.0f, 1.0f, false }, { "stereoWidth", 0.5f, 1.65f, 1.0f, false } } },
        { "Mod", "%", 0.28f, { { "clockModDepth", 0.0f, 0.52f, 1.1f, false } } },
        { "Swell", "%", 0.22f, { { "tap*attack", 0.0f, 0.70f, 1.2f, false } } }
    ));

    // 38: Source Audio Nemesis
    rigs.push_back (makeRig (
        "Nemesis Helix Rev",
        "Source Audio Nemesis-inspired reverse octave",
        "Ambient, Pitch & Multi-Tap", 0, 4, 480.0f, 0.54f, 0.48f,
        {
            { "fbAllTaps", 1.0f }, { "fbComp", 1.0f },
            { "preampModel", 0.0f }, { "dacModel", 6.0f }, { "stereoWidth", 1.44f },
            { "tap0subdiv", 5.0f }, { "tap1subdiv", 7.0f }, { "tap2subdiv", 8.0f }, { "tap3subdiv", 10.0f },
            { "tap*panAlt", 0.78f }, { "tap*loCut", 100.0f }
        },
        { "Helix", "%", 0.54f, { { "octUp1Mix", 0.0f, 0.90f, 1.0f, false }, { "tap*revGrad", 0.25f, 1.0f, 1.0f, false } } },
        { "Spread", "%", 0.48f, { { "stereoSpreadMs", 0.0f, 28.0f, 1.0f, false }, { "echoDensity", 0.0f, 0.65f, 1.0f, false } } },
        { "Degrade", "%", 0.24f, { { "degradeAmt", 0.0f, 0.72f, 1.3f, false }, { "bitCrushBits", 24.0f, 8.0f, 1.0f, false } } },
        { "Tone", "%", 0.56f, { { "tap*hiCut", 1400.0f, 15500.0f, 1.9f, false } } }
    ));

    // 39: ChowDSP ChowMatrix
    rigs.push_back (makeRig (
        "ChowMatrix Tree",
        "ChowMatrix-inspired branching multi-tap tree",
        "Ambient, Pitch & Multi-Tap", 2, 8, 460.0f, 0.50f, 0.46f,
        {
            { "spacingMode", 1.0f }, { "fbAllTaps", 1.0f }, { "fbComp", 1.0f },
            { "preampModel", 0.0f }, { "dacModel", 0.0f }, { "clockModWave", 1.0f },
            { "tap*fltMode", 1.0f }, { "tap*panAlt", 0.86f }, { "tap*serial2xN", 1.0f }, { "tap*loCut", 85.0f }
        },
        { "Spread", "%", 0.62f, { { "tapSpread", 0.20f, 1.0f, 1.0f, false }, { "tapSkew", -0.70f, 0.70f, 1.0f, false } } },
        { "Filter", "%", 0.54f, { { "tap*hiCut", 900.0f, 16500.0f, 2.0f, false }, { "tap*res", 0.0f, 0.62f, 1.2f, false } } },
        { "Taper", "bipolar", 0.40f, { { "taper", -0.90f, 0.90f, 1.0f, false } } },
        { "Mod", "%", 0.34f, { { "clockModDepth", 0.0f, 0.55f, 1.1f, false }, { "clockModStereoPhase", 0.0f, 160.0f, 1.0f, false } } }
    ));

    // 40: Steinberg MultiTap Delay
    rigs.push_back (makeRig (
        "MultiTap FX Rack",
        "Steinberg MultiTap-inspired 6-slot VST host",
        "Ambient, Pitch & Multi-Tap", 0, 6, 440.0f, 0.42f, 0.44f,
        {
            { "fbAllTaps", 1.0f }, { "fbComp", 1.0f }, { "loopTopology", 0.0f },
            { "preampModel", 0.0f }, { "dacModel", 0.0f },
            { "tap*panAlt", 0.80f }, { "tap*loCut", 75.0f }
        },
        { "Macro", "%", 0.35f, { { "vstMacro", 0.0f, 1.0f, 1.0f, false } } },
        { "Taper", "bipolar", 0.42f, { { "taper", -0.90f, 0.90f, 1.0f, false } } },
        { "Filter", "%", 0.68f, { { "tap*hiCut", 1500.0f, 18500.0f, 2.0f, false } } },
        { "Width", "%", 0.62f, { { "stereoWidth", 0.0f, 1.85f, 1.0f, false } } }
    ));

    // 41: Valhalla Delay / ÜberMod (Ghost & OverMod)
    rigs.push_back (makeRig (
        "Valhalla Ghost Mod",
        "Valhalla Delay/UberMod-inspired Ghost & OverMod",
        "Ambient, Pitch & Multi-Tap", 0, 4, 480.0f, 0.56f, 0.48f,
        {
            { "fbAllTaps", 1.0f }, { "fbComp", 1.0f },
            { "preampModel", 4.0f }, { "dacModel", 1.0f }, { "eraMode", 1.0f },
            { "clockModWave", 1.0f }, { "overModScale", 1.0f }, { "clockModStereoPhase", 120.0f },
            { "tap0subdiv", 5.0f }, { "tap1subdiv", 7.0f }, { "tap2subdiv", 8.0f }, { "tap3subdiv", 10.0f },
            { "tap*panAlt", 0.78f }, { "tap*loCut", 100.0f }
        },
        { "Ghost", "%", 0.58f, { { "ghostAmt", 0.0f, 0.96f, 1.0f, false }, { "ghostDetuneHz", 0.5f, 28.0f, 1.8f, false } } },
        { "OverMod", "%", 0.42f, { { "clockModDepth", 0.0f, 0.75f, 1.2f, false }, { "clockModRate", 0.25f, 3.20f, 1.4f, false } } },
        { "Diffuse", "%", 0.52f, { { "echoDensity", 0.0f, 0.88f, 1.0f, false }, { "diffSize", 0.50f, 1.85f, 1.0f, false } } },
        { "Tone", "%", 0.48f, { { "tap*hiCut", 1200.0f, 13500.0f, 1.9f, false }, { "tapeAge", 0.0f, 0.55f, 1.1f, false } } }
    ));

    // --- Modulation & Chaos (42..45) ---

    // 42: Red Panda Raster 2 / Tensor
    rigs.push_back (makeRig (
        "Raster 2 Spiral",
        "Red Panda Raster 2-inspired feedback Hz spiral",
        "Modulation & Chaos", 0, 2, 380.0f, 0.56f, 0.48f,
        {
            { "fbAllTaps", 0.0f }, { "fbComp", 1.0f },
            { "preampModel", 0.0f }, { "dacModel", 6.0f },
            { "freqShiftMode", 1.0f }, { "freqShiftMix", 0.85f }, // Spiral inside feedback
            { "tap0subdiv", 7.0f }, { "tap1subdiv", 8.0f },
            { "tap0pan", -0.68f }, { "tap1pan", 0.68f }, { "tap*loCut", 90.0f }, { "tap*gain", 1.22f }
        },
        { "Shift", "bipolar", 0.58f, { { "freqShiftHz", -220.0f, 220.0f, 1.0f, false } } },
        { "ShiftMix", "%", 0.80f, { { "freqShiftMix", 0.0f, 1.0f, 1.0f, false } } },
        { "Reverse", "%", 0.30f, { { "tap*revGrad", 0.0f, 1.0f, 1.0f, false }, { "stereoSpreadMs", 0.0f, 26.0f, 1.0f, false } } },
        { "Filter", "%", 0.60f, { { "tap*hiCut", 1400.0f, 16500.0f, 1.9f, false } } }
    ));

    // 43: Bode Frequency Shifter
    rigs.push_back (makeRig (
        "Bode Linear Shift",
        "Bode-inspired Hilbert SSB linear Hz shifter",
        "Modulation & Chaos", 0, 2, 190.0f, 0.44f, 0.52f,
        {
            { "fbAllTaps", 0.0f }, { "fbComp", 1.0f },
            { "preampModel", 0.0f }, { "dacModel", 0.0f },
            { "freqShiftMode", 0.0f }, { "freqShiftMix", 1.0f }, { "wetPhaseMode", 2.0f },
            { "tap0subdiv", 5.0f }, { "tap1subdiv", 8.0f },
            { "tap0pan", -0.60f }, { "tap1pan", 0.60f }, { "tap*loCut", 65.0f }, { "tap*gain", 1.25f }
        },
        { "Coarse", "bipolar", 0.62f, { { "freqShiftHz", -1200.0f, 1200.0f, 1.0f, false } } },
        { "Mix", "%", 0.90f, { { "freqShiftMix", 0.0f, 1.0f, 1.0f, false } } },
        { "Ghost", "%", 0.32f, { { "ghostAmt", 0.0f, 0.78f, 1.0f, false }, { "ghostDetuneHz", 0.5f, 18.0f, 1.5f, false } } },
        { "Tone", "%", 0.66f, { { "tap*hiCut", 1800.0f, 18500.0f, 2.0f, false } } }
    ));

    // 44: Industrialectric Echo Degrader
    rigs.push_back (makeRig (
        "Echo Degrader Static",
        "Industrialectric-inspired clock degrade static",
        "Modulation & Chaos", 0, 2, 360.0f, 0.58f, 0.48f,
        {
            { "fbAllTaps", 0.0f }, { "fbComp", 1.0f },
            { "preampModel", 3.0f }, { "dacModel", 8.0f }, // PT2399
            { "tap0subdiv", 8.0f }, { "tap1subdiv", 10.0f },
            { "tap0pan", -0.25f }, { "tap1pan", 0.25f }, { "tap*loCut", 125.0f }
        },
        { "Degrade", "%", 0.56f, { { "degradeAmt", 0.0f, 0.96f, 1.0f, false }, { "bitCrushBits", 24.0f, 5.0f, 1.0f, false } } },
        { "Stability", "%", 0.44f, { { "envWarpAmt", 0.0f, 0.85f, 1.0f, false }, { "selfFmAmt", 0.0f, 0.48f, 1.3f, false } } },
        { "Drive", "%", 0.50f, { { "preampDrive", 0.0f, 0.94f, 1.0f, false }, { "burnTape", 0.0f, 0.55f, 1.2f, false } } },
        { "Tone", "%", 0.40f, { { "tap*hiCut", 900.0f, 8200.0f, 1.8f, false } } }
    ));

    // 45: Snazzy FX Wow and Flutter
    rigs.push_back (makeRig (
        "Wow & Flutter Warp",
        "Snazzy FX-inspired envelope tape-eating warp",
        "Modulation & Chaos", 0, 2, 340.0f, 0.52f, 0.48f,
        {
            { "fbAllTaps", 0.0f }, { "fbComp", 1.0f },
            { "preampModel", 4.0f }, { "dacModel", 1.0f }, { "envWarpRunaway", 1.0f },
            { "clockModWave", 2.0f }, { "clockModRate", 1.8f }, { "clockModStereoPhase", 65.0f },
            { "tap0subdiv", 8.0f }, { "tap1subdiv", 8.0f },
            { "tap0pan", -0.35f }, { "tap1pan", 0.35f }, { "tap*loCut", 110.0f }
        },
        { "Warp", "%", 0.62f, { { "envWarpAmt", 0.0f, 1.0f, 1.0f, false } } },
        { "Thresh", "%", 0.28f, { { "envWarpThresh", 0.04f, 0.82f, 1.0f, false } } },
        { "Flutter", "%", 0.45f, { { "clockModDepth", 0.0f, 0.82f, 1.1f, false }, { "clockModRate", 0.50f, 7.50f, 1.6f, false } } },
        { "Tone", "%", 0.44f, { { "tap*hiCut", 1000.0f, 8500.0f, 1.8f, false }, { "tapeAge", 0.0f, 0.72f, 1.0f, false } } }
    ));

    // --- Zone C: Experimental Physics, Memory, Micro-Loops, Sequencer, Portals & Eurorack (46..69) ---

    // 46: Abbey Road Reel ADT & S.T.E.E.D. (#4)
    rigs.push_back (makeRig (
        "Reel ADT & STEED",
        "Abbey Road-inspired negative ADT & RS127 EQ",
        "Experimental & Lab", 0, 2, 160.0f, 0.22f, 0.50f,
        {
            { "fbAllTaps", 0.0f }, { "preampModel", 4.0f }, { "dacModel", 1.0f },
            { "adtEnable", 1.0f }, { "satinIps", 2.0f },
            { "tap0subdiv", 5.0f }, { "tap1subdiv", 8.0f },
            { "tap0pan", -0.58f }, { "tap1pan", 0.58f }, { "tap*loCut", 120.0f }
        },
        { "Offset", "bipolar", 0.35f, { { "adtOffsetMs", -24.0f, 24.0f, 1.0f, false } } },
        { "Varispd", "%", 0.48f, { { "adtDepth", 0.0f, 1.0f, 1.0f, false }, { "adtRateHz", 0.08f, 3.20f, 1.6f, false } } },
        { "STEED", "%", 0.62f, { { "steedEqAmt", 0.0f, 1.0f, 1.0f, false } } },
        { "Tape", "%", 0.45f, { { "preampDrive", 0.0f, 0.85f, 1.0f, false }, { "satinCrosstalk", 0.0f, 0.25f, 1.0f, false } } }
    ));

    // 47: AMS Neve DMX 15-80S (#4)
    rigs.push_back (makeRig (
        "DMX 15-80S Xing",
        "AMS DMX 15-80S-inspired zero-crossing pitch",
        "Experimental & Lab", 0, 2, 240.0f, 0.36f, 0.48f,
        {
            { "fbAllTaps", 0.0f }, { "preampModel", 0.0f }, { "dacModel", 3.0f }, { "clockModWave", 1.0f },
            { "playheadPitchMode", 2.0f }, { "stereoWidth", 1.38f },
            { "tap0subdiv", 5.0f }, { "tap1subdiv", 8.0f },
            { "tap0pan", -0.74f }, { "tap1pan", 0.74f }, { "tap*loCut", 80.0f }
        },
        { "Detune", "%", 0.52f, { { "tap*detuneAlt", 0.0f, 38.0f, 1.0f, false } } },
        { "Stereo", "%", 0.50f, { { "stereoSpreadMs", 0.0f, 28.0f, 1.0f, false }, { "stereoWidth", 0.4f, 1.85f, 1.0f, false } } },
        { "Tone", "%", 0.62f, { { "tap*hiCut", 1800.0f, 15000.0f, 1.9f, false } } },
        { "Mod", "%", 0.25f, { { "clockModDepth", 0.0f, 0.42f, 1.2f, false } } }
    ));

    // 48: Eltro Mark II Information Rate Changer (#4)
    rigs.push_back (makeRig (
        "Eltro Rotary Drum",
        "Eltro Mark II-inspired 4-head rotary pitch",
        "Experimental & Lab", 0, 2, 280.0f, 0.44f, 0.52f,
        {
            { "fbAllTaps", 0.0f }, { "fbComp", 1.0f },
            { "preampModel", 4.0f }, { "dacModel", 1.0f },
            { "playheadPitchMode", 1.0f }, { "satinIps", 3.0f },
            { "tap0subdiv", 5.0f }, { "tap1subdiv", 8.0f },
            { "tap0pitch", 1.0f }, { "tap1pitch", 5.0f }, // -7 / +7 rotary shifts
            { "tap0pan", -0.52f }, { "tap1pan", 0.52f }, { "tap*loCut", 110.0f }, { "tap*gain", 1.48f }
        },
        { "Detune", "%", 0.46f, { { "tap*detuneAlt", 0.0f, 48.0f, 1.0f, false } } },
        { "Motor", "%", 0.40f, { { "motorInertia", 0.0f, 0.85f, 1.1f, false }, { "tapeAge", 0.0f, 0.65f, 1.0f, false } } },
        { "Tone", "%", 0.48f, { { "tap*hiCut", 1100.0f, 9200.0f, 1.8f, false } } },
        { "Splice", "%", 0.35f, { { "spliceClick", 0.0f, 0.78f, 1.0f, false } } }
    ));

    // 49: Publison DHM 89 B2 / Infernal Machine 90 (#4)
    rigs.push_back (makeRig (
        "Publison DHM 89",
        "Publison DHM 89-inspired dual Xing harmonizer",
        "Experimental & Lab", 0, 4, 320.0f, 0.46f, 0.50f,
        {
            { "fbAllTaps", 1.0f }, { "fbComp", 1.0f },
            { "preampModel", 0.0f }, { "dacModel", 6.0f },
            { "playheadPitchMode", 2.0f }, { "stereoWidth", 1.48f },
            { "tap0subdiv", 2.0f }, { "tap1subdiv", 5.0f }, { "tap2subdiv", 7.0f }, { "tap3subdiv", 8.0f },
            { "tap0pitch", 5.0f }, { "tap1pitch", 6.0f }, { "tap2pitch", 3.0f }, { "tap3pitch", 0.0f },
            { "tap*panAlt", 0.78f }, { "tap*loCut", 95.0f }
        },
        { "Detune", "%", 0.54f, { { "tap*detuneAlt", 0.0f, 42.0f, 1.0f, false } } },
        { "Reverse", "%", 0.32f, { { "tap*revGrad", 0.0f, 1.0f, 1.0f, false } } },
        { "Diffuse", "%", 0.38f, { { "echoDensity", 0.0f, 0.72f, 1.0f, false } } },
        { "Tone", "%", 0.58f, { { "tap*hiCut", 1600.0f, 16000.0f, 1.9f, false } } }
    ));

    // 50: u-he Satin Tape Physics Engine (#4)
    rigs.push_back (makeRig (
        "Satin 7.5 IPS Tape",
        "u-he Satin-inspired IPS gap, azimuth & Dolby A",
        "Tape & Drum", 0, 4, 390.0f, 0.50f, 0.46f,
        {
            { "fbAllTaps", 1.0f }, { "fbComp", 1.0f },
            { "preampModel", 4.0f }, { "dacModel", 1.0f },
            { "satinIps", 3.0f }, { "satinDolbyA", 1.0f },
            { "tap0subdiv", 2.0f }, { "tap1subdiv", 5.0f }, { "tap2subdiv", 7.0f }, { "tap3subdiv", 8.0f },
            { "tap*panAlt", 0.62f }, { "tap*loCut", 85.0f }
        },
        { "Azimuth", "bipolar", 0.62f, { { "satinAzimuthMs", -0.50f, 0.50f, 1.0f, false } } },
        { "Xtalk", "%", 0.45f, { { "satinCrosstalk", 0.0f, 0.35f, 1.0f, false } } },
        { "Drive", "%", 0.42f, { { "preampDrive", 0.0f, 0.88f, 1.0f, false }, { "tapeAge", 0.0f, 0.62f, 1.0f, false } } },
        { "Wear", "%", 0.32f, { { "overdubWear", 0.0f, 0.82f, 1.0f, false }, { "tapeDropouts", 0.0f, 0.55f, 1.1f, false } } }
    ));

    // 51: UREI Model 920 Cooper Time Cube (#4)
    rigs.push_back (makeRig (
        "Cooper Time Cube",
        "UREI 920-inspired 14/16/30ms garden-hose tube",
        "Experimental & Lab", 0, 2, 16.0f, 0.14f, 0.55f,
        {
            { "delayOff", 1.0f }, { "fbAllTaps", 0.0f },
            { "preampModel", 3.0f }, { "dacModel", 0.0f },
            { "cooperMode", 4.0f }, { "cooperMix", 0.88f }, // Dual 14ms L / 16ms R
            { "tap0pan", -0.82f }, { "tap1pan", 0.82f }, { "tap*loCut", 130.0f }
        },
        { "TubeMix", "%", 0.88f, { { "cooperMix", 0.0f, 1.0f, 1.0f, false } } },
        { "Drive", "%", 0.36f, { { "preampDrive", 0.0f, 0.82f, 1.0f, false } } },
        { "STEED", "%", 0.25f, { { "steedEqAmt", 0.0f, 1.0f, 1.0f, false } } },
        { "Tone", "%", 0.54f, { { "tap*hiCut", 1400.0f, 12000.0f, 1.8f, false }, { "stereoWidth", 0.2f, 1.85f, 1.0f, false } } }
    ));

    // 52: Bel Electronics BD-80 / BD-80S (#5)
    rigs.push_back (makeRig (
        "BD-80S Loop Edit",
        "Bel BD-80S-inspired 1V/Oct & 300ms splice trim",
        "Experimental & Lab", 0, 2, 420.0f, 0.52f, 0.48f,
        {
            { "fbAllTaps", 0.0f }, { "fbComp", 1.0f },
            { "preampModel", 0.0f }, { "dacModel", 3.0f },
            { "midiPitchEnable", 1.0f }, { "midiPitchRoot", 60.0f },
            { "tap0subdiv", 8.0f }, { "tap1subdiv", 10.0f },
            { "tap0pan", -0.45f }, { "tap1pan", 0.45f }, { "tap*loCut", 90.0f }
        },
        { "TrimSt", "%", 0.12f, { { "loopStartTrimMs", 0.0f, 300.0f, 1.0f, false } } },
        { "TrimEnd", "%", 0.12f, { { "loopEndTrimMs", 0.0f, 300.0f, 1.0f, false } } },
        { "Pitch", "%", 0.50f, { { "midiPitchNote", 48.0f, 72.0f, 1.0f, false } } },
        { "Tone", "%", 0.56f, { { "tap*hiCut", 1500.0f, 14500.0f, 1.9f, false } } }
    ));

    // 53: Chase Bliss Habit / MOOD / Thermae (#5 & #9)
    rigs.push_back (makeRig (
        "Habit & MOOD Memory",
        "Chase Bliss-inspired 3-min memory & micro-loop",
        "Experimental & Lab", 0, 4, 440.0f, 0.52f, 0.50f,
        {
            { "fbAllTaps", 1.0f }, { "fbComp", 1.0f },
            { "preampModel", 2.0f }, { "dacModel", 2.0f },
            { "memScanEnable", 1.0f }, { "memScanPos", 0.35f }, { "memScanWander", 0.32f }, { "memScanMix", 0.58f },
            { "tap0subdiv", 5.0f }, { "tap1subdiv", 7.0f }, { "tap2subdiv", 8.0f }, { "tap3subdiv", 10.0f },
            { "tap*panAlt", 0.68f }, { "tap*loCut", 105.0f }
        },
        { "Scan", "%", 0.38f, { { "memScanPos", 0.05f, 0.95f, 1.0f, false }, { "memScanWander", 0.0f, 0.85f, 1.0f, false } } },
        { "Micro", "%", 0.54f, { { "microLoopMix", 0.0f, 0.90f, 1.0f, false }, { "microLoopMs", 22.0f, 135.0f, 1.2f, false } } },
        { "Drop", "%", 0.32f, { { "dropperProb", 0.0f, 0.85f, 1.0f, false }, { "trimmerAmt", 0.0f, 0.72f, 1.1f, false } } },
        { "Tone", "%", 0.46f, { { "tap*hiCut", 1100.0f, 10500.0f, 1.8f, false }, { "echoDensity", 0.0f, 0.68f, 1.0f, false } } }
    ));

    // 54: Glou-Glou Loupe (#5)
    rigs.push_back (makeRig (
        "Loupe Buffer Jump",
        "Glou-Glou Loupe-inspired click-free buffer jumps",
        "Experimental & Lab", 0, 4, 460.0f, 0.54f, 0.50f,
        {
            { "fbAllTaps", 1.0f }, { "fbComp", 1.0f },
            { "preampModel", 0.0f }, { "dacModel", 6.0f },
            { "bufJumpMode", 1.0f }, { "bufJumpRate", 3.5f }, { "bufJumpProb", 0.65f },
            { "tap0subdiv", 2.0f }, { "tap1subdiv", 5.0f }, { "tap2subdiv", 7.0f }, { "tap3subdiv", 8.0f },
            { "tap*panAlt", 0.72f }, { "tap*loCut", 90.0f }, { "tap*gain", 1.18f }
        },
        { "JumpPrb", "%", 0.62f, { { "bufJumpProb", 0.0f, 1.0f, 1.0f, false } } },
        { "JumpHz", "%", 0.44f, { { "bufJumpRate", 0.50f, 14.0f, 1.8f, false } } },
        { "Trim", "%", 0.36f, { { "trimmerAmt", 0.0f, 0.90f, 1.0f, false } } },
        { "Tone", "%", 0.58f, { { "tap*hiCut", 1600.0f, 16500.0f, 1.9f, false } } }
    ));

    // 55: Boss SL-20 Slicer (#9)
    rigs.push_back (makeRig (
        "SL-20 Step Slicer",
        "Boss SL-20-inspired 16-step stereo audio slicer",
        "Modulation & Chaos", 0, 4, 360.0f, 0.44f, 0.54f,
        {
            { "fbAllTaps", 1.0f }, { "fbComp", 1.0f },
            { "preampModel", 0.0f }, { "dacModel", 0.0f },
            { "slicerMode", 2.0f }, { "slicerDepth", 0.86f }, { "slicerRateHz", 8.0f },
            { "stereoWidth", 1.52f },
            { "tap0subdiv", 2.0f }, { "tap1subdiv", 5.0f }, { "tap2subdiv", 7.0f }, { "tap3subdiv", 8.0f },
            { "tap*panAlt", 0.85f }, { "tap*loCut", 80.0f }
        },
        { "Depth", "%", 0.85f, { { "slicerDepth", 0.0f, 1.0f, 1.0f, false } } },
        { "Rate", "%", 0.48f, { { "slicerRateHz", 1.0f, 24.0f, 1.7f, false } } },
        { "Attack", "%", 0.25f, { { "tap*attack", 0.0f, 0.72f, 1.1f, false }, { "trimmerAmt", 0.0f, 0.68f, 1.0f, false } } },
        { "Tone", "%", 0.64f, { { "tap*hiCut", 1800.0f, 18000.0f, 1.9f, false } } }
    ));

    // 56: Drolo FX Stamme[n] / Stretch Weaver (#9)
    rigs.push_back (makeRig (
        "Stretch Weaver",
        "Drolo Stamme[n]-inspired cross-tap grain weave",
        "Experimental & Lab", 0, 4, 480.0f, 0.54f, 0.52f,
        {
            { "fbAllTaps", 1.0f }, { "fbComp", 1.0f },
            { "preampModel", 4.0f }, { "dacModel", 1.0f },
            { "stretchWeaveAmt", 0.72f }, { "microLoopMs", 75.0f }, { "microLoopMix", 0.36f },
            { "tap0subdiv", 2.0f }, { "tap1subdiv", 5.0f }, { "tap2subdiv", 7.0f }, { "tap3subdiv", 8.0f },
            { "tap*panAlt", 0.80f }, { "tap*loCut", 105.0f }, { "tap*gain", 1.38f }
        },
        { "Weave", "%", 0.72f, { { "stretchWeaveAmt", 0.0f, 1.0f, 1.0f, false } } },
        { "Stutter", "%", 0.42f, { { "microLoopMix", 0.0f, 0.90f, 1.0f, false }, { "microLoopMs", 18.0f, 145.0f, 1.2f, false } } },
        { "Drop", "%", 0.30f, { { "dropperProb", 0.0f, 0.80f, 1.0f, false } } },
        { "Tone", "%", 0.48f, { { "tap*hiCut", 1200.0f, 12000.0f, 1.8f, false }, { "tapeAge", 0.0f, 0.58f, 1.0f, false } } }
    ));

    // 57: Hologram Electronics Microcosm (#9)
    rigs.push_back (makeRig (
        "Microcosm Mosaic",
        "Hologram Microcosm-inspired granular mosaic",
        "Ambient, Pitch & Multi-Tap", 0, 6, 540.0f, 0.60f, 0.52f,
        {
            { "spacingMode", 1.0f }, { "fbAllTaps", 1.0f }, { "fbComp", 1.0f },
            { "preampModel", 4.0f }, { "dacModel", 6.0f },
            { "microLoopMs", 82.0f }, { "microLoopMix", 0.58f }, { "dropperProb", 0.14f },
            { "stretchWeaveAmt", 0.42f }, { "echoDensity", 0.62f }, { "octUp1Mix", 0.36f },
            { "tap*attack", 0.28f }, { "tap*disp", 0.46f }, { "tap*panAlt", 0.84f }, { "tap*loCut", 110.0f }, { "tap*gain", 1.60f }
        },
        { "Activity", "%", 0.56f, { { "microLoopMix", 0.0f, 0.92f, 1.0f, false }, { "stretchWeaveAmt", 0.0f, 0.88f, 1.0f, false } } },
        { "Shape", "%", 0.42f, { { "dropperProb", 0.0f, 0.78f, 1.0f, false }, { "microLoopMs", 20.0f, 148.0f, 1.2f, false } } },
        { "Space", "%", 0.60f, { { "echoDensity", 0.0f, 0.95f, 1.0f, false }, { "octUp1Mix", 0.0f, 0.72f, 1.1f, false } } },
        { "Filter", "%", 0.54f, { { "tap*hiCut", 1200.0f, 15500.0f, 1.9f, false } } }
    ));

    // 58: Montreal Assembly Count to 5 / 856 for Zellersasn (#9)
    rigs.push_back (makeRig (
        "Count to 5 Scanner",
        "Montreal Assembly-inspired quantized tap scan",
        "Experimental & Lab", 0, 6, 400.0f, 0.54f, 0.50f,
        {
            { "fbAllTaps", 1.0f }, { "fbComp", 1.0f },
            { "preampModel", 0.0f }, { "dacModel", 7.0f },
            { "tapScannerMode", 1.0f }, { "tapScannerRateHz", 4.5f },
            { "scaleMode", 7.0f }, { "scaleRoot", 0.0f }, // Pentatonic Major
            { "tap0scaleDeg", 0.0f }, { "tap1scaleDeg", 2.0f }, { "tap2scaleDeg", 4.0f },
            { "tap3scaleDeg", 5.0f }, { "tap4scaleDeg", 7.0f }, { "tap5scaleDeg", -5.0f },
            { "tap*panAlt", 0.82f }, { "tap*loCut", 95.0f }, { "tap*gain", 1.65f }
        },
        { "ScanHz", "%", 0.46f, { { "tapScannerRateHz", 0.50f, 14.0f, 1.8f, false } } },
        { "Dir", "%", 0.50f, { { "tap*revGrad", 0.0f, 1.0f, 1.0f, false } } },
        { "Len", "%", 0.48f, { { "microLoopMix", 0.0f, 0.72f, 1.0f, false }, { "microLoopMs", 22.0f, 120.0f, 1.2f, false } } },
        { "Tone", "%", 0.56f, { { "tap*hiCut", 1400.0f, 14500.0f, 1.9f, false } } }
    ));

    // 59: Bastl Thyme+ / Basil / MicroGranny (#10 & #28)
    rigs.push_back (makeRig (
        "Thyme+ Robot Seq",
        "Bastl Thyme+/Basil-inspired Robot & 2x Blur",
        "Experimental & Lab", 0, 4, 340.0f, 0.50f, 0.48f,
        {
            { "fbAllTaps", 1.0f }, { "fbComp", 1.0f },
            { "preampModel", 0.0f }, { "dacModel", 7.0f },
            { "ramMode", 1.0f }, { "halfSpeedBlur", 0.36f },
            { "robot0Target", 1.0f }, { "robot0Wave", 0.0f }, { "robot0Rate", 0.85f }, { "robot0Depth", 0.28f },
            { "tap0subdiv", 2.0f }, { "tap1subdiv", 5.0f }, { "tap2subdiv", 7.0f }, { "tap3subdiv", 8.0f },
            { "tap*panAlt", 0.74f }, { "tap*loCut", 100.0f }
        },
        { "Robot", "bipolar", 0.64f, { { "robot0Depth", -0.85f, 0.85f, 1.0f, false } } },
        { "RobRate", "%", 0.34f, { { "robot0Rate", 0.10f, 6.50f, 1.8f, false } } },
        { "Blur", "%", 0.38f, { { "halfSpeedBlur", 0.0f, 0.92f, 1.0f, false }, { "ramBend", 0.0f, 0.65f, 1.2f, false } } },
        { "Tone", "%", 0.52f, { { "tap*hiCut", 1200.0f, 13500.0f, 1.8f, false } } }
    ));

    // 60: Death By Audio Echo Dream 2 (#10)
    rigs.push_back (makeRig (
        "Echo Dream 2 Fuzz",
        "DBA Echo Dream 2-inspired PT2399 + master fuzz",
        "Modulation & Chaos", 0, 2, 360.0f, 0.50f, 0.48f,
        {
            { "fbAllTaps", 0.0f }, { "fbComp", 1.0f },
            { "preampModel", 3.0f }, { "preampDrive", 0.36f }, { "dacModel", 8.0f },
            { "clockModWave", 1.0f }, { "clockModRate", 1.4f }, { "clockModDepth", 0.36f }, { "clockModShape", 0.45f },
            { "masterFuzz", 0.40f },
            { "tap0subdiv", 8.0f }, { "tap1subdiv", 10.0f },
            { "tap0pan", -0.28f }, { "tap1pan", 0.28f }, { "tap*loCut", 120.0f }, { "tap*gain", 0.70f }
        },
        { "Fuzz", "%", 0.40f, { { "masterFuzz", 0.0f, 1.0f, 1.0f, false } } },
        { "ModDep", "%", 0.44f, { { "clockModDepth", 0.0f, 0.92f, 1.0f, false } } },
        { "ModSpd", "%", 0.38f, { { "clockModRate", 0.15f, 9.50f, 1.8f, false }, { "clockModShape", 0.0f, 1.0f, 1.0f, false } } },
        { "Tone", "%", 0.44f, { { "tap*hiCut", 850.0f, 8800.0f, 1.8f, false } } }
    ));

    // 61: SOMA Laboratory Cosmos / Lyra-8 FX (#10)
    rigs.push_back (makeRig (
        "Cosmos Prime Drift",
        "SOMA Cosmos/Lyra-8-inspired prime drift & FM",
        "Ambient, Pitch & Multi-Tap", 0, 8, 920.0f, 0.72f, 0.56f,
        {
            { "spacingMode", 5.0f }, { "fbAllTaps", 1.0f }, { "fbComp", 1.0f }, // Prime ratios
            { "preampModel", 3.0f }, { "dacModel", 1.0f },
            { "selfFmAmt", 0.26f }, { "echoDensity", 0.68f }, { "diffSize", 1.55f },
            { "tap*attack", 0.58f }, { "tap*disp", 0.52f }, { "tap*panAlt", 0.88f }, { "tap*loCut", 95.0f }
        },
        { "Drift", "%", 0.56f, { { "echoDensity", 0.15f, 0.96f, 1.0f, false }, { "diffSize", 0.65f, 2.0f, 1.0f, false } } },
        { "SelfFM", "%", 0.32f, { { "selfFmAmt", 0.0f, 0.88f, 1.3f, false } } },
        { "Blur", "%", 0.48f, { { "tap*disp", 0.0f, 0.92f, 1.0f, false }, { "tap*attack", 0.0f, 0.88f, 1.0f, false } } },
        { "Drive", "%", 0.36f, { { "preampDrive", 0.0f, 0.85f, 1.0f, false }, { "tap*hiCut", 1200.0f, 12000.0f, 1.8f, false } } }
    ));

    // 62: Ursa Major Space Station SST-282 (#10)
    rigs.push_back (makeRig (
        "Space Station 282",
        "Ursa Major SST-282-inspired 16-tap early room",
        "Digital & Studio Rack", 0, 16, 260.0f, 0.48f, 0.48f,
        {
            { "spacingMode", 6.0f }, { "fbAllTaps", 1.0f }, { "fbComp", 1.0f }, // SST282 16-tap cluster
            { "preampModel", 0.0f }, { "dacModel", 4.0f }, // 10-bit early rack crunch
            { "brokenTapAmt", 0.32f }, { "echoDensity", 0.42f }, { "stereoWidth", 1.42f },
            { "tap*panAlt", 0.86f }, { "tap*loCut", 130.0f }, { "tap*hiCutDarken", 7200.0f }
        },
        { "Audition", "%", 0.48f, { { "echoDensity", 0.0f, 0.88f, 1.0f, false }, { "taper", -0.85f, 0.35f, 1.0f, false } } },
        { "Broken", "%", 0.34f, { { "brokenTapAmt", 0.0f, 1.0f, 1.0f, false } } },
        { "Width", "%", 0.70f, { { "stereoWidth", 0.0f, 1.95f, 1.0f, false } } },
        { "Tone", "%", 0.50f, { { "tap*hiCutDarken", 1600.0f, 12000.0f, 1.8f, false } } }
    ));

    // 63: Valhalla Supermassive (#10)
    rigs.push_back (makeRig (
        "Supermassive Warp",
        "Valhalla Supermassive-inspired warped echo cloud",
        "Ambient, Pitch & Multi-Tap", 0, 8, 560.0f, 0.68f, 0.54f,
        {
            { "spacingMode", 4.0f }, { "fbAllTaps", 1.0f }, { "fbComp", 1.0f },
            { "preampModel", 0.0f }, { "dacModel", 0.0f },
            { "netWarpAmt", 0.64f }, { "echoDensity", 0.72f }, { "diffSize", 1.65f },
            { "ghostAmt", 0.35f }, { "ghostDetuneHz", 5.5f },
            { "tap*attack", 0.52f }, { "tap*disp", 0.56f }, { "tap*panAlt", 0.90f }, { "tap*loCut", 90.0f }
        },
        { "Warp", "%", 0.64f, { { "netWarpAmt", 0.0f, 1.0f, 1.0f, false } } },
        { "Density", "%", 0.72f, { { "echoDensity", 0.0f, 1.0f, 1.0f, false }, { "diffSize", 0.50f, 2.0f, 1.0f, false } } },
        { "Mod", "%", 0.42f, { { "ghostAmt", 0.0f, 0.88f, 1.0f, false }, { "diffModDepth", 0.0f, 0.90f, 1.0f, false } } },
        { "Tone", "%", 0.58f, { { "tap*hiCut", 1400.0f, 16500.0f, 1.9f, false }, { "tiltEqDb", -5.0f, 4.0f, 1.0f, false } } }
    ));

    // 64: Lunacy Audio Taps & Portals (#29)
    rigs.push_back (makeRig (
        "Taps & Portals",
        "Lunacy-inspired tuned tap bank & nested portals",
        "Ambient, Pitch & Multi-Tap", 0, 8, 420.0f, 0.36f, 0.52f,
        {
            { "fbAllTaps", 1.0f }, { "fbComp", 1.0f },
            { "preampModel", 4.0f }, { "dacModel", 1.0f },
            { "scaleMode", 1.0f }, { "scaleRoot", 0.0f },
            { "tapPitchResMode", 2.0f }, { "tapPitchResMix", 0.54f }, // NarrowBPF tuned bank
            { "portal0Src", 5.0f }, { "portal0Dst", 1.0f }, { "portal0Lvl", 0.52f },
            { "portal1Src", 7.0f }, { "portal1Dst", 0.0f }, { "portal1Lvl", 0.44f },
            { "fbReturnDelayMs", 65.0f }, { "tapeDropouts", 0.16f }, { "tapeDust", 0.14f },
            { "tap*panAlt", 0.84f }, { "tap*loCut", 85.0f }
        },
        { "ResMix", "%", 0.54f, { { "tapPitchResMix", 0.0f, 1.0f, 1.0f, false } } },
        { "Portals", "%", 0.55f, { { "portal0Lvl", 0.0f, 0.88f, 1.0f, false }, { "portal1Lvl", 0.0f, 0.80f, 1.0f, false } } },
        { "RetDly", "%", 0.22f, { { "fbReturnDelayMs", 20.0f, 450.0f, 1.6f, false }, { "fbReturnFeel", -0.6f, 0.6f, 1.0f, false } } },
        { "TapeFx", "%", 0.28f, { { "tapeDropouts", 0.0f, 0.78f, 1.0f, false }, { "tapeDust", 0.0f, 0.75f, 1.0f, false } } }
    ));

    // 65: Eurorack Karplus 1V/Oct & Modal Comb (#27 - Mimeophon / Starlab / Rainmaker)
    rigs.push_back (makeRig (
        "Karplus 1V/Oct Comb",
        "Mimeophon/Rainmaker-inspired 1V/Oct modal string",
        "Experimental & Lab", 0, 2, 180.0f, 0.30f, 0.56f,
        {
            { "delayOff", 1.0f }, { "fbAllTaps", 0.0f },
            { "combEnable", 1.0f }, { "combMidiNote", 57.0f }, { "combDecay", 0.90f },
            { "combColor", 0.64f }, { "combGlimmer", 0.34f }, { "combModalAmt", 0.42f },
            { "tap0pan", -0.55f }, { "tap1pan", 0.55f }, { "tap*loCut", 70.0f }, { "tap*gain", 1.40f }
        },
        { "Pitch", "%", 21.0f / 48.0f, { { "combMidiNote", 36.0f, 84.0f, 1.0f, false } } },
        { "Decay", "%", 0.84f, { { "combDecay", 0.25f, 0.98f, 0.7f, false } } },
        { "Color", "%", 0.64f, { { "combColor", 0.05f, 0.98f, 1.0f, false }, { "combGlimmer", 0.0f, 0.82f, 1.1f, false } } },
        { "Modal", "%", 0.42f, { { "combModalAmt", 0.0f, 1.0f, 1.0f, false } } }
    ));

    // 66: Eurorack Raw 512-Stage BBD (#27 - Doepfer A-188-1 / XAOC Sarajewo)
    rigs.push_back (makeRig (
        "Raw 512-Stage BBD",
        "Doepfer A-188-1-inspired raw BBD & clock bleed",
        "Analog & BBD", 0, 2, 220.0f, 0.54f, 0.48f,
        {
            { "fbAllTaps", 0.0f }, { "fbComp", 1.0f },
            { "preampModel", 2.0f }, { "dacModel", 2.0f },
            { "bbdStages", 3.0f }, { "bbdAaBypass", 1.0f }, { "bbdClockBleed", 0.28f },
            { "clockModWave", 1.0f }, { "clockModRate", 0.95f }, { "clockModDepth", 0.26f },
            { "tap0subdiv", 8.0f }, { "tap1subdiv", 10.0f },
            { "tap0pan", -0.45f }, { "tap1pan", 0.45f }, { "tap*loCut", 110.0f }
        },
        { "Bleed", "%", 0.30f, { { "bbdClockBleed", 0.0f, 0.95f, 1.0f, false } } },
        { "Mod", "%", 0.32f, { { "clockModDepth", 0.0f, 0.80f, 1.1f, false }, { "clockModRate", 0.15f, 6.50f, 1.6f, false } } },
        { "Drive", "%", 0.40f, { { "preampDrive", 0.0f, 0.90f, 1.0f, false } } },
        { "Tone", "%", 0.42f, { { "tap*hiCut", 900.0f, 8400.0f, 1.8f, false } } }
    ));

    // 67: Eurorack Spring Tank & Tube Ensemble (#27 - Magneto / Ghost / Fusion Delay)
    rigs.push_back (makeRig (
        "Spring Tank Echo",
        "Magneto/Fusion-inspired spring drip & tube sub",
        "Tape & Drum", 0, 4, 380.0f, 0.52f, 0.50f,
        {
            { "fbAllTaps", 1.0f }, { "fbComp", 1.0f },
            { "preampModel", 3.0f }, { "dacModel", 1.0f },
            { "springMode", 2.0f }, { "springAmt", 0.58f }, { "tubeEnsembleAmt", 0.46f },
            { "tap0subdiv", 2.0f }, { "tap1subdiv", 5.0f }, { "tap2subdiv", 7.0f }, { "tap3subdiv", 8.0f },
            { "tap*panAlt", 0.64f }, { "tap*loCut", 105.0f }
        },
        { "Spring", "%", 0.58f, { { "springAmt", 0.0f, 1.0f, 1.0f, false } } },
        { "TubeSub", "%", 0.46f, { { "tubeEnsembleAmt", 0.0f, 1.0f, 1.0f, false } } },
        { "Age", "%", 0.34f, { { "tapeAge", 0.0f, 0.85f, 1.0f, false }, { "preampDrive", 0.0f, 0.80f, 1.0f, false } } },
        { "Tone", "%", 0.48f, { { "tap*hiCut", 1200.0f, 11000.0f, 1.8f, false } } }
    ));

    // 68: Eurorack Data Bender CD-Skip & A-Law RAM (#28 - Data Bender / Crush / Tyme Sefari)
    rigs.push_back (makeRig (
        "Data Bender CD-Skip",
        "Qu-Bit/Tyme Sefari-inspired CD-skip & A-Law RAM",
        "Modulation & Chaos", 0, 4, 320.0f, 0.48f, 0.52f,
        {
            { "fbAllTaps", 1.0f }, { "fbComp", 1.0f },
            { "preampModel", 0.0f }, { "dacModel", 7.0f },
            { "cdSkipAmt", 0.56f }, { "cdSkipRateHz", 10.0f }, { "cmosBendAmt", 0.34f },
            { "ramMode", 2.0f }, { "ramBend", 0.28f },
            { "tap0subdiv", 2.0f }, { "tap1subdiv", 5.0f }, { "tap2subdiv", 7.0f }, { "tap3subdiv", 8.0f },
            { "tap*panAlt", 0.76f }, { "tap*loCut", 95.0f }
        },
        { "Skip", "%", 0.56f, { { "cdSkipAmt", 0.0f, 1.0f, 1.0f, false }, { "cdSkipRateHz", 2.0f, 24.0f, 1.5f, false } } },
        { "Bend", "%", 0.36f, { { "cmosBendAmt", 0.0f, 0.92f, 1.0f, false }, { "ramBend", 0.0f, 0.85f, 1.0f, false } } },
        { "Scrub", "%", 0.25f, { { "ramScrub", 0.0f, 0.90f, 1.0f, false }, { "halfSpeedBlur", 0.0f, 0.75f, 1.1f, false } } },
        { "Tone", "%", 0.54f, { { "tap*hiCut", 1200.0f, 15000.0f, 1.9f, false } } }
    ));

    // 69: Eurorack Morphagene Reel & Strega Chaos (#28 - Morphagene / Lubadh / Strega / Nautilus)
    rigs.push_back (makeRig (
        "Morphagene Splice",
        "Morphagene/Strega-inspired reel genes & Chroma",
        "Experimental & Lab", 0, 4, 460.0f, 0.58f, 0.52f,
        {
            { "fbAllTaps", 1.0f }, { "fbComp", 1.0f },
            { "preampModel", 4.0f }, { "dacModel", 1.0f },
            { "reelSplices", 4.0f }, { "geneSize", 0.38f }, { "geneSlide", 0.28f }, { "sparScatter", 0.44f },
            { "overdubWear", 0.42f }, { "dualPtChaos", 0.32f }, { "chromaAmt", 0.36f },
            { "tap0subdiv", 2.0f }, { "tap1subdiv", 5.0f }, { "tap2subdiv", 7.0f }, { "tap3subdiv", 8.0f },
            { "tap*panAlt", 0.78f }, { "tap*loCut", 100.0f }, { "tap*gain", 1.35f }
        },
        { "Gene", "%", 0.38f, { { "geneSize", 0.08f, 0.95f, 1.0f, false }, { "geneSlide", 0.0f, 0.95f, 1.0f, false } } },
        { "Spar", "%", 0.44f, { { "sparScatter", 0.0f, 1.0f, 1.0f, false }, { "motorInertia", 0.0f, 0.75f, 1.1f, false } } },
        { "Chroma", "%", 0.36f, { { "chromaAmt", 0.0f, 0.95f, 1.0f, false }, { "dualPtChaos", 0.0f, 0.85f, 1.1f, false } } },
        { "Wear", "%", 0.42f, { { "overdubWear", 0.0f, 0.95f, 1.0f, false }, { "tap*hiCut", 1100.0f, 12000.0f, 1.8f, false } } }
    ));

    // 70: Dual Channel Digital (Joyo / Wave-X D-SEED 4-mode copy/analog/mod/reverse delay)
    rigs.push_back (makeRig (
        "Dual Channel Digital",
        "Joyo / Wave-X D-SEED 4-mode copy/analog/mod/reverse delay",
        "Digital & Studio Rack", 0, 2, 380.0f, 0.44f, 0.42f,
        {
            { "fbAllTaps", 0.0f }, { "fbComp", 1.0f },
            { "preampModel", 0.0f }, { "dacModel", 0.0f },
            { "clockModWave", 1.0f }, { "clockModRate", 0.85f }, { "clockModDepth", 0.14f },
            { "tap0subdiv", 8.0f }, { "tap1subdiv", 8.0f },
            { "tap0pan", -0.22f }, { "tap1pan", 0.22f },
            { "tap*loCut", 90.0f }, { "tap*hiCut", 12500.0f }
        },
        { "Analog", "%", 0.25f, { { "tap*hiCut", 16000.0f, 2400.0f, 1.3f, false }, { "preampDrive", 0.0f, 0.35f, 1.0f, false } } },
        { "Mod", "%", 0.18f, { { "clockModDepth", 0.0f, 0.52f, 1.1f, false }, { "clockModRate", 0.4f, 1.8f, 1.0f, false } } },
        { "Reverse", "%", 0.0f, { { "tap*revGrad", 0.0f, 1.0f, 1.0f, false }, { "tap*attack", 0.0f, 0.35f, 1.0f, false } } },
        { "Spread", "%", 0.22f, { { "tap*panAlt", 0.0f, 0.85f, 1.0f, false }, { "stereoSpreadMs", 0.0f, 18.0f, 1.0f, false } } }
    ));

    // =========================================================================
    // Indices 71..120: v1.11.0 50-Pedal Expansion
    // =========================================================================

    // 71: Boss DM-2 / DM-2W
    rigs.push_back (makeRig (
        "Waza 300ms Analog",
        "Boss DM-2 / DM-2W-inspired MN3005 BBD echo",
        "Analog & BBD", 0, 2, 295.0f, 0.46f, 0.43f,
        {
            { "fbAllTaps", 0.0f }, { "fbComp", 1.0f },
            { "preampModel", 2.0f }, { "dacModel", 2.0f }, { "companderOn", 1.0f }, { "bbdStages", 2.0f },
            { "tap0subdiv", 8.0f }, { "tap1subdiv", 8.0f },
            { "tap0pan", -0.18f }, { "tap1pan", 0.18f }, { "tap*loCut", 115.0f }
        },
        { "Custom", "%", 0.35f, { { "tap*hiCut", 1900.0f, 6200.0f, 1.6f, false }, { "tiltEqDb", -4.5f, 2.5f, 1.0f, false } } },
        { "Warmth", "%", 0.42f, { { "preampDrive", 0.08f, 0.68f, 1.0f, false }, { "driveNoise", 0.0f, 0.18f, 1.3f, false } } },
        { "Slew", "%", 0.38f, { { "delaySlewMs", 25.0f, 240.0f, 1.4f, false } } },
        { "Spread", "%", 0.20f, { { "tap*panAlt", 0.0f, 0.72f, 1.0f, false }, { "stereoSpreadMs", 0.0f, 12.0f, 1.0f, false } } }
    ));

    // 72: Boss DM-101
    rigs.push_back (makeRig (
        "12-Mode 8-Chip BBD",
        "Boss DM-101-inspired 8-BBD multi-head analog delay",
        "Analog & BBD", 1, 4, 410.0f, 0.48f, 0.45f,
        {
            { "fbAllTaps", 1.0f }, { "fbComp", 1.0f },
            { "preampModel", 2.0f }, { "dacModel", 2.0f }, { "companderOn", 1.0f }, { "bbdStages", 2.0f },
            { "stereoMode", 1.0f }, { "stereoWidth", 1.32f },
            { "clockModWave", 1.0f }, { "clockModStereoPhase", 90.0f },
            { "tap0subdiv", 2.0f }, { "tap1subdiv", 5.0f }, { "tap2subdiv", 7.0f }, { "tap3subdiv", 8.0f },
            { "tap*panAlt", 0.68f }, { "tap*loCut", 105.0f }
        },
        { "Mod", "%", 0.40f, { { "clockModDepth", 0.0f, 0.64f, 1.1f, false }, { "clockModRate", 0.25f, 3.20f, 1.4f, false } } },
        { "Var", "%", 0.46f, { { "tapSpread", 0.15f, 1.0f, 1.0f, false }, { "echoDensity", 0.0f, 0.65f, 1.0f, false } } },
        { "Tone", "%", 0.44f, { { "tap*hiCut", 1300.0f, 7600.0f, 1.7f, false }, { "tap*hiCutDarken", 0.0f, 0.55f, 1.0f, false } } },
        { "Drive", "%", 0.34f, { { "preampDrive", 0.0f, 0.72f, 1.0f, false }, { "bbdClockBleed", 0.0f, 0.28f, 1.3f, false } } }
    ));

    // 73: MXR Carbon Copy / Deluxe
    rigs.push_back (makeRig (
        "Dark Carbon BBD",
        "MXR Carbon Copy / Deluxe-inspired dark BBD echo",
        "Analog & BBD", 0, 2, 360.0f, 0.48f, 0.44f,
        {
            { "fbAllTaps", 0.0f }, { "fbComp", 1.0f },
            { "preampModel", 2.0f }, { "dacModel", 2.0f }, { "companderOn", 1.0f }, { "bbdStages", 1.0f },
            { "clockModWave", 1.0f }, { "clockModStereoPhase", 45.0f },
            { "tap0subdiv", 8.0f }, { "tap1subdiv", 7.0f },
            { "tap0pan", -0.24f }, { "tap1pan", 0.24f }, { "tap*loCut", 125.0f }
        },
        { "Bright", "%", 0.28f, { { "tap*hiCut", 1100.0f, 5800.0f, 1.7f, false }, { "tiltEqDb", -6.0f, 2.0f, 1.0f, false } } },
        { "Mod", "%", 0.36f, { { "clockModDepth", 0.0f, 0.58f, 1.1f, false }, { "clockModRate", 0.30f, 2.80f, 1.4f, false } } },
        { "Drive", "%", 0.34f, { { "preampDrive", 0.05f, 0.70f, 1.0f, false } } },
        { "Width", "%", 0.28f, { { "tap*panAlt", 0.0f, 0.78f, 1.0f, false }, { "stereoSpreadMs", 0.0f, 10.0f, 1.0f, false } } }
    ));

    // 74: Ibanez AD-9 / AD-999
    rigs.push_back (makeRig (
        "Nine-Chip 900ms BBD",
        "Ibanez AD-9 / AD-999-inspired warm multi-chip BBD",
        "Analog & BBD", 0, 2, 460.0f, 0.46f, 0.44f,
        {
            { "fbAllTaps", 0.0f }, { "fbComp", 1.0f },
            { "preampModel", 2.0f }, { "dacModel", 2.0f }, { "companderOn", 1.0f }, { "bbdStages", 2.0f },
            { "tap0subdiv", 8.0f }, { "tap1subdiv", 10.0f },
            { "tap0pan", -0.26f }, { "tap1pan", 0.26f }, { "tap*loCut", 110.0f }
        },
        { "Tone", "%", 0.40f, { { "tap*hiCut", 1200.0f, 6400.0f, 1.7f, false }, { "tap*hiCutDarken", 0.05f, 0.65f, 1.0f, false } } },
        { "Bloom", "%", 0.38f, { { "preampDrive", 0.05f, 0.74f, 1.0f, false }, { "driveNoise", 0.0f, 0.20f, 1.3f, false } } },
        { "Slew", "%", 0.42f, { { "delaySlewMs", 30.0f, 260.0f, 1.4f, false } } },
        { "Mod", "%", 0.16f, { { "clockModDepth", 0.0f, 0.45f, 1.2f, false }, { "clockModRate", 0.25f, 2.20f, 1.3f, false } } }
    ));

    // 75: Way Huge Aqua-Puss
    rigs.push_back (makeRig (
        "Bright 300ms Slap",
        "Way Huge Aqua-Puss-inspired punchy analog slapback",
        "Analog & BBD", 0, 2, 135.0f, 0.34f, 0.42f,
        {
            { "fbAllTaps", 0.0f }, { "fbComp", 1.0f },
            { "preampModel", 2.0f }, { "dacModel", 2.0f }, { "companderOn", 1.0f }, { "bbdStages", 2.0f },
            { "tap0subdiv", 5.0f }, { "tap1subdiv", 8.0f },
            { "tap0pan", -0.15f }, { "tap1pan", 0.15f }, { "tap*loCut", 140.0f }
        },
        { "Snap", "%", 0.62f, { { "tap*hiCut", 2200.0f, 9200.0f, 1.6f, false }, { "tiltEqDb", -2.0f, 4.5f, 1.0f, false } } },
        { "Drive", "%", 0.36f, { { "preampDrive", 0.05f, 0.78f, 1.0f, false } } },
        { "Slap", "%", 0.30f, { { "stereoSpreadMs", 0.0f, 16.0f, 1.0f, false }, { "tap*panAlt", 0.0f, 0.65f, 1.0f, false } } },
        { "Bleed", "%", 0.18f, { { "bbdClockBleed", 0.0f, 0.35f, 1.2f, false } } }
    ));

    // 76: Moog MF-104M
    rigs.push_back (makeRig (
        "Moogerfooger BBD",
        "Moog MF-104M-inspired lush drive & LFO BBD",
        "Analog & BBD", 0, 2, 480.0f, 0.50f, 0.45f,
        {
            { "fbAllTaps", 0.0f }, { "fbComp", 1.0f },
            { "preampModel", 2.0f }, { "dacModel", 2.0f }, { "companderOn", 1.0f }, { "bbdStages", 2.0f },
            { "clockModWave", 2.0f }, { "clockModStereoPhase", 60.0f },
            { "tap0subdiv", 8.0f }, { "tap1subdiv", 7.0f },
            { "tap0pan", -0.35f }, { "tap1pan", 0.35f }, { "tap*loCut", 95.0f }
        },
        { "Drive", "%", 0.48f, { { "preampDrive", 0.10f, 0.88f, 1.0f, false }, { "driveNoise", 0.0f, 0.22f, 1.3f, false } } },
        { "LFO", "%", 0.44f, { { "clockModDepth", 0.0f, 0.76f, 1.1f, false }, { "clockModRate", 0.15f, 5.50f, 1.6f, false } } },
        { "Spill", "%", 0.45f, { { "tap*hiCut", 1000.0f, 6800.0f, 1.7f, false }, { "tap*res", 0.10f, 0.58f, 1.1f, false } } },
        { "Shape", "%", 0.35f, { { "clockModShape", 0.0f, 1.0f, 1.0f, false }, { "delaySlewMs", 20.0f, 220.0f, 1.3f, false } } }
    ));

    // 77: Chase Bliss Tonal Recall RKM
    rigs.push_back (makeRig (
        "Red Knob RKM BBD",
        "Chase Bliss Tonal Recall RKM-inspired dual-MN3005 BBD",
        "Analog & BBD", 1, 2, 430.0f, 0.50f, 0.45f,
        {
            { "fbAllTaps", 0.0f }, { "fbComp", 1.0f },
            { "preampModel", 2.0f }, { "dacModel", 2.0f }, { "companderOn", 1.0f }, { "bbdStages", 2.0f },
            { "clockModWave", 3.0f }, { "clockModStereoPhase", 90.0f },
            { "tap0subdiv", 7.0f }, { "tap1subdiv", 8.0f },
            { "tap0pan", -0.58f }, { "tap1pan", 0.58f }, { "tap*loCut", 100.0f }
        },
        { "Tone", "%", 0.46f, { { "tap*hiCut", 1100.0f, 7800.0f, 1.8f, false }, { "tiltEqDb", -5.5f, 3.0f, 1.0f, false } } },
        { "Mod", "%", 0.48f, { { "clockModDepth", 0.0f, 0.74f, 1.1f, false }, { "clockModRate", 0.20f, 4.80f, 1.5f, false } } },
        { "Ramp", "%", 0.36f, { { "clockModShape", 0.0f, 1.0f, 1.0f, false }, { "clockModRand", 0.0f, 0.60f, 1.2f, false } } },
        { "Drive", "%", 0.38f, { { "preampDrive", 0.05f, 0.80f, 1.0f, false }, { "bbdClockBleed", 0.0f, 0.30f, 1.2f, false } } }
    ));

    // 78: Suhr Discovery
    rigs.push_back (makeRig (
        "Discovery Sculpt BBD",
        "Suhr Discovery-inspired sculpted filter analog BBD",
        "Analog & BBD", 0, 2, 400.0f, 0.46f, 0.44f,
        {
            { "fbAllTaps", 0.0f }, { "fbComp", 1.0f },
            { "preampModel", 2.0f }, { "dacModel", 2.0f }, { "companderOn", 1.0f }, { "bbdStages", 2.0f },
            { "clockModWave", 1.0f }, { "clockModStereoPhase", 75.0f },
            { "tap0subdiv", 8.0f }, { "tap1subdiv", 7.0f },
            { "tap0pan", -0.42f }, { "tap1pan", 0.42f }
        },
        { "HiCut", "%", 0.52f, { { "tap*hiCut", 1200.0f, 9600.0f, 1.8f, false } } },
        { "LoCut", "%", 0.32f, { { "tap*loCut", 45.0f, 680.0f, 1.6f, false } } },
        { "Mod", "%", 0.38f, { { "clockModDepth", 0.0f, 0.62f, 1.1f, false }, { "clockModRate", 0.25f, 3.60f, 1.4f, false } } },
        { "Drive", "%", 0.30f, { { "preampDrive", 0.0f, 0.65f, 1.0f, false }, { "tiltEqDb", -4.0f, 4.0f, 1.0f, false } } }
    ));

    // 79: Diamond Memory Lane 2 / Jr.
    rigs.push_back (makeRig (
        "Memory Lane Tilt",
        "Diamond Memory Lane 2 / Jr.-inspired tilt-EQ analog delay",
        "Analog & BBD", 0, 2, 415.0f, 0.46f, 0.44f,
        {
            { "fbAllTaps", 0.0f }, { "fbComp", 1.0f },
            { "preampModel", 2.0f }, { "dacModel", 2.0f }, { "companderOn", 1.0f },
            { "clockModWave", 1.0f }, { "clockModStereoPhase", 55.0f },
            { "tap0subdiv", 8.0f }, { "tap1subdiv", 7.0f },
            { "tap0pan", -0.34f }, { "tap1pan", 0.34f }, { "tap*loCut", 100.0f }
        },
        { "Tilt", "%", 0.46f, { { "tiltEqDb", -6.5f, 6.5f, 1.0f, false }, { "tap*hiCut", 1400.0f, 8800.0f, 1.7f, false } } },
        { "Mod", "%", 0.36f, { { "clockModDepth", 0.0f, 0.56f, 1.1f, false }, { "clockModRate", 0.25f, 2.50f, 1.3f, false } } },
        { "Warmth", "%", 0.34f, { { "preampDrive", 0.05f, 0.68f, 1.0f, false } } },
        { "Spread", "%", 0.34f, { { "tap*panAlt", 0.0f, 0.80f, 1.0f, false }, { "stereoSpreadMs", 0.0f, 14.0f, 1.0f, false } } }
    ));

    // 80: JHS Panther Cub V2
    rigs.push_back (makeRig (
        "Panther Roast BBD",
        "JHS Panther Cub V2-inspired warm modulated BBD",
        "Analog & BBD", 0, 2, 425.0f, 0.46f, 0.44f,
        {
            { "fbAllTaps", 0.0f }, { "fbComp", 1.0f },
            { "preampModel", 2.0f }, { "dacModel", 2.0f }, { "companderOn", 1.0f }, { "bbdStages", 2.0f },
            { "clockModWave", 1.0f }, { "clockModStereoPhase", 50.0f },
            { "tap0subdiv", 8.0f }, { "tap1subdiv", 7.0f },
            { "tap0pan", -0.30f }, { "tap1pan", 0.30f }, { "tap*loCut", 105.0f }
        },
        { "Roast", "%", 0.42f, { { "preampDrive", 0.08f, 0.78f, 1.0f, false }, { "tap*hiCut", 5800.0f, 1300.0f, 1.5f, false } } },
        { "Mod", "%", 0.40f, { { "clockModDepth", 0.0f, 0.64f, 1.1f, false }, { "clockModRate", 0.30f, 3.40f, 1.4f, false } } },
        { "Ratio", "%", 0.45f, { { "stereoRatio", 0.75f, 1.25f, 1.0f, false } } },
        { "Width", "%", 0.32f, { { "tap*panAlt", 0.0f, 0.78f, 1.0f, false }, { "stereoSpreadMs", 0.0f, 12.0f, 1.0f, false } } }
    ));

    // 81: Malekko Ekko 616
    rigs.push_back (makeRig (
        "Dark 616 Vibrato",
        "Malekko Ekko 616-inspired compact modulated BBD",
        "Analog & BBD", 0, 2, 340.0f, 0.48f, 0.44f,
        {
            { "fbAllTaps", 0.0f }, { "fbComp", 1.0f },
            { "preampModel", 2.0f }, { "dacModel", 2.0f }, { "companderOn", 1.0f }, { "bbdStages", 1.0f },
            { "clockModWave", 1.0f }, { "clockModStereoPhase", 65.0f },
            { "tap0subdiv", 8.0f }, { "tap1subdiv", 8.0f },
            { "tap0pan", -0.25f }, { "tap1pan", 0.25f }, { "tap*loCut", 120.0f }
        },
        { "Depth", "%", 0.44f, { { "clockModDepth", 0.0f, 0.72f, 1.1f, false } } },
        { "Speed", "%", 0.38f, { { "clockModRate", 0.25f, 5.20f, 1.6f, false } } },
        { "Dark", "%", 0.42f, { { "tap*hiCut", 1100.0f, 5600.0f, 1.7f, false }, { "preampDrive", 0.05f, 0.65f, 1.0f, false } } },
        { "Bleed", "%", 0.22f, { { "bbdClockBleed", 0.0f, 0.40f, 1.2f, false } } }
    ));

    // 82: Seymour Duncan Vapor Trail Deluxe
    rigs.push_back (makeRig (
        "Vapor Trail Runaway",
        "Seymour Duncan Vapor Trail Deluxe-inspired runaway BBD",
        "Analog & BBD", 0, 2, 410.0f, 0.50f, 0.45f,
        {
            { "fbAllTaps", 0.0f }, { "fbComp", 1.0f },
            { "preampModel", 2.0f }, { "dacModel", 2.0f }, { "companderOn", 1.0f }, { "bbdStages", 2.0f },
            { "clockModWave", 1.0f }, { "clockModStereoPhase", 80.0f },
            { "tap0subdiv", 8.0f }, { "tap1subdiv", 7.0f },
            { "tap0pan", -0.38f }, { "tap1pan", 0.38f }, { "tap*loCut", 105.0f }
        },
        { "Mod", "%", 0.40f, { { "clockModDepth", 0.0f, 0.66f, 1.1f, false }, { "clockModRate", 0.25f, 3.80f, 1.4f, false } } },
        { "Runaway", "%", 0.30f, { { "envWarpAmt", 0.0f, 0.52f, 1.2f, false }, { "preampDrive", 0.08f, 0.78f, 1.0f, false } } },
        { "Tone", "%", 0.44f, { { "tap*hiCut", 1200.0f, 7200.0f, 1.7f, false } } },
        { "Duck", "%", 0.22f, { { "duck", 0.0f, 0.80f, 1.0f, false } } }
    ));

    // 83: Roland RE-201 / Boss RE-202
    rigs.push_back (makeRig (
        "Space Echo 201 Spring",
        "Roland RE-201 / Boss RE-202-inspired 3-head tape & spring",
        "Tape & Drum", 0, 3, 395.0f, 0.48f, 0.47f,
        {
            { "fbAllTaps", 1.0f }, { "fbComp", 1.0f },
            { "preampModel", 1.0f }, { "dacModel", 1.0f }, { "eraMode", 1.0f },
            { "springMode", 2.0f }, { "springAmt", 0.44f },
            { "clockModWave", 1.0f }, { "clockModRate", 0.65f }, { "clockModDepth", 0.20f },
            { "tap0subdiv", 2.0f }, { "tap1subdiv", 5.0f }, { "tap2subdiv", 8.0f },
            { "tap0pan", -0.44f }, { "tap1pan", 0.0f }, { "tap2pan", 0.44f },
            { "tap*loCut", 110.0f }
        },
        { "Spring", "%", 0.44f, { { "springAmt", 0.0f, 0.92f, 1.0f, false }, { "echoDensity", 0.0f, 0.55f, 1.0f, false } } },
        { "TapeAge", "%", 0.38f, { { "tapeAge", 0.0f, 0.85f, 1.0f, false }, { "tapeDropouts", 0.0f, 0.45f, 1.2f, false } } },
        { "Preamp", "%", 0.42f, { { "preampDrive", 0.05f, 0.82f, 1.0f, false }, { "driveNoise", 0.0f, 0.20f, 1.3f, false } } },
        { "Tone", "%", 0.46f, { { "tap*hiCut", 1400.0f, 9500.0f, 1.8f, false }, { "tiltEqDb", -5.0f, 3.5f, 1.0f, false } } }
    ));

    // 84: Strymon Deco
    rigs.push_back (makeRig (
        "Dual-Deck Tape Lag",
        "Strymon Deco-inspired studio tape lag & saturation",
        "Tape & Drum", 0, 2, 165.0f, 0.36f, 0.45f,
        {
            { "fbAllTaps", 0.0f }, { "fbComp", 1.0f },
            { "preampModel", 1.0f }, { "dacModel", 1.0f },
            { "adtEnable", 1.0f }, { "adtOffsetMs", 14.0f }, { "adtDepth", 0.28f }, { "adtRateHz", 0.45f },
            { "satinIps", 1.0f }, { "satinAzimuthMs", 0.35f },
            { "tap0subdiv", 5.0f }, { "tap1subdiv", 8.0f },
            { "tap0pan", -0.62f }, { "tap1pan", 0.62f }, { "tap*loCut", 80.0f }
        },
        { "Sat", "%", 0.46f, { { "preampDrive", 0.05f, 0.85f, 1.0f, false }, { "satinCrosstalk", 0.0f, 0.45f, 1.1f, false } } },
        { "Wobble", "%", 0.34f, { { "adtDepth", 0.0f, 0.80f, 1.1f, false }, { "clockModDepth", 0.0f, 0.48f, 1.2f, false } } },
        { "Lag", "%", 0.32f, { { "adtOffsetMs", 2.0f, 45.0f, 1.3f, false }, { "stereoSpreadMs", 0.0f, 22.0f, 1.0f, false } } },
        { "Tone", "%", 0.56f, { { "tap*hiCut", 1800.0f, 14500.0f, 1.8f, false }, { "tapeAge", 0.0f, 0.65f, 1.0f, false } } }
    ));

    // 85: Keeley Eccos
    rigs.push_back (makeRig (
        "Flanged Tape SOS",
        "Keeley Eccos-inspired stereo flanged tape echo",
        "Tape & Drum", 1, 2, 390.0f, 0.48f, 0.45f,
        {
            { "fbAllTaps", 0.0f }, { "fbComp", 1.0f },
            { "preampModel", 1.0f }, { "dacModel", 1.0f },
            { "stereoMode", 1.0f }, { "stereoWidth", 1.36f },
            { "clockModWave", 1.0f }, { "clockModStereoPhase", 120.0f },
            { "adtEnable", 1.0f }, { "adtOffsetMs", 4.5f }, { "adtDepth", 0.42f }, { "adtRateHz", 0.55f },
            { "tap0subdiv", 7.0f }, { "tap1subdiv", 8.0f },
            { "tap0pan", -0.72f }, { "tap1pan", 0.72f }, { "tap*loCut", 95.0f }
        },
        { "Flange", "%", 0.45f, { { "adtDepth", 0.0f, 0.90f, 1.0f, false }, { "adtRateHz", 0.15f, 2.60f, 1.4f, false } } },
        { "Tone", "%", 0.50f, { { "tap*hiCut", 1400.0f, 11500.0f, 1.8f, false }, { "tiltEqDb", -4.5f, 3.5f, 1.0f, false } } },
        { "Tape", "%", 0.36f, { { "tapeAge", 0.0f, 0.78f, 1.0f, false }, { "preampDrive", 0.0f, 0.70f, 1.0f, false } } },
        { "Duck", "%", 0.24f, { { "duck", 0.0f, 0.85f, 1.0f, false } } }
    ));

    // 86: Fulltone Tube Tape Echo
    rigs.push_back (makeRig (
        "All-Tube Tape Loop",
        "Fulltone Tube Tape Echo-inspired tube preamp tape delay",
        "Tape & Drum", 0, 2, 365.0f, 0.46f, 0.45f,
        {
            { "fbAllTaps", 0.0f }, { "fbComp", 1.0f },
            { "preampModel", 3.0f }, { "dacModel", 1.0f }, { "eraMode", 1.0f },
            { "tubeEnsembleAmt", 0.32f },
            { "clockModWave", 1.0f }, { "clockModRate", 0.52f }, { "clockModDepth", 0.16f },
            { "tap0subdiv", 8.0f }, { "tap1subdiv", 10.0f },
            { "tap0pan", -0.28f }, { "tap1pan", 0.28f }, { "tap*loCut", 105.0f }
        },
        { "Tube", "%", 0.46f, { { "preampDrive", 0.10f, 0.86f, 1.0f, false }, { "tubeEnsembleAmt", 0.0f, 0.80f, 1.0f, false } } },
        { "Tone", "%", 0.50f, { { "tap*hiCut", 1600.0f, 10800.0f, 1.8f, false }, { "tiltEqDb", -4.0f, 4.0f, 1.0f, false } } },
        { "Flutter", "%", 0.32f, { { "clockModDepth", 0.0f, 0.55f, 1.1f, false }, { "tapeAge", 0.0f, 0.72f, 1.0f, false } } },
        { "Motor", "%", 0.36f, { { "motorInertia", 0.0f, 0.80f, 1.1f, false }, { "delaySlewMs", 25.0f, 220.0f, 1.3f, false } } }
    ));

    // 87: T-Rex Replicator
    rigs.push_back (makeRig (
        "Chrome Cassette Dual",
        "T-Rex Replicator-inspired dual-head cassette tape echo",
        "Tape & Drum", 0, 2, 375.0f, 0.48f, 0.45f,
        {
            { "fbAllTaps", 1.0f }, { "fbComp", 1.0f },
            { "preampModel", 1.0f }, { "dacModel", 1.0f }, { "eraMode", 1.0f },
            { "clockModWave", 2.0f }, { "clockModRate", 0.78f }, { "clockModDepth", 0.24f },
            { "tapeDropouts", 0.18f }, { "tapeDust", 0.16f },
            { "tap0subdiv", 5.0f }, { "tap1subdiv", 8.0f },
            { "tap0pan", -0.40f }, { "tap1pan", 0.40f }, { "tap*loCut", 115.0f }
        },
        { "Chorus", "%", 0.40f, { { "clockModDepth", 0.0f, 0.68f, 1.1f, false }, { "clockModRate", 0.25f, 3.20f, 1.4f, false } } },
        { "Cassette", "%", 0.38f, { { "tapeAge", 0.05f, 0.88f, 1.0f, false }, { "tapeDropouts", 0.0f, 0.60f, 1.2f, false } } },
        { "Sat", "%", 0.40f, { { "preampDrive", 0.08f, 0.80f, 1.0f, false }, { "vhsScrape", 0.0f, 0.50f, 1.2f, false } } },
        { "Tone", "%", 0.44f, { { "tap*hiCut", 1200.0f, 8200.0f, 1.7f, false } } }
    ));

    // 88: EQD Disaster Transport Sr.
    rigs.push_back (makeRig (
        "Dual Transport Bleed",
        "EQD Disaster Transport Sr.-inspired dual modulated bleed",
        "Tape & Drum", 2, 4, 420.0f, 0.48f, 0.46f,
        {
            { "fbAllTaps", 1.0f }, { "fbComp", 1.0f },
            { "preampModel", 1.0f }, { "dacModel", 1.0f },
            { "springMode", 2.0f }, { "springAmt", 0.34f },
            { "clockModWave", 1.0f }, { "clockModStereoPhase", 95.0f },
            { "tap0subdiv", 7.0f }, { "tap1subdiv", 8.0f }, { "tap2subdiv", 5.0f }, { "tap3subdiv", 10.0f },
            { "tap*panAlt", 0.62f }, { "tap*loCut", 110.0f }, { "tap*serial2xN", 1.0f }
        },
        { "Bleed", "%", 0.46f, { { "crossFeedback", 0.0f, 0.88f, 1.0f, false }, { "echoDensity", 0.0f, 0.68f, 1.0f, false } } },
        { "Mod", "%", 0.42f, { { "clockModDepth", 0.0f, 0.72f, 1.1f, false }, { "clockModRate", 0.25f, 3.60f, 1.4f, false } } },
        { "Reverb", "%", 0.38f, { { "springAmt", 0.0f, 0.88f, 1.0f, false }, { "slurmAmt", 0.0f, 0.65f, 1.0f, false } } },
        { "Tone", "%", 0.46f, { { "tap*hiCut", 1200.0f, 8800.0f, 1.8f, false } } }
    ));

    // 89: Skreddy Echo
    rigs.push_back (makeRig (
        "Organic Flutter Tape",
        "Skreddy Echo-inspired warm flutter tape echo",
        "Tape & Drum", 0, 2, 385.0f, 0.46f, 0.44f,
        {
            { "fbAllTaps", 0.0f }, { "fbComp", 1.0f },
            { "preampModel", 1.0f }, { "dacModel", 1.0f },
            { "clockModWave", 1.0f }, { "clockModRate", 1.15f }, { "clockModDepth", 0.28f }, { "clockModRand", 0.25f },
            { "tap0subdiv", 8.0f }, { "tap1subdiv", 7.0f },
            { "tap0pan", -0.32f }, { "tap1pan", 0.32f }, { "tap*loCut", 105.0f }
        },
        { "Flutter", "%", 0.44f, { { "clockModDepth", 0.0f, 0.70f, 1.1f, false }, { "clockModRand", 0.0f, 0.72f, 1.1f, false } } },
        { "Tone", "%", 0.46f, { { "tap*hiCut", 1300.0f, 9200.0f, 1.8f, false }, { "tiltEqDb", -4.5f, 3.5f, 1.0f, false } } },
        { "Age", "%", 0.36f, { { "tapeAge", 0.0f, 0.80f, 1.0f, false }, { "preampDrive", 0.05f, 0.74f, 1.0f, false } } },
        { "Spread", "%", 0.32f, { { "tap*panAlt", 0.0f, 0.78f, 1.0f, false }, { "stereoSpreadMs", 0.0f, 14.0f, 1.0f, false } } }
    ));

    // 90: Strymon Brig
    rigs.push_back (makeRig (
        "Bucket-Loss Multi BBD",
        "Strymon Brig-inspired multi-voiced bucket-loss BBD",
        "Analog & BBD", 1, 2, 410.0f, 0.48f, 0.45f,
        {
            { "fbAllTaps", 0.0f }, { "fbComp", 1.0f },
            { "preampModel", 2.0f }, { "dacModel", 2.0f }, { "companderOn", 1.0f }, { "bbdStages", 2.0f },
            { "stereoMode", 1.0f }, { "stereoWidth", 1.34f },
            { "clockModWave", 1.0f }, { "clockModStereoPhase", 90.0f },
            { "tap0subdiv", 7.0f }, { "tap1subdiv", 8.0f },
            { "tap0pan", -0.66f }, { "tap1pan", 0.66f }, { "tap*loCut", 100.0f }
        },
        { "BktLoss", "%", 0.40f, { { "bbdClockBleed", 0.0f, 0.55f, 1.2f, false }, { "driveNoise", 0.0f, 0.25f, 1.3f, false } } },
        { "Filter", "%", 0.48f, { { "tap*hiCut", 1100.0f, 8400.0f, 1.8f, false }, { "tap*hiCutDarken", 0.0f, 0.60f, 1.0f, false } } },
        { "Mod", "%", 0.38f, { { "clockModDepth", 0.0f, 0.62f, 1.1f, false }, { "clockModRate", 0.25f, 3.00f, 1.4f, false } } },
        { "Drive", "%", 0.34f, { { "preampDrive", 0.0f, 0.76f, 1.0f, false } } }
    ));

    // 91: Boss DD-2 / DD-3 / DD-3T
    rigs.push_back (makeRig (
        "Stutter Hold Digital",
        "Boss DD-2 / DD-3 / DD-3T-inspired classic 12-bit hold delay",
        "Digital & Studio Rack", 0, 2, 340.0f, 0.44f, 0.42f,
        {
            { "fbAllTaps", 0.0f }, { "fbComp", 1.0f },
            { "preampModel", 0.0f }, { "dacModel", 3.0f },
            { "microLoopMs", 95.0f },
            { "tap0subdiv", 8.0f }, { "tap1subdiv", 8.0f },
            { "tap0pan", -0.18f }, { "tap1pan", 0.18f }, { "tap*loCut", 85.0f }
        },
        { "Hold", "%", 0.22f, { { "microLoopMix", 0.0f, 0.78f, 1.1f, false }, { "microLoopMs", 28.0f, 240.0f, 1.3f, false } } },
        { "Tone", "%", 0.64f, { { "tap*hiCut", 2400.0f, 15500.0f, 1.8f, false } } },
        { "Bit12", "%", 0.30f, { { "bitCrushBits", 16.0f, 10.0f, 1.0f, false }, { "degradeAmt", 0.0f, 0.42f, 1.2f, false } } },
        { "Spread", "%", 0.22f, { { "tap*panAlt", 0.0f, 0.75f, 1.0f, false }, { "stereoSpreadMs", 0.0f, 12.0f, 1.0f, false } } }
    ));

    // 92: Boss DD-7 / DD-8
    rigs.push_back (makeRig (
        "Compact Glitch & Warm",
        "Boss DD-7 / DD-8-inspired warm/glitch digital echo",
        "Digital & Studio Rack", 1, 2, 390.0f, 0.46f, 0.44f,
        {
            { "fbAllTaps", 0.0f }, { "fbComp", 1.0f },
            { "preampModel", 0.0f }, { "dacModel", 0.0f },
            { "stereoMode", 1.0f }, { "stereoWidth", 1.28f },
            { "clockModWave", 1.0f }, { "clockModStereoPhase", 90.0f },
            { "tap0subdiv", 8.0f }, { "tap1subdiv", 7.0f },
            { "tap0pan", -0.58f }, { "tap1pan", 0.58f }, { "tap*loCut", 85.0f }
        },
        { "Warm", "%", 0.36f, { { "tap*hiCut", 15000.0f, 2200.0f, 1.5f, false }, { "preampDrive", 0.0f, 0.45f, 1.0f, false } } },
        { "Glitch", "%", 0.20f, { { "microLoopMix", 0.0f, 0.75f, 1.1f, false }, { "cdSkipAmt", 0.0f, 0.55f, 1.2f, false } } },
        { "Mod", "%", 0.30f, { { "clockModDepth", 0.0f, 0.56f, 1.1f, false }, { "clockModRate", 0.30f, 2.80f, 1.3f, false } } },
        { "Shimmer", "%", 0.22f, { { "octUp1Mix", 0.0f, 0.60f, 1.1f, false }, { "echoDensity", 0.0f, 0.58f, 1.0f, false } } }
    ));

    // 93: Boss DD-20 Giga Delay
    rigs.push_back (makeRig (
        "Giga Twist & Smooth",
        "Boss DD-20-inspired dual-head smooth & twist digital delay",
        "Digital & Studio Rack", 1, 4, 420.0f, 0.46f, 0.45f,
        {
            { "fbAllTaps", 1.0f }, { "fbComp", 1.0f },
            { "preampModel", 0.0f }, { "dacModel", 0.0f },
            { "stereoMode", 1.0f }, { "stereoWidth", 1.32f },
            { "clockModWave", 1.0f }, { "clockModStereoPhase", 110.0f },
            { "tap0subdiv", 5.0f }, { "tap1subdiv", 7.0f }, { "tap2subdiv", 8.0f }, { "tap3subdiv", 10.0f },
            { "tap*panAlt", 0.72f }, { "tap*loCut", 90.0f }
        },
        { "Smooth", "%", 0.44f, { { "echoDensity", 0.0f, 0.72f, 1.0f, false }, { "diffSize", 0.45f, 1.50f, 1.0f, false } } },
        { "Twist", "%", 0.24f, { { "envWarpAmt", 0.0f, 0.55f, 1.2f, false }, { "delaySlewMs", 20.0f, 260.0f, 1.4f, false } } },
        { "Mod", "%", 0.34f, { { "clockModDepth", 0.0f, 0.62f, 1.1f, false }, { "clockModRate", 0.25f, 3.20f, 1.4f, false } } },
        { "Tone", "%", 0.58f, { { "tap*hiCut", 1600.0f, 15000.0f, 1.8f, false } } }
    ));

    // 94: DigiTech PDS 1002 / 8000
    rigs.push_back (makeRig (
        "PDS 8-Sec Lo-Bit",
        "DigiTech PDS 1002 / 8000-inspired lo-bit sampling delay",
        "Digital & Studio Rack", 0, 2, 520.0f, 0.48f, 0.45f,
        {
            { "fbAllTaps", 0.0f }, { "fbComp", 1.0f },
            { "preampModel", 0.0f }, { "dacModel", 4.0f },
            { "ramMode", 1.0f }, { "halfSpeedBlur", 0.28f },
            { "tap0subdiv", 8.0f }, { "tap1subdiv", 10.0f },
            { "tap0pan", -0.30f }, { "tap1pan", 0.30f }, { "tap*loCut", 95.0f }
        },
        { "LoBit", "%", 0.42f, { { "bitCrushBits", 14.0f, 8.0f, 1.0f, false }, { "degradeAmt", 0.05f, 0.68f, 1.1f, false } } },
        { "HalfSpd", "%", 0.34f, { { "halfSpeedBlur", 0.0f, 0.85f, 1.0f, false }, { "ramBend", 0.0f, 0.60f, 1.2f, false } } },
        { "Hold", "%", 0.24f, { { "microLoopMix", 0.0f, 0.78f, 1.1f, false } } },
        { "Tone", "%", 0.44f, { { "tap*hiCut", 1200.0f, 9200.0f, 1.7f, false } } }
    ));

    // 95: DigiTech Obscura
    rigs.push_back (makeRig (
        "Obscura Altered Echo",
        "DigiTech Obscura-inspired degraded tape & lo-fi altered echo",
        "Digital & Studio Rack", 1, 2, 405.0f, 0.48f, 0.45f,
        {
            { "fbAllTaps", 0.0f }, { "fbComp", 1.0f },
            { "preampModel", 1.0f }, { "dacModel", 3.0f },
            { "clockModWave", 2.0f }, { "clockModStereoPhase", 85.0f },
            { "tap0subdiv", 7.0f }, { "tap1subdiv", 8.0f },
            { "tap0pan", -0.58f }, { "tap1pan", 0.58f }, { "tap*loCut", 115.0f }
        },
        { "Degrade", "%", 0.46f, { { "degradeAmt", 0.05f, 0.85f, 1.0f, false }, { "tapeAge", 0.0f, 0.80f, 1.0f, false } } },
        { "Tone", "%", 0.44f, { { "tap*hiCut", 1000.0f, 8600.0f, 1.8f, false }, { "tiltEqDb", -5.5f, 2.5f, 1.0f, false } } },
        { "Mod", "%", 0.38f, { { "clockModDepth", 0.0f, 0.65f, 1.1f, false }, { "clockModRate", 0.25f, 3.60f, 1.4f, false } } },
        { "Reverse", "%", 0.15f, { { "tap*revGrad", 0.0f, 1.0f, 1.0f, false }, { "tap*attack", 0.0f, 0.40f, 1.0f, false } } }
    ));

    // 96: Ibanez DE7
    rigs.push_back (makeRig (
        "Cult Oscillating Echo",
        "Ibanez DE7-inspired warm oscillating echo mode",
        "Digital & Studio Rack", 0, 2, 370.0f, 0.50f, 0.44f,
        {
            { "fbAllTaps", 0.0f }, { "fbComp", 1.0f },
            { "preampModel", 1.0f }, { "dacModel", 1.0f }, { "eraMode", 1.0f },
            { "tap0subdiv", 8.0f }, { "tap1subdiv", 8.0f },
            { "tap0pan", -0.22f }, { "tap1pan", 0.22f }, { "tap*loCut", 110.0f }
        },
        { "EchoMode", "%", 0.52f, { { "tap*hiCut", 12000.0f, 1600.0f, 1.4f, false }, { "preampDrive", 0.0f, 0.72f, 1.0f, false } } },
        { "Darken", "%", 0.44f, { { "tap*hiCutDarken", 0.0f, 0.75f, 1.0f, false }, { "tapeAge", 0.0f, 0.68f, 1.0f, false } } },
        { "Slew", "%", 0.40f, { { "delaySlewMs", 20.0f, 250.0f, 1.4f, false } } },
        { "Spread", "%", 0.25f, { { "tap*panAlt", 0.0f, 0.76f, 1.0f, false }, { "stereoSpreadMs", 0.0f, 12.0f, 1.0f, false } } }
    ));

    // 97: Walrus Audio ARP-87
    rigs.push_back (makeRig (
        "Compact Lo-Fi 87",
        "Walrus Audio ARP-87-inspired compact lo-fi & slap digital",
        "Digital & Studio Rack", 0, 2, 355.0f, 0.44f, 0.44f,
        {
            { "fbAllTaps", 0.0f }, { "fbComp", 1.0f },
            { "preampModel", 1.0f }, { "dacModel", 3.0f },
            { "clockModWave", 1.0f }, { "clockModStereoPhase", 70.0f },
            { "tap0subdiv", 8.0f }, { "tap1subdiv", 7.0f },
            { "tap0pan", -0.38f }, { "tap1pan", 0.38f }
        },
        { "Dampen", "%", 0.46f, { { "tap*hiCut", 1400.0f, 12000.0f, 1.8f, false }, { "tap*loCut", 40.0f, 480.0f, 1.6f, false } } },
        { "X-Mod", "%", 0.38f, { { "clockModDepth", 0.0f, 0.66f, 1.1f, false }, { "clockModRate", 0.30f, 3.40f, 1.4f, false } } },
        { "LoFi", "%", 0.40f, { { "degradeAmt", 0.0f, 0.72f, 1.1f, false }, { "preampDrive", 0.0f, 0.65f, 1.0f, false } } },
        { "Width", "%", 0.36f, { { "tap*panAlt", 0.0f, 0.82f, 1.0f, false }, { "stereoSpreadMs", 0.0f, 14.0f, 1.0f, false } } }
    ));

    // 98: Walrus Audio Mako D1 V2
    rigs.push_back (makeRig (
        "Mako Dual Spread",
        "Walrus Audio Mako D1 V2-inspired stereo attack digital",
        "Digital & Studio Rack", 1, 2, 410.0f, 0.46f, 0.45f,
        {
            { "fbAllTaps", 0.0f }, { "fbComp", 1.0f },
            { "preampModel", 0.0f }, { "dacModel", 0.0f },
            { "stereoMode", 1.0f }, { "stereoWidth", 1.38f },
            { "clockModWave", 1.0f }, { "clockModStereoPhase", 110.0f },
            { "tap0subdiv", 7.0f }, { "tap1subdiv", 8.0f },
            { "tap0pan", -0.70f }, { "tap1pan", 0.70f }, { "tap*loCut", 90.0f }
        },
        { "Attack", "%", 0.28f, { { "tap*attack", 0.0f, 0.85f, 1.1f, false } } },
        { "Age", "%", 0.34f, { { "tapeAge", 0.0f, 0.80f, 1.0f, false }, { "degradeAmt", 0.0f, 0.62f, 1.1f, false } } },
        { "Mod", "%", 0.36f, { { "clockModDepth", 0.0f, 0.62f, 1.1f, false }, { "clockModRate", 0.25f, 3.00f, 1.4f, false } } },
        { "Spread", "%", 0.54f, { { "stereoWidth", 0.80f, 1.75f, 1.0f, false }, { "stereoSpreadMs", 0.0f, 22.0f, 1.0f, false } } }
    ));

    // 99: EHX Canyon / Grand Canyon
    rigs.push_back (makeRig (
        "Grand Canyon Multi",
        "EHX Canyon / Grand Canyon-inspired multi-tap & octave echo",
        "Digital & Studio Rack", 1, 4, 415.0f, 0.46f, 0.45f,
        {
            { "fbAllTaps", 1.0f }, { "fbComp", 1.0f },
            { "preampModel", 0.0f }, { "dacModel", 0.0f },
            { "octUp1Mix", 0.24f }, { "octSubMix", 0.14f },
            { "clockModWave", 1.0f }, { "clockModStereoPhase", 95.0f },
            { "tap0subdiv", 2.0f }, { "tap1subdiv", 5.0f }, { "tap2subdiv", 7.0f }, { "tap3subdiv", 8.0f },
            { "tap*panAlt", 0.74f }, { "tap*loCut", 95.0f }
        },
        { "Octave", "%", 0.34f, { { "octUp1Mix", 0.0f, 0.78f, 1.1f, false }, { "octSubMix", 0.0f, 0.55f, 1.1f, false } } },
        { "Mod", "%", 0.36f, { { "clockModDepth", 0.0f, 0.64f, 1.1f, false }, { "clockModRate", 0.25f, 3.40f, 1.4f, false } } },
        { "Shimmer", "%", 0.32f, { { "echoDensity", 0.0f, 0.74f, 1.0f, false }, { "slurmAmt", 0.0f, 0.70f, 1.0f, false } } },
        { "Tone", "%", 0.54f, { { "tap*hiCut", 1500.0f, 15000.0f, 1.8f, false } } }
    ));

    // 100: Keeley Caverns V2
    rigs.push_back (makeRig (
        "Caverns Spring & Shimmer",
        "Keeley Caverns V2-inspired modulated delay & shimmer spring",
        "Ambient, Pitch & Multi-Tap", 0, 2, 430.0f, 0.48f, 0.48f,
        {
            { "fbAllTaps", 0.0f }, { "fbComp", 1.0f },
            { "preampModel", 1.0f }, { "dacModel", 1.0f },
            { "springMode", 2.0f }, { "springAmt", 0.48f },
            { "echoDensity", 0.42f }, { "octUp1Mix", 0.26f },
            { "clockModWave", 1.0f }, { "clockModStereoPhase", 85.0f },
            { "tap0subdiv", 7.0f }, { "tap1subdiv", 8.0f },
            { "tap0pan", -0.52f }, { "tap1pan", 0.52f }, { "tap*loCut", 100.0f }
        },
        { "Spring", "%", 0.48f, { { "springAmt", 0.0f, 0.94f, 1.0f, false }, { "echoDensity", 0.0f, 0.80f, 1.0f, false } } },
        { "Shimmer", "%", 0.34f, { { "octUp1Mix", 0.0f, 0.76f, 1.1f, false }, { "diffSize", 0.50f, 1.80f, 1.0f, false } } },
        { "Mod", "%", 0.36f, { { "clockModDepth", 0.0f, 0.62f, 1.1f, false }, { "clockModRate", 0.25f, 2.80f, 1.3f, false } } },
        { "Warmth", "%", 0.48f, { { "tap*hiCut", 1400.0f, 11500.0f, 1.8f, false }, { "tapeAge", 0.0f, 0.65f, 1.0f, false } } }
    ));

    // 101: Strymon TimeLine
    rigs.push_back (makeRig (
        "Twelve-Machine Studio",
        "Strymon TimeLine-inspired dual-band dTape & Ice studio echo",
        "Digital & Studio Rack", 1, 4, 425.0f, 0.48f, 0.46f,
        {
            { "fbAllTaps", 1.0f }, { "fbComp", 1.0f },
            { "preampModel", 1.0f }, { "dacModel", 0.0f },
            { "stereoMode", 1.0f }, { "stereoWidth", 1.40f },
            { "clockModWave", 1.0f }, { "clockModStereoPhase", 110.0f },
            { "tap0subdiv", 5.0f }, { "tap1subdiv", 7.0f }, { "tap2subdiv", 8.0f }, { "tap3subdiv", 10.0f },
            { "tap*panAlt", 0.76f }, { "tap*loCut", 90.0f }
        },
        { "Smear", "%", 0.42f, { { "echoDensity", 0.0f, 0.82f, 1.0f, false }, { "slurmAmt", 0.0f, 0.78f, 1.0f, false } } },
        { "Grit", "%", 0.32f, { { "preampDrive", 0.0f, 0.76f, 1.0f, false }, { "tapeAge", 0.0f, 0.74f, 1.0f, false } } },
        { "Ice", "%", 0.24f, { { "octUp1Mix", 0.0f, 0.72f, 1.1f, false }, { "octUp2Mix", 0.0f, 0.42f, 1.2f, false } } },
        { "Filter", "%", 0.54f, { { "tap*hiCut", 1400.0f, 15500.0f, 1.9f, false }, { "clockModDepth", 0.0f, 0.56f, 1.1f, false } } }
    ));

    // 102: Boss DD-500
    rigs.push_back (makeRig (
        "Dual 32-Bit Pattern",
        "Boss DD-500-inspired dual-line 32-bit pattern delay",
        "Digital & Studio Rack", 1, 4, 400.0f, 0.46f, 0.45f,
        {
            { "fbAllTaps", 1.0f }, { "fbComp", 1.0f },
            { "preampModel", 0.0f }, { "dacModel", 0.0f },
            { "stereoMode", 1.0f }, { "stereoWidth", 1.38f }, { "xoverMode", 1.0f }, { "xoverFreq", 850.0f },
            { "tap0subdiv", 2.0f }, { "tap1subdiv", 5.0f }, { "tap2subdiv", 7.0f }, { "tap3subdiv", 8.0f },
            { "tap*panAlt", 0.78f }, { "tap*loCut", 80.0f }
        },
        { "Pattern", "%", 0.48f, { { "tapSpread", 0.10f, 1.0f, 1.0f, false }, { "grooveSwing", 0.0f, 0.65f, 1.0f, false } } },
        { "Mod", "%", 0.32f, { { "clockModDepth", 0.0f, 0.60f, 1.1f, false }, { "clockModRate", 0.25f, 3.20f, 1.4f, false } } },
        { "Duck", "%", 0.28f, { { "duck", 0.0f, 0.88f, 1.0f, false } } },
        { "Tone", "%", 0.62f, { { "tap*hiCut", 1800.0f, 18000.0f, 1.9f, false }, { "tiltEqDb", -4.5f, 4.5f, 1.0f, false } } }
    ));

    // 103: Eventide TimeFactor
    rigs.push_back (makeRig (
        "Dual Band FilterPong",
        "Eventide TimeFactor-inspired dual resonant filter ping-pong",
        "Digital & Studio Rack", 1, 4, 415.0f, 0.48f, 0.46f,
        {
            { "fbAllTaps", 1.0f }, { "fbComp", 1.0f },
            { "preampModel", 0.0f }, { "dacModel", 0.0f },
            { "stereoMode", 1.0f }, { "stereoWidth", 1.42f }, { "stereoRatio", 0.75f },
            { "sweepDepth", 0.42f }, { "sweepRateHz", 0.65f },
            { "tap0subdiv", 5.0f }, { "tap1subdiv", 7.0f }, { "tap2subdiv", 8.0f }, { "tap3subdiv", 10.0f },
            { "tap*panAlt", 0.80f }, { "tap*loCut", 90.0f }, { "tap*res", 0.32f }
        },
        { "Filter", "%", 0.46f, { { "sweepDepth", 0.0f, 0.90f, 1.0f, false }, { "tap*res", 0.10f, 0.72f, 1.1f, false } } },
        { "Xnob", "%", 0.45f, { { "stereoRatio", 0.50f, 1.0f, 1.0f, false }, { "tapSkew", -0.45f, 0.45f, 1.0f, false } } },
        { "Mod", "%", 0.34f, { { "clockModDepth", 0.0f, 0.62f, 1.1f, false }, { "clockModRate", 0.25f, 3.60f, 1.4f, false } } },
        { "Tone", "%", 0.54f, { { "tap*hiCut", 1500.0f, 16000.0f, 1.9f, false } } }
    ));

    // 104: Meris LVX
    rigs.push_back (makeRig (
        "Modular Preamp & Pitch",
        "Meris LVX-inspired modular preamp, pitch & granular echo",
        "Ambient, Pitch & Multi-Tap", 1, 4, 435.0f, 0.46f, 0.48f,
        {
            { "fbAllTaps", 1.0f }, { "fbComp", 1.0f },
            { "preampModel", 4.0f }, { "dacModel", 0.0f },
            { "stereoMode", 1.0f }, { "stereoWidth", 1.44f },
            { "echoDensity", 0.38f }, { "octUp1Mix", 0.22f },
            { "tap0subdiv", 5.0f }, { "tap1subdiv", 7.0f }, { "tap2subdiv", 8.0f }, { "tap3subdiv", 10.0f },
            { "tap*panAlt", 0.80f }, { "tap*loCut", 85.0f }, { "tap*detuneAlt", 9.0f }
        },
        { "Preamp", "%", 0.38f, { { "preampDrive", 0.0f, 0.82f, 1.0f, false }, { "tiltEqDb", -4.5f, 4.5f, 1.0f, false } } },
        { "Pitch", "%", 0.34f, { { "octUp1Mix", 0.0f, 0.75f, 1.1f, false }, { "tap*detuneAlt", 0.0f, 24.0f, 1.2f, false } } },
        { "Mod", "%", 0.40f, { { "spectralModDepth", 0.0f, 0.72f, 1.0f, false }, { "clockModDepth", 0.0f, 0.56f, 1.1f, false } } },
        { "Space", "%", 0.44f, { { "echoDensity", 0.0f, 0.86f, 1.0f, false }, { "diffSize", 0.45f, 1.80f, 1.0f, false } } }
    ));

    // 105: Free The Tone Flight Time FT-2Y
    rigs.push_back (makeRig (
        "Flight Time Precision",
        "Free The Tone FT-2Y-inspired precision hi-fi studio delay",
        "Digital & Studio Rack", 0, 2, 390.0f, 0.42f, 0.42f,
        {
            { "fbAllTaps", 0.0f }, { "fbComp", 1.0f },
            { "preampModel", 0.0f }, { "dacModel", 0.0f },
            { "stereoWidth", 1.22f },
            { "tap0subdiv", 8.0f }, { "tap1subdiv", 7.0f },
            { "tap0pan", -0.45f }, { "tap1pan", 0.45f }, { "tap*loCut", 75.0f }
        },
        { "HiCut", "%", 0.68f, { { "tap*hiCut", 2200.0f, 19000.0f, 1.9f, false } } },
        { "LoCut", "%", 0.25f, { { "tap*loCut", 30.0f, 520.0f, 1.6f, false } } },
        { "Mod", "%", 0.24f, { { "clockModDepth", 0.0f, 0.48f, 1.1f, false }, { "clockModRate", 0.25f, 2.60f, 1.3f, false } } },
        { "Duck", "%", 0.26f, { { "duck", 0.0f, 0.85f, 1.0f, false } } }
    ));

    // 106: Eventide Rose
    rigs.push_back (makeRig (
        "Hybrid Multiplier Rose",
        "Eventide Rose-inspired hybrid clock-multiplier delay",
        "Digital & Studio Rack", 0, 2, 380.0f, 0.48f, 0.45f,
        {
            { "fbAllTaps", 0.0f }, { "fbComp", 1.0f },
            { "preampModel", 2.0f }, { "dacModel", 1.0f },
            { "clockModWave", 2.0f }, { "clockModStereoPhase", 90.0f },
            { "tap0subdiv", 8.0f }, { "tap1subdiv", 10.0f },
            { "tap0pan", -0.42f }, { "tap1pan", 0.42f }, { "tap*loCut", 95.0f }
        },
        { "Mult", "%", 0.35f, { { "clockMult", 0.0f, 3.0f, 1.0f, false }, { "halfSpeedBlur", 0.0f, 0.72f, 1.1f, false } } },
        { "Mod", "%", 0.42f, { { "clockModDepth", 0.0f, 0.72f, 1.1f, false }, { "clockModRate", 0.20f, 4.40f, 1.5f, false } } },
        { "Filter", "%", 0.50f, { { "tap*hiCut", 1200.0f, 12500.0f, 1.8f, false }, { "fbPolarity", 0.0f, 1.0f, 1.0f, false } } },
        { "Reverse", "%", 0.16f, { { "tap*revGrad", 0.0f, 1.0f, 1.0f, false } } }
    ));

    // 107: Alexander Rewind
    rigs.push_back (makeRig (
        "Ten-Mode Morph Rewind",
        "Alexander Rewind-inspired multi-voice morphing digital echo",
        "Digital & Studio Rack", 1, 4, 405.0f, 0.46f, 0.45f,
        {
            { "fbAllTaps", 1.0f }, { "fbComp", 1.0f },
            { "preampModel", 0.0f }, { "dacModel", 0.0f },
            { "stereoMode", 1.0f }, { "stereoWidth", 1.35f },
            { "clockModWave", 1.0f }, { "clockModStereoPhase", 95.0f },
            { "tap0subdiv", 5.0f }, { "tap1subdiv", 7.0f }, { "tap2subdiv", 8.0f }, { "tap3subdiv", 10.0f },
            { "tap*panAlt", 0.74f }, { "tap*loCut", 90.0f }
        },
        { "Filter", "%", 0.52f, { { "tap*hiCut", 1300.0f, 15000.0f, 1.8f, false }, { "tiltEqDb", -5.0f, 4.0f, 1.0f, false } } },
        { "Mod", "%", 0.36f, { { "clockModDepth", 0.0f, 0.64f, 1.1f, false }, { "clockModRate", 0.25f, 3.40f, 1.4f, false } } },
        { "Tweak", "%", 0.32f, { { "echoDensity", 0.0f, 0.72f, 1.0f, false }, { "degradeAmt", 0.0f, 0.58f, 1.1f, false } } },
        { "Pitch", "%", 0.20f, { { "octUp1Mix", 0.0f, 0.65f, 1.1f, false }, { "tap*detuneAlt", 0.0f, 18.0f, 1.2f, false } } }
    ));

    // 108: Red Panda Particle 2
    rigs.push_back (makeRig (
        "Granular Chop & Freeze",
        "Red Panda Particle 2-inspired granular chop & pitch delay",
        "Experimental & Lab", 0, 4, 360.0f, 0.46f, 0.49f,
        {
            { "fbAllTaps", 1.0f }, { "fbComp", 1.0f },
            { "preampModel", 0.0f }, { "dacModel", 0.0f },
            { "geneSize", 0.34f }, { "sparScatter", 0.42f },
            { "microLoopMs", 78.0f }, { "microLoopMix", 0.32f },
            { "tap0subdiv", 2.0f }, { "tap1subdiv", 5.0f }, { "tap2subdiv", 7.0f }, { "tap3subdiv", 8.0f },
            { "tap*panAlt", 0.76f }, { "tap*loCut", 90.0f }
        },
        { "Chop", "%", 0.42f, { { "geneSize", 0.08f, 0.90f, 1.0f, false }, { "microLoopMix", 0.0f, 0.80f, 1.0f, false } } },
        { "Density", "%", 0.44f, { { "sparScatter", 0.0f, 0.95f, 1.0f, false }, { "dropperProb", 0.0f, 0.55f, 1.2f, false } } },
        { "Pitch", "%", 0.30f, { { "octUp1Mix", 0.0f, 0.68f, 1.1f, false }, { "tap*detuneAlt", 0.0f, 28.0f, 1.2f, false } } },
        { "Reverse", "%", 0.28f, { { "tap*revGrad", 0.0f, 1.0f, 1.0f, false }, { "tap*attack", 0.0f, 0.45f, 1.0f, false } } }
    ));

    // 109: Chase Bliss Reverse Mode C
    rigs.push_back (makeRig (
        "Multi-Dir Mode C",
        "Chase Bliss Reverse Mode C-inspired forward/reverse/octave taps",
        "Ambient, Pitch & Multi-Tap", 1, 4, 430.0f, 0.46f, 0.48f,
        {
            { "fbAllTaps", 1.0f }, { "fbComp", 1.0f },
            { "preampModel", 0.0f }, { "dacModel", 0.0f },
            { "stereoMode", 1.0f }, { "stereoWidth", 1.42f },
            { "octUp1Mix", 0.32f },
            { "tap0subdiv", 5.0f }, { "tap1subdiv", 7.0f }, { "tap2subdiv", 8.0f }, { "tap3subdiv", 10.0f },
            { "tap*panAlt", 0.82f }, { "tap*loCut", 90.0f }
        },
        { "RevMix", "%", 0.52f, { { "tap*revGrad", 0.0f, 1.0f, 1.0f, false }, { "tap*attack", 0.0f, 0.48f, 1.0f, false } } },
        { "OctUp", "%", 0.40f, { { "octUp1Mix", 0.0f, 0.82f, 1.0f, false }, { "octSubMix", 0.0f, 0.45f, 1.2f, false } } },
        { "Seq", "%", 0.38f, { { "tapScannerRateHz", 0.25f, 6.0f, 1.5f, false }, { "autopanDepth", 0.0f, 0.72f, 1.0f, false } } },
        { "Tone", "%", 0.54f, { { "tap*hiCut", 1400.0f, 14500.0f, 1.8f, false }, { "echoDensity", 0.0f, 0.65f, 1.0f, false } } }
    ));

    // 110: EQD Avalanche Run
    rigs.push_back (makeRig (
        "Avalanche Plate Swell",
        "EQD Avalanche Run-inspired reverse swell & ambient wash",
        "Ambient, Pitch & Multi-Tap", 1, 2, 460.0f, 0.48f, 0.48f,
        {
            { "fbAllTaps", 0.0f }, { "fbComp", 1.0f },
            { "preampModel", 0.0f }, { "dacModel", 0.0f },
            { "springMode", 2.0f }, { "springAmt", 0.42f },
            { "echoDensity", 0.54f }, { "diffSize", 1.35f }, { "inputSwell", 0.26f },
            { "tap0subdiv", 7.0f }, { "tap1subdiv", 8.0f },
            { "tap0pan", -0.68f }, { "tap1pan", 0.68f }, { "tap*loCut", 90.0f }
        },
        { "Reverb", "%", 0.54f, { { "echoDensity", 0.05f, 0.92f, 1.0f, false }, { "springAmt", 0.0f, 0.85f, 1.0f, false } } },
        { "Swell", "%", 0.32f, { { "inputSwell", 0.0f, 0.85f, 1.0f, false }, { "tap*attack", 0.0f, 0.70f, 1.0f, false } } },
        { "Reverse", "%", 0.25f, { { "tap*revGrad", 0.0f, 1.0f, 1.0f, false } } },
        { "Tone", "%", 0.50f, { { "tap*hiCut", 1200.0f, 13500.0f, 1.8f, false }, { "diffSize", 0.50f, 1.90f, 1.0f, false } } }
    ));

    // 111: EQD Dispatch Master
    rigs.push_back (makeRig (
        "Dispatch Master Wash",
        "EQD Dispatch Master-inspired pristine delay & hall wash",
        "Ambient, Pitch & Multi-Tap", 0, 2, 420.0f, 0.44f, 0.48f,
        {
            { "fbAllTaps", 0.0f }, { "fbComp", 1.0f },
            { "preampModel", 0.0f }, { "dacModel", 0.0f },
            { "springMode", 2.0f }, { "springAmt", 0.38f },
            { "echoDensity", 0.56f }, { "diffSize", 1.45f }, { "slurmAmt", 0.48f },
            { "tap0subdiv", 8.0f }, { "tap1subdiv", 8.0f },
            { "tap0pan", -0.42f }, { "tap1pan", 0.42f }, { "tap*loCut", 85.0f }
        },
        { "Reverb", "%", 0.56f, { { "echoDensity", 0.0f, 0.94f, 1.0f, false }, { "springAmt", 0.0f, 0.80f, 1.0f, false } } },
        { "Wash", "%", 0.50f, { { "slurmAmt", 0.0f, 0.92f, 1.0f, false }, { "diffSize", 0.50f, 1.95f, 1.0f, false } } },
        { "Tone", "%", 0.56f, { { "tap*hiCut", 1600.0f, 15000.0f, 1.8f, false } } },
        { "Spread", "%", 0.44f, { { "tap*panAlt", 0.0f, 0.84f, 1.0f, false }, { "stereoSpreadMs", 0.0f, 18.0f, 1.0f, false } } }
    ));

    // 112: OBNE Minim
    rigs.push_back (makeRig (
        "Double-Speed Minim",
        "OBNE Minim-inspired double-speed reverse & harmonic wash",
        "Ambient, Pitch & Multi-Tap", 0, 4, 440.0f, 0.48f, 0.48f,
        {
            { "fbAllTaps", 1.0f }, { "fbComp", 1.0f },
            { "preampModel", 1.0f }, { "dacModel", 1.0f },
            { "echoDensity", 0.50f }, { "octUp1Mix", 0.34f }, { "revTremAmt", 0.28f },
            { "tap0subdiv", 5.0f }, { "tap1subdiv", 7.0f }, { "tap2subdiv", 8.0f }, { "tap3subdiv", 10.0f },
            { "tap*panAlt", 0.76f }, { "tap*loCut", 95.0f }
        },
        { "Rev2x", "%", 0.50f, { { "tap*revGrad", 0.0f, 1.0f, 1.0f, false }, { "octUp1Mix", 0.0f, 0.80f, 1.0f, false } } },
        { "Wash", "%", 0.52f, { { "echoDensity", 0.05f, 0.90f, 1.0f, false }, { "diffSize", 0.50f, 1.85f, 1.0f, false } } },
        { "Harm", "%", 0.36f, { { "revTremAmt", 0.0f, 0.85f, 1.0f, false }, { "clockModDepth", 0.0f, 0.56f, 1.1f, false } } },
        { "Tone", "%", 0.48f, { { "tap*hiCut", 1300.0f, 12500.0f, 1.8f, false } } }
    ));

    // 113: Pladask Elektrisk Baklengs
    rigs.push_back (makeRig (
        "Baklengs Clock Stretch",
        "Pladask Elektrisk Baklengs-inspired clock-stretched reverse",
        "Experimental & Lab", 0, 4, 470.0f, 0.48f, 0.49f,
        {
            { "fbAllTaps", 1.0f }, { "fbComp", 1.0f },
            { "preampModel", 1.0f }, { "dacModel", 4.0f },
            { "halfSpeedBlur", 0.44f }, { "stretchWeaveAmt", 0.42f },
            { "geneSize", 0.42f }, { "geneSlide", 0.26f },
            { "tap0subdiv", 5.0f }, { "tap1subdiv", 7.0f }, { "tap2subdiv", 8.0f }, { "tap3subdiv", 10.0f },
            { "tap*panAlt", 0.74f }, { "tap*loCut", 95.0f }
        },
        { "Clock", "%", 0.46f, { { "halfSpeedBlur", 0.0f, 0.90f, 1.0f, false }, { "degradeAmt", 0.0f, 0.65f, 1.1f, false } } },
        { "Stretch", "%", 0.44f, { { "stretchWeaveAmt", 0.0f, 0.92f, 1.0f, false }, { "geneSize", 0.10f, 0.90f, 1.0f, false } } },
        { "Reverse", "%", 0.56f, { { "tap*revGrad", 0.0f, 1.0f, 1.0f, false }, { "tap*attack", 0.0f, 0.55f, 1.0f, false } } },
        { "Mod", "%", 0.36f, { { "clockModDepth", 0.0f, 0.68f, 1.1f, false }, { "clockModRand", 0.0f, 0.72f, 1.1f, false } } }
    ));

    // 114: Walrus Audio Lore
    rigs.push_back (makeRig (
        "Dual Reverse Lore",
        "Walrus Audio Lore-inspired dual reverse soundscape generator",
        "Ambient, Pitch & Multi-Tap", 1, 4, 480.0f, 0.50f, 0.49f,
        {
            { "fbAllTaps", 1.0f }, { "fbComp", 1.0f },
            { "preampModel", 0.0f }, { "dacModel", 0.0f },
            { "stereoMode", 1.0f }, { "stereoWidth", 1.46f },
            { "echoDensity", 0.54f }, { "diffSize", 1.45f }, { "octUp1Mix", 0.28f }, { "octSubMix", 0.18f },
            { "tap0subdiv", 5.0f }, { "tap1subdiv", 7.0f }, { "tap2subdiv", 8.0f }, { "tap3subdiv", 10.0f },
            { "tap*panAlt", 0.84f }, { "tap*loCut", 90.0f }
        },
        { "Reverse", "%", 0.60f, { { "tap*revGrad", 0.0f, 1.0f, 1.0f, false }, { "tap*attack", 0.05f, 0.65f, 1.0f, false } } },
        { "Octave", "%", 0.40f, { { "octUp1Mix", 0.0f, 0.78f, 1.0f, false }, { "octSubMix", 0.0f, 0.62f, 1.1f, false } } },
        { "Space", "%", 0.54f, { { "echoDensity", 0.05f, 0.92f, 1.0f, false }, { "slurmAmt", 0.0f, 0.85f, 1.0f, false } } },
        { "Mod", "%", 0.36f, { { "diffModDepth", 0.0f, 0.88f, 1.0f, false }, { "tap*hiCut", 1400.0f, 14500.0f, 1.8f, false } } }
    ));

    // 115: Meris Hedra
    rigs.push_back (makeRig (
        "3-Voice Key Harmony",
        "Meris Hedra-inspired 3-voice scale-quantized pitch delay",
        "Ambient, Pitch & Multi-Tap", 0, 3, 385.0f, 0.42f, 0.48f,
        {
            { "fbAllTaps", 1.0f }, { "fbComp", 1.0f },
            { "preampModel", 0.0f }, { "dacModel", 0.0f },
            { "scaleMode", 1.0f }, { "scaleRoot", 0.0f },
            { "tap0scaleDeg", 2.0f }, { "tap1scaleDeg", 4.0f }, { "tap2scaleDeg", 7.0f },
            { "tap0subdiv", 5.0f }, { "tap1subdiv", 7.0f }, { "tap2subdiv", 8.0f },
            { "tap0pan", -0.76f }, { "tap1pan", 0.0f }, { "tap2pan", 0.76f },
            { "tap*loCut", 90.0f }
        },
        { "Micro", "%", 0.34f, { { "tap*detuneAlt", 0.0f, 28.0f, 1.1f, false } } },
        { "Glide", "%", 0.32f, { { "delaySlewMs", 15.0f, 180.0f, 1.3f, false }, { "clockModDepth", 0.0f, 0.42f, 1.1f, false } } },
        { "Space", "%", 0.34f, { { "echoDensity", 0.0f, 0.74f, 1.0f, false }, { "stereoSpreadMs", 0.0f, 20.0f, 1.0f, false } } },
        { "Tone", "%", 0.60f, { { "tap*hiCut", 1800.0f, 16500.0f, 1.9f, false } } }
    ));

    // 116: Caroline Kilobyte / Megabyte
    rigs.push_back (makeRig (
        "Kilobyte Havoc PT2399",
        "Caroline Kilobyte / Megabyte-inspired driven PT2399 havoc",
        "Modulation & Chaos", 0, 2, 390.0f, 0.48f, 0.45f,
        {
            { "fbAllTaps", 0.0f }, { "fbComp", 1.0f },
            { "preampModel", 2.0f }, { "dacModel", 5.0f },
            { "dualPtChaos", 0.24f },
            { "clockModWave", 1.0f }, { "clockModStereoPhase", 65.0f },
            { "tap0subdiv", 8.0f }, { "tap1subdiv", 7.0f },
            { "tap0pan", -0.34f }, { "tap1pan", 0.34f }, { "tap*loCut", 115.0f }
        },
        { "Attack", "%", 0.48f, { { "preampDrive", 0.10f, 0.90f, 1.0f, false }, { "masterFuzz", 0.0f, 0.42f, 1.3f, false } } },
        { "Mod", "%", 0.38f, { { "clockModDepth", 0.0f, 0.68f, 1.1f, false }, { "clockModRate", 0.25f, 4.00f, 1.5f, false } } },
        { "Havoc", "%", 0.28f, { { "dualPtChaos", 0.0f, 0.85f, 1.1f, false }, { "degradeAmt", 0.05f, 0.72f, 1.1f, false } } },
        { "Tone", "%", 0.44f, { { "tap*hiCut", 1100.0f, 7600.0f, 1.7f, false } } }
    ));

    // 117: Mid-Fi Electronics Clari(not)
    rigs.push_back (makeRig (
        "Clari-Not Envelope Fuzz",
        "Mid-Fi Clari(not)-inspired envelope-warped fuzz delay",
        "Modulation & Chaos", 0, 2, 345.0f, 0.46f, 0.46f,
        {
            { "fbAllTaps", 0.0f }, { "fbComp", 1.0f },
            { "preampModel", 2.0f }, { "dacModel", 5.0f },
            { "envWarpAmt", 0.42f }, { "envWarpThresh", 0.22f }, { "masterFuzz", 0.28f },
            { "tap0subdiv", 8.0f }, { "tap1subdiv", 7.0f },
            { "tap0pan", -0.28f }, { "tap1pan", 0.28f }, { "tap*loCut", 120.0f }
        },
        { "Track", "%", 0.44f, { { "envWarpAmt", 0.0f, 0.90f, 1.0f, false }, { "envWarpThresh", 0.08f, 0.68f, 1.0f, false } } },
        { "Fuzz", "%", 0.36f, { { "masterFuzz", 0.0f, 0.75f, 1.2f, false }, { "preampDrive", 0.10f, 0.88f, 1.0f, false } } },
        { "Chaos", "%", 0.30f, { { "dualPtChaos", 0.0f, 0.78f, 1.1f, false }, { "selfFmAmt", 0.0f, 0.48f, 1.4f, false } } },
        { "Tone", "%", 0.42f, { { "tap*hiCut", 1000.0f, 7200.0f, 1.7f, false } } }
    ));

    // 118: Mad Professor Deep Blue Delay
    rigs.push_back (makeRig (
        "Deep Blue Amp Echo",
        "Mad Professor Deep Blue Delay-inspired natural amp-voiced echo",
        "Analog & BBD", 0, 2, 365.0f, 0.44f, 0.42f,
        {
            { "fbAllTaps", 0.0f }, { "fbComp", 1.0f },
            { "preampModel", 1.0f }, { "dacModel", 5.0f },
            { "tap0subdiv", 8.0f }, { "tap1subdiv", 8.0f },
            { "tap0pan", -0.20f }, { "tap1pan", 0.20f }, { "tap*loCut", 120.0f }
        },
        { "Tone", "%", 0.46f, { { "tap*hiCut", 1400.0f, 7800.0f, 1.7f, false }, { "tiltEqDb", -4.0f, 3.0f, 1.0f, false } } },
        { "Warmth", "%", 0.34f, { { "preampDrive", 0.05f, 0.65f, 1.0f, false }, { "tapeAge", 0.0f, 0.55f, 1.0f, false } } },
        { "Slew", "%", 0.30f, { { "delaySlewMs", 15.0f, 180.0f, 1.3f, false } } },
        { "Spread", "%", 0.24f, { { "tap*panAlt", 0.0f, 0.72f, 1.0f, false }, { "stereoSpreadMs", 0.0f, 12.0f, 1.0f, false } } }
    ));

    // 119: Boss DSD-2 / DSD-3
    rigs.push_back (makeRig (
        "12-Bit Trigger Sampler",
        "Boss DSD-2 / DSD-3-inspired 12-bit triggered jump sampler",
        "Digital & Studio Rack", 0, 2, 360.0f, 0.44f, 0.44f,
        {
            { "fbAllTaps", 0.0f }, { "fbComp", 1.0f },
            { "preampModel", 0.0f }, { "dacModel", 3.0f },
            { "bufJumpMode", 1.0f }, { "bufJumpProb", 0.36f }, { "bufJumpRate", 2.0f },
            { "envWarpThresh", 0.28f },
            { "tap0subdiv", 8.0f }, { "tap1subdiv", 5.0f },
            { "tap0pan", -0.28f }, { "tap1pan", 0.28f }, { "tap*loCut", 90.0f }
        },
        { "Trig", "%", 0.38f, { { "bufJumpProb", 0.0f, 0.90f, 1.0f, false }, { "bufJumpRate", 0.5f, 8.0f, 1.4f, false } } },
        { "Thresh", "%", 0.32f, { { "envWarpThresh", 0.05f, 0.78f, 1.0f, false } } },
        { "LoBit", "%", 0.36f, { { "bitCrushBits", 16.0f, 10.0f, 1.0f, false }, { "degradeAmt", 0.0f, 0.55f, 1.1f, false } } },
        { "Tone", "%", 0.56f, { { "tap*hiCut", 1800.0f, 14500.0f, 1.8f, false } } }
    ));

    // 120: KMA Machines Cirrus
    rigs.push_back (makeRig (
        "Cirrus S&H Ambient",
        "KMA Machines Cirrus-inspired S&H filter & shimmer ambient",
        "Ambient, Pitch & Multi-Tap", 1, 4, 445.0f, 0.48f, 0.48f,
        {
            { "fbAllTaps", 1.0f }, { "fbComp", 1.0f },
            { "preampModel", 0.0f }, { "dacModel", 0.0f },
            { "springMode", 2.0f }, { "springAmt", 0.38f },
            { "echoDensity", 0.48f }, { "octUp1Mix", 0.24f },
            { "clockModWave", 5.0f }, { "clockModRate", 1.80f }, { "clockModDepth", 0.28f },
            { "sweepDepth", 0.38f }, { "sweepRateHz", 1.10f },
            { "tap0subdiv", 5.0f }, { "tap1subdiv", 7.0f }, { "tap2subdiv", 8.0f }, { "tap3subdiv", 10.0f },
            { "tap*panAlt", 0.80f }, { "tap*loCut", 95.0f }, { "tap*res", 0.28f }
        },
        { "S&H", "%", 0.42f, { { "clockModDepth", 0.0f, 0.72f, 1.1f, false }, { "sweepDepth", 0.0f, 0.88f, 1.0f, false } } },
        { "Reverb", "%", 0.48f, { { "echoDensity", 0.05f, 0.90f, 1.0f, false }, { "springAmt", 0.0f, 0.85f, 1.0f, false } } },
        { "Shimmer", "%", 0.32f, { { "octUp1Mix", 0.0f, 0.75f, 1.1f, false }, { "diffSize", 0.50f, 1.85f, 1.0f, false } } },
        { "Sens", "%", 0.36f, { { "envWarpAmt", 0.0f, 0.52f, 1.2f, false }, { "tap*hiCut", 1300.0f, 14000.0f, 1.8f, false } } }
    ));

    return rigs;
}
} // namespace

const std::vector<RigDefinition>& getBuiltInRigs()
{
    static const std::vector<RigDefinition> kRigs = buildAllRigs();
    return kRigs;
}

int getBuiltInRigCount() noexcept
{
    return static_cast<int> (getBuiltInRigs().size());
}

RigDefinition getBuiltInRig (int index)
{
    const auto& rigs = getBuiltInRigs();
    if (rigs.empty())
        return {};
    return rigs[static_cast<size_t> (juce::jlimit (0, static_cast<int> (rigs.size()) - 1, index))];
}

juce::StringArray getCategoryOrder()
{
    return {
        "Analog & BBD",
        "Tape & Drum",
        "Digital & Studio Rack",
        "Ambient, Pitch & Multi-Tap",
        "Modulation & Chaos",
        "Experimental & Lab"
    };
}
} // namespace PedalRigs
