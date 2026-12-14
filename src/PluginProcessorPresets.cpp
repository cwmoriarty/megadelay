#include "PluginProcessor.h"
#include "ProcessorHelpers.h"
#include <cmath>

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

void applyRigParamWildcard (juce::AudioProcessorValueTreeState& apvts,
                            const juce::String& paramId,
                            float plainVal,
                            int tapCount,
                            bool alternateSign = false)
{
    if (! paramId.startsWith ("tap*"))
    {
        setPresetAny (apvts, paramId, plainVal);
        return;
    }

    const auto suffix = paramId.substring (4);
    const int n = juce::jlimit (1, kMaxTaps, tapCount);

    if (suffix == "revGrad")
    {
        const int revCount = juce::roundToInt (juce::jlimit (0.0f, 1.0f, plainVal) * static_cast<float> (n));
        for (int t = 0; t < n; ++t)
            setPresetBool (apvts, tapParamId (t, "reverse"), t >= (n - revCount));
    }
    else if (suffix == "panAlt")
    {
        const float maxSpread = juce::jlimit (0.0f, 1.0f, plainVal);
        for (int t = 0; t < n; ++t)
        {
            const float spread = juce::jmax (0.18f, maxSpread - 0.09f * static_cast<float> (t / 2));
            setPresetFloat (apvts, tapParamId (t, "pan"), (t % 2 == 0) ? -spread : spread);
        }
    }
    else if (suffix == "detuneAlt")
    {
        for (int t = 0; t < n; ++t)
            setPresetFloat (apvts, tapParamId (t, "detune"), (t % 2 == 0) ? plainVal : -plainVal);
    }
    else if (suffix == "serial2xN")
    {
        const bool enable = plainVal > 0.5f;
        for (int t = 0; t < n; ++t)
            setPresetFloat (apvts, tapParamId (t, "serial"), (enable && (t % 2 == 1)) ? 1.0f : 0.0f);
    }
    else if (suffix == "hiCutDarken")
    {
        for (int t = 0; t < n; ++t)
        {
            const float darkened = juce::jlimit (400.0f, 20000.0f, plainVal * std::pow (0.90f, static_cast<float> (t)));
            setPresetFloat (apvts, tapParamId (t, "hiCut"), darkened);
        }
    }
    else
    {
        const int startTap = (suffix == "serial") ? 1 : 0;
        for (int t = startTap; t < n; ++t)
        {
            const float sign = (alternateSign && (t % 2 == 1)) ? -1.0f : 1.0f;
            setPresetAny (apvts, tapParamId (t, suffix.toRawUTF8()), plainVal * sign);
        }
    }
}

void writeRigProfileXml (juce::XmlElement& parent, const RigDefinition& def, bool isCustom)
{
    auto* rp = parent.createNewChildElement ("RigProfile");
    rp->setAttribute ("isCustom", isCustom ? 1 : 0);
    rp->setAttribute ("name", def.name);
    rp->setAttribute ("subtitle", def.subtitle);
    rp->setAttribute ("category", def.category);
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

float readFiniteFloatAttr (const juce::XmlElement& elem, const char* attr, float fallback) noexcept
{
    const double v = elem.getDoubleAttribute (attr, static_cast<double> (fallback));
    return std::isfinite (v) ? static_cast<float> (v) : fallback;
}

bool readRigProfileXml (const juce::XmlElement& rp, RigDefinition& outDef)
{
    const auto nm = rp.getStringAttribute ("name").trim();
    if (nm.isEmpty())
        return false;
    outDef = {};
    outDef.name = nm.substring (0, 48);
    outDef.subtitle = rp.getStringAttribute ("subtitle").trim().substring (0, 96);
    outDef.category = rp.getStringAttribute ("category", "Analog & BBD").trim().substring (0, 40);
    outDef.defaultRouteMode = juce::jlimit (0, 2, rp.getIntAttribute ("defaultRouteMode", 0));
    outDef.numTaps = juce::jlimit (kMinTaps, kMaxTaps, rp.getIntAttribute ("numTaps", kDefaultTaps));
    outDef.defaultTimeMs = juce::jlimit (1.0f, static_cast<float> (kMaxDelaySec * 1000.0),
                                         readFiniteFloatAttr (rp, "defaultTimeMs", 380.0f));
    outDef.defaultFeedback = juce::jlimit (0.0f, 1.0f, readFiniteFloatAttr (rp, "defaultFeedback", 0.45f));
    outDef.defaultMix = juce::jlimit (0.0f, 1.0f, readFiniteFloatAttr (rp, "defaultMix", 0.44f));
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
        mac.defaultNorm = juce::jlimit (0.0f, 1.0f, readFiniteFloatAttr (*mElem, "default", 0.5f));
        mac.targets.clear();
        for (auto* tElem : mElem->getChildWithTagNameIterator ("Target"))
        {
            RigMacroTarget t;
            t.paramId = tElem->getStringAttribute ("param").trim();
            if (t.paramId.isEmpty())
                continue;
            t.minVal = readFiniteFloatAttr (*tElem, "min", 0.0f);
            t.maxVal = readFiniteFloatAttr (*tElem, "max", 1.0f);
            t.curveExp = juce::jlimit (0.1f, 8.0f, readFiniteFloatAttr (*tElem, "curve", 1.0f));
            t.alternateSign = tElem->getIntAttribute ("altSign", 0) != 0;
            mac.targets.push_back (std::move (t));
        }
    }
    return true;
}

