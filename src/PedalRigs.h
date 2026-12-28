#pragma once

#include <juce_core/juce_core.h>
#include <array>
#include <vector>

struct RigParamInit
{
    juce::String paramId; // Exact APVTS param ID or wildcard ("tap*loCut", "tap*hiCut", "tap*hiCutDarken",
                          // "tap*panAlt", "tap*detuneAlt", "tap*serial2xN", "tap*serial", "tap*res",
                          // "tap*disp", "tap*attack", "tap*fltMode", "tap*reverse", "tap*transRev",
                          // "tap*band", "tap*msMode", "tap*pitch", "tap*clkRate", "tap*scaleDeg")
    float value = 0.0f;
};

struct RigMacroTarget
{
    juce::String paramId; // Exact APVTS param ID or wildcard ("tap*hiCut", "tap*loCut", "tap*res",
                          // "tap*detune", "tap*attack", "tap*disp", "tap*revGrad", "tap*panAlt",
                          // "tap*scaleSpread", "tap*hiCutDarken")
    float minVal = 0.0f;
    float maxVal = 1.0f;
    float curveExp = 1.0f;
    bool alternateSign = false;
};

struct RigMacroDef
{
    juce::String name;
    juce::String unit; // "%", "deg", "Hz", "ms", "bipolar"
    float defaultNorm = 0.5f;
    std::vector<RigMacroTarget> targets;
};

struct RigDefinition
{
    juce::String name;
    juce::String subtitle;
    juce::String category { "Ancient" };
    int defaultRouteMode = 0; // 0=Par, 1=PingPong, 2=Ser
    int numTaps = 2;
    float defaultTimeMs = 380.0f;
    float defaultFeedback = 0.45f;
    float defaultMix = 0.44f;
    std::vector<RigParamInit> params;
    std::array<RigMacroDef, 4> macros;
};

namespace PedalRigs
{
    int getBuiltInRigCount() noexcept;
    const std::vector<RigDefinition>& getBuiltInRigs();
    const RigDefinition& getBuiltInRigRef (int index);
    RigDefinition getBuiltInRig (int index);
    juce::StringArray getCategoryOrder();
}
