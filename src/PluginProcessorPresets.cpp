#include "PluginProcessor.h"
#include "ProcessorHelpers.h"
#if JUCE_WINDOWS
 #ifndef NOMINMAX
  #define NOMINMAX 1
 #endif
 #include <windows.h>
#else
 #include <unistd.h>
#endif
#if HAS_CLAP_JUCE_EXTENSIONS
 #include <clap/factory/preset-discovery.h>
#endif
#include <algorithm>
#include <cerrno>
#include <cmath>
#include <cstdlib>
#include <unordered_map>
#include <utility>
#include <vector>

namespace
{
constexpr int kNumFactoryPresets = 10;

bool isLockedCoreParamId (const juce::String& id) noexcept
{
    return id == "presetLockCore" || id == "timeMs" || id == "tempoSync"
        || id == "mix" || id == "killDry" || id == "numTaps";
}

bool isWindowsReservedStem (const juce::String& stem)
{
    const auto up = stem.trim().toUpperCase();
    if (up == "CON" || up == "PRN" || up == "AUX" || up == "NUL")
        return true;
    if (up.length() == 4 && (up.startsWith ("COM") || up.startsWith ("LPT")) && up[3] >= '1' && up[3] <= '9')
        return true;
    return false;
}

bool isSafeUnscannedPluginRestore (const juce::PluginDescription& desc,
                                   juce::AudioPluginFormatManager& fmtMgr)
{
    if (isMegaDelayPluginDescription (desc))
        return false;

    const auto fmt = desc.pluginFormatName.trim();
    const auto id = desc.fileOrIdentifier.trim();
    if (id.isEmpty())
        return false;

    if (fmt == "Dummy" || fmt == "Internal")
        return true;

    if (fmt == "AudioUnit")
        return id.startsWith ("AudioUnit:");

    if (fmt != "VST3" && fmt != "CLAP")
        return false;

    const juce::String reqExt = (fmt == "VST3") ? ".vst3" : ".clap";
    if (! id.endsWithIgnoreCase (reqExt))
        return false;

    // Reject path traversal segments in unscanned descriptors.
    if (id.contains ("/../") || id.contains ("\\..\\") || id.startsWith ("../") || id.startsWith ("..\\"))
        return false;

    const auto f = juce::File::createFileWithoutCheckingPath (id);
    if (! f.exists())
        return false; // Missing on disk -> let caller immediately mark slot MISSING without dlopen.

    const auto resolved = f.getLinkedTarget();
    if (isMegaDelayPluginIdentifier (resolved.getFullPathName())
        || isMegaDelayPluginIdentifier (resolved.getFileName()))
    {
        return false;
    }

    // Require unscanned on-disk binaries to live inside a standard search path for that format.
    for (int i = 0; i < fmtMgr.getNumFormats(); ++i)
    {
        if (auto* af = fmtMgr.getFormat (i))
        {
            if (af->getName() != fmt)
                continue;
            const auto searchPaths = af->getDefaultLocationsToSearch();
            for (int p = 0; p < searchPaths.getNumPaths(); ++p)
            {
                const auto dir = searchPaths[p];
                if (dir.exists() && (f.isAChildOf (dir) || resolved.isAChildOf (dir)))
                    return true;
            }
        }
    }
    return false;
}

bool parseFiniteNumber (const juce::String& text, double& outVal) noexcept
{
    const auto trimmed = text.trim();
    if (trimmed.isEmpty() || trimmed.startsWithIgnoreCase ("base64:"))
        return false;
    const auto utf8 = trimmed.toStdString();
    char* endPtr = nullptr;
    errno = 0;
    const double v = std::strtod (utf8.c_str(), &endPtr);
    if (endPtr == utf8.c_str() || *endPtr != '\0' || errno == ERANGE || ! std::isfinite (v))
        return false;
    outVal = v;
    return true;
}

bool decodeValidatedBase64 (const juce::String& b64,
                            juce::MemoryBlock& outBlock,
                            size_t maxBytes = 64u * 1024u * 1024u)
{
    outBlock.reset();
    const auto trimmed = b64.trim();
    const int dotPos = trimmed.indexOfChar ('.');
    if (dotPos <= 0 || dotPos > 10)
        return false;

    uint64_t declaredSize = 0;
    for (int i = 0; i < dotPos; ++i)
    {
        const auto ch = trimmed[i];
        if (ch < '0' || ch > '9')
            return false;
        declaredSize = declaredSize * 10u + static_cast<uint64_t> (ch - '0');
        if (declaredSize > static_cast<uint64_t> (maxBytes))
            return false;
    }
    if (declaredSize == 0u || declaredSize > static_cast<uint64_t> (maxBytes))
        return false;

    const uint64_t expectedChars = ((declaredSize * 8u) + 5u) / 6u;
    const uint64_t payloadLen = static_cast<uint64_t> (trimmed.length() - dotPos - 1);
    if (payloadLen < expectedChars || payloadLen > expectedChars + 4u)
        return false;

    for (int i = dotPos + 1; i < trimmed.length(); ++i)
    {
        const auto c = trimmed[i];
        const bool ok = (c == '.' || c == '+'
                         || (c >= 'A' && c <= 'Z')
                         || (c >= 'a' && c <= 'z')
                         || (c >= '0' && c <= '9'));
        if (! ok)
            return false;
    }

    try
    {
        if (! outBlock.fromBase64Encoding (trimmed) || outBlock.getSize() != static_cast<size_t> (declaredSize))
        {
            outBlock.reset();
            return false;
        }
        return true;
    }
    catch (...)
    {
        outBlock.reset();
        return false;
    }
}

void sanitizeAndReplaceApvtsParams (juce::AudioProcessorValueTreeState& apvts,
                                    const juce::XmlElement& paramsOrig,
                                    int stateVersion,
                                    bool preserveLockedCore)
{
    std::unordered_map<std::string, double> parsed;
    bool hasPerTapSerialInXml = false;
    bool legacySerial = false;

    for (auto* child : paramsOrig.getChildIterator())
    {
        if (child == nullptr || ! child->hasTagName ("PARAM"))
            continue;
        const auto id = child->getStringAttribute ("id").trim();
        if (id.isEmpty())
            continue;
        double val = 0.0;
        if (! parseFiniteNumber (child->getStringAttribute ("value"), val))
            continue;

        if (stateVersion <= 1)
        {
            if (id.endsWith ("serial") && id != "parallelSerial")
                hasPerTapSerialInXml = true;
            else if (id == "parallelSerial")
                legacySerial = (val > 0.5);
        }
        parsed[id.toStdString()] = val;
    }

    if (stateVersion <= 1 && ! hasPerTapSerialInXml)
    {
        for (int i = 0; i < kNumTaps; ++i)
            parsed[tapParamId (i, "serial").toStdString()] = (i > 0 && legacySerial) ? 1.0 : 0.0;
    }

    const auto& params = apvts.processor.getParameters();
    std::vector<std::pair<juce::String, float>> entries;
    entries.reserve (static_cast<size_t> (params.size()));
    for (auto* param : params)
    {
        auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (param);
        if (ranged == nullptr)
            continue;

        const auto id = ranged->getParameterID();
        const auto& range = ranged->getNormalisableRange();
        float finalPlain = ranged->convertFrom0to1 (ranged->getDefaultValue());

        if (preserveLockedCore && isLockedCoreParamId (id))
        {
            finalPlain = (id == "presetLockCore") ? 1.0f : ranged->convertFrom0to1 (ranged->getValue());
        }
        else
        {
            const auto it = parsed.find (id.toStdString());
            if (it != parsed.end())
            {
                const double clampedD = juce::jlimit (static_cast<double> (range.start),
                                                      static_cast<double> (range.end),
                                                      it->second);
                finalPlain = static_cast<float> (clampedD);
            }
        }

        if (! std::isfinite (finalPlain))
            finalPlain = ranged->convertFrom0to1 (ranged->getDefaultValue());
        finalPlain = juce::jlimit (range.start, range.end, finalPlain);
        if (dynamic_cast<juce::AudioParameterBool*> (ranged) != nullptr)
            finalPlain = (finalPlain > 0.5f) ? 1.0f : 0.0f;

        entries.emplace_back (id, finalPlain);
    }

    std::sort (entries.begin(), entries.end(),
               [] (const auto& a, const auto& b) { return a.first < b.first; });

    juce::ValueTree cleanTree (apvts.state.getType());
    for (const auto& entry : entries)
    {
        juce::ValueTree pTree ("PARAM");
        pTree.setProperty ("id", entry.first, nullptr);
        pTree.setProperty ("value", entry.second, nullptr);
        cleanTree.addChild (pTree, -1, nullptr);
    }

    apvts.replaceState (cleanTree);
}

const char* const kFactoryPresetNames[kNumFactoryPresets] =
{
    "Clean 8-Tap",
    "Tape Slap & Echo",
    "4-Head Drum",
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
            const float spread = (maxSpread <= 1.0e-4f)
                                     ? 0.0f
                                     : juce::jmax (juce::jmin (0.18f, maxSpread), maxSpread - 0.09f * static_cast<float> (t / 2));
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
    outDef.category = rp.getStringAttribute ("category", "Ancient").trim().substring (0, 40);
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
            if (mac.targets.size() >= 16)
                break;
            RigMacroTarget t;
            t.paramId = tElem->getStringAttribute ("param").trim();
            if (t.paramId.isEmpty())
                continue;
            t.minVal = juce::jlimit (-20000.0f, 20000.0f, readFiniteFloatAttr (*tElem, "min", 0.0f));
            t.maxVal = juce::jlimit (-20000.0f, 20000.0f, readFiniteFloatAttr (*tElem, "max", 1.0f));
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
template <typename Setter>
void emitFactoryPresetOverrides (int idx, Setter&& setParam)
{
    switch (idx)
    {
        case 0: // Clean 8-Tap (default rhythmic spread)
            break;

        case 1: // Tape Slap & Echo (3-head EP-3 tape machine)
            setParam ("numTaps", 3.0f);
            setParam ("timeMs", 380.0f);
            setParam ("feedback", 0.42f);
            setParam ("mix", 0.38f);
            setParam ("fbAllTaps", 0.0f);
            setParam ("preampModel", 1.0f); // EP-3
            setParam ("preampDrive", 0.45f);
            setParam ("dacModel", 1.0f);    // Tape
            setParam ("tap0subdiv", 5.0f);  // 1/8
            setParam ("tap1subdiv", 8.0f);  // 1/4
            setParam ("tap2subdiv", 10.0f); // 1/4.
            setParam ("tap0hiCut", 5200.0f);
            setParam ("tap1hiCut", 3800.0f);
            setParam ("tap2hiCut", 2600.0f);
            setParam ("tap0loCut", 95.0f);
            setParam ("tap1loCut", 120.0f);
            setParam ("tap2loCut", 150.0f);
            setParam ("tap0pan", -0.25f);
            setParam ("tap1pan",  0.0f);
            setParam ("tap2pan",  0.25f);
            break;

        case 2: // Echorec 4-Head (magnetic drum multi-head swell)
            setParam ("numTaps", 4.0f);
            setParam ("timeMs", 420.0f);
            setParam ("feedback", 0.62f);
            setParam ("mix", 0.44f);
            setParam ("fbAllTaps", 1.0f);
            setParam ("fbComp", 1.0f);
            setParam ("taper", -0.22f);
            setParam ("preampModel", 3.0f); // Tube
            setParam ("preampDrive", 0.35f);
            setParam ("dacModel", 1.0f);    // Tape
            setParam ("tap0subdiv", 2.0f);  // 1/16
            setParam ("tap1subdiv", 5.0f);  // 1/8
            setParam ("tap2subdiv", 7.0f);  // 1/8.
            setParam ("tap3subdiv", 8.0f);  // 1/4
            for (int t = 0; t < 4; ++t)
            {
                setParam (tapParamId (t, "loCut"), 115.0f);
                setParam (tapParamId (t, "hiCut"), 4400.0f - static_cast<float> (t) * 450.0f);
                setParam (tapParamId (t, "pan"), (t % 2 == 0 ? -0.32f : 0.32f));
            }
            break;

        case 3: // Golden Wash (non-periodic diffused ambient pad)
            setParam ("numTaps", 8.0f);
            setParam ("spacingMode", 1.0f); // Golden
            setParam ("timeMs", 720.0f);
            setParam ("feedback", 0.58f);
            setParam ("mix", 0.46f);
            setParam ("fbAllTaps", 1.0f);
            setParam ("fbComp", 1.0f);
            setParam ("taper", -0.35f);
            setParam ("duck", 0.25f);
            setParam ("preampModel", 4.0f); // Tape
            setParam ("preampDrive", 0.20f);
            for (int t = 0; t < 8; ++t)
            {
                setParam (tapParamId (t, "disp"), 0.55f);
                setParam (tapParamId (t, "attack"), 0.35f);
                setParam (tapParamId (t, "loCut"), 130.0f);
                setParam (tapParamId (t, "hiCut"), 6800.0f);
                const float spread = 0.25f + 0.09f * static_cast<float> (t);
                setParam (tapParamId (t, "pan"), (t % 2 == 0 ? -spread : spread));
            }
            break;

        case 4: // Bouncing Ball (accelerating stereo arc)
            setParam ("numTaps", 8.0f);
            setParam ("spacingMode", 2.0f); // Bounce
            setParam ("timeMs", 650.0f);
            setParam ("feedback", 0.18f);
            setParam ("mix", 0.48f);
            setParam ("taper", -0.45f);
            setParam ("dacModel", 2.0f);    // BBD
            for (int t = 0; t < 8; ++t)
            {
                const float norm = static_cast<float> (t) / 7.0f;
                setParam (tapParamId (t, "pan"), -0.78f + 1.56f * norm);
                setParam (tapParamId (t, "hiCut"), 7500.0f - 3500.0f * norm);
            }
            break;

        case 5: // 12-Bit Rack (Euclidean early digital studio delay)
            setParam ("numTaps", 6.0f);
            setParam ("spacingMode", 3.0f); // Euclid
            setParam ("timeMs", 460.0f);
            setParam ("feedback", 0.40f);
            setParam ("mix", 0.42f);
            setParam ("preampModel", 2.0f); // DMM
            setParam ("preampDrive", 0.25f);
            setParam ("dacModel", 3.0f);    // 12-Bit
            setParam ("duck", 0.35f);
            for (int t = 0; t < 6; ++t)
            {
                setParam (tapParamId (t, "loCut"), 90.0f);
                setParam (tapParamId (t, "hiCut"), 6400.0f);
                setParam (tapParamId (t, "pan"), (t % 2 == 0 ? -0.45f : 0.45f));
            }
            break;

        case 6: // Reverse Shimmer (octave & fifth reverse crystal bed)
            setParam ("numTaps", 6.0f);
            setParam ("timeMs", 840.0f);
            setParam ("feedback", 0.52f);
            setParam ("mix", 0.45f);
            setParam ("fbAllTaps", 1.0f);
            setParam ("fbComp", 1.0f);
            setParam ("taper", -0.20f);
            for (int t = 0; t < 6; ++t)
            {
                setParam (tapParamId (t, "reverse"), ((t % 2 == 1) || t >= 2) ? 1.0f : 0.0f);
                const int pitchChoice = (t % 3 == 0) ? 3 : ((t % 3 == 1) ? 5 : 6); // 0, +7, +12
                setParam (tapParamId (t, "pitch"), static_cast<float> (pitchChoice));
                setParam (tapParamId (t, "fltMode"), 1.0f); // 24LP
                setParam (tapParamId (t, "hiCut"), 5200.0f);
                setParam (tapParamId (t, "loCut"), 140.0f);
                setParam (tapParamId (t, "disp"), 0.45f);
                setParam (tapParamId (t, "attack"), 0.45f);
                setParam (tapParamId (t, "pan"), (t % 2 == 0 ? -0.55f : 0.55f));
            }
            break;

        case 7: // Ducked Lead (clean picking articulation + blooming phrase tails)
            setParam ("numTaps", 4.0f);
            setParam ("timeMs", 520.0f);
            setParam ("feedback", 0.46f);
            setParam ("mix", 0.44f);
            setParam ("fbAllTaps", 0.0f);
            setParam ("duck", 0.58f);
            setParam ("preampModel", 1.0f); // EP-3
            setParam ("preampDrive", 0.30f);
            setParam ("dacModel", 2.0f);    // BBD
            setParam ("tap0subdiv", 5.0f);  // 1/8
            setParam ("tap1subdiv", 7.0f);  // 1/8.
            setParam ("tap2subdiv", 8.0f);  // 1/4
            setParam ("tap3subdiv", 10.0f); // 1/4.
            for (int t = 0; t < 4; ++t)
            {
                setParam (tapParamId (t, "loCut"), 140.0f);
                setParam (tapParamId (t, "hiCut"), 3600.0f);
                setParam (tapParamId (t, "pan"), (t % 2 == 0 ? -0.38f : 0.38f));
            }
            break;

        case 8: // Resonant Cluster (dragged bandpass filter cluster)
            setParam ("numTaps", 8.0f);
            setParam ("timeMs", 340.0f);
            setParam ("drag", 0.72f);
            setParam ("feedback", 0.46f);
            setParam ("mix", 0.45f);
            setParam ("fbComp", 1.0f);
            setParam ("dacModel", 5.0f); // ADM
            for (int t = 0; t < 8; ++t)
            {
                setParam (tapParamId (t, "fltMode"), 2.0f); // 24BP
                setParam (tapParamId (t, "res"), 0.52f);
                setParam (tapParamId (t, "hiCut"), 480.0f + 330.0f * static_cast<float> (t));
                setParam (tapParamId (t, "pan"), (t % 2 == 0 ? -0.60f : 0.60f));
            }
            break;

        case 9: // 4-Slot FX Rack (zero-delay parallel plugin mixer)
            setParam ("numTaps", 4.0f);
            setParam ("delayOff", 1.0f);
            setParam ("feedback", 0.0f);
            setParam ("mix", 0.50f);
            setParam ("tap0pan", -0.60f);
            setParam ("tap1pan", -0.20f);
            setParam ("tap2pan",  0.20f);
            setParam ("tap3pan",  0.60f);
            break;
    }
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

void MegaDelayProcessor::resetModulatorRuntimeTracking() noexcept
{
    seqCurrentStep.store (0, std::memory_order_release);
    seqPrevStep = 0;
    seqDir = 1;
    seqClockPhase = 0.0;
    seqGlideAlpha = 1.0f;
    for (int r = 0; r < kNumRobots; ++r)
    {
        const auto idx = static_cast<size_t> (r);
        robotActiveParamId[idx].clear();
        robotLastWrittenNorm[idx] = -1.0f;
    }
    robotPhase = { 0.0, 0.37 };
}

void MegaDelayProcessor::requestModulatorRuntimeReset() noexcept
{
    if (auto* mm = juce::MessageManager::getInstanceWithoutCreating())
    {
        if (mm->isThisTheMessageThread())
        {
            modulatorResetPending.store (false, std::memory_order_release);
            resetModulatorRuntimeTracking();
            return;
        }
        seqCurrentStep.store (0, std::memory_order_release);
        modulatorResetPending.store (true, std::memory_order_release);
        return;
    }
    modulatorResetPending.store (false, std::memory_order_release);
    resetModulatorRuntimeTracking();
}

std::vector<std::pair<juce::String, float>> MegaDelayProcessor::buildFactoryPresetSnapshotValues (int idx) const
{
    std::vector<std::pair<juce::String, float>> values;
    std::unordered_map<std::string, size_t> indexById;
    const auto& params = getParameters();
    values.reserve (static_cast<size_t> (params.size()));
    indexById.reserve (static_cast<size_t> (params.size()));

    for (auto* p : params)
    {
        if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (p))
        {
            const auto id = ranged->getParameterID();
            if (! isMorphExcludedParamId (id))
            {
                indexById[id.toStdString()] = values.size();
                values.emplace_back (id, ranged->convertFrom0to1 (ranged->getDefaultValue()));
            }
        }
    }

    emitFactoryPresetOverrides (idx, [&] (const juce::String& id, float plainVal)
    {
        const auto it = indexById.find (id.toStdString());
        if (it == indexById.end())
            return;
        if (auto* ranged = const_cast<juce::AudioProcessorValueTreeState&> (apvts).getParameter (id))
        {
            const auto& r = ranged->getNormalisableRange();
            const float clamped = juce::jlimit (r.start, r.end, plainVal);
            values[it->second].second = (dynamic_cast<juce::AudioParameterBool*> (ranged) != nullptr)
                                            ? (clamped > 0.5f ? 1.0f : 0.0f)
                                            : clamped;
        }
    });

    return values;
}

void MegaDelayProcessor::applyFactoryPresetParamsOnly (int idx, bool preserveLockedCore)
{
    // Reset all APVTS parameters cleanly to factory defaults while preserving hosted VST3/AU instances
    // and skipping locked core params when Lock Core is enabled so audio never glitches mid-switch.
    for (auto* param : getParameters())
    {
        if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (param))
        {
            if (preserveLockedCore && isLockedCoreParamId (ranged->getParameterID()))
                continue;
            ranged->setValueNotifyingHost (ranged->getDefaultValue());
        }
    }

    emitFactoryPresetOverrides (idx, [&] (const juce::String& id, float plainVal)
    {
        if (preserveLockedCore && isLockedCoreParamId (id))
            return;
        setPresetAny (apvts, id, plainVal);
    });
}

void MegaDelayProcessor::setCurrentProgram (int index)
{
    recordUndoCheckpointNow();
    {
        const ScopedPollSuppress paramSyncGuard (suppressParamSync);
        const ScopedPollSuppress undoGuard (suppressUndoCapture);
        const ScopedPollSuppress rigGuard (suppressRigMacroPoll);
        const ScopedPollSuppress morphGuard (suppressMorphPoll);
        const ScopedPollSuppress metaGuard (suppressMetaPoll);

        const int idx = juce::jlimit (0, kNumFactoryPresets - 1, index);
        currentProgramIndex.store (idx, std::memory_order_release);
        clearActiveRig();

        const bool lockCore = isPresetLockCoreEnabled();

        {
            const juce::ScopedLock sl (userPresetLock);
            activeUserPresetFile = juce::File();
            activeUserPresetName.clear();
        }

        for (auto& idxAtom : tapMacroParamIndices)
            idxAtom.store (-1, std::memory_order_release);
        for (auto& idxAtom : globalSlotMacroParamIndices)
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
            lastAppliedAbMorph.store (0.0f, std::memory_order_relaxed);
            lastAppliedMetaScan.store (0.0f, std::memory_order_relaxed);
        }

        applyFactoryPresetParamsOnly (idx, lockCore);
        requestModulatorRuntimeReset();
        ensureActiveLazyBuffersOffThread();
        if (auto* mm = juce::MessageManager::getInstanceWithoutCreating())
            if (mm->isThisTheMessageThread())
                syncReportedLatencyOnMessageThread();

        if (rawGlobal.vstMacro != nullptr)
            lastAppliedVstMacro.store (rawGlobal.vstMacro->load (std::memory_order_relaxed), std::memory_order_relaxed);

        bumpStateRevision();
        bumpRigVersion();
        updateHostDisplay (ChangeDetails().withProgramChanged (true));
    }
    recordUndoCheckpointNow();
}