bool rigDefinitionsEqual (const RigDefinition& a, const RigDefinition& b)
{
    if (a.name != b.name || a.subtitle != b.subtitle || a.category != b.category
        || a.defaultRouteMode != b.defaultRouteMode || a.numTaps != b.numTaps)
    {
        return false;
    }
    for (size_t m = 0; m < a.macros.size(); ++m)
    {
        const auto& ma = a.macros[m];
        const auto& mb = b.macros[m];
        if (ma.name != mb.name || ma.unit != mb.unit
            || std::abs (ma.defaultNorm - mb.defaultNorm) > 1.0e-4f
            || ma.targets.size() != mb.targets.size())
        {
            return false;
        }
        for (size_t t = 0; t < ma.targets.size(); ++t)
        {
            const auto& ta = ma.targets[t];
            const auto& tb = mb.targets[t];
            if (ta.paramId != tb.paramId || ta.alternateSign != tb.alternateSign
                || std::abs (ta.minVal - tb.minVal) > 1.0e-4f
                || std::abs (ta.maxVal - tb.maxVal) > 1.0e-4f
                || std::abs (ta.curveExp - tb.curveExp) > 1.0e-4f)
            {
                return false;
            }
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

void MegaDelayProcessor::applyFactoryPresetParamsOnly (int idx)
{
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
}

void MegaDelayProcessor::setCurrentProgram (int index)
{
    recordUndoCheckpointNow();
    const juce::ScopedValueSetter<bool> undoGuard (suppressUndoCapture, true);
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
        for (auto& ss : seqSnapshots)
            ss = {};
        for (auto& cid : robotCustomParamId)
            cid.clear();
        for (auto& flag : robotHasCustomTarget)
            flag.store (false, std::memory_order_release);
        lastAppliedAbMorph = 0.0f;
        lastAppliedMetaScan = 0.0f;
    }

    applyFactoryPresetParamsOnly (idx);

    if (lockCore)
    {
        setPresetBool  (apvts, "presetLockCore", true);
        setPresetFloat (apvts, "timeMs", savedTimeMs);
        setPresetBool  (apvts, "tempoSync", savedSync);
        setPresetFloat (apvts, "mix", savedMix);
        setPresetBool  (apvts, "killDry", savedKillDry);
        setPresetInt   (apvts, "numTaps", savedTaps);
    }

    if (rawGlobal.vstMacro != nullptr)
        lastAppliedVstMacro = rawGlobal.vstMacro->load (std::memory_order_relaxed);

    bumpStateRevision();
    bumpRigVersion();
    updateHostDisplay (ChangeDetails().withProgramChanged (true));
    suppressUndoCapture = false;
    recordUndoCheckpointNow();
}

juce::String MegaDelayProcessor::getPedalRigName (int rigIndex) const
{
    if (rigIndex < 0 || rigIndex >= getNumPedalRigs())
        return {};
    return PedalRigs::getBuiltInRig (rigIndex).name;
}

juce::String MegaDelayProcessor::getPedalRigSubtitle (int rigIndex) const
{
    if (rigIndex < 0 || rigIndex >= getNumPedalRigs())
        return {};
    return PedalRigs::getBuiltInRig (rigIndex).subtitle;
}

juce::String MegaDelayProcessor::getPedalRigCategory (int rigIndex) const
{
    if (rigIndex < 0 || rigIndex >= getNumPedalRigs())
        return {};
    return PedalRigs::getBuiltInRig (rigIndex).category;
}

RigDefinition MegaDelayProcessor::getPedalRigDefinition (int rigIndex) const
{
    return PedalRigs::getBuiltInRig (rigIndex);
}

RigDefinition MegaDelayProcessor::getActiveRigDefinition() const
{
    const juce::ScopedLock sl (rigLock);
    if (hasCustomRigProfile)
        return activeRigProfile;
    const int idx = activeRigIndex.load (std::memory_order_acquire);
    if (idx >= 0 && idx < getNumPedalRigs())
        return PedalRigs::getBuiltInRig (idx);
    return PedalRigs::getBuiltInRig (0);
}

bool MegaDelayProcessor::hasActiveRig() const
{
    if (activeRigIndex.load (std::memory_order_acquire) >= 0)
        return true;
    const juce::ScopedLock sl (rigLock);
    return hasCustomRigProfile;
}

bool MegaDelayProcessor::isCustomRigProfileActive() const
{
    const juce::ScopedLock sl (rigLock);
    return hasCustomRigProfile;
}

void MegaDelayProcessor::clearActiveRig()
{
    activeRigIndex.store (-1, std::memory_order_release);
    {
        const juce::ScopedLock sl (rigLock);
        hasCustomRigProfile = false;
        activeRigProfile = {};
    }
    bumpRigVersion();
    bumpStateRevision();
}

void MegaDelayProcessor::setCustomRigProfile (const RigDefinition& profile)
{
    {
        const juce::ScopedLock sl (rigLock);
        activeRigProfile = profile;
        hasCustomRigProfile = true;
        for (int m = 0; m < kNumRigMacros; ++m)
            if (auto* p = rawGlobal.rigMacros[static_cast<size_t> (m)])
                lastAppliedRigMacros[static_cast<size_t> (m)] = p->load (std::memory_order_relaxed);
    }
    bumpRigVersion();
    bumpStateRevision();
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
            applyRoutingPattern (2); // 2xN dual-series pairs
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
            if (idx < 0 || idx >= getNumPedalRigs())
                return;
            macroCopy = PedalRigs::getBuiltInRig (idx).macros[static_cast<size_t> (macroIndex)];
        }
    }

    const float u = juce::jlimit (0.0f, 1.0f, normVal);
    const int activeTaps = getActiveTapCount();

    for (const auto& tgt : macroCopy.targets)
    {
        const float expVal = juce::jlimit (0.1f, 8.0f, tgt.curveExp);
        const float shaped = (u <= 0.0f) ? 0.0f : ((u >= 1.0f) ? 1.0f : std::pow (u, expVal));
        const float plain = tgt.minVal + (tgt.maxVal - tgt.minVal) * shaped;
        applyRigParamWildcard (apvts, tgt.paramId, plain, activeTaps, tgt.alternateSign);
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
    recordUndoCheckpointNow();
    const juce::ScopedValueSetter<bool> undoGuard (suppressUndoCapture, true);
    const int count = getNumPedalRigs();
    const int idx = juce::jlimit (0, juce::jmax (0, count - 1), rigIndex);
    const auto def = PedalRigs::getBuiltInRig (idx);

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
        for (auto& ss : seqSnapshots)
            ss = {};
        for (auto& cid : robotCustomParamId)
            cid.clear();
        for (auto& flag : robotHasCustomTarget)
            flag.store (false, std::memory_order_release);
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

    for (const auto& pInit : def.params)
        applyRigParamWildcard (apvts, pInit.paramId, pInit.value, kMaxTaps, false);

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
    if (rawGlobal.vstMacro != nullptr)
        lastAppliedVstMacro = rawGlobal.vstMacro->load (std::memory_order_relaxed);

    bumpRigVersion();
    bumpStateRevision();
    updateHostDisplay (ChangeDetails().withProgramChanged (true));
    suppressUndoCapture = false;
    recordUndoCheckpointNow();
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
            writeRigProfileXml (*root, activeRigProfile, true);
        else if (savedRigIdx >= 0 && savedRigIdx < getNumPedalRigs())
            writeRigProfileXml (*root, PedalRigs::getBuiltInRig (savedRigIdx), false);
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

        bool anySeq = false;
        for (const auto& ss : seqSnapshots)
            if (ss.valid) anySeq = true;
        if (anySeq)
        {
            auto* seqSnapsElem = root->createNewChildElement ("SeqSnapshots");
            for (int s = 0; s < kNumSeqSlots; ++s)
            {
                const auto& snap = seqSnapshots[static_cast<size_t> (s)];
                if (! snap.valid)
                    continue;
                auto* sElem = seqSnapsElem->createNewChildElement ("Slot" + juce::String (s));
                for (const auto& kv : snap.values)
                {
                    auto* pElem = sElem->createNewChildElement ("P");
                    pElem->setAttribute ("id", kv.first);
                    pElem->setAttribute ("val", static_cast<double> (kv.second));
                }
            }
        }

        bool anyCustomRobot = false;
        for (const auto& cid : robotCustomParamId)
            if (cid.isNotEmpty()) anyCustomRobot = true;
        if (anyCustomRobot)
        {
            auto* robElem = root->createNewChildElement ("RobotSlots");
            for (int r = 0; r < kNumRobots; ++r)
            {
                if (robotCustomParamId[static_cast<size_t> (r)].isNotEmpty())
                {
                    auto* slotElem = robElem->createNewChildElement ("Robot");
                    slotElem->setAttribute ("index", r);
                    slotElem->setAttribute ("paramId", robotCustomParamId[static_cast<size_t> (r)]);
                }
            }
        }
    }

    {
        const juce::ScopedLock sl (midiMapLock);
        if (! midiMappings.empty())
        {
            auto* midiElem = root->createNewChildElement ("MidiMappings");
            for (const auto& m : midiMappings)
            {
                auto* me = midiElem->createNewChildElement ("Map");
                me->setAttribute ("cc", m.ccNumber);
                me->setAttribute ("ch", m.channel);
                me->setAttribute ("target", m.targetId);
                me->setAttribute ("min", static_cast<double> (m.minVal));
                me->setAttribute ("max", static_cast<double> (m.maxVal));
                me->setAttribute ("invert", m.invert ? 1 : 0);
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

    for (int i = 0; i < kNumTaps; ++i)
    {
        auto& item = restores[static_cast<size_t> (i)];
        auto& slot = taps[static_cast<size_t> (i)].getSlot();

        if (item.hasPlugin)
        {
            const juce::MemoryBlock* statePtr = item.stateChunk.getSize() > 0 ? &item.stateChunk : nullptr;
            slot.loadPlugin (item.desc, getFormatManager(), sr, kMaxInternalChunk, &deletionPool, statePtr, nullptr);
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
        const juce::ScopedValueSetter<bool> rigGuard (suppressRigMacroPoll, true);
        const juce::ScopedValueSetter<bool> morphGuard (suppressMorphPoll, true);
        const juce::ScopedValueSetter<bool> metaGuard (suppressMetaPoll, true);

        // Reset missing parameters cleanly to defaults before applying legacy <Params> XML.
        for (auto* param : getParameters())
            if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (param))
                ranged->setValueNotifyingHost (ranged->getDefaultValue());
        apvts.replaceState (juce::ValueTree::fromXml (root));

        activeRigIndex.store (-1, std::memory_order_release);
        {
            const juce::ScopedLock sl (rigLock);
            hasCustomRigProfile = false;
            activeRigProfile = {};
        }
        {
            const juce::ScopedLock sl (tapNamesLock);
            for (auto& n : customTapNames)
                n.clear();
        }
        for (auto& idxAtom : tapMacroParamIndices)
            idxAtom.store (-1, std::memory_order_release);
        {
            const juce::ScopedLock sl (morphLock);
            morphSnapshots[0] = {};
            morphSnapshots[1] = {};
            for (auto& ms : metaSnapshots) ms = {};
            for (auto& ss : seqSnapshots) ss = {};
            for (auto& cid : robotCustomParamId) cid.clear();
            for (auto& flag : robotHasCustomTarget) flag.store (false, std::memory_order_release);
        }
        {
            const juce::ScopedLock sl (midiMapLock);
            midiMappings.clear();
        }
        syncMomentaryMidiCcAtomics();
        {
            const juce::ScopedLock sl (tapoLock);
            for (auto& bk : tapoBanks) bk = {};
        }

        lastAppliedVstMacro = rawGlobal.vstMacro != nullptr ? rawGlobal.vstMacro->load (std::memory_order_relaxed) : 0.0f;
        lastAppliedAbMorph  = rawGlobal.abMorph != nullptr ? rawGlobal.abMorph->load (std::memory_order_relaxed) : 0.0f;
        lastAppliedMetaScan = rawGlobal.metaScan != nullptr ? rawGlobal.metaScan->load (std::memory_order_relaxed) : 0.0f;
        for (int m = 0; m < kNumRigMacros; ++m)
            lastAppliedRigMacros[static_cast<size_t> (m)] = rawGlobal.rigMacros[static_cast<size_t> (m)] != nullptr
                                                                ? rawGlobal.rigMacros[static_cast<size_t> (m)]->load (std::memory_order_relaxed)
                                                                : 0.5f;
        bumpStateRevision();
        bumpRigVersion();
        if (auto* mm = juce::MessageManager::getInstanceWithoutCreating())
            if (mm->isThisTheMessageThread())
                syncReportedLatencyOnMessageThread();
        return true;
    }

    if (! root.hasTagName ("MegaDelayState"))
        return false;

    const juce::ScopedValueSetter<bool> rigGuard (suppressRigMacroPoll, true);
    const juce::ScopedValueSetter<bool> morphGuard (suppressMorphPoll, true);
    const juce::ScopedValueSetter<bool> metaGuard (suppressMetaPoll, true);

    const int stateVersion = root.getIntAttribute ("version", 1);

    if (const auto* paramsOrig = root.getChildByName (apvts.state.getType()))
    {
        // Reset all parameters to defaults first so parameters omitted from older XML states never leak stale values.
        for (auto* param : getParameters())
            if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (param))
                ranged->setValueNotifyingHost (ranged->getDefaultValue());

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

    int restoredRigIdx = -1;
    if (const auto* metaElem = root.getChildByName ("EngineMeta"))
    {
        stackVerticalPref.store (metaElem->getIntAttribute ("stackVertical", 1) != 0, std::memory_order_release);
        currentProgramIndex.store (juce::jlimit (0, kNumFactoryPresets - 1, metaElem->getIntAttribute ("programIndex", 0)),
                                   std::memory_order_release);
        restoredRigIdx = metaElem->getIntAttribute ("activeRigIndex", -1);
        if (restoredRigIdx < -1 || restoredRigIdx >= getNumPedalRigs())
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
                const int explicitCustom = rpElem->getIntAttribute ("isCustom", -1);
                if (explicitCustom >= 0)
                    hasCustomRigProfile = (explicitCustom != 0);
                else
                    hasCustomRigProfile = (restoredRigIdx < 0)
                                       || (activeRigProfile.name != PedalRigs::getBuiltInRig (restoredRigIdx).name);
            }
        }
        else if (restoredRigIdx >= 0 && restoredRigIdx < getNumPedalRigs())
        {
            activeRigProfile = PedalRigs::getBuiltInRig (restoredRigIdx);
        }
    }
    for (int m = 0; m < kNumRigMacros; ++m)
    {
        lastAppliedRigMacros[static_cast<size_t> (m)] = rawGlobal.rigMacros[static_cast<size_t> (m)] != nullptr
                                                            ? rawGlobal.rigMacros[static_cast<size_t> (m)]->load (std::memory_order_relaxed)
                                                            : 0.5f;
    }
    lastAppliedVstMacro = rawGlobal.vstMacro != nullptr ? rawGlobal.vstMacro->load (std::memory_order_relaxed) : 0.0f;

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
                            snap.values.emplace_back (id, readFiniteFloatAttr (*pElem, "val", 0.0f));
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
                            snap.values.emplace_back (id, readFiniteFloatAttr (*pElem, "val", 0.0f));
                    }
                    snap.valid = ! snap.values.empty();
                    metaSnapshots[static_cast<size_t> (s)] = std::move (snap);
                }
            }
        }

        for (auto& ss : seqSnapshots)
            ss = {};
        if (const auto* seqSnapsElem = root.getChildByName ("SeqSnapshots"))
        {
            for (int s = 0; s < kNumSeqSlots; ++s)
            {
                if (const auto* sElem = seqSnapsElem->getChildByName ("Slot" + juce::String (s)))
                {
                    MorphSnapshot snap;
                    for (auto* pElem : sElem->getChildWithTagNameIterator ("P"))
                    {
                        const auto id = pElem->getStringAttribute ("id");
                        if (id.isNotEmpty() && apvts.getParameter (id) != nullptr)
                            snap.values.emplace_back (id, readFiniteFloatAttr (*pElem, "val", 0.0f));
                    }
                    snap.valid = ! snap.values.empty();
                    seqSnapshots[static_cast<size_t> (s)] = std::move (snap);
                }
            }
        }

        for (auto& cid : robotCustomParamId)
            cid.clear();
        for (auto& flag : robotHasCustomTarget)
            flag.store (false, std::memory_order_release);
        if (const auto* robElem = root.getChildByName ("RobotSlots"))
        {
            for (auto* slotElem : robElem->getChildWithTagNameIterator ("Robot"))
            {
                const int idx = slotElem->getIntAttribute ("index", -1);
                const auto pid = slotElem->getStringAttribute ("paramId").trim();
                if (idx >= 0 && idx < kNumRobots && pid.isNotEmpty())
                {
                    robotCustomParamId[static_cast<size_t> (idx)] = pid;
                    robotHasCustomTarget[static_cast<size_t> (idx)].store (true, std::memory_order_release);
                }
            }
        }
    }

    {
        const juce::ScopedLock sl (midiMapLock);
        midiMappings.clear();
        if (const auto* midiElem = root.getChildByName ("MidiMappings"))
        {
            for (auto* me : midiElem->getChildWithTagNameIterator ("Map"))
            {
                MidiCcMapping m;
                m.ccNumber = juce::jlimit (0, 127, me->getIntAttribute ("cc", 1));
                m.channel  = juce::jlimit (0, 16, me->getIntAttribute ("ch", 0));
                m.targetId = me->getStringAttribute ("target").trim();
                m.minVal   = juce::jlimit (0.0f, 1.0f, readFiniteFloatAttr (*me, "min", 0.0f));
                m.maxVal   = juce::jlimit (0.0f, 1.0f, readFiniteFloatAttr (*me, "max", 1.0f));
                m.invert   = me->getIntAttribute ("invert", 0) != 0;
                if (m.targetId.isNotEmpty() && midiMappings.size() < 64)
                    midiMappings.push_back (std::move (m));
            }
        }
    }
    syncMomentaryMidiCcAtomics();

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
                            bk.delayMs[static_cast<size_t> (idx)] = juce::jlimit (0.5f, static_cast<float> (kMaxDelaySec * 1000.0), readFiniteFloatAttr (*tElem, "ms", 250.0f));
                            bk.gains[static_cast<size_t> (idx)] = juce::jlimit (0.0f, 2.0f, readFiniteFloatAttr (*tElem, "g", 0.75f));
                            bk.hiCutHz[static_cast<size_t> (idx)] = juce::jlimit (200.0f, 20000.0f, readFiniteFloatAttr (*tElem, "hc", 20000.0f));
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
        syncReportedLatencyOnMessageThread();
    }
    else
    {
        latencySyncNeeded.store (true, std::memory_order_release);
        juce::WeakReference<MegaDelayProcessor> safeThis (this);
        juce::MessageManager::callAsync ([safeThis, r = std::move (restores)]() mutable
        {
            if (safeThis != nullptr)
            {
                safeThis->applyTapRestores (std::move (r));
                safeThis->syncReportedLatencyOnMessageThread();
            }
        });
    }

    bumpStateRevision();
    bumpRigVersion();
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
            // Host session recall detaches any disk file handle while preserving the saved presetName display label.
            const juce::ScopedLock sl (userPresetLock);
            activeUserPresetFile = juce::File();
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
                  : getAppDataDir().getChildFile ("Presets");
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

    recordUndoCheckpointNow();
    if (! loadStateFromXml (*xml))
        return false;

    {
        const juce::ScopedLock sl (userPresetLock);
        activeUserPresetFile = file;
        const auto attrName = xml->getStringAttribute ("presetName").trim();
        activeUserPresetName = attrName.isNotEmpty() ? attrName : file.getFileNameWithoutExtension();
    }

    updateHostDisplay (ChangeDetails().withProgramChanged (true));
    recordUndoCheckpointNow();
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
    if (rigIdx >= 0 && rigIdx < getNumPedalRigs())
        return PedalRigs::getBuiltInRig (rigIdx).name;

    const int idx = juce::jlimit (0, kNumFactoryPresets - 1, currentProgramIndex.load (std::memory_order_acquire));
    return kFactoryPresetNames[idx];
}

