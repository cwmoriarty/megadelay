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
    rigs.reserve (64);

    // =========================================================================
    // ANCIENT ERA (16 Rigs)
    // =========================================================================

    // 00: Acoustic Tube Delay [Ancient]
    rigs.push_back (makeRig (
        "Acoustic Tube Delay",
        "14/16/30ms dual acoustic waveguide reflection",
        "Ancient", 0, 2, 16.0f, 0.14f, 0.55f,
        {
            { "delayOff", 1.0f }, { "fbAllTaps", 0.0f },
            { "preampModel", 3.0f }, { "dacModel", 0.0f },
            { "cooperMode", 4.0f }, { "cooperMix", 0.88f }, // Dual 14ms L / 16ms R
            { "tap0pan", -0.82f }, { "tap1pan", 0.82f }, { "tap*loCut", 130.0f }
        },
        { "TubeMix", "%", 0.88f, { { "cooperMix", 0.0f, 1.0f, 1.0f, false } } },
        { "Drive", "%", 0.36f, { { "preampDrive", 0.0f, 0.82f, 1.0f, false } } },
        { "AirEQ", "%", 0.25f, { { "steedEqAmt", 0.0f, 1.0f, 1.0f, false } } },
        { "Tone", "%", 0.54f, { { "tap*hiCut", 1400.0f, 12000.0f, 1.8f, false }, { "stereoWidth", 0.2f, 1.85f, 1.0f, false } } }
    ));

    // 01: 4-Head Magnetic Drum [Ancient]
    rigs.push_back (makeRig (
        "4-Head Magnetic Drum",
        "4-head magnetic disc echo with swell bus",
        "Ancient", 0, 4, 420.0f, 0.62f, 0.46f,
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

    // 02: 3-Head Endless Tape [Ancient]
    rigs.push_back (makeRig (
        "3-Head Endless Tape",
        "Classic 3-head endless-loop tape echo",
        "Ancient", 0, 3, 380.0f, 0.54f, 0.44f,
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

    // 03: All-Tube Tape Loop [Ancient]
    rigs.push_back (makeRig (
        "All-Tube Tape Loop",
        "All-tube preamp warm endless tape loop",
        "Ancient", 0, 2, 365.0f, 0.46f, 0.45f,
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

    // 04: FET Preamp Tape [Ancient]
    rigs.push_back (makeRig (
        "FET Preamp Tape",
        "Discrete FET preamp warm tape echo",
        "Ancient", 0, 2, 340.0f, 0.44f, 0.40f,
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

    // 05: 3-Head Tape & Spring [Ancient]
    rigs.push_back (makeRig (
        "3-Head Tape & Spring",
        "3-head vintage tape transport and spring reverb",
        "Ancient", 0, 3, 395.0f, 0.48f, 0.47f,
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

    // 06: 4-Head Drum & Tape [Ancient]
    rigs.push_back (makeRig (
        "4-Head Drum & Tape",
        "4-head drum and tape transport with spring",
        "Ancient", 0, 4, 460.0f, 0.54f, 0.45f,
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

    // 07: Negative Reel ADT [Ancient]
    rigs.push_back (makeRig (
        "Negative Reel ADT",
        "Lookahead reel ADT with chamber presence EQ",
        "Ancient", 0, 2, 160.0f, 0.22f, 0.50f,
        {
            { "fbAllTaps", 0.0f }, { "preampModel", 4.0f }, { "dacModel", 1.0f },
            { "adtEnable", 1.0f }, { "satinIps", 2.0f },
            { "tap0subdiv", 5.0f }, { "tap1subdiv", 8.0f },
            { "tap0pan", -0.58f }, { "tap1pan", 0.58f }, { "tap*loCut", 120.0f }
        },
        { "Offset", "bipolar", 0.35f, { { "adtOffsetMs", -24.0f, 24.0f, 1.0f, false } } },
        { "Varispd", "%", 0.48f, { { "adtDepth", 0.0f, 1.0f, 1.0f, false }, { "adtRateHz", 0.08f, 3.20f, 1.6f, false } } },
        { "AirEQ", "%", 0.62f, { { "steedEqAmt", 0.0f, 1.0f, 1.0f, false } } },
        { "Tape", "%", 0.45f, { { "preampDrive", 0.0f, 0.85f, 1.0f, false }, { "satinCrosstalk", 0.0f, 0.25f, 1.0f, false } } }
    ));

    // 08: Dual-Deck Tape Lag [Ancient]
    rigs.push_back (makeRig (
        "Dual-Deck Tape Lag",
        "Studio dual-deck tape saturation and doubletrack",
        "Ancient", 0, 2, 165.0f, 0.36f, 0.45f,
        {
            { "fbAllTaps", 0.0f }, { "fbComp", 1.0f },
            { "preampModel", 1.0f }, { "dacModel", 1.0f },
            { "adtEnable", 1.0f }, { "adtOffsetMs", 14.0f }, { "adtDepth", 0.28f }, { "adtRateHz", 0.45f },
            { "satinIps", 1.0f }, { "satinAzimuthMs", 0.35f },
            { "tap0subdiv", 5.0f }, { "tap1subdiv", 8.0f },
            { "tap0pan", -0.62f }, { "tap1pan", 0.62f }, { "tap*loCut", 80.0f }
        },
        { "Sat", "%", 0.46f, { { "preampDrive", 0.05f, 0.85f, 1.0f, false }, { "satinCrosstalk", 0.0f, 0.35f, 1.1f, false } } },
        { "Wobble", "%", 0.34f, { { "adtDepth", 0.0f, 0.80f, 1.1f, false }, { "clockModDepth", 0.0f, 0.48f, 1.2f, false } } },
        { "Lag", "%", 0.32f, { { "adtOffsetMs", 2.0f, 24.0f, 1.3f, false }, { "stereoSpreadMs", 0.0f, 22.0f, 1.0f, false } } },
        { "Tone", "%", 0.56f, { { "tap*hiCut", 1800.0f, 14500.0f, 1.8f, false }, { "tapeAge", 0.0f, 0.65f, 1.0f, false } } }
    ));

    // 09: 7.5 IPS Studio Tape [Ancient]
    rigs.push_back (makeRig (
        "7.5 IPS Studio Tape",
        "7.5 IPS head bump, azimuth, and A-type air",
        "Ancient", 0, 4, 390.0f, 0.50f, 0.46f,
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

    // 10: Dark Oil Can [Ancient]
    rigs.push_back (makeRig (
        "Dark Oil Can",
        "Viscous flywheel oil-can vibrato and throb",
        "Ancient", 0, 3, 410.0f, 0.52f, 0.48f,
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

    // 11: Spring Tank Echo [Ancient]
    rigs.push_back (makeRig (
        "Spring Tank Echo",
        "Dispersive spring tank drip and tube sub ensemble",
        "Ancient", 0, 4, 380.0f, 0.52f, 0.50f,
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

    // 12: Rotary Drum Pitch [Ancient]
    rigs.push_back (makeRig (
        "Rotary Drum Pitch",
        "4-head rotating magnetic drum pitch changer",
        "Ancient", 0, 2, 280.0f, 0.44f, 0.52f,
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

    // 13: Vintage Analog Chorus [Ancient]
    rigs.push_back (makeRig (
        "Vintage Analog Chorus",
        "Classic companded BBD chorus and vibrato",
        "Ancient", 0, 2, 420.0f, 0.44f, 0.44f,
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

    // 14: Motionless Chorus [Ancient]
    rigs.push_back (makeRig (
        "Motionless Chorus",
        "4-button motionless dual-BBD stereo widener",
        "Ancient", 0, 2, 42.0f, 0.14f, 0.48f,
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

    // 15: Tube 24dB Ladder [Ancient]
    rigs.push_back (makeRig (
        "Tube 24dB Ladder",
        "Tube-driven delay with resonant 24dB filter",
        "Ancient", 1, 3, 350.0f, 0.44f, 0.44f,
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

    // =========================================================================
    // VINTAGE 80S ERA (16 Rigs)
    // =========================================================================

    // 16: Compact 300ms Analog [Vintage 80s]
    rigs.push_back (makeRig (
        "Compact 300ms Analog",
        "Classic 300ms warm companded MN3005 BBD echo",
        "Vintage 80s", 0, 2, 295.0f, 0.46f, 0.43f,
        {
            { "fbAllTaps", 0.0f }, { "fbComp", 1.0f },
            { "preampModel", 2.0f }, { "dacModel", 2.0f }, { "companderOn", 1.0f }, { "bbdStages", 2.0f },
            { "tap0subdiv", 8.0f }, { "tap1subdiv", 7.0f },
            { "tap0pan", -0.18f }, { "tap1pan", 0.18f }, { "tap*loCut", 115.0f }
        },
        { "Custom", "%", 0.35f, { { "tap*hiCut", 1900.0f, 6200.0f, 1.6f, false }, { "tiltEqDb", -4.5f, 2.5f, 1.0f, false } } },
        { "Warmth", "%", 0.42f, { { "preampDrive", 0.08f, 0.68f, 1.0f, false }, { "driveNoise", 0.0f, 0.18f, 1.3f, false } } },
        { "Slew", "%", 0.38f, { { "delaySlewMs", 25.0f, 240.0f, 1.4f, false } } },
        { "Spread", "%", 0.20f, { { "tap*panAlt", 0.0f, 0.72f, 1.0f, false }, { "stereoSpreadMs", 0.0f, 12.0f, 1.0f, false } } }
    ));

    // 17: Bright 300ms Slap [Vintage 80s]
    rigs.push_back (makeRig (
        "Bright 300ms Slap",
        "Punchy bright analog rockabilly slapback",
        "Vintage 80s", 0, 2, 135.0f, 0.34f, 0.42f,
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

    // 18: Warm Modulated BBD [Vintage 80s]
    rigs.push_back (makeRig (
        "Warm Modulated BBD",
        "Lush vibrato-modulated vintage analog BBD",
        "Vintage 80s", 0, 2, 425.0f, 0.46f, 0.44f,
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

    // 19: Raw 512-Stage BBD [Vintage 80s]
    rigs.push_back (makeRig (
        "Raw 512-Stage BBD",
        "Raw 512-stage BBD with AA bypass and clock bleed",
        "Vintage 80s", 0, 2, 220.0f, 0.54f, 0.48f,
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

    // 20: Through-Zero BBD [Vintage 80s]
    rigs.push_back (makeRig (
        "Through-Zero BBD",
        "Through-zero stereo BBD flanger and slap",
        "Vintage 80s", 0, 2, 180.0f, 0.46f, 0.50f,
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

    // 21: Chrome Cassette Dual [Vintage 80s]
    rigs.push_back (makeRig (
        "Chrome Cassette Dual",
        "Dual-head chrome cassette tape saturation echo",
        "Vintage 80s", 0, 2, 375.0f, 0.48f, 0.45f,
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

    // 22: 12-Bit Studio Rack [Vintage 80s]
    rigs.push_back (makeRig (
        "12-Bit Studio Rack",
        "Vintage 12-bit rack echo with recursive pan",
        "Vintage 80s", 0, 4, 480.0f, 0.48f, 0.44f,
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

    // 23: Hot Preamp Rack [Vintage 80s]
    rigs.push_back (makeRig (
        "Hot Preamp Rack",
        "High-headroom rack preamp and sweep modulation",
        "Vintage 80s", 1, 2, 375.0f, 0.46f, 0.44f,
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

    // 24: Ducked Stereo Rack [Vintage 80s]
    rigs.push_back (makeRig (
        "Ducked Stereo Rack",
        "Dynamic ducked hi-fi stereo studio delay",
        "Vintage 80s", 0, 2, 400.0f, 0.46f, 0.44f,
        {
            { "fbAllTaps", 0.0f }, { "fbComp", 1.0f },
            { "preampModel", 0.0f }, { "dacModel", 6.0f }, // 18-Bit
            { "stereoMode", 4.0f }, { "stereoWidth", 1.40f }, // Haas
            { "tap0subdiv", 7.0f }, { "tap1subdiv", 8.0f },
            { "tap0pan", -0.72f }, { "tap1pan", 0.72f }, { "tap1phase", 1.0f }, { "tap*loCut", 85.0f }, { "tap*gain", 1.15f }
        },
        { "Duck", "%", 0.58f, { { "duck", 0.0f, 0.95f, 1.0f, false } } },
        { "PanMod", "%", 0.36f, { { "autopanDepth", 0.0f, 0.85f, 1.0f, false }, { "autopanRateHz", 0.20f, 3.50f, 1.5f, false } } },
        { "Expr", "%", 0.0f, { { "mashAmount", 0.0f, 1.0f, 1.0f, false } } },
        { "Tone", "%", 0.72f, { { "tap*hiCut", 2200.0f, 18000.0f, 2.0f, false } } }
    ));

    // 25: Warm Dispersion Rack [Vintage 80s]
    rigs.push_back (makeRig (
        "Warm Dispersion Rack",
        "80s warm digital echo with all-pass dispersion",
        "Vintage 80s", 1, 4, 420.0f, 0.50f, 0.44f,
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

    // 26: 10-Bit Swell Rack [Vintage 80s]
    rigs.push_back (makeRig (
        "10-Bit Swell Rack",
        "Lo-bit 10-bit digital swell and wash",
        "Vintage 80s", 0, 6, 480.0f, 0.52f, 0.48f,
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

    // 27: 1-Bit ADM Rack [Vintage 80s]
    rigs.push_back (makeRig (
        "1-Bit ADM Rack",
        "Adaptive delta-modulation vintage rack delay",
        "Vintage 80s", 0, 2, 340.0f, 0.50f, 0.46f,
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

    // 28: Micro-Pitch Cluster [Vintage 80s]
    rigs.push_back (makeRig (
        "Micro-Pitch Cluster",
        "Stereo micro-pitch detune and multi-tap cluster",
        "Vintage 80s", 0, 8, 500.0f, 0.44f, 0.48f,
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

    // 29: Zero-Cross Pitch [Vintage 80s]
    rigs.push_back (makeRig (
        "Zero-Cross Pitch",
        "Autocorrelation zero-crossing splicer pitch",
        "Vintage 80s", 0, 2, 240.0f, 0.36f, 0.48f,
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

    // 30: Stutter Hold Digital [Vintage 80s]
    rigs.push_back (makeRig (
        "Stutter Hold Digital",
        "Classic 12-bit crisp digital hold and stutter",
        "Vintage 80s", 0, 2, 340.0f, 0.44f, 0.42f,
        {
            { "fbAllTaps", 0.0f }, { "fbComp", 1.0f },
            { "preampModel", 0.0f }, { "dacModel", 3.0f },
            { "microLoopMs", 95.0f },
            { "tap0subdiv", 8.0f }, { "tap1subdiv", 7.0f },
            { "tap0pan", -0.18f }, { "tap1pan", 0.18f }, { "tap*loCut", 85.0f }
        },
        { "Hold", "%", 0.22f, { { "microLoopMix", 0.0f, 0.78f, 1.1f, false }, { "microLoopMs", 28.0f, 150.0f, 1.3f, false } } },
        { "Tone", "%", 0.64f, { { "tap*hiCut", 2400.0f, 15500.0f, 1.8f, false } } },
        { "Bit12", "%", 0.30f, { { "bitCrushBits", 16.0f, 10.0f, 1.0f, false }, { "degradeAmt", 0.0f, 0.42f, 1.2f, false } } },
        { "Spread", "%", 0.22f, { { "tap*panAlt", 0.0f, 0.75f, 1.0f, false }, { "stereoSpreadMs", 0.0f, 12.0f, 1.0f, false } } }
    ));

    // 31: 8-Sec Lo-Bit Sampler [Vintage 80s]
    rigs.push_back (makeRig (
        "8-Sec Lo-Bit Sampler",
        "Vintage 8-second lo-bit digital sampling delay",
        "Vintage 80s", 0, 2, 520.0f, 0.48f, 0.45f,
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

    // =========================================================================
    // MODERN ERA (16 Rigs)
    // =========================================================================

    // 32: Dual MN3005 BBD [Modern]
    rigs.push_back (makeRig (
        "Dual MN3005 BBD",
        "Dual true-stereo 8-chip analog BBD delay",
        "Modern", 1, 2, 390.0f, 0.46f, 0.44f,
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

    // 33: Cross-BBD Chaos [Modern]
    rigs.push_back (makeRig (
        "Cross-BBD Chaos",
        "Dual cross-modulated stereo analog BBD delay",
        "Modern", 1, 4, 360.0f, 0.56f, 0.46f,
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

    // 34: Dual Series Halo [Modern]
    rigs.push_back (makeRig (
        "Dual Series Halo",
        "Cascaded dual-series modulated analog echo",
        "Modern", 2, 4, 440.0f, 0.54f, 0.45f,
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

    // 35: Multi-Tap Reverse [Modern]
    rigs.push_back (makeRig (
        "Multi-Tap Reverse",
        "6-tap golden-ratio reverse and micro-detune",
        "Modern", 0, 6, 520.0f, 0.48f, 0.46f,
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

    // 36: Dark Carbon BBD [Modern]
    rigs.push_back (makeRig (
        "Dark Carbon BBD",
        "Dark modulated analog bucket-brigade echo",
        "Modern", 0, 2, 360.0f, 0.48f, 0.44f,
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

    // 37: Octave Glide Analog [Modern]
    rigs.push_back (makeRig (
        "Octave Glide Analog",
        "Analog BBD with momentary octave-up glide",
        "Modern", 0, 2, 370.0f, 0.48f, 0.42f,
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

    // 38: Driven PT2399 Havoc [Modern]
    rigs.push_back (makeRig (
        "Driven PT2399 Havoc",
        "Preamp-driven CMOS PT2399 runaway echo",
        "Modern", 0, 2, 390.0f, 0.48f, 0.45f,
        {
            { "fbAllTaps", 0.0f }, { "fbComp", 1.0f },
            { "preampModel", 2.0f }, { "dacModel", 8.0f },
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

    // 39: PT2399 Master Fuzz [Modern]
    rigs.push_back (makeRig (
        "PT2399 Master Fuzz",
        "Lo-fi CMOS echo feeding asymmetric post-sum fuzz",
        "Modern", 0, 2, 360.0f, 0.50f, 0.48f,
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

    // 40: Videotape Lo-Fi [Modern]
    rigs.push_back (makeRig (
        "Videotape Lo-Fi",
        "VHS bandwidth scrape and flutter tape echo",
        "Modern", 0, 2, 390.0f, 0.50f, 0.46f,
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

    // 41: Burned Oxide Tape [Modern]
    rigs.push_back (makeRig (
        "Burned Oxide Tape",
        "Burned oxide crackle, dropouts, and tremolo",
        "Modern", 0, 3, 410.0f, 0.56f, 0.48f,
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

    // 42: Studio Groove Tape [Modern]
    rigs.push_back (makeRig (
        "Studio Groove Tape",
        "Master studio tape with groove feel and saturation",
        "Modern", 0, 4, 440.0f, 0.46f, 0.42f,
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

    // 43: Dual-Engine 2xN [Modern]
    rigs.push_back (makeRig (
        "Dual-Engine 2xN",
        "Dual parallel-serial engine with cross-routing",
        "Modern", 2, 4, 420.0f, 0.52f, 0.45f,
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

    // 44: Sweep & Euclid CrissX [Modern]
    rigs.push_back (makeRig (
        "Sweep & Euclid CrissX",
        "Cross-coupled sweeping filter and Euclidean taps",
        "Modern", 1, 4, 410.0f, 0.52f, 0.46f,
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

    // 45: Multi-Tap FX Host [Modern]
    rigs.push_back (makeRig (
        "Multi-Tap FX Host",
        "6-tap parallel studio FX hosting rack",
        "Modern", 0, 6, 440.0f, 0.42f, 0.44f,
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

    // 46: Dual Channel Digital [Modern]
    rigs.push_back (makeRig (
        "Dual Channel Digital",
        "4-mode clean, analog, modulated, and reverse echo",
        "Modern", 0, 2, 380.0f, 0.44f, 0.42f,
        {
            { "fbAllTaps", 0.0f }, { "fbComp", 1.0f },
            { "preampModel", 0.0f }, { "dacModel", 0.0f },
            { "clockModWave", 1.0f }, { "clockModRate", 0.85f }, { "clockModDepth", 0.14f },
            { "tap0subdiv", 8.0f }, { "tap1subdiv", 7.0f },
            { "tap0pan", -0.22f }, { "tap1pan", 0.22f },
            { "tap*loCut", 90.0f }, { "tap*hiCut", 12500.0f }
        },
        { "Analog", "%", 0.25f, { { "tap*hiCut", 16000.0f, 2400.0f, 1.3f, false }, { "preampDrive", 0.0f, 0.35f, 1.0f, false } } },
        { "Mod", "%", 0.18f, { { "clockModDepth", 0.0f, 0.52f, 1.1f, false }, { "clockModRate", 0.4f, 1.8f, 1.0f, false } } },
        { "Reverse", "%", 0.0f, { { "tap*revGrad", 0.0f, 1.0f, 1.0f, false }, { "tap*attack", 0.0f, 0.35f, 1.0f, false } } },
        { "Spread", "%", 0.22f, { { "tap*panAlt", 0.0f, 0.85f, 1.0f, false }, { "stereoSpreadMs", 0.0f, 18.0f, 1.0f, false } } }
    ));

    // 47: 16-Tap Early Room [Modern]
    rigs.push_back (makeRig (
        "16-Tap Early Room",
        "16-tap early-reflection cluster with aged taps",
        "Modern", 0, 16, 260.0f, 0.48f, 0.48f,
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

    // =========================================================================
    // AVANT-GARDE ERA (16 Rigs)
    // =========================================================================

    // 48: 3-Min Rolling Memory [Avant-Garde]
    rigs.push_back (makeRig (
        "3-Min Rolling Memory",
        "3-minute history scanner and micro-loop stutter",
        "Avant-Garde", 0, 4, 440.0f, 0.52f, 0.50f,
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

    // 49: Reel Gene Splice [Avant-Garde]
    rigs.push_back (makeRig (
        "Reel Gene Splice",
        "Microsound reel splices, gene slide, and wavefold",
        "Avant-Garde", 0, 4, 460.0f, 0.58f, 0.52f,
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

    // 50: Granular Mosaic Cloud [Avant-Garde]
    rigs.push_back (makeRig (
        "Granular Mosaic Cloud",
        "Layered granular micro-loop and diffuse wash",
        "Avant-Garde", 0, 6, 540.0f, 0.60f, 0.52f,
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

    // 51: Karplus 1V/Oct Comb [Avant-Garde]
    rigs.push_back (makeRig (
        "Karplus 1V/Oct Comb",
        "Polyphonic 1V/Oct Karplus-Strong modal comb",
        "Avant-Garde", 0, 2, 180.0f, 0.30f, 0.56f,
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

    // 52: Tuned Tap Portals [Avant-Garde]
    rigs.push_back (makeRig (
        "Tuned Tap Portals",
        "Note-tuned tap pitch bank and nested tap portals",
        "Avant-Garde", 0, 8, 420.0f, 0.36f, 0.52f,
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

    // 53: Warped Echo Cloud [Avant-Garde]
    rigs.push_back (makeRig (
        "Warped Echo Cloud",
        "Network-warped multi-tap cosmic FDN cloud",
        "Avant-Garde", 0, 8, 560.0f, 0.68f, 0.54f,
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

    // 54: Cross-Tap Grain Weave [Avant-Garde]
    rigs.push_back (makeRig (
        "Cross-Tap Grain Weave",
        "Time-stretched cross-tap grain weaving",
        "Avant-Garde", 0, 4, 480.0f, 0.54f, 0.52f,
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

    // 55: 16-Step Stereo Slicer [Avant-Garde]
    rigs.push_back (makeRig (
        "16-Step Stereo Slicer",
        "Rhythmic 16-step gated stereo pattern slicer",
        "Avant-Garde", 0, 4, 360.0f, 0.44f, 0.54f,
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

    // 56: Quantized Tap Scanner [Avant-Garde]
    rigs.push_back (makeRig (
        "Quantized Tap Scanner",
        "Sequential quantized tap scanner and pitch",
        "Avant-Garde", 0, 6, 400.0f, 0.54f, 0.50f,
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

    // 57: Robot Seq & 2x Blur [Avant-Garde]
    rigs.push_back (makeRig (
        "Robot Seq & 2x Blur",
        "Dual parameter robot sequencer and half-speed blur",
        "Avant-Garde", 0, 4, 340.0f, 0.50f, 0.48f,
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

    // 58: CD-Skip & A-Law RAM [Avant-Garde]
    rigs.push_back (makeRig (
        "CD-Skip & A-Law RAM",
        "Clocked CD-skip stutter and 8-bit A-Law RAM bend",
        "Avant-Garde", 0, 4, 320.0f, 0.48f, 0.52f,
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

    // 59: Prime Drift & Self-FM [Avant-Garde]
    rigs.push_back (makeRig (
        "Prime Drift & Self-FM",
        "Asynchronous prime tap drift and audio-rate FM",
        "Avant-Garde", 0, 8, 920.0f, 0.72f, 0.56f,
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

    // 60: Lorenz Chaos BBD [Avant-Garde]
    rigs.push_back (makeRig (
        "Lorenz Chaos BBD",
        "Preamp-driven chaotic Lorenz-modulated BBD",
        "Avant-Garde", 0, 3, 400.0f, 0.52f, 0.44f,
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

    // 61: Hilbert Linear Shift [Avant-Garde]
    rigs.push_back (makeRig (
        "Hilbert Linear Shift",
        "Single-sideband Hilbert linear Hz shifter",
        "Avant-Garde", 0, 2, 190.0f, 0.44f, 0.52f,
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

    // 62: Barberpole Dimension [Avant-Garde]
    rigs.push_back (makeRig (
        "Barberpole Dimension",
        "Endless barberpole phaser and stereo wash",
        "Avant-Garde", 0, 6, 460.0f, 0.56f, 0.50f,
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

    // 63: Triple Octave Choir [Avant-Garde]
    rigs.push_back (makeRig (
        "Triple Octave Choir",
        "Dark BBD repeats with 3-octave shimmer choir",
        "Avant-Garde", 0, 4, 460.0f, 0.54f, 0.48f,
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

const RigDefinition& getBuiltInRigRef (int index)
{
    const auto& rigs = getBuiltInRigs();
    static const RigDefinition kEmpty {};
    if (rigs.empty())
        return kEmpty;
    return rigs[static_cast<size_t> (juce::jlimit (0, static_cast<int> (rigs.size()) - 1, index))];
}

RigDefinition getBuiltInRig (int index)
{
    return getBuiltInRigRef (index);
}

juce::StringArray getCategoryOrder()
{
    return {
        "Ancient",
        "Vintage 80s",
        "Modern",
        "Avant-Garde"
    };
}
} // namespace PedalRigs