void MegaDelayProcessor::resetToInitPatch()
{
    recordUndoCheckpointNow();
    {
        const ScopedPollSuppress paramSyncGuard (suppressParamSync);
        const ScopedPollSuppress undoGuard (suppressUndoCapture);
        const ScopedPollSuppress rigGuard (suppressRigMacroPoll);
        const ScopedPollSuppress morphGuard (suppressMorphPoll);
        const ScopedPollSuppress metaGuard (suppressMetaPoll);

        currentProgramIndex.store (0, std::memory_order_release);
        clearActiveRig();

        {
            const juce::ScopedLock sl (userPresetLock);
            activeUserPresetFile = juce::File();
            activeUserPresetName.clear();
        }
        {
            const juce::ScopedLock sl (tapNamesLock);
            for (auto& n : customTapNames)
                n.clear();
        }
        for (auto& idxAtom : tapMacroParamIndices)
            idxAtom.store (-1, std::memory_order_release);
        for (auto& idxAtom : globalSlotMacroParamIndices)
            idxAtom.store (-1, std::memory_order_release);
        {
            const juce::ScopedLock sl (morphLock);
            morphSnapshots[0] = {};
            morphSnapshots[1] = {};
            for (auto& ms : metaSnapshots) ms = {};
            for (auto& ss : seqSnapshots) ss = {};
            for (auto& cid : robotCustomParamId) cid.clear();
            for (auto& flag : robotHasCustomTarget) flag.store (false, std::memory_order_release);
            lastAppliedAbMorph.store (0.0f, std::memory_order_relaxed);
            lastAppliedMetaScan.store (0.0f, std::memory_order_relaxed);
        }

        for (auto* param : getParameters())
            if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (param))
                ranged->setValueNotifyingHost (ranged->getDefaultValue());

        for (int i = 0; i < kNumTaps; ++i)
            taps[static_cast<size_t> (i)].getSlot().unload (&deletionPool);
        for (int g = 0; g < kNumGlobalSlots; ++g)
            globalSlots[static_cast<size_t> (g)].unload (&deletionPool);

        requestModulatorRuntimeReset();
        if (auto* mm = juce::MessageManager::getInstanceWithoutCreating())
            if (mm->isThisTheMessageThread())
                syncReportedLatencyOnMessageThread();
        if (rawGlobal.vstMacro != nullptr)
            lastAppliedVstMacro.store (rawGlobal.vstMacro->load (std::memory_order_relaxed), std::memory_order_relaxed);

        bumpStateRevision();
        bumpRigVersion();
        updateHostDisplay (ChangeDetails().withProgramChanged (true));
    }
    recordUndoCheckpointNow();
}