//==============================================================================
// A/B Compare & Coalesced Undo / Redo History
//==============================================================================
MegaDelayProcessor::QuickStateSnapshot MegaDelayProcessor::captureQuickStateSnapshot() const
{
    QuickStateSnapshot snap;
    snap.valid = true;
    // apvts.copyState() already returns an independent deep copy (U1: remove redundant .createCopy()).
    snap.params = const_cast<juce::AudioProcessorValueTreeState&> (apvts).copyState();
    snap.programIndex = currentProgramIndex.load (std::memory_order_acquire);
    snap.rigIndex = activeRigIndex.load (std::memory_order_acquire);
    {
        const juce::ScopedLock sl (rigLock);
        snap.hasCustomRig = hasCustomRigProfile;
        if (hasCustomRigProfile)
            snap.rigProfile = activeRigProfile;
    }
    {
        const juce::ScopedLock sl (tapNamesLock);
        snap.tapNames = customTapNames;
    }
    for (size_t i = 0; i < kNumTaps; ++i)
        snap.tapMacroParamIndices[i] = tapMacroParamIndices[i].load (std::memory_order_acquire);
    {
        const juce::ScopedLock sl (morphLock);
        snap.robotCustomParamId = robotCustomParamId;
    }
    {
        const juce::ScopedLock sl (userPresetLock);
        snap.userPresetName = activeUserPresetName;
        snap.userPresetPath = activeUserPresetFile.getFullPathName();
    }
    return snap;
}