juce::String MegaDelayProcessor::getPedalRigName (int rigIndex) const
{
    if (rigIndex < 0 || rigIndex >= getNumPedalRigs())
        return {};
    return PedalRigs::getBuiltInRigRef (rigIndex).name;
}

juce::String MegaDelayProcessor::getPedalRigCategory (int rigIndex) const
{
    if (rigIndex < 0 || rigIndex >= getNumPedalRigs())
        return {};
    return PedalRigs::getBuiltInRigRef (rigIndex).category;
}

juce::String MegaDelayProcessor::getActiveRigCategory() const
{
    if (hasCustomRigProfile.load (std::memory_order_acquire))
    {
        const juce::ScopedLock sl (rigLock);
        if (hasCustomRigProfile.load (std::memory_order_relaxed))
            return activeRigProfile.category;
    }
    const int idx = activeRigIndex.load (std::memory_order_acquire);
    if (idx >= 0 && idx < getNumPedalRigs())
        return PedalRigs::getBuiltInRigRef (idx).category;
    return {};
}

RigDefinition MegaDelayProcessor::getPedalRigDefinition (int rigIndex) const
{
    return PedalRigs::getBuiltInRig (rigIndex);
}

RigDefinition MegaDelayProcessor::getActiveRigDefinition() const
{
    const juce::ScopedLock sl (rigLock);
    if (hasCustomRigProfile.load (std::memory_order_acquire))
        return activeRigProfile;
    const int idx = activeRigIndex.load (std::memory_order_acquire);
    if (idx >= 0 && idx < getNumPedalRigs())
        return PedalRigs::getBuiltInRig (idx);
    return PedalRigs::getBuiltInRig (0);
}

bool MegaDelayProcessor::hasActiveRig() const
{
    return activeRigIndex.load (std::memory_order_acquire) >= 0
        || hasCustomRigProfile.load (std::memory_order_acquire);
}

bool MegaDelayProcessor::isCustomRigProfileActive() const
{
    return hasCustomRigProfile.load (std::memory_order_acquire);
}

void MegaDelayProcessor::clearActiveRig()
{
    activeRigIndex.store (-1, std::memory_order_release);
    {
        const juce::ScopedLock sl (rigLock);
        hasCustomRigProfile.store (false, std::memory_order_release);
        activeRigProfile = {};
    }
    bumpRigVersion();
    bumpStateRevision();
}