bool MegaDelayProcessor::quickSnapshotsEqual (const QuickStateSnapshot& a, const QuickStateSnapshot& b)
{
    if (! a.valid || ! b.valid)
        return a.valid == b.valid;
    if (a.programIndex != b.programIndex || a.rigIndex != b.rigIndex || a.hasCustomRig != b.hasCustomRig)
        return false;
    if (a.hasCustomRig && ! rigDefinitionsEqual (a.rigProfile, b.rigProfile))
        return false;
    if (a.tapNames != b.tapNames || a.tapMacroParamIndices != b.tapMacroParamIndices || a.robotCustomParamId != b.robotCustomParamId)
        return false;
    return a.params.isEquivalentTo (b.params);
}

void MegaDelayProcessor::restoreQuickStateSnapshot (const QuickStateSnapshot& snap)
{
    if (! snap.valid)
        return;

    const juce::ScopedValueSetter<bool> undoGuard (suppressUndoCapture, true);
    const juce::ScopedValueSetter<bool> rigGuard (suppressRigMacroPoll, true);
    const juce::ScopedValueSetter<bool> morphGuard (suppressMorphPoll, true);
    const juce::ScopedValueSetter<bool> metaGuard (suppressMetaPoll, true);

    if (snap.params.isValid())
        apvts.replaceState (snap.params.createCopy());

    currentProgramIndex.store (snap.programIndex, std::memory_order_release);
    activeRigIndex.store (snap.rigIndex, std::memory_order_release);
    {
        const juce::ScopedLock sl (rigLock);
        hasCustomRigProfile = snap.hasCustomRig;
        if (snap.hasCustomRig)
            activeRigProfile = snap.rigProfile;
        else if (snap.rigIndex >= 0 && snap.rigIndex < getNumPedalRigs())
            activeRigProfile = PedalRigs::getBuiltInRig (snap.rigIndex);
        else
            activeRigProfile = RigDefinition {};
    }
    {
        const juce::ScopedLock sl (tapNamesLock);
        customTapNames = snap.tapNames;
    }
    for (size_t i = 0; i < kNumTaps; ++i)
        tapMacroParamIndices[i].store (snap.tapMacroParamIndices[i], std::memory_order_release);
    {
        const juce::ScopedLock sl (morphLock);
        robotCustomParamId = snap.robotCustomParamId;
        for (size_t r = 0; r < kNumRobots; ++r)
            robotHasCustomTarget[r].store (robotCustomParamId[r].isNotEmpty(), std::memory_order_release);
    }
    {
        const juce::ScopedLock sl (userPresetLock);
        activeUserPresetName = snap.userPresetName;
        activeUserPresetFile = snap.userPresetPath.isNotEmpty() ? juce::File (snap.userPresetPath) : juce::File {};
    }
    for (int m = 0; m < kNumRigMacros; ++m)
        if (auto* raw = rawGlobal.rigMacros[static_cast<size_t> (m)])
            lastAppliedRigMacros[static_cast<size_t> (m)] = raw->load (std::memory_order_relaxed);
    if (rawGlobal.vstMacro != nullptr)
        lastAppliedVstMacro = rawGlobal.vstMacro->load (std::memory_order_relaxed);
    if (rawGlobal.abMorph != nullptr)
        lastAppliedAbMorph = rawGlobal.abMorph->load (std::memory_order_relaxed);
    if (rawGlobal.metaScan != nullptr)
        lastAppliedMetaScan = rawGlobal.metaScan->load (std::memory_order_relaxed);

    bumpRigVersion();
    bumpStateRevision();
    {
        const juce::ScopedLock sl (historyLock);
        const uint64_t rev = stateRevision.load (std::memory_order_acquire);
        lastUndoObservedRevision = rev;
        lastUndoCommittedRevision = rev;
    }
    if (auto* mm = juce::MessageManager::getInstanceWithoutCreating())
        if (mm->isThisTheMessageThread())
            syncReportedLatencyOnMessageThread();
    updateHostDisplay (ChangeDetails().withParameterInfoChanged (false).withProgramChanged (true));
}