void MegaDelayProcessor::setCustomRigProfile (const RigDefinition& profile)
{
    activeRigIndex.store (-1, std::memory_order_release);
    {
        const juce::ScopedLock sl (rigLock);
        activeRigProfile = profile;
        hasCustomRigProfile.store (true, std::memory_order_release);
        for (int m = 0; m < kNumRigMacros; ++m)
            if (auto* p = rawGlobal.rigMacros[static_cast<size_t> (m)])
                lastAppliedRigMacros[static_cast<size_t> (m)].store (p->load (std::memory_order_relaxed), std::memory_order_relaxed);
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

void MegaDelayProcessor::randomizeParameters (bool mutateOnly, uint32_t seed)
{
    recordUndoCheckpointNow();
    {
        const ScopedPollSuppress paramSyncGuard (suppressParamSync);
        const ScopedPollSuppress undoGuard (suppressUndoCapture);
        const ScopedPollSuppress rigGuard (suppressRigMacroPoll);
        const ScopedPollSuppress morphGuard (suppressMorphPoll);
        const ScopedPollSuppress metaGuard (suppressMetaPoll);

        uint32_t rng = seed != 0u
                           ? seed
                           : static_cast<uint32_t> (juce::Time::getHighResolutionTicks() ^ 0x9e3779b9u);
        if (rng == 0u)
            rng = 0x6d2b79f5u;

        auto nextU32 = [&rng]() noexcept -> uint32_t
        {
            rng ^= rng << 13;
            rng ^= rng >> 17;
            rng ^= rng << 5;
            return rng;
        };
        auto nextFloat = [&nextU32] (float lo, float hi) noexcept -> float
        {
            const float u = static_cast<float> (nextU32() & 0x00ffffffu) / static_cast<float> (0x01000000u);
            return lo + u * (hi - lo);
        };
        auto nextInt = [&nextU32] (int lo, int hi) noexcept -> int
        {
            if (hi <= lo)
                return lo;
            return lo + static_cast<int> (nextU32() % static_cast<uint32_t> (hi - lo + 1));
        };
        auto readFloat = [this] (const juce::String& id, float fallback) noexcept -> float
        {
            if (const auto* raw = apvts.getRawParameterValue (id))
                return raw->load (std::memory_order_relaxed);
            return fallback;
        };
        auto nudgeFloat = [&] (const juce::String& id, float maxDelta, float lo, float hi)
        {
            const float cur = readFloat (id, 0.5f * (lo + hi));
            const float nxt = juce::jlimit (lo, hi, cur + nextFloat (-maxDelta, maxDelta));
            setPresetFloat (apvts, id, nxt);
        };

        const bool lockCore = isPresetLockCoreEnabled();

        if (mutateOnly)
        {
            if (! lockCore)
            {
                const float curTime = readFloat ("timeMs", 420.0f);
                setPresetFloat (apvts, "timeMs", juce::jlimit (40.0f, 1800.0f, curTime * nextFloat (0.86f, 1.15f)));
                nudgeFloat ("mix", 0.08f, 0.16f, 0.72f);
            }

            nudgeFloat ("feedback", 0.12f, 0.08f, 0.76f);
            nudgeFloat ("taper", 0.18f, -0.65f, 0.45f);
            nudgeFloat ("drag", 0.14f, 0.0f, 0.65f);
            nudgeFloat ("preampDrive", 0.15f, 0.0f, 0.62f);
            nudgeFloat ("duck", 0.12f, 0.0f, 0.55f);
            nudgeFloat ("stereoWidth", 0.22f, 0.25f, 1.55f);
            nudgeFloat ("echoDensity", 0.16f, 0.0f, 0.65f);
            nudgeFloat ("tapeAge", 0.14f, 0.0f, 0.55f);
            nudgeFloat ("clockModDepth", 0.10f, 0.0f, 0.42f);

            if (hasActiveRig())
            {
                for (int m = 0; m < kNumRigMacros; ++m)
                    nudgeFloat ("rigMacro" + juce::String (m), 0.18f, 0.08f, 0.92f);
                applyRigMacros();
            }

            const int activeTaps = getActiveTapCount();
            for (int t = 0; t < activeTaps; ++t)
            {
                nudgeFloat (tapParamId (t, "pan"), 0.24f, -0.92f, 0.92f);
                nudgeFloat (tapParamId (t, "gain"), 0.16f, 0.35f, 1.05f);
                const float curHi = readFloat (tapParamId (t, "hiCut"), 10000.0f);
                setPresetFloat (apvts, tapParamId (t, "hiCut"),
                                juce::jlimit (1200.0f, 19000.0f, curHi * nextFloat (0.78f, 1.25f)));
                const float curLo = readFloat (tapParamId (t, "loCut"), 80.0f);
                setPresetFloat (apvts, tapParamId (t, "loCut"),
                                juce::jlimit (20.0f, 480.0f, curLo * nextFloat (0.75f, 1.30f)));
                nudgeFloat (tapParamId (t, "disp"), 0.15f, 0.0f, 0.60f);
                nudgeFloat (tapParamId (t, "attack"), 0.12f, 0.0f, 0.45f);
            }
        }
        else
        {
            // Full musically bounded random delay — preserves core params when Lock is enabled and keeps hosted plugins intact.
            {
                const juce::ScopedLock sl (userPresetLock);
                activeUserPresetFile = juce::File();
                activeUserPresetName.clear();
            }
            clearActiveRig();
            applyFactoryPresetParamsOnly (0, lockCore);

            if (! lockCore)
            {
                setPresetInt (apvts, "numTaps", nextInt (2, 8));
                setPresetFloat (apvts, "timeMs", nextFloat (110.0f, 980.0f));
                setPresetFloat (apvts, "mix", nextFloat (0.24f, 0.56f));
                setPresetBool (apvts, "killDry", false);
            }

            const float fb = nextFloat (0.18f, 0.66f);
            setPresetFloat (apvts, "feedback", fb);
            setPresetBool (apvts, "fbAllTaps", nextInt (0, 1) == 1);
            setPresetBool (apvts, "fbComp", fb > 0.48f);
            setPresetInt (apvts, "spacingMode", nextInt (0, 5));
            setPresetFloat (apvts, "taper", nextFloat (-0.48f, 0.25f));
            setPresetFloat (apvts, "drag", nextInt (0, 2) == 0 ? nextFloat (0.05f, 0.48f) : 0.0f);
            setPresetInt (apvts, "preampModel", nextInt (0, 4));
            setPresetFloat (apvts, "preampDrive", nextFloat (0.0f, 0.46f));
            setPresetInt (apvts, "dacModel", nextInt (0, 9));
            setPresetFloat (apvts, "duck", nextInt (0, 2) == 0 ? nextFloat (0.08f, 0.42f) : 0.0f);
            setPresetInt (apvts, "stereoMode", nextInt (0, 4));
            setPresetFloat (apvts, "stereoWidth", nextFloat (0.45f, 1.45f));
            setPresetFloat (apvts, "echoDensity", nextInt (0, 1) == 1 ? nextFloat (0.08f, 0.54f) : 0.0f);
            setPresetFloat (apvts, "tapeAge", nextFloat (0.0f, 0.42f));
            setPresetInt (apvts, "clockModWave", nextInt (0, 5));
            setPresetFloat (apvts, "clockModRate", nextFloat (0.25f, 3.8f));
            setPresetFloat (apvts, "clockModDepth", nextInt (0, 1) == 1 ? nextFloat (0.04f, 0.30f) : 0.0f);

            const int activeTaps = getActiveTapCount();
            const bool cascade = (nextInt (0, 3) == 0);
            for (int t = 0; t < activeTaps; ++t)
            {
                setPresetBool (apvts, tapParamId (t, "freeTime"), false);
                setPresetInt (apvts, tapParamId (t, "subdiv"), nextInt (2, 10));
                setPresetBool (apvts, tapParamId (t, "mute"), false);
                setPresetBool (apvts, tapParamId (t, "solo"), false);
                setPresetFloat (apvts, tapParamId (t, "gain"), nextFloat (0.45f, 0.98f));
                const float spread = nextFloat (0.18f, 0.85f);
                setPresetFloat (apvts, tapParamId (t, "pan"), (t % 2 == 0) ? -spread : spread);
                setPresetFloat (apvts, tapParamId (t, "hiCut"), nextFloat (1800.0f, 15500.0f));
                setPresetFloat (apvts, tapParamId (t, "loCut"), nextFloat (40.0f, 280.0f));
                setPresetBool (apvts, tapParamId (t, "reverse"), (t > 0) && (nextInt (0, 5) == 0));
                const int pRoll = nextInt (0, 9);
                const int pitchChoice = (pRoll == 0) ? 5 : ((pRoll == 1) ? 6 : ((pRoll == 2) ? 0 : 3));
                setPresetInt (apvts, tapParamId (t, "pitch"), pitchChoice);
                setPresetFloat (apvts, tapParamId (t, "disp"), nextInt (0, 1) == 1 ? nextFloat (0.05f, 0.48f) : 0.0f);
                setPresetFloat (apvts, tapParamId (t, "attack"), nextInt (0, 2) == 0 ? nextFloat (0.05f, 0.34f) : 0.0f);
                setPresetFloat (apvts, tapParamId (t, "serial"), (t > 0 && cascade && (t % 2 == 1)) ? 1.0f : 0.0f);
            }
        }

        bumpStateRevision();
    }

    ensureActiveLazyBuffersOffThread();
    if (auto* mm = juce::MessageManager::getInstanceWithoutCreating())
        if (mm->isThisTheMessageThread())
            syncReportedLatencyOnMessageThread();
    recordUndoCheckpointNow();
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
        const bool isCrissCrossRig = hasActiveRig() && getActiveRigDefinition().name == "Cross-BBD Chaos";
        setPresetInt (apvts, "stereoMode", isCrissCrossRig ? 2 : 1); // CrissX for Cross-BBD Chaos, PingPong otherwise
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
        if (hasCustomRigProfile.load (std::memory_order_acquire))
        {
            macroCopy = activeRigProfile.macros[static_cast<size_t> (macroIndex)];
        }
        else
        {
            const int idx = activeRigIndex.load (std::memory_order_acquire);
            if (idx < 0 || idx >= getNumPedalRigs())
                return;
            macroCopy = PedalRigs::getBuiltInRigRef (idx).macros[static_cast<size_t> (macroIndex)];
        }
    }

    const float u = std::isfinite (normVal) ? juce::jlimit (0.0f, 1.0f, normVal) : 0.0f;
    const int activeTaps = getActiveTapCount();

    for (const auto& tgt : macroCopy.targets)
    {
        if (! std::isfinite (tgt.minVal) || ! std::isfinite (tgt.maxVal) || ! std::isfinite (tgt.curveExp))
            continue;
        const float expVal = juce::jlimit (0.1f, 8.0f, tgt.curveExp);
        const float shaped = (u <= 0.0f) ? 0.0f : ((u >= 1.0f) ? 1.0f : std::pow (u, expVal));
        const double plainD = static_cast<double> (tgt.minVal)
                            + (static_cast<double> (tgt.maxVal) - static_cast<double> (tgt.minVal)) * static_cast<double> (shaped);
        if (! std::isfinite (plainD))
            continue;
        const float plain = static_cast<float> (juce::jlimit (-20000.0, 20000.0, plainD));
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
        lastAppliedRigMacros[static_cast<size_t> (m)].store (val, std::memory_order_relaxed);
    }
}

void MegaDelayProcessor::pollRigMacroAutomation()
{
    if (suppressRigMacroPoll.load (std::memory_order_acquire) > 0 || ! hasActiveRig())
        return;

    for (int m = 0; m < kNumRigMacros; ++m)
    {
        auto* raw = rawGlobal.rigMacros[static_cast<size_t> (m)];
        auto* modP = rawGlobal.modRigMacros[static_cast<size_t> (m)];
        if (raw == nullptr && modP == nullptr)
            continue;
        const float cur = (modP != nullptr) ? modP->getEffectivePlain() : raw->load (std::memory_order_relaxed);
        if (std::abs (cur - lastAppliedRigMacros[static_cast<size_t> (m)].load (std::memory_order_relaxed)) > 0.0005f)
        {
            lastAppliedRigMacros[static_cast<size_t> (m)].store (cur, std::memory_order_relaxed);
            applySingleRigMacro (m, cur);
        }
    }
}

void MegaDelayProcessor::loadPedalRig (int rigIndex)
{
    recordUndoCheckpointNow();
    {
        const ScopedPollSuppress paramSyncGuard (suppressParamSync);
        const ScopedPollSuppress undoGuard (suppressUndoCapture);
        const ScopedPollSuppress rigGuard (suppressRigMacroPoll);
        const ScopedPollSuppress morphGuard (suppressMorphPoll);
        const ScopedPollSuppress metaGuard (suppressMetaPoll);

        const int count = getNumPedalRigs();
        const int idx = juce::jlimit (0, juce::jmax (0, count - 1), rigIndex);
        const auto& def = PedalRigs::getBuiltInRigRef (idx);
        const bool lockCore = isPresetLockCoreEnabled();

        {
            const juce::ScopedLock sl (userPresetLock);
            activeUserPresetFile = juce::File();
            activeUserPresetName.clear();
        }

        for (auto& idxAtom : tapMacroParamIndices)
            idxAtom.store (-1, std::memory_order_release);
        for (auto& idxAtom : globalSlotMacroParamIndices)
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
            lastAppliedAbMorph.store (0.0f, std::memory_order_relaxed);
            lastAppliedMetaScan.store (0.0f, std::memory_order_relaxed);
        }

        // Reset all APVTS parameters cleanly while preserving hosted plugins and locked core params.
        for (auto* param : getParameters())
        {
            if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (param))
            {
                if (lockCore && isLockedCoreParamId (ranged->getParameterID()))
                    continue;
                if (std::abs (ranged->getValue() - ranged->getDefaultValue()) > 1.0e-6f)
                    ranged->setValueNotifyingHost (ranged->getDefaultValue());
            }
        }

        if (! lockCore)
        {
            setPresetInt   (apvts, "numTaps", def.numTaps);
            setPresetFloat (apvts, "timeMs", def.defaultTimeMs);
            setPresetFloat (apvts, "mix", def.defaultMix);
        }
        setPresetFloat (apvts, "feedback", def.defaultFeedback);

        for (const auto& pInit : def.params)
        {
            if (lockCore && isLockedCoreParamId (pInit.paramId))
                continue;
            applyRigParamWildcard (apvts, pInit.paramId, pInit.value, kMaxTaps, false);
        }

        activeRigIndex.store (idx, std::memory_order_release);
        {
            const juce::ScopedLock sl (rigLock);
            hasCustomRigProfile.store (false, std::memory_order_release);
            activeRigProfile = def;
        }

        for (int m = 0; m < kNumRigMacros; ++m)
        {
            const float defNorm = def.macros[static_cast<size_t> (m)].defaultNorm;
            setPresetFloat (apvts, "rigMacro" + juce::String (m), defNorm);
            lastAppliedRigMacros[static_cast<size_t> (m)].store (defNorm, std::memory_order_relaxed);
        }

        applyRigMacros();
        requestModulatorRuntimeReset();
        ensureActiveLazyBuffersOffThread();
        if (auto* mm = juce::MessageManager::getInstanceWithoutCreating())
            if (mm->isThisTheMessageThread())
                syncReportedLatencyOnMessageThread();
        if (rawGlobal.vstMacro != nullptr)
            lastAppliedVstMacro.store (rawGlobal.vstMacro->load (std::memory_order_relaxed), std::memory_order_relaxed);

        bumpRigVersion();
        bumpStateRevision();
        updateHostDisplay (ChangeDetails().withProgramChanged (true));
    }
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
        if (hasCustomRigProfile.load (std::memory_order_acquire))
            writeRigProfileXml (*root, activeRigProfile, true);
        else if (savedRigIdx >= 0 && savedRigIdx < getNumPedalRigs())
            writeRigProfileXml (*root, PedalRigs::getBuiltInRigRef (savedRigIdx), false);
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
        for (int g = 0; g < kNumGlobalSlots; ++g)
        {
            const int pIdx = getGlobalSlotMacroParamIndex (g);
            if (pIdx >= 0)
            {
                auto* ge = macrosElem->createNewChildElement ("GlobalSlot");
                ge->setAttribute ("index", g);
                ge->setAttribute ("paramIndex", pIdx);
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
    bool usePendingRestores = false;
    std::array<PendingTapRestore, kNumTaps> stagedTaps;
    std::array<PendingTapRestore, kNumGlobalSlots> stagedGlobals;
    {
        const juce::ScopedLock sl (pendingRestoreLock);
        if (pendingAsyncRestoreGen != 0u
            && pendingAsyncRestoreGen == tapRestoreGen.load (std::memory_order_acquire))
        {
            usePendingRestores = true;
            stagedTaps = pendingAsyncTapRestores;
            stagedGlobals = pendingAsyncGlobalRestores;
        }
    }

    for (int i = 0; i < kNumTaps; ++i)
    {
        juce::PluginDescription desc;
        juce::MemoryBlock chunk;
        bool hasState = false;
        if (usePendingRestores)
        {
            const auto& st = stagedTaps[static_cast<size_t> (i)];
            if (st.hasPlugin)
            {
                desc = st.desc;
                chunk = st.stateChunk;
                hasState = true;
            }
        }
        else
        {
            hasState = taps[static_cast<size_t> (i)].getSlot().getState (desc, chunk);
        }

        if (hasState)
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
    for (int g = 0; g < kNumGlobalSlots; ++g)
    {
        juce::PluginDescription desc;
        juce::MemoryBlock chunk;
        bool hasState = false;
        if (usePendingRestores)
        {
            const auto& st = stagedGlobals[static_cast<size_t> (g)];
            if (st.hasPlugin)
            {
                desc = st.desc;
                chunk = st.stateChunk;
                hasState = true;
            }
        }
        else
        {
            hasState = globalSlots[static_cast<size_t> (g)].getState (desc, chunk);
        }

        if (hasState)
        {
            auto* gElem = pluginsElem->createNewChildElement ("GlobalSlot");
            gElem->setAttribute ("index", g);

            if (auto descXml = desc.createXml())
                gElem->addChildElement (descXml.release());

            if (chunk.getSize() > 0)
            {
                auto* stateElem = gElem->createNewChildElement ("PluginState");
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

void MegaDelayProcessor::applyTapRestores (std::array<PendingTapRestore, kNumTaps> restores,
                                           std::array<PendingTapRestore, kNumGlobalSlots> globalRestores,
                                           uint64_t expectedGen)
{
    const double sr = getPreparedSampleRate();

    // Safe-Load Crash Guard (PID-tagged + InterProcessLock so concurrent instances never poison each other):
    const auto myPid = juce::String (juce::Time::getCurrentTime().toMilliseconds()) + ":" + juce::String::toHexString (reinterpret_cast<uintptr_t> (this));
    const auto pedalFile = getLoadCrashPedalFile();
    if (pedalFile.existsAsFile())
    {
        juce::InterProcessLock ipLock ("MegaDelayLoadCrashPedalLock");
        if (ipLock.enter (200))
        {
            if (pedalFile.existsAsFile())
            {
                const auto rawPedal = pedalFile.loadFileAsString().trim();
                const int barPos = rawPedal.indexOfChar ('|');
                const auto pedalPid = (barPos > 0) ? rawPedal.substring (0, barPos) : juce::String();
                const auto crashedId = (barPos > 0) ? rawPedal.substring (barPos + 1).trim() : rawPedal;
                const auto curPid = juce::String (
                   #if JUCE_WINDOWS
                    static_cast<int64_t> (GetCurrentProcessId())
                   #else
                    static_cast<int64_t> (getpid())
                   #endif
                );
                // Treat pedal as a real crash only if written by a prior process (different PID) or untagged legacy pedal.
                if (crashedId.isNotEmpty() && (pedalPid.isEmpty() || pedalPid != curPid))
                {
                    {
                        const juce::ScopedLock sl (userPresetLock);
                        if (! sessionCrashSkippedPlugins.contains (crashedId))
                            sessionCrashSkippedPlugins.add (crashedId);
                    }
                    pedalFile.deleteFile();
                }
            }
            ipLock.exit();
        }
    }

    const bool isMsgThread = []
    {
        auto* mm = juce::MessageManager::getInstanceWithoutCreating();
        return mm != nullptr && mm->isThisTheMessageThread();
    }();
    const bool shiftSafeLoad = safeLoadForceForTest.load (std::memory_order_acquire)
                               || (isMsgThread && juce::ModifierKeys::getCurrentModifiersRealtime().isShiftDown());
    bool triggeredThisRestore = false;

    const auto knownTypes = getKnownPlugins().getTypes();
    auto resolveTrustedDescriptor = [&] (const juce::PluginDescription& candidate, juce::PluginDescription& outDesc) -> bool
    {
        const auto candId = candidate.createIdentifierString();
        for (const auto& k : knownTypes)
        {
            if (isMegaDelayPluginDescription (k))
                continue;
            if (candId.isNotEmpty() && k.createIdentifierString() == candId)
            {
                outDesc = k;
                return true;
            }
            if (k.pluginFormatName == candidate.pluginFormatName
                && k.uniqueId == candidate.uniqueId
                && k.name == candidate.name
                && k.fileOrIdentifier == candidate.fileOrIdentifier)
            {
                outDesc = k;
                return true;
            }
        }
        // Cross-machine / relocated folder fallback: match by format + uniqueId + identity (ignoring path differences).
        for (const auto& k : knownTypes)
        {
            if (isMegaDelayPluginDescription (k))
                continue;
            if (k.pluginFormatName == candidate.pluginFormatName
                && candidate.uniqueId != 0
                && k.uniqueId == candidate.uniqueId
                && ((candidate.descriptiveName.isNotEmpty() && k.descriptiveName == candidate.descriptiveName)
                    || (candidate.name.isNotEmpty() && k.name == candidate.name
                        && candidate.manufacturerName.isNotEmpty() && k.manufacturerName == candidate.manufacturerName)))
            {
                outDesc = k;
                return true;
            }
        }
        if (isSafeUnscannedPluginRestore (candidate, getFormatManager()))
        {
            outDesc = candidate;
            return true;
        }
        return false;
    };

    const auto curPidStr = juce::String (
       #if JUCE_WINDOWS
        static_cast<int64_t> (GetCurrentProcessId())
       #else
        static_cast<int64_t> (getpid())
       #endif
    );
    (void) myPid;

    auto restoreOneSlot = [&] (HostedSlot& slot, PendingTapRestore& item)
    {
        if (item.hasPlugin && ! isMegaDelayPluginDescription (item.desc))
        {
            const juce::MemoryBlock* statePtr = item.stateChunk.getSize() > 0 ? &item.stateChunk : nullptr;
            const juce::String key = item.desc.fileOrIdentifier.isNotEmpty()
                                         ? item.desc.fileOrIdentifier
                                         : (item.desc.pluginFormatName + ":" + item.desc.name);

            bool crashSkipped = false;
            {
                const juce::ScopedLock sl (userPresetLock);
                crashSkipped = sessionCrashSkippedPlugins.contains (key);
            }

            if (shiftSafeLoad || crashSkipped)
            {
                triggeredThisRestore = true;
                slot.setMissingPlugin (item.desc, statePtr, &deletionPool);
                return;
            }

            juce::PluginDescription trustedDesc;
            if (! resolveTrustedDescriptor (item.desc, trustedDesc))
            {
                slot.setMissingPlugin (item.desc, statePtr, &deletionPool);
                return;
            }

            if (pedalFile != juce::File())
            {
                juce::InterProcessLock ipLock ("MegaDelayLoadCrashPedalLock");
                if (ipLock.enter (200))
                {
                    pedalFile.getParentDirectory().createDirectory();
                    pedalFile.replaceWithText (curPidStr + "|" + key);
                    ipLock.exit();
                }
            }
            const bool loadedOk = slot.loadPlugin (trustedDesc, getFormatManager(), sr, kMaxInternalChunk, &deletionPool, statePtr, nullptr);
            if (pedalFile != juce::File())
            {
                juce::InterProcessLock ipLock ("MegaDelayLoadCrashPedalLock");
                if (ipLock.enter (200))
                {
                    pedalFile.deleteFile();
                    ipLock.exit();
                }
            }

            if (! loadedOk)
                slot.setMissingPlugin (item.desc, statePtr, &deletionPool);
        }
        else
        {
            slot.unload (&deletionPool);
        }
    };

    for (int i = 0; i < kNumTaps; ++i)
        restoreOneSlot (taps[static_cast<size_t> (i)].getSlot(), restores[static_cast<size_t> (i)]);

    for (int g = 0; g < kNumGlobalSlots; ++g)
        restoreOneSlot (globalSlots[static_cast<size_t> (g)], globalRestores[static_cast<size_t> (g)]);

    {
        const juce::ScopedLock sl (pendingRestoreLock);
        if (expectedGen == 0u || pendingAsyncRestoreGen == expectedGen)
        {
            pendingAsyncRestoreGen = 0u;
            for (auto& r : pendingAsyncTapRestores) r = {};
            for (auto& g : pendingAsyncGlobalRestores) g = {};
        }
    }

    if (triggeredThisRestore)
        safeLoadTriggered.store (true, std::memory_order_release);
}

bool MegaDelayProcessor::loadStateFromXml (const juce::XmlElement& root, bool preserveLockedCore)
{
    auto dispatchTapRestores = [this] (std::array<PendingTapRestore, kNumTaps> restores,
                                       std::array<PendingTapRestore, kNumGlobalSlots> globalRestores)
    {
        const uint64_t gen = tapRestoreGen.fetch_add (1u, std::memory_order_acq_rel) + 1u;
        if (auto* mm = juce::MessageManager::getInstanceWithoutCreating())
        {
            if (mm->isThisTheMessageThread())
            {
                applyTapRestores (std::move (restores), std::move (globalRestores), gen);
                syncReportedLatencyOnMessageThread();
                return;
            }
            {
                const juce::ScopedLock sl (pendingRestoreLock);
                pendingAsyncRestoreGen = gen;
                pendingAsyncTapRestores = restores;
                pendingAsyncGlobalRestores = globalRestores;
            }
            latencySyncNeeded.store (true, std::memory_order_release);
            mm->callAsync ([this, gate = asyncLifeGate, gen, r = std::move (restores), gr = std::move (globalRestores)]() mutable
            {
                const juce::ScopedLock sl (gate->lock);
                if (! gate->alive.load (std::memory_order_acquire))
                    return;
                if (tapRestoreGen.load (std::memory_order_acquire) != gen)
                    return;
                applyTapRestores (std::move (r), std::move (gr), gen);
                syncReportedLatencyOnMessageThread();
            });
        }
        else
        {
            applyTapRestores (std::move (restores), std::move (globalRestores), gen);
            syncReportedLatencyOnMessageThread();
        }
    };

    auto parseValidatedSnapshotElem = [this] (const juce::XmlElement& sElem, MorphSnapshot& outSnap)
    {
        outSnap = {};
        std::unordered_map<std::string, size_t> seen;
        for (auto* pElem : sElem.getChildWithTagNameIterator ("P"))
        {
            const auto id = pElem->getStringAttribute ("id").trim();
            if (id.isEmpty() || isMorphExcludedParamId (id))
                continue;
            auto* ranged = apvts.getParameter (id);
            if (ranged == nullptr)
                continue;
            double dv = 0.0;
            if (! parseFiniteNumber (pElem->getStringAttribute ("val"), dv))
                continue;
            const auto& r = ranged->getNormalisableRange();
            const float clamped = static_cast<float> (juce::jlimit (static_cast<double> (r.start),
                                                                    static_cast<double> (r.end),
                                                                    dv));
            const auto key = id.toStdString();
            const auto it = seen.find (key);
            if (it != seen.end())
            {
                outSnap.values[it->second].second = clamped;
            }
            else if (outSnap.values.size() < 1024)
            {
                seen[key] = outSnap.values.size();
                outSnap.values.emplace_back (id, clamped);
            }
        }
        outSnap.valid = ! outSnap.values.empty();
    };

    if (root.hasTagName (apvts.state.getType()))
    {
        const ScopedPollSuppress paramSyncGuard (suppressParamSync);
        const ScopedPollSuppress rigGuard (suppressRigMacroPoll);
        const ScopedPollSuppress morphGuard (suppressMorphPoll);
        const ScopedPollSuppress metaGuard (suppressMetaPoll);

        // Clear snapshots before replacing APVTS state so AutomationPoller never blends stale snapshots.
        {
            const juce::ScopedLock sl (morphLock);
            morphSnapshots[0] = {};
            morphSnapshots[1] = {};
            for (auto& ms : metaSnapshots) ms = {};
            for (auto& ss : seqSnapshots) ss = {};
            for (auto& cid : robotCustomParamId) cid.clear();
            for (auto& flag : robotHasCustomTarget) flag.store (false, std::memory_order_release);
        }

        sanitizeAndReplaceApvtsParams (apvts, root, 1, preserveLockedCore);

        currentProgramIndex.store (0, std::memory_order_release);
        activeRigIndex.store (-1, std::memory_order_release);
        {
            const juce::ScopedLock sl (rigLock);
            hasCustomRigProfile.store (false, std::memory_order_release);
            activeRigProfile = {};
        }
        {
            const juce::ScopedLock sl (userPresetLock);
            activeUserPresetFile = juce::File();
            activeUserPresetName.clear();
        }
        {
            const juce::ScopedLock sl (tapNamesLock);
            for (auto& n : customTapNames)
                n.clear();
        }
        for (auto& idxAtom : tapMacroParamIndices)
            idxAtom.store (-1, std::memory_order_release);
        for (auto& idxAtom : globalSlotMacroParamIndices)
            idxAtom.store (-1, std::memory_order_release);
        {
            const juce::ScopedLock sl (midiMapLock);
            midiMappings.clear();
        }
        syncMomentaryMidiCcAtomics();
        {
            const juce::ScopedLock sl (tapoLock);
            for (auto& bk : tapoBanks) bk = {};
        }

        requestModulatorRuntimeReset();
        lastAppliedVstMacro.store (rawGlobal.vstMacro != nullptr ? rawGlobal.vstMacro->load (std::memory_order_relaxed) : 0.0f, std::memory_order_relaxed);
        lastAppliedAbMorph.store (rawGlobal.abMorph != nullptr ? rawGlobal.abMorph->load (std::memory_order_relaxed) : 0.0f, std::memory_order_relaxed);
        lastAppliedMetaScan.store (rawGlobal.metaScan != nullptr ? rawGlobal.metaScan->load (std::memory_order_relaxed) : 0.0f, std::memory_order_relaxed);
        for (int m = 0; m < kNumRigMacros; ++m)
        {
            lastAppliedRigMacros[static_cast<size_t> (m)].store (
                rawGlobal.rigMacros[static_cast<size_t> (m)] != nullptr
                    ? rawGlobal.rigMacros[static_cast<size_t> (m)]->load (std::memory_order_relaxed)
                    : 0.5f,
                std::memory_order_relaxed);
        }

        std::array<PendingTapRestore, kNumTaps> emptyRestores;
        std::array<PendingTapRestore, kNumGlobalSlots> emptyGlobalRestores;
        dispatchTapRestores (std::move (emptyRestores), std::move (emptyGlobalRestores));
        ensureActiveLazyBuffersOffThread();

        bumpStateRevision();
        bumpRigVersion();
        return true;
    }

    if (! root.hasTagName ("MegaDelayState"))
        return false;

    const ScopedPollSuppress paramSyncGuard (suppressParamSync);
    const ScopedPollSuppress rigGuard (suppressRigMacroPoll);
    const ScopedPollSuppress morphGuard (suppressMorphPoll);
    const ScopedPollSuppress metaGuard (suppressMetaPoll);

    const int stateVersion = root.getIntAttribute ("version", 1);

    // Clear morph/meta/seq snapshots before replacing APVTS state.
    {
        const juce::ScopedLock sl (morphLock);
        morphSnapshots[0] = {};
        morphSnapshots[1] = {};
        for (auto& ms : metaSnapshots) ms = {};
        for (auto& ss : seqSnapshots) ss = {};
        for (auto& cid : robotCustomParamId) cid.clear();
        for (auto& flag : robotHasCustomTarget) flag.store (false, std::memory_order_release);
    }

    if (const auto* paramsOrig = root.getChildByName (apvts.state.getType()))
        sanitizeAndReplaceApvtsParams (apvts, *paramsOrig, stateVersion, preserveLockedCore);

    int restoredRigIdx = -1;
    currentProgramIndex.store (0, std::memory_order_release);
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
        hasCustomRigProfile.store (false, std::memory_order_release);
        activeRigProfile = {};
        if (const auto* rpElem = root.getChildByName ("RigProfile"))
        {
            RigDefinition parsed;
            if (readRigProfileXml (*rpElem, parsed))
            {
                activeRigProfile = std::move (parsed);
                const int explicitCustom = rpElem->getIntAttribute ("isCustom", -1);
                if (explicitCustom > 0)
                {
                    restoredRigIdx = -1;
                    activeRigIndex.store (-1, std::memory_order_release);
                    hasCustomRigProfile.store (true, std::memory_order_release);
                }
                else
                {
                    // Resolve by name so v1 / pre-v2.0 rigs re-link cleanly to the curated 64-rig table.
                    int matchedIdx = -1;
                    const int totalRigs = getNumPedalRigs();
                    if (restoredRigIdx >= 0 && restoredRigIdx < totalRigs
                        && PedalRigs::getBuiltInRigRef (restoredRigIdx).name == activeRigProfile.name)
                    {
                        matchedIdx = restoredRigIdx;
                    }
                    else
                    {
                        for (int r = 0; r < totalRigs; ++r)
                        {
                            if (PedalRigs::getBuiltInRigRef (r).name == activeRigProfile.name)
                            {
                                matchedIdx = r;
                                break;
                            }
                        }
                    }
                    if (matchedIdx >= 0)
                    {
                        restoredRigIdx = matchedIdx;
                        activeRigIndex.store (matchedIdx, std::memory_order_release);
                        hasCustomRigProfile.store (false, std::memory_order_release);
                    }
                    else
                    {
                        // Retired pre-v2.0 rig or unmatched profile: preserve exact saved profile as a custom rig.
                        restoredRigIdx = -1;
                        activeRigIndex.store (-1, std::memory_order_release);
                        hasCustomRigProfile.store (true, std::memory_order_release);
                    }
                }
            }
        }
        else if (restoredRigIdx >= 0 && restoredRigIdx < getNumPedalRigs())
        {
            activeRigProfile = PedalRigs::getBuiltInRig (restoredRigIdx);
        }
    }
    for (int m = 0; m < kNumRigMacros; ++m)
    {
        lastAppliedRigMacros[static_cast<size_t> (m)].store (
            rawGlobal.rigMacros[static_cast<size_t> (m)] != nullptr
                ? rawGlobal.rigMacros[static_cast<size_t> (m)]->load (std::memory_order_relaxed)
                : 0.5f,
            std::memory_order_relaxed);
    }
    lastAppliedVstMacro.store (rawGlobal.vstMacro != nullptr ? rawGlobal.vstMacro->load (std::memory_order_relaxed) : 0.0f, std::memory_order_relaxed);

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
    for (auto& idxAtom : globalSlotMacroParamIndices)
        idxAtom.store (-1, std::memory_order_release);

    {
        const juce::ScopedLock sl (morphLock);
        lastAppliedAbMorph.store (rawGlobal.abMorph != nullptr ? rawGlobal.abMorph->load (std::memory_order_relaxed) : 0.0f, std::memory_order_relaxed);

        if (const auto* morphElem = root.getChildByName ("MorphSnapshots"))
        {
            for (int s = 0; s < 2; ++s)
            {
                if (const auto* sElem = morphElem->getChildByName (s == 0 ? "SnapA" : "SnapB"))
                    parseValidatedSnapshotElem (*sElem, morphSnapshots[static_cast<size_t> (s)]);
            }
        }

        lastAppliedMetaScan.store (rawGlobal.metaScan != nullptr ? rawGlobal.metaScan->load (std::memory_order_relaxed) : 0.0f, std::memory_order_relaxed);
        if (const auto* metaSnapsElem = root.getChildByName ("MetaSnapshots"))
        {
            for (int s = 0; s < kNumMetaSlots; ++s)
            {
                if (const auto* sElem = metaSnapsElem->getChildByName ("Slot" + juce::String (s)))
                    parseValidatedSnapshotElem (*sElem, metaSnapshots[static_cast<size_t> (s)]);
            }
        }

        if (const auto* seqSnapsElem = root.getChildByName ("SeqSnapshots"))
        {
            for (int s = 0; s < kNumSeqSlots; ++s)
            {
                if (const auto* sElem = seqSnapsElem->getChildByName ("Slot" + juce::String (s)))
                    parseValidatedSnapshotElem (*sElem, seqSnapshots[static_cast<size_t> (s)]);
            }
        }

        if (const auto* robElem = root.getChildByName ("RobotSlots"))
        {
            for (auto* slotElem : robElem->getChildWithTagNameIterator ("Robot"))
            {
                const int idx = slotElem->getIntAttribute ("index", -1);
                const auto pid = slotElem->getStringAttribute ("paramId").trim();
                if (idx >= 0 && idx < kNumRobots && pid.isNotEmpty()
                    && apvts.getParameter (pid) != nullptr && ! isMorphExcludedParamId (pid))
                {
                    robotCustomParamId[static_cast<size_t> (idx)] = pid;
                    robotHasCustomTarget[static_cast<size_t> (idx)].store (true, std::memory_order_release);
                }
            }
        }
    }

    requestModulatorRuntimeReset();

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
                    bk.delayMs.fill (250.0f);
                    bk.gains.fill (0.75f);
                    bk.hiCutHz.fill (20000.0f);
                    int parsedTaps = 0;
                    for (auto* tElem : bElem->getChildWithTagNameIterator ("T"))
                    {
                        const int idx = tElem->getIntAttribute ("i", -1);
                        if (idx >= 0 && idx < kMaxTaps)
                        {
                            bk.delayMs[static_cast<size_t> (idx)] = juce::jlimit (0.5f, static_cast<float> (kMaxDelaySec * 1000.0), readFiniteFloatAttr (*tElem, "ms", 250.0f));
                            bk.gains[static_cast<size_t> (idx)] = juce::jlimit (0.0f, 2.0f, readFiniteFloatAttr (*tElem, "g", 0.75f));
                            bk.hiCutHz[static_cast<size_t> (idx)] = juce::jlimit (200.0f, 20000.0f, readFiniteFloatAttr (*tElem, "hc", 20000.0f));
                            ++parsedTaps;
                        }
                    }
                    bk.valid = (parsedTaps > 0);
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
        for (auto* ge : macrosElem->getChildWithTagNameIterator ("GlobalSlot"))
        {
            const int idx = ge->getIntAttribute ("index", -1);
            if (idx >= 0 && idx < kNumGlobalSlots)
                globalSlotMacroParamIndices[static_cast<size_t> (idx)].store (juce::jmax (-1, ge->getIntAttribute ("paramIndex", -1)),
                                                                              std::memory_order_release);
        }
    }

    std::array<PendingTapRestore, kNumTaps> restores;
    std::array<PendingTapRestore, kNumGlobalSlots> globalRestores;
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
                if (parsedDesc.loadFromXml (*descXml) && ! isMegaDelayPluginDescription (parsedDesc))
                {
                    auto& dst = restores[static_cast<size_t> (idx)];
                    dst.hasPlugin = true;
                    dst.desc = parsedDesc;
                    dst.stateChunk.reset();

                    if (auto* stateElem = tapElem->getChildByName ("PluginState"))
                    {
                        const auto b64 = stateElem->getAllSubText().trim();
                        if (b64.isNotEmpty())
                            decodeValidatedBase64 (b64, dst.stateChunk);
                    }
                }
            }
        }
        for (auto* gElem : pluginsElem->getChildWithTagNameIterator ("GlobalSlot"))
        {
            const int idx = gElem->getIntAttribute ("index", -1);
            if (idx < 0 || idx >= kNumGlobalSlots)
                continue;

            if (auto* descXml = gElem->getChildByName ("PLUGIN"))
            {
                juce::PluginDescription parsedDesc;
                if (parsedDesc.loadFromXml (*descXml) && ! isMegaDelayPluginDescription (parsedDesc))
                {
                    auto& dst = globalRestores[static_cast<size_t> (idx)];
                    dst.hasPlugin = true;
                    dst.desc = parsedDesc;
                    dst.stateChunk.reset();

                    if (auto* stateElem = gElem->getChildByName ("PluginState"))
                    {
                        const auto b64 = stateElem->getAllSubText().trim();
                        if (b64.isNotEmpty())
                            decodeValidatedBase64 (b64, dst.stateChunk);
                    }
                }
            }
        }
    }

    dispatchTapRestores (std::move (restores), std::move (globalRestores));
    ensureActiveLazyBuffersOffThread();

    bumpStateRevision();
    bumpRigVersion();
    return true;
}

void MegaDelayProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    constexpr int kMaxStateBytes = 64 * 1024 * 1024;
    if (data == nullptr || sizeInBytes <= 0 || sizeInBytes > kMaxStateBytes)
        return;

    if (auto root = parseBinaryXmlSafely (data, sizeInBytes, static_cast<size_t> (kMaxStateBytes)))
    {
        const ScopedPollSuppress undoGuard (suppressUndoCapture);
        const juce::ScopedLock treeSl (stateTreeLock);
        if (loadStateFromXml (*root))
        {
            {
                const juce::ScopedLock sl (userPresetLock);
                activeUserPresetFile = juce::File();
            }
            // Clear stale A/B Compare & Undo history from prior session state.
            {
                const juce::ScopedLock sl (historyLock);
                compareSlots[0] = {};
                compareSlots[1] = {};
                undoStack.clear();
                undoCursor = -1;
                undoQuietTicks = 0;
            }
        }
    }
}