void MegaDelayProcessor::switchCompareSlot (int slotIndex)
{
    const int target = juce::jlimit (0, 1, slotIndex);
    const int current = activeCompareSlot.load (std::memory_order_acquire);
    if (target == current)
        return;

    recordUndoCheckpointNow();
    QuickStateSnapshot targetSnap;
    {
        const juce::ScopedLock sl (historyLock);
        compareSlots[static_cast<size_t> (current)] = captureQuickStateSnapshot();
        if (! compareSlots[static_cast<size_t> (target)].valid)
            compareSlots[static_cast<size_t> (target)] = compareSlots[static_cast<size_t> (current)];
        targetSnap = compareSlots[static_cast<size_t> (target)];
    }

    activeCompareSlot.store (target, std::memory_order_release);
    restoreQuickStateSnapshot (targetSnap);
    recordUndoCheckpointNow();
}

void MegaDelayProcessor::copyCompareSlotToOther()
{
    const int current = activeCompareSlot.load (std::memory_order_acquire);
    const int other = 1 - current;
    const juce::ScopedLock sl (historyLock);
    auto snap = captureQuickStateSnapshot();
    compareSlots[static_cast<size_t> (current)] = snap;
    compareSlots[static_cast<size_t> (other)] = std::move (snap);
}

bool MegaDelayProcessor::hasCompareSlotStored (int slotIndex) const
{
    if (slotIndex < 0 || slotIndex > 1)
        return false;
    const juce::ScopedLock sl (historyLock);
    return compareSlots[static_cast<size_t> (slotIndex)].valid;
}