juce::File MegaDelayProcessor::getDefaultUserPresetsDirectory()
{
    juce::PropertiesFile::Options propOpts;
    propOpts.applicationName = "MegaDelay";
    propOpts.filenameSuffix = ".settings";
    propOpts.folderName = "MegaDelay";
    propOpts.osxLibrarySubFolder = "Application Support";
    propOpts.storageFormat = juce::PropertiesFile::storeAsXML;

    auto dir = propOpts.getDefaultFile().getParentDirectory().getChildFile ("Presets");
    if (! dir.exists())
        dir.createDirectory();
    return dir;
}

int MegaDelayProcessor::getFactoryPresetCount() noexcept
{
    return kNumFactoryPresets;
}

juce::String MegaDelayProcessor::getFactoryPresetDisplayName (int index)
{
    if (index >= 0 && index < kNumFactoryPresets)
        return kFactoryPresetNames[index];
    return {};
}

#if HAS_CLAP_JUCE_EXTENSIONS
bool MegaDelayProcessor::presetLoadFromLocation (uint32_t location_kind,
                                                 const char* location,
                                                 const char* load_key) noexcept
{
    try
    {
        if (location_kind == CLAP_PRESET_DISCOVERY_LOCATION_PLUGIN)
        {
            if (load_key == nullptr || load_key[0] == '\0')
            {
                reportPresetLoadError (location_kind, location, load_key, 0, "Missing preset load_key");
                return false;
            }
            if (location != nullptr && location[0] != '\0')
            {
                reportPresetLoadError (location_kind, location, load_key, 0, "Plugin preset location must be null");
                return false;
            }

            const auto key = juce::String::fromUTF8 (load_key).trim();
            auto parseExactNonNegativeInt = [] (const juce::String& s, int& outIdx) -> bool
            {
                if (s.isEmpty() || s.length() > 6 || ! s.containsOnly ("0123456789"))
                    return false;
                const int64_t v = s.getLargeIntValue();
                if (v < 0 || v > 100000)
                    return false;
                outIdx = static_cast<int> (v);
                return true;
            };

            if (key.startsWith ("factory:"))
            {
                int idx = -1;
                if (parseExactNonNegativeInt (key.substring (8), idx) && idx < getNumPrograms())
                {
                    setCurrentProgram (idx);
                    updateHostDisplay (ChangeDetails().withProgramChanged (true).withNonParameterStateChanged (true));
                    return true;
                }
            }
            else if (key.startsWith ("rig:"))
            {
                int idx = -1;
                if (parseExactNonNegativeInt (key.substring (4), idx) && idx < getNumPedalRigs())
                {
                    loadPedalRig (idx);
                    updateHostDisplay (ChangeDetails().withProgramChanged (true).withNonParameterStateChanged (true));
                    return true;
                }
            }

            reportPresetLoadError (location_kind, location, load_key, 0, "Unknown preset load_key");
            return false;
        }

        if (location_kind == CLAP_PRESET_DISCOVERY_LOCATION_FILE)
        {
            if (location == nullptr || location[0] == '\0')
            {
                reportPresetLoadError (location_kind, location, load_key, 0, "Missing preset file path");
                return false;
            }

            const juce::File presetFile (juce::String::fromUTF8 (location));
            if (! presetFile.existsAsFile() || ! loadUserPresetFromFile (presetFile))
            {
                reportPresetLoadError (location_kind, location, load_key, 0, "Failed to load .mdpreset file");
                return false;
            }

            updateHostDisplay (ChangeDetails().withProgramChanged (true).withNonParameterStateChanged (true));
            return true;
        }

        reportPresetLoadError (location_kind, location, load_key, 0, "Unsupported preset location kind");
        return false;
    }
    catch (...)
    {
        return false;
    }
}

void MegaDelayProcessor::paramIndicationSetMapping (const juce::RangedAudioParameter& param,
                                                    bool has_mapping,
                                                    const juce::Colour* colour,
                                                    const juce::String&,
                                                    const juce::String&) noexcept
{
    try
    {
        const auto it = paramIndicationIndex.find (param.getParameterID().toStdString());
        if (it == paramIndicationIndex.end())
            return;

        auto& slot = *paramIndications[it->second];
        slot.hasMapping.store (has_mapping, std::memory_order_relaxed);
        slot.mappingColourArgb.store (colour != nullptr ? colour->getARGB() : 0u, std::memory_order_relaxed);
        bool anyInd = has_mapping;
        if (! anyInd)
        {
            for (const auto& s : paramIndications)
            {
                if (s->hasMapping.load (std::memory_order_relaxed)
                    || s->automationState.load (std::memory_order_relaxed) != 0u)
                {
                    anyInd = true;
                    break;
                }
            }
        }
        cachedAnyIndication.store (anyInd, std::memory_order_release);
        paramIndicationRevision.fetch_add (1u, std::memory_order_release);
    }
    catch (...) {}
}

void MegaDelayProcessor::paramIndicationSetAutomation (const juce::RangedAudioParameter& param,
                                                       uint32_t automation_state,
                                                       const juce::Colour* colour) noexcept
{
    try
    {
        const auto it = paramIndicationIndex.find (param.getParameterID().toStdString());
        if (it == paramIndicationIndex.end())
            return;

        auto& slot = *paramIndications[it->second];
        slot.automationState.store (automation_state, std::memory_order_relaxed);
        slot.automationColourArgb.store (colour != nullptr ? colour->getARGB() : 0u, std::memory_order_relaxed);
        bool anyInd = (automation_state != 0u);
        if (! anyInd)
        {
            for (const auto& s : paramIndications)
            {
                if (s->hasMapping.load (std::memory_order_relaxed)
                    || s->automationState.load (std::memory_order_relaxed) != 0u)
                {
                    anyInd = true;
                    break;
                }
            }
        }
        cachedAnyIndication.store (anyInd, std::memory_order_release);
        paramIndicationRevision.fetch_add (1u, std::memory_order_release);
    }
    catch (...) {}
}