void MegaDelayProcessor::recordUndoCheckpointNow()
{
    if (suppressUndoCapture)
        return;

    const uint64_t rev = stateRevision.load (std::memory_order_acquire);
    auto snap = captureQuickStateSnapshot();
    const juce::ScopedLock sl (historyLock);
    pendingUndoCandidate.valid = false;
    undoQuietTicks = 0;
    lastUndoObservedRevision = rev;
    lastUndoCommittedRevision = rev;

    if (undoCursor >= 0 && undoCursor < static_cast<int> (undoStack.size())
        && quickSnapshotsEqual (undoStack[static_cast<size_t> (undoCursor)], snap))
    {
        return;
    }

    if (undoCursor + 1 < static_cast<int> (undoStack.size()))
        undoStack.resize (static_cast<size_t> (undoCursor + 1));

    undoStack.push_back (std::move (snap));
    if (undoStack.size() > kMaxUndoSnapshots)
        undoStack.erase (undoStack.begin());

    undoCursor = static_cast<int> (undoStack.size()) - 1;
}

void MegaDelayProcessor::pollUndoTracker()
{
    if (suppressUndoCapture || suppressRigMacroPoll || suppressMorphPoll || suppressMetaPoll)
        return;

    // Avoid flooding undo stack when a clocked sequencer or active robot modulator is moving knobs
    const int seqM = rawGlobal.seqMode != nullptr ? juce::roundToInt (rawGlobal.seqMode->load (std::memory_order_relaxed)) : 0;
    if (seqM > 0)
        return;
    for (int r = 0; r < kNumRobots; ++r)
    {
        const auto idx = static_cast<size_t> (r);
        const int rt = rawGlobal.robotTarget[idx] != nullptr
                           ? juce::roundToInt (rawGlobal.robotTarget[idx]->load (std::memory_order_relaxed))
                           : 0;
        const float rd = rawGlobal.robotDepth[idx] != nullptr
                             ? rawGlobal.robotDepth[idx]->load (std::memory_order_relaxed)
                             : 0.0f;
        if ((rt > 0 || robotHasCustomTarget[idx].load (std::memory_order_relaxed)) && std::abs (rd) > 0.005f)
            return;
    }

    // U1 zero-allocation fast path: skip ValueTree deep-copy completely when stateRevision has not changed.
    const uint64_t rev = stateRevision.load (std::memory_order_acquire);
    {
        const juce::ScopedLock sl (historyLock);
        if (! undoStack.empty() && rev == lastUndoObservedRevision)
        {
            if (! pendingUndoCandidate.valid)
                return;

            if (++undoQuietTicks >= 10) // ~330 ms quiet after gesture finishes
            {
                if (undoCursor + 1 < static_cast<int> (undoStack.size()))
                    undoStack.resize (static_cast<size_t> (undoCursor + 1));
                undoStack.push_back (std::move (pendingUndoCandidate));
                if (undoStack.size() > kMaxUndoSnapshots)
                    undoStack.erase (undoStack.begin());
                undoCursor = static_cast<int> (undoStack.size()) - 1;
                pendingUndoCandidate = {};
                undoQuietTicks = 0;
                lastUndoCommittedRevision = rev;
            }
            return;
        }
    }

    auto current = captureQuickStateSnapshot();
    const juce::ScopedLock sl (historyLock);
    lastUndoObservedRevision = rev;
    if (undoStack.empty())
    {
        undoStack.push_back (std::move (current));
        undoCursor = 0;
        lastUndoCommittedRevision = rev;
        return;
    }

    if (undoCursor >= 0 && undoCursor < static_cast<int> (undoStack.size())
        && quickSnapshotsEqual (undoStack[static_cast<size_t> (undoCursor)], current))
    {
        pendingUndoCandidate.valid = false;
        undoQuietTicks = 0;
        lastUndoCommittedRevision = rev;
        return;
    }

    if (! pendingUndoCandidate.valid || ! quickSnapshotsEqual (pendingUndoCandidate, current))
    {
        pendingUndoCandidate = std::move (current);
        undoQuietTicks = 0;
    }
    else if (++undoQuietTicks >= 10) // ~330 ms quiet after gesture finishes
    {
        if (undoCursor + 1 < static_cast<int> (undoStack.size()))
            undoStack.resize (static_cast<size_t> (undoCursor + 1));
        undoStack.push_back (pendingUndoCandidate);
        if (undoStack.size() > kMaxUndoSnapshots)
            undoStack.erase (undoStack.begin());
        undoCursor = static_cast<int> (undoStack.size()) - 1;
        pendingUndoCandidate.valid = false;
        undoQuietTicks = 0;
        lastUndoCommittedRevision = rev;
    }
}