bool MegaDelayProcessor::remoteControlsPageFill (uint32_t pageIndex,
                                                 juce::String& sectionName,
                                                 uint32_t& pageID,
                                                 juce::String& pageName,
                                                 std::array<juce::AudioProcessorParameter*, CLAP_REMOTE_CONTROLS_COUNT>& params) noexcept
{
    params.fill (nullptr);
    auto setIds = [this, &params] (const std::array<const char*, CLAP_REMOTE_CONTROLS_COUNT>& ids)
    {
        for (size_t i = 0; i < CLAP_REMOTE_CONTROLS_COUNT; ++i)
            params[i] = (ids[i] != nullptr) ? apvts.getParameter (ids[i]) : nullptr;
    };

    try
    {
        switch (pageIndex)
        {
            case 0:
                sectionName = "Main";
                pageID = 0u;
                pageName = hasActiveRig() ? ("Rig: " + getActiveRigDefinition().name)
                                          : juce::String ("Main & Rig Macros");
                setIds ({ "timeMs", "feedback", "mix", "vstMacro",
                          "rigMacro0", "rigMacro1", "rigMacro2", "rigMacro3" });
                return true;

            case 1:
                sectionName = "Voice";
                pageID = 1u;
                pageName = "Voice & Tone";
                setIds ({ "taper", "drag", "preampDrive", "inputSwell",
                          "duck", "stereoWidth", "echoDensity", "xoverFreq" });
                return true;

            case 2:
                sectionName = "Modulation";
                pageID = 2u;
                pageName = "Clock & Wear";
                setIds ({ "clockModRate", "clockModDepth", "tapeAge", "degradeAmt",
                          "freqShiftHz", "freqShiftMix", "ghostAmt", "magicAmt" });
                return true;

            case 3:
                sectionName = "Inserts";
                pageID = 3u;
                pageName = "Global Inserts & Tap 1";
                setIds ({ "fbInsertMix", "fbInsertBypass", "masterWetMix", "masterWetBypass",
                          "tap0gain", "tap0pan", "tap0hiCut", "tap0vstMix" });
                return true;

            default:
                return false;
        }
    }
    catch (...)
    {
        return false;
    }
}
#endif

void MegaDelayProcessor::bumpRigVersion() noexcept
{
    rigVersion.fetch_add (1u, std::memory_order_release);
   #if HAS_CLAP_JUCE_EXTENSIONS
    try
    {
        if (auto* mm = juce::MessageManager::getInstanceWithoutCreating())
        {
            if (mm->isThisTheMessageThread())
            {
                remoteControlsChanged();
            }
            else
            {
                auto gate = asyncLifeGate;
                mm->callAsync ([this, gate]
                {
                    const juce::ScopedLock sl (gate->lock);
                    if (gate->alive.load (std::memory_order_acquire))
                        remoteControlsChanged();
                });
            }
        }
    }
    catch (...) {}
   #endif
}

MegaDelayProcessor::ParamVisualIndication MegaDelayProcessor::getParamVisualIndication (const juce::String& paramId) const noexcept
{
    ParamVisualIndication out;
    if (! hasAnyClapVisualState())
        return out;
    try
    {
        const auto it = paramIndicationIndex.find (paramId.toStdString());
        if (it == paramIndicationIndex.end())
            return out;

        const auto& slot = *paramIndications[it->second];
        out.modOffsetNorm = (slot.modParam != nullptr) ? slot.modParam->getModulationOffsetNormalized() : 0.0f;
        out.hasMapping = slot.hasMapping.load (std::memory_order_relaxed);
        out.mappingColourArgb = slot.mappingColourArgb.load (std::memory_order_relaxed);
        out.automationState = slot.automationState.load (std::memory_order_relaxed);
        out.automationColourArgb = slot.automationColourArgb.load (std::memory_order_relaxed);
    }
    catch (...) {}
    return out;
}

bool MegaDelayProcessor::hasAnyActiveModulationOrIndication() const noexcept
{
    return hasAnyClapVisualState();
}

void MegaDelayProcessor::resetAllClapModulation() noexcept
{
    for (auto* p : allClapModParams)
        if (p != nullptr)
            p->resetModulation();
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
    juce::String cleanName;
    for (int i = 0; i < presetName.length(); ++i)
    {
        const auto ch = presetName[i];
        if (ch >= 0x20 && ch != 0x7f)
            cleanName += ch;
    }
    cleanName = cleanName.trim().substring (0, 64);
    if (cleanName.isEmpty())
        return false;

    auto safeStem = juce::File::createLegalFileName (cleanName).trim();
    while (safeStem.startsWithChar ('.'))
        safeStem = safeStem.substring (1).trim();
    if (safeStem.isEmpty())
        return false;
    if (isWindowsReservedStem (safeStem))
        safeStem = "_" + safeStem;

    // Different names can map to the same legal file name, so never overwrite another preset's file.
    const auto dir = getUserPresetsDirectory();
    auto target = dir.getChildFile (safeStem + ".mdpreset");
    bool foundSlot = false;
    for (int n = 1; n < 1000; ++n)
    {
        target = (n == 1)
                     ? dir.getChildFile (safeStem + ".mdpreset")
                     : dir.getChildFile (safeStem + " (" + juce::String (n) + ").mdpreset");
        if (! target.existsAsFile())
        {
            foundSlot = true;
            break;
        }
        bool sameName = false;
        if (auto existing = parseXmlFileSafely (target))
        {
            const auto stored = existing->getStringAttribute ("presetName").trim();
            sameName = stored.isEmpty() ? (target.getFileNameWithoutExtension() == cleanName) : (stored == cleanName);
        }
        if (sameName)
        {
            foundSlot = true;
            break;
        }
    }
    if (! foundSlot || ! saveUserPresetToFile (target, cleanName))
        return false;

    if (outFile != nullptr)
        *outFile = target;
    return true;
}