bool MegaDelayProcessor::canUndo() const
{
    const uint64_t rev = stateRevision.load (std::memory_order_acquire);
    const juce::ScopedLock sl (historyLock);
    if (undoCursor > 0)
        return true;
    if (undoCursor == 0 && ! undoStack.empty())
    {
        if (rev == lastUndoCommittedRevision)
            return false;
        auto live = captureQuickStateSnapshot();
        return ! quickSnapshotsEqual (undoStack[0], live);
    }
    return false;
}

bool MegaDelayProcessor::canRedo() const
{
    const juce::ScopedLock sl (historyLock);
    return undoCursor >= 0 && (undoCursor + 1) < static_cast<int> (undoStack.size());
}

bool MegaDelayProcessor::performUndo()
{
    QuickStateSnapshot targetSnap;
    {
        const juce::ScopedLock sl (historyLock);
        if (undoStack.empty() || undoCursor < 0)
            return false;

        // If user edited a parameter and hit Undo before the debounce elapsed, save live state so Redo can return to it
        auto live = captureQuickStateSnapshot();
        if (! quickSnapshotsEqual (undoStack[static_cast<size_t> (undoCursor)], live))
        {
            if (undoCursor + 1 < static_cast<int> (undoStack.size()))
                undoStack.resize (static_cast<size_t> (undoCursor + 1));
            undoStack.push_back (std::move (live));
            if (undoStack.size() > kMaxUndoSnapshots)
                undoStack.erase (undoStack.begin());
            undoCursor = static_cast<int> (undoStack.size()) - 1;
        }

        if (undoCursor <= 0)
            return false;

        --undoCursor;
        targetSnap = undoStack[static_cast<size_t> (undoCursor)];
        pendingUndoCandidate.valid = false;
        undoQuietTicks = 0;
    }

    restoreQuickStateSnapshot (targetSnap);
    return true;
}


bool MegaDelayProcessor::performRedo()
{
    QuickStateSnapshot targetSnap;
    {
        const juce::ScopedLock sl (historyLock);
        if (undoCursor < 0 || (undoCursor + 1) >= static_cast<int> (undoStack.size()))
            return false;

        ++undoCursor;
        targetSnap = undoStack[static_cast<size_t> (undoCursor)];
        pendingUndoCandidate.valid = false;
        undoQuietTicks = 0;
    }

    restoreQuickStateSnapshot (targetSnap);
    return true;
}

//==============================================================================
// Tap Strip Copy / Paste / Swap / Move / Reset
//==============================================================================
namespace
{
constexpr std::array<const char*, 32> kAllTapParamSuffixes {{
    "subdiv", "freeTime", "freeRatio", "bypass", "loCut", "hiCut", "pan", "phase",
    "mute", "solo", "gain", "autoSleep", "serial", "reverse", "pitch", "fltMode",
    "res", "disp", "attack", "band", "msMode", "macroMin", "macroMax", "scaleDeg",
    "detune", "clkRate", "transRev", "modTarget", "modWave", "modRate", "modDepth",
    "vstMix"
}};
} // namespace