bool MegaDelayProcessor::loadUserPresetFromFile (const juce::File& file)
{
    constexpr size_t kMaxPresetFileBytes = 64u * 1024u * 1024u;
    if (! file.existsAsFile())
        return false;

    auto xml = parseXmlFileSafely (file, kMaxPresetFileBytes);
    if (xml == nullptr)
    {
        std::unique_ptr<juce::FileInputStream> stream (file.createInputStream());
        if (stream != nullptr && stream->openedOk())
        {
            const auto totalLen = stream->getTotalLength();
            if (totalLen > 8 && static_cast<size_t> (totalLen) <= kMaxPresetFileBytes)
            {
                juce::MemoryBlock mb;
                mb.ensureSize (static_cast<size_t> (totalLen));
                const int n = stream->read (mb.getData(), static_cast<int> (totalLen));
                char extra = 0;
                if (n > 8 && stream->read (&extra, 1) == 0)
                    xml = parseBinaryXmlSafely (mb.getData(), n, kMaxPresetFileBytes);
            }
        }
    }
    if (xml == nullptr)
        return false;

    recordUndoCheckpointNow();
    if (! loadStateFromXml (*xml, isPresetLockCoreEnabled()))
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
    const auto presetsDir = getUserPresetsDirectory();
    if (! file.existsAsFile()
        || file.isSymbolicLink()
        || ! file.hasFileExtension (".mdpreset")
        || ! file.isAChildOf (presetsDir))
    {
        return false;
    }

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
    if (hasCustomRigProfile.load (std::memory_order_acquire))
    {
        const juce::ScopedLock sl (rigLock);
        if (hasCustomRigProfile.load (std::memory_order_relaxed) && activeRigProfile.name.isNotEmpty())
            return activeRigProfile.name;
    }
    if (rigIdx >= 0 && rigIdx < getNumPedalRigs())
        return PedalRigs::getBuiltInRigRef (rigIdx).name;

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
    // apvts.copyState() already returns an independent deep copy (guarded against concurrent setStateInformation).
    {
        const juce::ScopedLock treeSl (stateTreeLock);
        snap.params = const_cast<juce::AudioProcessorValueTreeState&> (apvts).copyState();
    }
    snap.compareSlot = activeCompareSlot.load (std::memory_order_acquire);
    snap.programIndex = currentProgramIndex.load (std::memory_order_acquire);
    snap.rigIndex = activeRigIndex.load (std::memory_order_acquire);
    {
        const juce::ScopedLock sl (rigLock);
        snap.hasCustomRig = hasCustomRigProfile.load (std::memory_order_acquire);
        if (snap.hasCustomRig)
            snap.rigProfile = activeRigProfile;
    }
    {
        const juce::ScopedLock sl (tapNamesLock);
        snap.tapNames = customTapNames;
    }
    for (size_t i = 0; i < kNumTaps; ++i)
    {
        snap.tapMacroParamIndices[i] = tapMacroParamIndices[i].load (std::memory_order_acquire);
        snap.slotTokens[i] = taps[i].getSlot().getInstanceToken();
    }
    for (size_t g = 0; g < kNumGlobalSlots; ++g)
        snap.globalSlotMacroParamIndices[g] = globalSlotMacroParamIndices[g].load (std::memory_order_acquire);
    {
        const juce::ScopedLock sl (morphLock);
        snap.robotCustomParamId = robotCustomParamId;
        snap.morphSnaps = morphSnapshots;
        snap.metaSnaps = metaSnapshots;
        snap.seqSnaps = seqSnapshots;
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
    auto morphSnapEqual = [] (const MorphSnapshot& x, const MorphSnapshot& y) -> bool
    {
        if (x.valid != y.valid)
            return false;
        if (! x.valid)
            return true;
        if (x.values.size() != y.values.size())
            return false;
        for (size_t i = 0; i < x.values.size(); ++i)
        {
            if (x.values[i].first != y.values[i].first
                || std::abs (x.values[i].second - y.values[i].second) > 1.0e-5f)
            {
                return false;
            }
        }
        return true;
    };

    if (! a.valid || ! b.valid)
        return a.valid == b.valid;
    if (a.compareSlot != b.compareSlot || a.programIndex != b.programIndex
        || a.rigIndex != b.rigIndex || a.hasCustomRig != b.hasCustomRig)
        return false;
    if (a.hasCustomRig && ! rigDefinitionsEqual (a.rigProfile, b.rigProfile))
        return false;
    if (a.tapNames != b.tapNames || a.tapMacroParamIndices != b.tapMacroParamIndices
        || a.globalSlotMacroParamIndices != b.globalSlotMacroParamIndices
        || a.robotCustomParamId != b.robotCustomParamId || a.slotTokens != b.slotTokens)
    {
        return false;
    }
    for (size_t i = 0; i < a.morphSnaps.size(); ++i)
        if (! morphSnapEqual (a.morphSnaps[i], b.morphSnaps[i]))
            return false;
    for (size_t i = 0; i < a.metaSnaps.size(); ++i)
        if (! morphSnapEqual (a.metaSnaps[i], b.metaSnaps[i]))
            return false;
    for (size_t i = 0; i < a.seqSnaps.size(); ++i)
        if (! morphSnapEqual (a.seqSnaps[i], b.seqSnaps[i]))
            return false;
    return a.params.isEquivalentTo (b.params);
}

void MegaDelayProcessor::restoreQuickStateSnapshot (const QuickStateSnapshot& snap)
{
    if (! snap.valid)
        return;

    const ScopedPollSuppress paramSyncGuard (suppressParamSync);
    const ScopedPollSuppress undoGuard (suppressUndoCapture);
    const ScopedPollSuppress rigGuard (suppressRigMacroPoll);
    const ScopedPollSuppress morphGuard (suppressMorphPoll);
    const ScopedPollSuppress metaGuard (suppressMetaPoll);

    const float prevVstMacro = lastAppliedVstMacro.load (std::memory_order_relaxed);
    std::array<int, kNumTaps> prevMacroIdx {};
    for (size_t i = 0; i < kNumTaps; ++i)
        prevMacroIdx[i] = tapMacroParamIndices[i].load (std::memory_order_acquire);

    if (snap.params.isValid())
        apvts.replaceState (snap.params.createCopy());

    activeCompareSlot.store (juce::jlimit (0, 1, snap.compareSlot), std::memory_order_release);
    currentProgramIndex.store (snap.programIndex, std::memory_order_release);
    activeRigIndex.store (snap.rigIndex, std::memory_order_release);
    {
        const juce::ScopedLock sl (rigLock);
        hasCustomRigProfile.store (snap.hasCustomRig, std::memory_order_release);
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

    // If live hosted slots are an exact permutation of the snapshot's slotTokens (e.g. after swap/move),
    // permute them back in place without tearing down or reloading any plugin instances.
    {
        std::array<uint64_t, kNumTaps> curTokens {};
        for (size_t i = 0; i < kNumTaps; ++i)
            curTokens[i] = taps[i].getSlot().getInstanceToken();

        if (curTokens != snap.slotTokens)
        {
            auto sortedCur = curTokens;
            auto sortedSnap = snap.slotTokens;
            std::sort (sortedCur.begin(), sortedCur.end());
            std::sort (sortedSnap.begin(), sortedSnap.end());
            if (sortedCur == sortedSnap)
            {
                for (size_t i = 0; i < kNumTaps; ++i)
                {
                    if (curTokens[i] == snap.slotTokens[i])
                        continue;
                    for (size_t j = i + 1; j < kNumTaps; ++j)
                    {
                        if (curTokens[j] == snap.slotTokens[i])
                        {
                            taps[i].getSlot().swapWith (taps[j].getSlot());
                            std::swap (curTokens[i], curTokens[j]);
                            break;
                        }
                    }
                }
            }
        }
    }

    bool macroChanged = false;
    for (size_t i = 0; i < kNumTaps; ++i)
    {
        if (prevMacroIdx[i] != snap.tapMacroParamIndices[i])
            macroChanged = true;
        tapMacroParamIndices[i].store (snap.tapMacroParamIndices[i], std::memory_order_release);
    }
    for (size_t g = 0; g < kNumGlobalSlots; ++g)
    {
        if (globalSlotMacroParamIndices[g].load (std::memory_order_acquire) != snap.globalSlotMacroParamIndices[g])
            macroChanged = true;
        globalSlotMacroParamIndices[g].store (snap.globalSlotMacroParamIndices[g], std::memory_order_release);
    }
    {
        const juce::ScopedLock sl (morphLock);
        robotCustomParamId = snap.robotCustomParamId;
        for (size_t r = 0; r < kNumRobots; ++r)
            robotHasCustomTarget[r].store (robotCustomParamId[r].isNotEmpty(), std::memory_order_release);
        morphSnapshots = snap.morphSnaps;
        metaSnapshots = snap.metaSnaps;
        seqSnapshots = snap.seqSnaps;
    }
    requestModulatorRuntimeReset();
    ensureActiveLazyBuffersOffThread();
    {
        const juce::ScopedLock sl (userPresetLock);
        activeUserPresetName = snap.userPresetName;
        activeUserPresetFile = snap.userPresetPath.isNotEmpty() ? juce::File (snap.userPresetPath) : juce::File {};
    }
    for (int m = 0; m < kNumRigMacros; ++m)
        if (auto* raw = rawGlobal.rigMacros[static_cast<size_t> (m)])
            lastAppliedRigMacros[static_cast<size_t> (m)].store (raw->load (std::memory_order_relaxed), std::memory_order_relaxed);
    if (rawGlobal.vstMacro != nullptr)
    {
        const float newVstMacro = rawGlobal.vstMacro->load (std::memory_order_relaxed);
        lastAppliedVstMacro.store (newVstMacro, std::memory_order_relaxed);
        if (macroChanged || std::abs (newVstMacro - prevVstMacro) > 1.0e-4f)
            applyVstMacroEscalation (newVstMacro);
    }
    if (rawGlobal.abMorph != nullptr)
        lastAppliedAbMorph.store (rawGlobal.abMorph->load (std::memory_order_relaxed), std::memory_order_relaxed);
    if (rawGlobal.metaScan != nullptr)
        lastAppliedMetaScan.store (rawGlobal.metaScan->load (std::memory_order_relaxed), std::memory_order_relaxed);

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
    targetSnap.compareSlot = target;
    restoreQuickStateSnapshot (targetSnap);
    recordUndoCheckpointNow();
}

void MegaDelayProcessor::copyCompareSlotToOther()
{
    const int current = activeCompareSlot.load (std::memory_order_acquire);
    const int other = 1 - current;
    const juce::ScopedLock sl (historyLock);
    auto snap = captureQuickStateSnapshot();
    snap.compareSlot = current;
    compareSlots[static_cast<size_t> (current)] = snap;
    snap.compareSlot = other;
    compareSlots[static_cast<size_t> (other)] = std::move (snap);
}

void MegaDelayProcessor::recordUndoCheckpointNow()
{
    if (suppressUndoCapture.load (std::memory_order_acquire) > 0)
        return;

    const uint64_t rev = stateRevision.load (std::memory_order_acquire);
    auto snap = captureQuickStateSnapshot();
    const juce::ScopedLock sl (historyLock);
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
    if (suppressUndoCapture.load (std::memory_order_acquire) > 0
        || suppressRigMacroPoll.load (std::memory_order_acquire) > 0
        || suppressMorphPoll.load (std::memory_order_acquire) > 0
        || suppressMetaPoll.load (std::memory_order_acquire) > 0)
    {
        return;
    }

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

    // Pure stateRevision debounce: zero ValueTree deep-cloning during drags or idle ticks.
    const uint64_t rev = stateRevision.load (std::memory_order_acquire);
    bool shouldCapture = false;
    {
        const juce::ScopedLock sl (historyLock);
        if (undoStack.empty())
        {
            shouldCapture = true;
        }
        else if (rev == lastUndoCommittedRevision)
        {
            undoQuietTicks = 0;
            lastUndoObservedRevision = rev;
            return;
        }
        else if (rev != lastUndoObservedRevision)
        {
            lastUndoObservedRevision = rev;
            undoQuietTicks = 0;
            return;
        }
        else if (++undoQuietTicks >= 10) // ~330 ms quiet after gesture finishes
        {
            shouldCapture = true;
        }
    }

    if (! shouldCapture)
        return;

    auto current = captureQuickStateSnapshot();
    const juce::ScopedLock sl (historyLock);
    lastUndoObservedRevision = rev;
    lastUndoCommittedRevision = rev;
    undoQuietTicks = 0;

    if (undoStack.empty())
    {
        undoStack.push_back (std::move (current));
        undoCursor = 0;
        return;
    }

    if (undoCursor >= 0 && undoCursor < static_cast<int> (undoStack.size())
        && quickSnapshotsEqual (undoStack[static_cast<size_t> (undoCursor)], current))
    {
        return;
    }

    if (undoCursor + 1 < static_cast<int> (undoStack.size()))
        undoStack.resize (static_cast<size_t> (undoCursor + 1));
    undoStack.push_back (std::move (current));
    if (undoStack.size() > kMaxUndoSnapshots)
        undoStack.erase (undoStack.begin());
    undoCursor = static_cast<int> (undoStack.size()) - 1;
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

MegaDelayProcessor::TapStripClipboard MegaDelayProcessor::captureTapStripData (int tapIndex, bool capturePluginState) const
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

    if (capturePluginState)
    {
        const auto& slot = taps[static_cast<size_t> (tapIndex)].getSlot();
        if (slot.hasInstance() || slot.isMissing())
        {
            if (slot.getState (data.pluginDesc, data.pluginState))
                data.hasPlugin = true;
        }
    }
    return data;
}

void MegaDelayProcessor::applyTapStripData (int tapIndex, const TapStripClipboard& data, bool includePlugin, bool includeMacroIndex)
{
    if (! data.valid || tapIndex < 0 || tapIndex >= kNumTaps)
        return;

    const ScopedPollSuppress undoGuard (suppressUndoCapture);
    for (const auto& kv : data.normParams)
    {
        // Tap 0 can never be serial (no preceding tap).
        const float normVal = (tapIndex == 0 && kv.first == "serial") ? 0.0f : juce::jlimit (0.0f, 1.0f, kv.second);
        if (auto* p = apvts.getParameter (tapParamId (tapIndex, kv.first.toRawUTF8())))
            p->setValueNotifyingHost (normVal);
    }
    setTapCustomName (tapIndex, data.customName);

    bool pluginLoadedOk = false;
    if (includePlugin)
    {
        if (data.hasPlugin && ! isMegaDelayPluginDescription (data.pluginDesc))
        {
            juce::String err;
            const juce::MemoryBlock* initState = data.pluginState.getSize() > 0 ? &data.pluginState : nullptr;
            tapRestoreGen.fetch_add (1u, std::memory_order_acq_rel);
            pluginLoadedOk = taps[static_cast<size_t> (tapIndex)].getSlot().loadPlugin (
                data.pluginDesc, getFormatManager(), getPreparedSampleRate(), kMaxInternalChunk,
                &deletionPool, initState, &err);
        }
        else
        {
            clearPluginOnTap (tapIndex);
        }
    }

    if (includeMacroIndex || (includePlugin && pluginLoadedOk))
        setTapMacroParamIndex (tapIndex, data.macroParamIndex);
    else if (includePlugin && ! pluginLoadedOk)
        setTapMacroParamIndex (tapIndex, -1);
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
    applyTapStripData (tapIndex, copy, includePlugin, false);
    recordUndoCheckpointNow();
}

void MegaDelayProcessor::swapTapStrips (int indexA, int indexB)
{
    if (indexA < 0 || indexA >= kNumTaps || indexB < 0 || indexB >= kNumTaps || indexA == indexB)
        return;

    recordUndoCheckpointNow();
    {
        const ScopedPollSuppress paramSyncGuard (suppressParamSync);
        const ScopedPollSuppress undoGuard (suppressUndoCapture);
        auto dataA = captureTapStripData (indexA, false);
        auto dataB = captureTapStripData (indexB, false);
        applyTapStripData (indexA, dataB, false, true);
        applyTapStripData (indexB, dataA, false, true);
        // Swap live HostedSlot handles directly without tearing down or re-instantiating plugins.
        taps[static_cast<size_t> (indexA)].getSlot().swapWith (taps[static_cast<size_t> (indexB)].getSlot());
    }
    if (auto* mm = juce::MessageManager::getInstanceWithoutCreating())
        if (mm->isThisTheMessageThread())
            syncReportedLatencyOnMessageThread();
    recordUndoCheckpointNow();
}

void MegaDelayProcessor::moveTapStrip (int fromIndex, int toIndex)
{
    const int active = getActiveTapCount();
    if (fromIndex < 0 || fromIndex >= active || toIndex < 0 || toIndex >= active || fromIndex == toIndex)
        return;

    recordUndoCheckpointNow();
    {
        const ScopedPollSuppress paramSyncGuard (suppressParamSync);
        const ScopedPollSuppress undoGuard (suppressUndoCapture);
        auto moving = captureTapStripData (fromIndex, false);
        if (fromIndex < toIndex)
        {
            for (int i = fromIndex; i < toIndex; ++i)
            {
                applyTapStripData (i, captureTapStripData (i + 1, false), false, true);
                taps[static_cast<size_t> (i)].getSlot().swapWith (taps[static_cast<size_t> (i + 1)].getSlot());
            }
        }
        else
        {
            for (int i = fromIndex; i > toIndex; --i)
            {
                applyTapStripData (i, captureTapStripData (i - 1, false), false, true);
                taps[static_cast<size_t> (i)].getSlot().swapWith (taps[static_cast<size_t> (i - 1)].getSlot());
            }
        }
        applyTapStripData (toIndex, moving, false, true);
    }
    if (auto* mm = juce::MessageManager::getInstanceWithoutCreating())
        if (mm->isThisTheMessageThread())
            syncReportedLatencyOnMessageThread();
    recordUndoCheckpointNow();
}

void MegaDelayProcessor::resetTapStrip (int tapIndex)
{
    if (tapIndex < 0 || tapIndex >= kNumTaps)
        return;

    recordUndoCheckpointNow();
    {
        const ScopedPollSuppress undoGuard (suppressUndoCapture);
        for (const char* suf : kAllTapParamSuffixes)
        {
            if (auto* p = apvts.getParameter (tapParamId (tapIndex, suf)))
                p->setValueNotifyingHost (p->getDefaultValue());
        }
        setTapCustomName (tapIndex, {});
        setTapMacroParamIndex (tapIndex, -1);
    }
    recordUndoCheckpointNow();
}