MegaDelayProcessor::TapStripClipboard MegaDelayProcessor::captureTapStripData (int tapIndex) const
{
    TapStripClipboard data;
    if (tapIndex < 0 || tapIndex >= kNumTaps)
        return data;

    data.valid = true;
    data.normParams.reserve (kAllTapParamSuffixes.size());
    for (const char* suf : kAllTapParamSuffixes)
    {
        if (auto* p = const_cast<juce::AudioProcessorValueTreeState&> (apvts).getParameter (tapParamId (tapIndex, suf)))
            data.normParams.emplace_back (suf, p->getValue());
    }
    data.customName = getTapCustomName (tapIndex);
    data.macroParamIndex = getTapMacroParamIndex (tapIndex);

    const auto& slot = taps[static_cast<size_t> (tapIndex)].getSlot();
    if (slot.hasInstance())
    {
        if (slot.getState (data.pluginDesc, data.pluginState))
            data.hasPlugin = true;
    }
    return data;
}

void MegaDelayProcessor::applyTapStripData (int tapIndex, const TapStripClipboard& data, bool includePlugin)
{
    if (! data.valid || tapIndex < 0 || tapIndex >= kNumTaps)
        return;

    const juce::ScopedValueSetter<bool> undoGuard (suppressUndoCapture, true);
    for (const auto& kv : data.normParams)
    {
        // Tap 0 can never be serial (no preceding tap).
        const float normVal = (tapIndex == 0 && kv.first == "serial") ? 0.0f : juce::jlimit (0.0f, 1.0f, kv.second);
        if (auto* p = apvts.getParameter (tapParamId (tapIndex, kv.first.toRawUTF8())))
            p->setValueNotifyingHost (normVal);
    }
    setTapCustomName (tapIndex, data.customName);

    if (includePlugin)
    {
        if (data.hasPlugin)
        {
            juce::String err;
            const juce::MemoryBlock* initState = data.pluginState.getSize() > 0 ? &data.pluginState : nullptr;
            taps[static_cast<size_t> (tapIndex)].getSlot().loadPlugin (
                data.pluginDesc, getFormatManager(), getPreparedSampleRate(), kMaxInternalChunk,
                &deletionPool, initState, &err);
        }
        else
        {
            clearPluginOnTap (tapIndex);
        }
    }
    setTapMacroParamIndex (tapIndex, data.macroParamIndex);
}

void MegaDelayProcessor::copyTapStrip (int tapIndex)
{
    if (tapIndex < 0 || tapIndex >= kNumTaps)
        return;
    auto captured = captureTapStripData (tapIndex);
    const juce::ScopedLock sl (tapClipboardLock);
    tapClipboard = std::move (captured);
}

bool MegaDelayProcessor::hasTapStripClipboard() const
{
    const juce::ScopedLock sl (tapClipboardLock);
    return tapClipboard.valid;
}

void MegaDelayProcessor::pasteTapStrip (int tapIndex, bool includePlugin)
{
    if (tapIndex < 0 || tapIndex >= kNumTaps)
        return;
    TapStripClipboard copy;
    {
        const juce::ScopedLock sl (tapClipboardLock);
        if (! tapClipboard.valid)
            return;
        copy = tapClipboard;
    }
    recordUndoCheckpointNow();
    applyTapStripData (tapIndex, copy, includePlugin);
    recordUndoCheckpointNow();
}

void MegaDelayProcessor::swapTapStrips (int indexA, int indexB)
{
    if (indexA < 0 || indexA >= kNumTaps || indexB < 0 || indexB >= kNumTaps || indexA == indexB)
        return;

    recordUndoCheckpointNow();
    const juce::ScopedValueSetter<bool> undoGuard (suppressUndoCapture, true);
    auto dataA = captureTapStripData (indexA);
    auto dataB = captureTapStripData (indexB);
    applyTapStripData (indexA, dataB, false);
    applyTapStripData (indexB, dataA, false);
    // Swap live HostedSlot handles directly without tearing down or re-instantiating plugins.
    taps[static_cast<size_t> (indexA)].getSlot().swapWith (taps[static_cast<size_t> (indexB)].getSlot());
    suppressUndoCapture = false;
    recordUndoCheckpointNow();
}

void MegaDelayProcessor::moveTapStrip (int fromIndex, int toIndex)
{
    const int active = getActiveTapCount();
    if (fromIndex < 0 || fromIndex >= active || toIndex < 0 || toIndex >= active || fromIndex == toIndex)
        return;

    recordUndoCheckpointNow();
    const juce::ScopedValueSetter<bool> undoGuard (suppressUndoCapture, true);
    auto moving = captureTapStripData (fromIndex);
    if (fromIndex < toIndex)
    {
        for (int i = fromIndex; i < toIndex; ++i)
        {
            applyTapStripData (i, captureTapStripData (i + 1), false);
            taps[static_cast<size_t> (i)].getSlot().swapWith (taps[static_cast<size_t> (i + 1)].getSlot());
        }
    }
    else
    {
        for (int i = fromIndex; i > toIndex; --i)
        {
            applyTapStripData (i, captureTapStripData (i - 1), false);
            taps[static_cast<size_t> (i)].getSlot().swapWith (taps[static_cast<size_t> (i - 1)].getSlot());
        }
    }
    applyTapStripData (toIndex, moving, false);
    suppressUndoCapture = false;
    recordUndoCheckpointNow();
}

void MegaDelayProcessor::resetTapStrip (int tapIndex)
{
    if (tapIndex < 0 || tapIndex >= kNumTaps)
        return;

    recordUndoCheckpointNow();
    const juce::ScopedValueSetter<bool> undoGuard (suppressUndoCapture, true);
    for (const char* suf : kAllTapParamSuffixes)
    {
        if (auto* p = apvts.getParameter (tapParamId (tapIndex, suf)))
            p->setValueNotifyingHost (p->getDefaultValue());
    }
    setTapCustomName (tapIndex, {});
    setTapMacroParamIndex (tapIndex, -1);
    suppressUndoCapture = false;
    recordUndoCheckpointNow();
}



