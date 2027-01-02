#include "ClapHostFormat.h"
#include "ProcessorHelpers.h"

#if HAS_CLAP_JUCE_EXTENSIONS

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

namespace megadelay
{
namespace
{

constexpr size_t kMaxClapStateBytes = 64u * 1024u * 1024u;
constexpr size_t kMaxInputEventsPerBlock = 512u;
constexpr uint32_t kMaxClapParams = 16384u;
constexpr uint32_t kMaxClapPorts = 64u;
constexpr uint32_t kMaxClapChannelsPerPort = 64u;
constexpr uint32_t kMaxClapPluginsPerModule = 1024u;

template <size_t N>
juce::String safeStringFromFixedUtf8 (const char (&buf)[N])
{
    size_t len = 0;
    while (len < N && buf[len] != '\0')
        ++len;
    return juce::String::fromUTF8 (buf, static_cast<int> (len));
}

int fnv1a32NonZero (const char* text) noexcept
{
    uint32_t h = 2166136261u;
    if (text != nullptr)
    {
        for (const auto* p = reinterpret_cast<const unsigned char*> (text); *p != 0; ++p)
        {
            h ^= static_cast<uint32_t> (*p);
            h *= 16777619u;
        }
    }
    const int signedVal = static_cast<int> (h & 0x7fffffffu);
    return signedVal != 0 ? signedVal : 1;
}

bool isMegaDelayPathOrId (const juce::String& s)
{
    return isMegaDelayPluginIdentifier (s);
}

bool descriptorHasFeature (const clap_plugin_descriptor_t* desc, const char* needle) noexcept
{
    if (desc == nullptr || desc->features == nullptr || needle == nullptr)
        return false;
    for (size_t i = 0; desc->features[i] != nullptr; ++i)
    {
        if (std::strcmp (desc->features[i], needle) == 0)
            return true;
    }
    return false;
}

juce::String deriveCategoryFromFeatures (const clap_plugin_descriptor_t* desc)
{
    if (desc == nullptr || desc->features == nullptr)
        return "Effect";

    for (size_t i = 0; desc->features[i] != nullptr; ++i)
    {
        const juce::String f (desc->features[i]);
        if (f.equalsIgnoreCase (CLAP_PLUGIN_FEATURE_DELAY))       return "Delay";
        if (f.equalsIgnoreCase (CLAP_PLUGIN_FEATURE_REVERB))      return "Reverb";
        if (f.equalsIgnoreCase (CLAP_PLUGIN_FEATURE_FILTER))      return "Filter";
        if (f.equalsIgnoreCase (CLAP_PLUGIN_FEATURE_DISTORTION))  return "Distortion";
        if (f.equalsIgnoreCase (CLAP_PLUGIN_FEATURE_CHORUS)
            || f.equalsIgnoreCase (CLAP_PLUGIN_FEATURE_FLANGER)
            || f.equalsIgnoreCase (CLAP_PLUGIN_FEATURE_PHASER)
            || f.equalsIgnoreCase (CLAP_PLUGIN_FEATURE_TREMOLO))  return "Modulation";
        if (f.equalsIgnoreCase (CLAP_PLUGIN_FEATURE_COMPRESSOR)
            || f.equalsIgnoreCase (CLAP_PLUGIN_FEATURE_LIMITER)
            || f.equalsIgnoreCase (CLAP_PLUGIN_FEATURE_TRANSIENT_SHAPER)) return "Dynamics";
        if (f.equalsIgnoreCase (CLAP_PLUGIN_FEATURE_EQUALIZER))   return "EQ";
        if (f.equalsIgnoreCase (CLAP_PLUGIN_FEATURE_PITCH_SHIFTER)
            || f.equalsIgnoreCase (CLAP_PLUGIN_FEATURE_PITCH_CORRECTION)) return "Pitch";
        if (f.equalsIgnoreCase (CLAP_PLUGIN_FEATURE_GRANULAR))    return "Granular";
        if (f.equalsIgnoreCase (CLAP_PLUGIN_FEATURE_UTILITY)
            || f.equalsIgnoreCase (CLAP_PLUGIN_FEATURE_ANALYZER)) return "Utility";
        if (f.equalsIgnoreCase (CLAP_PLUGIN_FEATURE_INSTRUMENT)
            || f.equalsIgnoreCase (CLAP_PLUGIN_FEATURE_SYNTHESIZER)
            || f.equalsIgnoreCase (CLAP_PLUGIN_FEATURE_SAMPLER))  return "Instrument";
    }
    return "Effect";
}

juce::PluginDescription makePluginDescription (const clap_plugin_descriptor_t* desc,
                                               const juce::File& fileOrBundle,
                                               int numInCh = 2,
                                               int numOutCh = 2)
{
    juce::PluginDescription pd;
    pd.name = (desc != nullptr && desc->name != nullptr && desc->name[0] != '\0')
                  ? juce::String::fromUTF8 (desc->name)
                  : fileOrBundle.getFileNameWithoutExtension();
    pd.descriptiveName = (desc != nullptr && desc->id != nullptr)
                             ? juce::String::fromUTF8 (desc->id)
                             : pd.name;
    pd.pluginFormatName = ClapHostPluginFormat::getFormatName();
    pd.category = deriveCategoryFromFeatures (desc);
    pd.manufacturerName = (desc != nullptr && desc->vendor != nullptr)
                              ? juce::String::fromUTF8 (desc->vendor)
                              : juce::String();
    pd.version = (desc != nullptr && desc->version != nullptr)
                     ? juce::String::fromUTF8 (desc->version)
                     : juce::String();
    pd.fileOrIdentifier = fileOrBundle.getFullPathName();
    pd.lastFileModTime = fileOrBundle.exists() ? fileOrBundle.getLastModificationTime() : juce::Time();
    pd.lastInfoUpdateTime = juce::Time::getCurrentTime();
    pd.uniqueId = fnv1a32NonZero (desc != nullptr ? desc->id : nullptr);
    pd.deprecatedUid = pd.uniqueId;
    const bool hasInst = descriptorHasFeature (desc, CLAP_PLUGIN_FEATURE_INSTRUMENT);
    const bool hasFx = descriptorHasFeature (desc, CLAP_PLUGIN_FEATURE_AUDIO_EFFECT);
    pd.isInstrument = hasInst && ! hasFx;
    pd.numInputChannels = numInCh;
    pd.numOutputChannels = numOutCh;
    pd.hasSharedContainer = false;
    return pd;
}

#if JUCE_MAC
juce::File resolveMacBundleExecutable (const juce::File& bundleDir)
{
    if (! bundleDir.isDirectory())
        return bundleDir;

    const auto macosDir = bundleDir.getChildFile ("Contents").getChildFile ("MacOS");
    if (! macosDir.isDirectory())
        return {};

    // Try XML Info.plist CFBundleExecutable first (bounded, rejects path traversal & symlinks).
    const auto infoPlist = bundleDir.getChildFile ("Contents").getChildFile ("Info.plist");
    if (infoPlist.existsAsFile())
    {
        if (auto xml = parseXmlFileSafely (infoPlist, 4u * 1024u * 1024u))
        {
            if (auto* dict = xml->getChildByName ("dict"))
            {
                bool nextIsExec = false;
                for (auto* child : dict->getChildIterator())
                {
                    if (child == nullptr)
                        continue;
                    if (child->hasTagName ("key"))
                    {
                        nextIsExec = (child->getAllSubText().trim() == "CFBundleExecutable");
                    }
                    else if (nextIsExec && child->hasTagName ("string"))
                    {
                        const auto execName = child->getAllSubText().trim();
                        if (execName.isNotEmpty()
                            && ! execName.containsAnyOf ("/\\")
                            && execName != "."
                            && execName != "..")
                        {
                            const auto candidate = macosDir.getChildFile (execName);
                            if (candidate.existsAsFile()
                                && ! candidate.isSymbolicLink()
                                && candidate.getParentDirectory() == macosDir)
                                return candidate;
                        }
                        nextIsExec = false;
                    }
                    else
                    {
                        nextIsExec = false;
                    }
                }
            }
        }
    }

    // Fallback for binary plists: match bundle basename, then first regular file in Contents/MacOS.
    const auto byBaseName = macosDir.getChildFile (bundleDir.getFileNameWithoutExtension());
    if (byBaseName.existsAsFile())
        return byBaseName;

    for (const auto& entry : juce::RangedDirectoryIterator (macosDir, false, "*", juce::File::findFiles))
    {
        const auto f = entry.getFile();
        if (f.existsAsFile() && ! f.isHidden())
            return f;
    }
    return {};
}
#endif

//==============================================================================
// Process-wide ref-counted CLAP DSO handle (pairs entry->init / entry->deinit)
//==============================================================================
struct ClapModuleHandle
{
    static std::mutex& registryMutex()
    {
        // Intentional immortal allocation avoids static destruction order UB during DAW DLL unload.
        static auto* m = new std::mutex();
        return *m;
    }

    static std::unordered_map<std::string, std::weak_ptr<ClapModuleHandle>>& registry()
    {
        static auto* map = new std::unordered_map<std::string, std::weak_ptr<ClapModuleHandle>>();
        return *map;
    }

    static std::shared_ptr<ClapModuleHandle> acquireFromFile (const juce::File& clapPath, juce::String& errorOut)
    {
        const auto resolvedFile = clapPath.exists() ? clapPath.getLinkedTarget() : clapPath;
        const auto canonical = resolvedFile.getFullPathName();
        const std::string key = canonical.toStdString();

        // Declare handle BEFORE lock so on early error return lock releases before ~ClapModuleHandle().
        std::shared_ptr<ClapModuleHandle> handle;
        std::unique_lock<std::mutex> lock (registryMutex());
        auto& reg = registry();
        if (auto it = reg.find (key); it != reg.end())
        {
            if (auto existing = it->second.lock())
                return existing;
        }

        juce::File binaryToOpen = resolvedFile;
       #if JUCE_MAC
        if (resolvedFile.isDirectory())
            binaryToOpen = resolveMacBundleExecutable (resolvedFile);
       #endif

        if (! binaryToOpen.existsAsFile())
        {
            errorOut = "CLAP binary not found inside " + canonical;
            return {};
        }

        handle.reset (new ClapModuleHandle());
        handle->ownsLibrary = true;

        if (! handle->library.open (binaryToOpen.getFullPathName()))
        {
            errorOut = "Failed to load CLAP library: " + binaryToOpen.getFullPathName();
            return {};
        }

        const auto* entry = static_cast<const clap_plugin_entry_t*> (handle->library.getFunction ("clap_entry"));
        if (entry == nullptr)
        {
            errorOut = "Missing clap_entry symbol in " + binaryToOpen.getFullPathName();
            return {};
        }

        if (! clap_version_is_compatible (entry->clap_version))
        {
            errorOut = "Incompatible CLAP ABI version in " + canonical;
            return {};
        }

        if (entry->init == nullptr || ! entry->init (canonical.toRawUTF8()))
        {
            errorOut = "clap_entry->init() failed for " + canonical;
            return {};
        }

        handle->entry = entry;
        handle->initialized = true;
        handle->factory = (entry->get_factory != nullptr)
                              ? static_cast<const clap_plugin_factory_t*> (entry->get_factory (CLAP_PLUGIN_FACTORY_ID))
                              : nullptr;

        if (handle->factory == nullptr)
        {
            errorOut = "CLAP module does not expose clap.plugin-factory: " + canonical;
            return {};
        }

        handle->registryKey = key;
        handle->registered = true;
        reg[key] = handle;
        return handle;
    }

    static std::shared_ptr<ClapModuleHandle> acquireFromInProcessEntry (const clap_plugin_entry_t* inEntry,
                                                                        juce::String& errorOut)
    {
        if (inEntry == nullptr)
        {
            errorOut = "Null clap_plugin_entry_t.";
            return {};
        }

        if (! clap_version_is_compatible (inEntry->clap_version))
        {
            errorOut = "Incompatible CLAP ABI version.";
            return {};
        }

        std::shared_ptr<ClapModuleHandle> handle;
        std::unique_lock<std::mutex> lock (registryMutex());
        handle.reset (new ClapModuleHandle());
        handle->ownsLibrary = false;

        if (inEntry->init != nullptr && ! inEntry->init (""))
        {
            errorOut = "clap_entry->init() failed.";
            return {};
        }

        handle->entry = inEntry;
        handle->initialized = (inEntry->init != nullptr);
        handle->factory = (inEntry->get_factory != nullptr)
                              ? static_cast<const clap_plugin_factory_t*> (inEntry->get_factory (CLAP_PLUGIN_FACTORY_ID))
                              : nullptr;

        if (handle->factory == nullptr)
        {
            errorOut = "CLAP entry does not expose clap.plugin-factory.";
            return {};
        }

        return handle;
    }

    ~ClapModuleHandle()
    {
        const clap_plugin_entry_t* localEntry = nullptr;
        bool shouldDeinit = false;
        {
            std::lock_guard<std::mutex> lock (registryMutex());
            localEntry = entry;
            shouldDeinit = initialized && localEntry != nullptr && localEntry->deinit != nullptr;
            initialized = false;
            factory = nullptr;
            entry = nullptr;
            if (registered && ! registryKey.empty())
            {
                auto& reg = registry();
                if (auto it = reg.find (registryKey); it != reg.end() && it->second.expired())
                    reg.erase (it);
            }
        }
        // Run third-party entry->deinit() and dlclose/FreeLibrary outside registryMutex to avoid deadlocks.
        if (shouldDeinit)
        {
            try { localEntry->deinit(); } catch (...) {}
        }
        if (ownsLibrary)
            library.close();
    }

    juce::DynamicLibrary library;
    const clap_plugin_entry_t* entry = nullptr;
    const clap_plugin_factory_t* factory = nullptr;
    bool initialized = false;
    bool ownsLibrary = false;
    bool registered = false;
    std::string registryKey;
};

//==============================================================================
// Thread-local audio-thread marker for clap.thread-check (lock-free, TSan-clean)
//==============================================================================
class ClapHostedPluginInstance;
thread_local const ClapHostedPluginInstance* gClapCurrentAudioInstance = nullptr;

struct AudioThreadScope
{
    const ClapHostedPluginInstance* prev = nullptr;

    explicit AudioThreadScope (const ClapHostedPluginInstance* inst) noexcept
        : prev (gClapCurrentAudioInstance)
    {
        gClapCurrentAudioInstance = inst;
    }

    ~AudioThreadScope() noexcept
    {
        gClapCurrentAudioInstance = prev;
    }
};

//==============================================================================
// Pre-allocated CLAP input event storage (zero audio-thread allocations)
//==============================================================================
struct ClapInputEventSlot
{
    union
    {
        clap_event_header_t header;
        clap_event_param_value_t paramValue;
        clap_event_param_mod_t paramMod;
        clap_event_midi_t midi;
    } data;
};

struct ClapInputEventList
{
    std::vector<ClapInputEventSlot> slots;
    uint32_t count = 0;

    ClapInputEventList()
    {
        slots.resize (kMaxInputEventsPerBlock);
    }

    void clear() noexcept { count = 0; }

    void pushParamValue (uint32_t sampleTime, clap_id paramId, void* cookie, double plainValue) noexcept
    {
        if (count >= slots.size())
            return;
        auto& ev = slots[count++].data.paramValue;
        std::memset (&ev, 0, sizeof (ev));
        ev.header.size = sizeof (clap_event_param_value_t);
        ev.header.time = sampleTime;
        ev.header.space_id = CLAP_CORE_EVENT_SPACE_ID;
        ev.header.type = CLAP_EVENT_PARAM_VALUE;
        ev.header.flags = 0;
        ev.param_id = paramId;
        ev.cookie = cookie;
        ev.note_id = -1;
        ev.port_index = -1;
        ev.channel = -1;
        ev.key = -1;
        ev.value = plainValue;
    }

    void pushParamMod (uint32_t sampleTime, clap_id paramId, void* cookie, double amount) noexcept
    {
        if (count >= slots.size())
            return;
        auto& ev = slots[count++].data.paramMod;
        std::memset (&ev, 0, sizeof (ev));
        ev.header.size = sizeof (clap_event_param_mod_t);
        ev.header.time = sampleTime;
        ev.header.space_id = CLAP_CORE_EVENT_SPACE_ID;
        ev.header.type = CLAP_EVENT_PARAM_MOD;
        ev.header.flags = 0;
        ev.param_id = paramId;
        ev.cookie = cookie;
        ev.note_id = -1;
        ev.port_index = -1;
        ev.channel = -1;
        ev.key = -1;
        ev.amount = amount;
    }

    void pushMidi (uint32_t sampleTime, const uint8_t* bytes, int numBytes) noexcept
    {
        if (count >= slots.size() || bytes == nullptr || numBytes <= 0 || numBytes > 3)
            return;
        auto& ev = slots[count++].data.midi;
        std::memset (&ev, 0, sizeof (ev));
        ev.header.size = sizeof (clap_event_midi_t);
        ev.header.time = sampleTime;
        ev.header.space_id = CLAP_CORE_EVENT_SPACE_ID;
        ev.header.type = CLAP_EVENT_MIDI;
        ev.header.flags = 0;
        ev.port_index = 0;
        for (int i = 0; i < numBytes; ++i)
            ev.data[i] = bytes[i];
    }

    void sortByTime() noexcept
    {
        // Zero-allocation stable insertion sort (RT-safe; count <= 512, nearly sorted in practice).
        for (size_t i = 1; i < count; ++i)
        {
            const ClapInputEventSlot key = slots[i];
            const uint32_t keyTime = key.data.header.time;
            size_t j = i;
            while (j > 0 && slots[j - 1].data.header.time > keyTime)
            {
                slots[j] = slots[j - 1];
                --j;
            }
            slots[j] = key;
        }
    }

    clap_input_events_t makeClapList() noexcept
    {
        clap_input_events_t list {};
        list.ctx = this;
        list.size = [] (const clap_input_events_t* l) -> uint32_t
        {
            const auto* self = static_cast<const ClapInputEventList*> (l->ctx);
            return self != nullptr ? self->count : 0u;
        };
        list.get = [] (const clap_input_events_t* l, uint32_t idx) -> const clap_event_header_t*
        {
            const auto* self = static_cast<const ClapInputEventList*> (l->ctx);
            if (self == nullptr || idx >= self->count)
                return nullptr;
            return &self->slots[idx].data.header;
        };
        return list;
    }
};

//==============================================================================
// ClapHostedParameter (bridges CLAP plain values <-> JUCE normalized [0,1])
//==============================================================================
class ClapHostedParameter final : public juce::HostedAudioProcessorParameter
{
public:
    ClapHostedParameter (ClapHostedPluginInstance& ownerInst, const clap_param_info_t& info, double initialPlain)
        : owner (ownerInst),
          paramId (info.id),
          cookie (info.cookie),
          flags (info.flags),
          minVal (std::isfinite (info.min_value) ? info.min_value : 0.0),
          maxVal (std::isfinite (info.max_value) ? info.max_value : 1.0),
          defaultVal (juce::jlimit (minVal, maxVal, std::isfinite (info.default_value) ? info.default_value : minVal)),
          desiredPlain (juce::jlimit (minVal, maxVal, std::isfinite (initialPlain) ? initialPlain : defaultVal))
    {
        updateDisplayInfo (info);
    }

    juce::String getParameterID() const override
    {
        return "clap_" + juce::String (static_cast<uint64_t> (paramId));
    }

    void updateDisplayInfo (const clap_param_info_t& info)
    {
        const juce::String rawName = safeStringFromFixedUtf8 (info.name);
        const juce::String modName = safeStringFromFixedUtf8 (info.module);
        juce::String combined = modName.isNotEmpty() ? (modName + " / " + rawName) : rawName;
        if (combined.isEmpty())
            combined = "Param " + juce::String (static_cast<uint64_t> (info.id));

        const juce::ScopedLock sl (metaLock);
        displayName = combined;
        cookie.store (info.cookie, std::memory_order_release);
        flags.store (info.flags, std::memory_order_release);
    }

    void updatePlainFromPlugin (double newPlain, bool notifyListeners) noexcept
    {
        if (! std::isfinite (newPlain))
            return;
        const double clamped = clampAndStep (newPlain);
        desiredPlain.store (clamped, std::memory_order_release);
        if (notifyListeners)
            sendValueChangedMessageToListeners (plainToNorm (clamped));
    }

    clap_id getClapId() const noexcept { return paramId; }
    void* getCookie() const noexcept { return cookie.load (std::memory_order_acquire); }
    double getDesiredPlain() const noexcept { return desiredPlain.load (std::memory_order_acquire); }

    bool consumeDirtyForAudio (double& outPlain) noexcept
    {
        if (! dirtyForAudio.exchange (false, std::memory_order_acq_rel))
            return false;
        outPlain = desiredPlain.load (std::memory_order_acquire);
        return true;
    }

    bool isModulatable() const noexcept
    {
        return (flags.load (std::memory_order_acquire) & CLAP_PARAM_IS_MODULATABLE) != 0;
    }

    bool setModulationNormalized (float modOffsetNorm) noexcept;

    bool consumeModDirtyForAudio (double& outAmount) noexcept
    {
        if (! modDirtyForAudio.exchange (false, std::memory_order_acq_rel))
            return false;
        outAmount = desiredModPlain.load (std::memory_order_acquire);
        return true;
    }

    float getValue() const override
    {
        return plainToNorm (desiredPlain.load (std::memory_order_acquire));
    }

    void setValue (float newValue) override;

    float getDefaultValue() const override
    {
        return plainToNorm (defaultVal);
    }

    juce::String getName (int maximumStringLength) const override
    {
        const juce::ScopedLock sl (metaLock);
        return displayName.substring (0, maximumStringLength);
    }

    juce::String getLabel() const override { return {}; }

    int getNumSteps() const override
    {
        const uint32_t f = flags.load (std::memory_order_acquire);
        if ((f & CLAP_PARAM_IS_STEPPED) != 0 && maxVal > minVal)
        {
            const double steps = std::floor (maxVal - minVal + 0.5) + 1.0;
            if (steps >= 2.0 && steps <= 100000.0)
                return static_cast<int> (steps);
        }
        return AudioProcessorParameter::getNumSteps();
    }

    bool isDiscrete() const override
    {
        return (flags.load (std::memory_order_acquire) & CLAP_PARAM_IS_STEPPED) != 0;
    }

    bool isAutomatable() const override
    {
        const uint32_t f = flags.load (std::memory_order_acquire);
        return (f & CLAP_PARAM_IS_READONLY) == 0 && (f & CLAP_PARAM_IS_AUTOMATABLE) != 0;
    }

    bool isMetaParameter() const override { return false; }

    juce::String getText (float normalizedValue, int maximumStringLength) const override;

    float getValueForText (const juce::String& text) const override;

    double normToPlain (float norm) const noexcept
    {
        const double n = juce::jlimit (0.0, 1.0, static_cast<double> (norm));
        if (maxVal <= minVal)
            return minVal;
        return clampAndStep (minVal + n * (maxVal - minVal));
    }

    float plainToNorm (double plain) const noexcept
    {
        if (maxVal <= minVal || ! std::isfinite (plain))
            return 0.0f;
        return static_cast<float> (juce::jlimit (0.0, 1.0, (plain - minVal) / (maxVal - minVal)));
    }

private:
    double clampAndStep (double plain) const noexcept
    {
        double v = juce::jlimit (minVal, maxVal, plain);
        if ((flags.load (std::memory_order_acquire) & CLAP_PARAM_IS_STEPPED) != 0)
            v = juce::jlimit (minVal, maxVal, std::round (v));
        return v;
    }

    ClapHostedPluginInstance& owner;
    const clap_id paramId;
    std::atomic<void*> cookie { nullptr };
    std::atomic<uint32_t> flags { 0 };
    const double minVal;
    const double maxVal;
    const double defaultVal;
    std::atomic<double> desiredPlain { 0.0 };
    std::atomic<bool> dirtyForAudio { false };
    std::atomic<double> desiredModPlain { 0.0 };
    std::atomic<bool> modDirtyForAudio { false };
    mutable juce::CriticalSection metaLock;
    juce::String displayName;
};

//==============================================================================
// ClapHostedEditor (embeds native CLAP GUI via Cocoa / Win32 / X11)
//==============================================================================
class ClapHostedEditor final : public juce::AudioProcessorEditor
{
public:
    ClapHostedEditor (ClapHostedPluginInstance& ownerInst,
                      const clap_plugin_t* clapPlugin,
                      const clap_plugin_gui_t* guiExtension,
                      const char* windowApi,
                      bool floatingMode = false);
    ~ClapHostedEditor() override;

    void paint (juce::Graphics& g) override;
    void parentHierarchyChanged() override;
    void visibilityChanged() override;
    void resized() override;

    bool handlePluginResizeRequest (uint32_t width, uint32_t height);
    void detachAndDestroyGui();
    bool isGuiCreated() const noexcept { return guiCreated; }

private:
    void tryAttachToPeer();
    double getNativeScale() const noexcept;

    ClapHostedPluginInstance& owner;
    const clap_plugin_t* plugin = nullptr;
    const clap_plugin_gui_t* guiExt = nullptr;
    const char* api = nullptr;
    bool isFloating = false;
    bool guiCreated = false;
    bool guiAttached = false;
    bool guiShown = false;
    bool canResize = false;
    bool inPluginResize = false;
    juce::TextButton raiseFloatingBtn { "Show Window" };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ClapHostedEditor)
};

//==============================================================================
// ClapHostedPluginInstance
//==============================================================================
class ClapHostedPluginInstance final : public juce::AudioPluginInstance
{
public:
    struct PortSpec
    {
        uint32_t channelCount = 2;
        bool isMain = false;
    };

    struct InitialLayout
    {
        BusesProperties buses;
        std::vector<PortSpec> inputPorts;
        std::vector<PortSpec> outputPorts;
    };

    static std::unique_ptr<ClapHostedPluginInstance> create (std::shared_ptr<ClapModuleHandle> moduleHandle,
                                                             const clap_plugin_descriptor_t* desc,
                                                             const juce::File& sourceFile,
                                                             double initialSampleRate,
                                                             int initialBufferSize,
                                                             juce::String& errorOut)
    {
        if (moduleHandle == nullptr || moduleHandle->factory == nullptr
            || moduleHandle->factory->create_plugin == nullptr
            || desc == nullptr || desc->id == nullptr)
        {
            errorOut = "Invalid CLAP plugin descriptor.";
            return {};
        }

        auto aliveGate = std::make_shared<AliveGate>();
        auto* rawHostBox = new HostBridgeBox();
        rawHostBox->aliveGate = aliveGate;
        rawHostBox->mainThreadId = std::this_thread::get_id();

        rawHostBox->host.clap_version = CLAP_VERSION;
        rawHostBox->host.host_data = rawHostBox;
        rawHostBox->host.name = "MegaDelay";
        rawHostBox->host.vendor = "cwmoriarty";
        rawHostBox->host.url = "https://megadelay.com";
       #ifdef MEGADELAY_VERSION_STRING
        rawHostBox->host.version = MEGADELAY_VERSION_STRING;
       #else
        rawHostBox->host.version = "2.0.1";
       #endif
        rawHostBox->host.get_extension = &ClapHostedPluginInstance::hostGetExtension;
        rawHostBox->host.request_restart = &ClapHostedPluginInstance::hostRequestRestart;
        rawHostBox->host.request_process = &ClapHostedPluginInstance::hostRequestProcess;
        rawHostBox->host.request_callback = &ClapHostedPluginInstance::hostRequestCallback;

        const clap_plugin_t* plugin = moduleHandle->factory->create_plugin (moduleHandle->factory, &rawHostBox->host, desc->id);
        if (plugin == nullptr)
        {
            delete rawHostBox;
            errorOut = "CLAP factory failed to create plugin: " + juce::String::fromUTF8 (desc->id);
            return {};
        }

        if (plugin->init == nullptr || ! plugin->init (plugin))
        {
            if (plugin->destroy != nullptr)
                plugin->destroy (plugin);
            delete rawHostBox;
            errorOut = "CLAP plugin->init() failed for " + juce::String::fromUTF8 (desc->id);
            return {};
        }

        InitialLayout layout = queryInitialLayout (plugin);
        const int mainInCh = layout.inputPorts.empty() ? 0 : static_cast<int> (layout.inputPorts[0].channelCount);
        const int mainOutCh = layout.outputPorts.empty() ? 0 : static_cast<int> (layout.outputPorts[0].channelCount);
        auto pd = makePluginDescription (desc, sourceFile, mainInCh, mainOutCh);

        std::unique_ptr<ClapHostedPluginInstance> inst (new ClapHostedPluginInstance (
            std::move (moduleHandle),
            std::unique_ptr<HostBridgeBox> (rawHostBox),
            std::move (aliveGate),
            plugin,
            pd,
            std::move (layout)));

        inst->setRateAndBufferSizeDetails (initialSampleRate > 0.0 ? initialSampleRate : 44100.0,
                                           juce::jmax (64, initialBufferSize));
        return inst;
    }

    ~ClapHostedPluginInstance() override
    {
        if (alive != nullptr)
        {
            const juce::ScopedLock sl (alive->lock);
            alive->alive.store (false, std::memory_order_release);
        }
        if (hostBox != nullptr)
            hostBox->owner.store (nullptr, std::memory_order_release);

        // Stop any registered CLAP timers before tearing down GUI or plugin.
        clearAllTimers();

        if (activeEditor != nullptr)
            activeEditor->detachAndDestroyGui();

        releaseResources();

        if (plugin != nullptr && plugin->destroy != nullptr)
            plugin->destroy (plugin);
        plugin = nullptr;
    }

    void setRestartCallback (std::function<void()> cb)
    {
        if (alive != nullptr)
        {
            const juce::ScopedLock sl (alive->lock);
            onRestartRequested = std::move (cb);
        }
    }

    //--------------------------------------------------------------------------
    // AudioPluginInstance overrides
    //--------------------------------------------------------------------------
    void fillInPluginDescription (juce::PluginDescription& description) const override
    {
        description = pluginDesc;
    }

    const juce::String getName() const override { return pluginDesc.name; }

    bool isBusesLayoutSupported (const BusesLayout& layouts) const override
    {
        if (layouts.inputBuses.size() != static_cast<int> (inputPortSpecs.size())
            || layouts.outputBuses.size() != static_cast<int> (outputPortSpecs.size()))
            return false;

        for (size_t i = 0; i < inputPortSpecs.size(); ++i)
        {
            const auto& bus = layouts.inputBuses[static_cast<int> (i)];
            const int expected = static_cast<int> (inputPortSpecs[i].channelCount);
            if (i == 0)
            {
                if (bus.size() != expected)
                    return false;
            }
            else if (! bus.isDisabled() && bus.size() != expected)
            {
                return false;
            }
        }

        for (size_t i = 0; i < outputPortSpecs.size(); ++i)
        {
            const auto& bus = layouts.outputBuses[static_cast<int> (i)];
            const int expected = static_cast<int> (outputPortSpecs[i].channelCount);
            if (i == 0)
            {
                if (bus.size() != expected)
                    return false;
            }
            else if (! bus.isDisabled() && bus.size() != expected)
            {
                return false;
            }
        }

        return true;
    }

    void prepareToPlay (double sampleRate, int samplesPerBlock) override
    {
        const double sr = sampleRate > 0.0 ? sampleRate : 44100.0;
        const uint32_t maxFrames = static_cast<uint32_t> (juce::jmax (64, samplesPerBlock));

        deactivateIfActive();

        preparedSampleRate = sr;
        preparedMaxFrames = maxFrames;
        allocateAudioBuffers (maxFrames);

        if (plugin != nullptr && plugin->activate != nullptr)
        {
            beingActivated.store (true, std::memory_order_release);
            const bool ok = plugin->activate (plugin, sr, 1u, maxFrames);
            beingActivated.store (false, std::memory_order_release);

            if (ok)
            {
                isActive.store (true, std::memory_order_release);
                isProcessing.store (false, std::memory_order_release);
                steadySampleTime = 0;
                refreshLatencyAndTail();
            }
        }
    }

    void releaseResources() override
    {
        deactivateIfActive();
    }

    void reset() override
    {
        if (plugin != nullptr && plugin->reset != nullptr && isActive.load (std::memory_order_acquire))
        {
            AudioThreadScope scope (this);
            plugin->reset (plugin);
        }
    }

    void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages) override
    {
        juce::ScopedNoDenormals noDenormals;

        const int totalSamples = buffer.getNumSamples();
        if (totalSamples <= 0 || plugin == nullptr || plugin->process == nullptr)
            return;

        if (! isActive.load (std::memory_order_acquire))
        {
            buffer.clear();
            return;
        }

        AudioThreadScope scope (this);

        if (! isProcessing.load (std::memory_order_acquire))
        {
            if (plugin->start_processing != nullptr)
            {
                bool started = false;
                try { started = plugin->start_processing (plugin); } catch (...) { started = false; }
                if (! started)
                {
                    buffer.clear();
                    return;
                }
            }
            isProcessing.store (true, std::memory_order_release);
        }

        size_t mainInIdx = 0;
        for (size_t p = 0; p < inputPortSpecs.size(); ++p)
        {
            if (inputPortSpecs[p].isMain) { mainInIdx = p; break; }
        }
        size_t mainOutIdx = 0;
        for (size_t p = 0; p < outputPortSpecs.size(); ++p)
        {
            if (outputPortSpecs[p].isMain) { mainOutIdx = p; break; }
        }

        const uint32_t chunkCap = juce::jmax (1u, preparedMaxFrames);
        int sampleOffset = 0;
        bool pushedParamChanges = false;

        while (sampleOffset < totalSamples)
        {
            const uint32_t chunkFrames = static_cast<uint32_t> (
                juce::jmin (totalSamples - sampleOffset, static_cast<int> (chunkCap)));

            // 1. Copy input audio from JUCE buffer into pre-allocated CLAP input ports.
            const int juceInCh = buffer.getNumChannels();
            for (size_t p = 0; p < inputPortBuffers.size(); ++p)
            {
                auto& portBuf = inputPortBuffers[p];
                const int portCh = portBuf.getNumChannels();
                for (int ch = 0; ch < portCh; ++ch)
                {
                    float* dst = portBuf.getWritePointer (ch);
                    if (p == mainInIdx && ch < juceInCh)
                    {
                        std::memcpy (dst, buffer.getReadPointer (ch) + sampleOffset, chunkFrames * sizeof (float));
                    }
                    else if (p == mainInIdx && juceInCh == 1)
                    {
                        std::memcpy (dst, buffer.getReadPointer (0) + sampleOffset, chunkFrames * sizeof (float));
                    }
                    else
                    {
                        std::memset (dst, 0, chunkFrames * sizeof (float));
                    }
                }
                clapInputs[p].channel_count = static_cast<uint32_t> (portCh);
                clapInputs[p].latency = 0;
                clapInputs[p].constant_mask = 0;
            }

            // 2. Zero pre-allocated CLAP output ports.
            for (size_t p = 0; p < outputPortBuffers.size(); ++p)
            {
                auto& portBuf = outputPortBuffers[p];
                const int portCh = portBuf.getNumChannels();
                for (int ch = 0; ch < portCh; ++ch)
                    std::memset (portBuf.getWritePointer (ch), 0, chunkFrames * sizeof (float));
                clapOutputs[p].channel_count = static_cast<uint32_t> (portCh);
                clapOutputs[p].latency = 0;
                clapOutputs[p].constant_mask = 0;
            }

            // 3. Gather parameter & MIDI input events (zero allocations; preserve overflow dirty params for next chunk).
            inputEventList.clear();

            if (! pushedParamChanges && anyParamDirty.exchange (false, std::memory_order_acq_rel))
            {
                bool overflowed = false;
                for (auto* param : hostedParams)
                {
                    if (inputEventList.count + 2u > inputEventList.slots.size())
                    {
                        overflowed = true;
                        break;
                    }
                    double plainVal = 0.0;
                    if (param->consumeDirtyForAudio (plainVal))
                        inputEventList.pushParamValue (0u, param->getClapId(), param->getCookie(), plainVal);
                    double modAmount = 0.0;
                    if (param->consumeModDirtyForAudio (modAmount))
                        inputEventList.pushParamMod (0u, param->getClapId(), param->getCookie(), modAmount);
                }
                if (overflowed)
                    anyParamDirty.store (true, std::memory_order_release);
                else
                    pushedParamChanges = true;
            }

            if (! midiMessages.isEmpty())
            {
                for (const auto metadata : midiMessages)
                {
                    const int pos = metadata.samplePosition;
                    if (pos >= sampleOffset && pos < sampleOffset + static_cast<int> (chunkFrames))
                    {
                        const auto msg = metadata.getMessage();
                        if (msg.getRawDataSize() > 0 && msg.getRawDataSize() <= 3)
                        {
                            inputEventList.pushMidi (static_cast<uint32_t> (pos - sampleOffset),
                                                     msg.getRawData(),
                                                     msg.getRawDataSize());
                        }
                    }
                }
            }

            inputEventList.sortByTime();
            const clap_input_events_t inEv = inputEventList.makeClapList();
            const clap_output_events_t outEv = makeOutputEventList();

            // 4. Populate transport info when host provides a PlayHead.
            clap_event_transport_t transport {};
            const clap_event_transport_t* transportPtr = fillTransport (transport);

            clap_process_t proc {};
            proc.steady_time = steadySampleTime;
            proc.frames_count = chunkFrames;
            proc.transport = transportPtr;
            proc.audio_inputs = clapInputs.empty() ? nullptr : clapInputs.data();
            proc.audio_outputs = clapOutputs.empty() ? nullptr : clapOutputs.data();
            proc.audio_inputs_count = static_cast<uint32_t> (clapInputs.size());
            proc.audio_outputs_count = static_cast<uint32_t> (clapOutputs.size());
            proc.in_events = &inEv;
            proc.out_events = &outEv;

            clap_process_status status = CLAP_PROCESS_ERROR;
            try { status = plugin->process (plugin, &proc); } catch (...) { status = CLAP_PROCESS_ERROR; }
            steadySampleTime += static_cast<int64_t> (chunkFrames);

            // 5. Copy main output port back to JUCE buffer.
            if (status == CLAP_PROCESS_ERROR || outputPortBuffers.empty())
            {
                for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
                    std::memset (buffer.getWritePointer (ch) + sampleOffset, 0, chunkFrames * sizeof (float));
            }
            else
            {
                const auto& mainOut = outputPortBuffers[mainOutIdx];
                const int outCh = mainOut.getNumChannels();
                const int dstCh = buffer.getNumChannels();
                for (int ch = 0; ch < dstCh; ++ch)
                {
                    float* dst = buffer.getWritePointer (ch) + sampleOffset;
                    if (ch < outCh)
                    {
                        std::memcpy (dst, mainOut.getReadPointer (ch), chunkFrames * sizeof (float));
                    }
                    else if (outCh == 1)
                    {
                        std::memcpy (dst, mainOut.getReadPointer (0), chunkFrames * sizeof (float));
                    }
                    else
                    {
                        std::memset (dst, 0, chunkFrames * sizeof (float));
                    }
                }
            }

            sampleOffset += static_cast<int> (chunkFrames);
        }
    }

    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }

    double getTailLengthSeconds() const override
    {
        return cachedTailSeconds.load (std::memory_order_acquire);
    }

    bool hasEditor() const override { return true; }

    juce::AudioProcessorEditor* createEditor() override
    {
        auto tryCreateNative = [this] (const char* api, bool floating) -> juce::AudioProcessorEditor*
        {
            auto ed = std::make_unique<ClapHostedEditor> (*this, plugin, guiExt, api, floating);
            if (! ed->isGuiCreated())
                return nullptr;
            activeEditor = ed.get();
            return ed.release();
        };

        if (guiExt != nullptr && plugin != nullptr && guiExt->is_api_supported != nullptr)
        {
           #if JUCE_LINUX
            const bool waylandSession = juce::SystemStats::getEnvironmentVariable ("WAYLAND_DISPLAY", {}).isNotEmpty();
            const bool hasX11Display  = juce::SystemStats::getEnvironmentVariable ("DISPLAY", {}).isNotEmpty();

            if ((! waylandSession || hasX11Display) && guiExt->is_api_supported (plugin, CLAP_WINDOW_API_X11, false))
                if (auto* ed = tryCreateNative (CLAP_WINDOW_API_X11, false))
                    return ed;
            // Wayland / non-embeddable X11 fallback: launch CLAP floating window if supported.
            for (const char* floatApi : { CLAP_WINDOW_API_WAYLAND, CLAP_WINDOW_API_X11, "" })
                if (guiExt->is_api_supported (plugin, floatApi, true))
                    if (auto* ed = tryCreateNative (floatApi, true))
                        return ed;
           #else
            const char* api = getNativeGuiApi();
            if (api != nullptr && guiExt->is_api_supported (plugin, api, false))
                if (auto* ed = tryCreateNative (api, false))
                    return ed;
            for (const char* floatApi : { api != nullptr ? api : "", "" })
                if (guiExt->is_api_supported (plugin, floatApi, true))
                    if (auto* ed = tryCreateNative (floatApi, true))
                        return ed;
           #endif
        }
        return new juce::GenericAudioProcessorEditor (*this);
    }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override
    {
        destData.reset();
        if (plugin == nullptr || stateExt == nullptr || stateExt->save == nullptr)
            return;

        struct WriteCtx
        {
            std::vector<uint8_t> bytes;
            bool overflowed = false;
        } ctx;

        clap_ostream_t ostream {};
        ostream.ctx = &ctx;
        ostream.write = [] (const clap_ostream_t* s, const void* buffer, uint64_t size) -> int64_t
        {
            try
            {
                auto* c = static_cast<WriteCtx*> (s->ctx);
                if (c == nullptr || (size > 0 && buffer == nullptr))
                    return -1;
                if (size == 0)
                    return 0;
                if (size > kMaxClapStateBytes || c->bytes.size() > kMaxClapStateBytes - static_cast<size_t> (size))
                {
                    c->overflowed = true;
                    return -1;
                }
                const auto* src = static_cast<const uint8_t*> (buffer);
                c->bytes.insert (c->bytes.end(), src, src + static_cast<size_t> (size));
                return static_cast<int64_t> (size);
            }
            catch (...)
            {
                return -1;
            }
        };

        if (stateExt->save (plugin, &ostream) && ! ctx.overflowed && ! ctx.bytes.empty())
            destData.append (ctx.bytes.data(), ctx.bytes.size());
    }

    void setStateInformation (const void* data, int sizeInBytes) override
    {
        if (plugin == nullptr || stateExt == nullptr || stateExt->load == nullptr
            || data == nullptr || sizeInBytes <= 0
            || static_cast<size_t> (sizeInBytes) > kMaxClapStateBytes)
            return;

        struct ReadCtx
        {
            const uint8_t* ptr = nullptr;
            size_t total = 0;
            size_t pos = 0;
        } ctx { static_cast<const uint8_t*> (data), static_cast<size_t> (sizeInBytes), 0u };

        clap_istream_t istream {};
        istream.ctx = &ctx;
        istream.read = [] (const clap_istream_t* s, void* buffer, uint64_t size) -> int64_t
        {
            auto* c = static_cast<ReadCtx*> (s->ctx);
            if (c == nullptr || (size > 0 && buffer == nullptr))
                return -1;
            if (c->pos >= c->total)
                return 0;
            const size_t avail = c->total - c->pos;
            const size_t toCopy = static_cast<size_t> (std::min<uint64_t> (size, avail));
            if (toCopy > 0)
            {
                std::memcpy (buffer, c->ptr + c->pos, toCopy);
                c->pos += toCopy;
            }
            return static_cast<int64_t> (toCopy);
        };

        if (stateExt->load (plugin, &istream))
            rescanParamValues (true);
    }

    //--------------------------------------------------------------------------
    // Helpers used by ClapHostedParameter & ClapHostedEditor
    //--------------------------------------------------------------------------
    void markParamDirty() noexcept
    {
        anyParamDirty.store (true, std::memory_order_release);

        // If the plugin is deactivated and we're on the main thread, flush immediately.
        if (! isActive.load (std::memory_order_acquire)
            && gClapCurrentAudioInstance != this
            && isCurrentlyMainThread())
        {
            flushParamsInactive();
        }
    }

    juce::String formatParamValue (clap_id paramId, double plainVal) const
    {
        if (plugin != nullptr && paramsExt != nullptr && paramsExt->value_to_text != nullptr
            && isCurrentlyMainThread())
        {
            char buf[128] {};
            if (paramsExt->value_to_text (plugin, paramId, plainVal, buf, sizeof (buf)))
                return safeStringFromFixedUtf8 (buf);
        }
        return juce::String (plainVal, 3);
    }

    bool parseParamText (clap_id paramId, const juce::String& text, double& outPlain) const
    {
        if (plugin != nullptr && paramsExt != nullptr && paramsExt->text_to_value != nullptr
            && isCurrentlyMainThread())
        {
            double parsed = 0.0;
            if (paramsExt->text_to_value (plugin, paramId, text.toRawUTF8(), &parsed) && std::isfinite (parsed))
            {
                outPlain = parsed;
                return true;
            }
        }
        return false;
    }

    void clearActiveEditorIfMatches (ClapHostedEditor* ed) noexcept
    {
        if (activeEditor == ed)
            activeEditor = nullptr;
    }

private:
    struct AliveGate
    {
        juce::CriticalSection lock;
        std::atomic<bool> alive { true };
    };

    struct HostBridgeBox
    {
        clap_host_t host {};
        std::atomic<ClapHostedPluginInstance*> owner { nullptr };
        std::shared_ptr<AliveGate> aliveGate;
        std::thread::id mainThreadId;
    };

    class ClapTimerEntry final : private juce::Timer
    {
    public:
        ClapTimerEntry (ClapHostedPluginInstance& o, clap_id id, uint32_t periodMs)
            : owner (o), timerId (id)
        {
            startTimer (static_cast<int> (juce::jlimit (10u, 60000u, periodMs)));
        }

        ~ClapTimerEntry() override
        {
            stopTimer();
        }

        void cancel() { stopTimer(); }

    private:
        void timerCallback() override
        {
            owner.fireClapTimer (timerId);
        }

        ClapHostedPluginInstance& owner;
        clap_id timerId;
    };

    static const char* getNativeGuiApi() noexcept
    {
       #if JUCE_MAC
        return CLAP_WINDOW_API_COCOA;
       #elif JUCE_WINDOWS
        return CLAP_WINDOW_API_WIN32;
       #elif JUCE_LINUX
        return CLAP_WINDOW_API_X11;
       #else
        return nullptr;
       #endif
    }

    static juce::AudioChannelSet channelSetForCount (uint32_t count)
    {
        if (count == 0) return juce::AudioChannelSet::disabled();
        if (count == 1) return juce::AudioChannelSet::mono();
        if (count == 2) return juce::AudioChannelSet::stereo();
        return juce::AudioChannelSet::discreteChannels (static_cast<int> (count));
    }

    static InitialLayout queryInitialLayout (const clap_plugin_t* p)
    {
        InitialLayout layout;
        const auto* audioPorts = (p != nullptr && p->get_extension != nullptr)
                                     ? static_cast<const clap_plugin_audio_ports_t*> (p->get_extension (p, CLAP_EXT_AUDIO_PORTS))
                                     : nullptr;

        if (audioPorts != nullptr && audioPorts->count != nullptr && audioPorts->get != nullptr)
        {
            const uint32_t nIn = std::min (audioPorts->count (p, true), kMaxClapPorts);
            for (uint32_t i = 0; i < nIn; ++i)
            {
                clap_audio_port_info_t info {};
                if (audioPorts->get (p, i, true, &info) && info.channel_count > 0 && info.channel_count <= kMaxClapChannelsPerPort)
                {
                    const juce::String name = info.name[0] != '\0' ? safeStringFromFixedUtf8 (info.name)
                                                                   : ("Input " + juce::String (i + 1));
                    layout.buses = layout.buses.withInput (name, channelSetForCount (info.channel_count), i == 0);
                    layout.inputPorts.push_back ({ info.channel_count, (info.flags & CLAP_AUDIO_PORT_IS_MAIN) != 0 || i == 0 });
                }
            }

            const uint32_t nOut = std::min (audioPorts->count (p, false), kMaxClapPorts);
            for (uint32_t i = 0; i < nOut; ++i)
            {
                clap_audio_port_info_t info {};
                if (audioPorts->get (p, i, false, &info) && info.channel_count > 0 && info.channel_count <= kMaxClapChannelsPerPort)
                {
                    const juce::String name = info.name[0] != '\0' ? safeStringFromFixedUtf8 (info.name)
                                                                   : ("Output " + juce::String (i + 1));
                    layout.buses = layout.buses.withOutput (name, channelSetForCount (info.channel_count), i == 0);
                    layout.outputPorts.push_back ({ info.channel_count, (info.flags & CLAP_AUDIO_PORT_IS_MAIN) != 0 || i == 0 });
                }
            }
        }

        if (layout.inputPorts.empty() && layout.outputPorts.empty())
        {
            layout.buses = BusesProperties()
                               .withInput ("Input", juce::AudioChannelSet::stereo(), true)
                               .withOutput ("Output", juce::AudioChannelSet::stereo(), true);
            layout.inputPorts.push_back ({ 2u, true });
            layout.outputPorts.push_back ({ 2u, true });
        }

        return layout;
    }

    ClapHostedPluginInstance (std::shared_ptr<ClapModuleHandle> moduleHandle,
                              std::unique_ptr<HostBridgeBox> bridgeBox,
                              std::shared_ptr<AliveGate> aliveGate,
                              const clap_plugin_t* initializedPlugin,
                              const juce::PluginDescription& desc,
                              InitialLayout layout)
        : AudioPluginInstance (layout.buses),
          module (std::move (moduleHandle)),
          hostBox (std::move (bridgeBox)),
          alive (std::move (aliveGate)),
          plugin (initializedPlugin),
          pluginDesc (desc),
          inputPortSpecs (std::move (layout.inputPorts)),
          outputPortSpecs (std::move (layout.outputPorts))
    {
        hostBox->owner.store (this, std::memory_order_release);

        if (plugin != nullptr && plugin->get_extension != nullptr)
        {
            paramsExt = static_cast<const clap_plugin_params_t*> (plugin->get_extension (plugin, CLAP_EXT_PARAMS));
            stateExt = static_cast<const clap_plugin_state_t*> (plugin->get_extension (plugin, CLAP_EXT_STATE));
            latencyExt = static_cast<const clap_plugin_latency_t*> (plugin->get_extension (plugin, CLAP_EXT_LATENCY));
            tailExt = static_cast<const clap_plugin_tail_t*> (plugin->get_extension (plugin, CLAP_EXT_TAIL));
            guiExt = static_cast<const clap_plugin_gui_t*> (plugin->get_extension (plugin, CLAP_EXT_GUI));
            timerExt = static_cast<const clap_plugin_timer_support_t*> (plugin->get_extension (plugin, CLAP_EXT_TIMER_SUPPORT));
        }

        populateInitialParameters();
    }

    void populateInitialParameters()
    {
        if (plugin == nullptr || paramsExt == nullptr || paramsExt->count == nullptr || paramsExt->get_info == nullptr)
            return;

        const uint32_t count = std::min (paramsExt->count (plugin), kMaxClapParams);
        hostedParams.reserve (count);

        for (uint32_t i = 0; i < count; ++i)
        {
            clap_param_info_t info {};
            if (! paramsExt->get_info (plugin, i, &info))
                continue;

            double curVal = info.default_value;
            if (paramsExt->get_value != nullptr)
            {
                double queried = 0.0;
                if (paramsExt->get_value (plugin, info.id, &queried) && std::isfinite (queried))
                    curVal = queried;
            }

            auto paramPtr = std::make_unique<ClapHostedParameter> (*this, info, curVal);
            auto* p = paramPtr.get();
            hostedParams.push_back (p);
            paramById[info.id] = p;
            addHostedParameter (std::move (paramPtr));
        }
    }

    void rescanParamValues (bool notifyListeners)
    {
        if (plugin == nullptr || paramsExt == nullptr || paramsExt->get_value == nullptr)
            return;

        for (auto* p : hostedParams)
        {
            double val = 0.0;
            if (paramsExt->get_value (plugin, p->getClapId(), &val) && std::isfinite (val))
                p->updatePlainFromPlugin (val, notifyListeners);
        }
    }

    void rescanParamInfo()
    {
        if (plugin == nullptr || paramsExt == nullptr || paramsExt->count == nullptr || paramsExt->get_info == nullptr)
            return;

        const uint32_t count = std::min (paramsExt->count (plugin), kMaxClapParams);
        for (uint32_t i = 0; i < count; ++i)
        {
            clap_param_info_t info {};
            if (! paramsExt->get_info (plugin, i, &info))
                continue;
            if (auto it = paramById.find (info.id); it != paramById.end())
                it->second->updateDisplayInfo (info);
        }
    }

    void flushParamsInactive()
    {
        if (plugin == nullptr || paramsExt == nullptr || paramsExt->flush == nullptr
            || isActive.load (std::memory_order_acquire))
            return;

        inputEventList.clear();
        if (anyParamDirty.exchange (false, std::memory_order_acq_rel))
        {
            for (auto* param : hostedParams)
            {
                double plainVal = 0.0;
                if (param->consumeDirtyForAudio (plainVal))
                    inputEventList.pushParamValue (0u, param->getClapId(), param->getCookie(), plainVal);
                double modAmount = 0.0;
                if (param->consumeModDirtyForAudio (modAmount))
                    inputEventList.pushParamMod (0u, param->getClapId(), param->getCookie(), modAmount);
            }
        }

        const clap_input_events_t inEv = inputEventList.makeClapList();
        const clap_output_events_t outEv = makeOutputEventList();
        paramsExt->flush (plugin, &inEv, &outEv);
    }

    void allocateAudioBuffers (uint32_t maxFrames)
    {
        inputPortBuffers.clear();
        inputPortPtrs.clear();
        clapInputs.clear();

        inputPortBuffers.reserve (inputPortSpecs.size());
        inputPortPtrs.reserve (inputPortSpecs.size());
        clapInputs.reserve (inputPortSpecs.size());

        for (const auto& spec : inputPortSpecs)
        {
            const int ch = juce::jmax (1, static_cast<int> (spec.channelCount));
            inputPortBuffers.emplace_back (ch, static_cast<int> (maxFrames));
            inputPortBuffers.back().clear();
            std::vector<float*> ptrs (static_cast<size_t> (ch));
            for (int c = 0; c < ch; ++c)
                ptrs[static_cast<size_t> (c)] = inputPortBuffers.back().getWritePointer (c);
            inputPortPtrs.push_back (std::move (ptrs));

            clap_audio_buffer_t ab {};
            ab.data32 = inputPortPtrs.back().data();
            ab.data64 = nullptr;
            ab.channel_count = static_cast<uint32_t> (ch);
            ab.latency = 0;
            ab.constant_mask = 0;
            clapInputs.push_back (ab);
        }

        outputPortBuffers.clear();
        outputPortPtrs.clear();
        clapOutputs.clear();

        outputPortBuffers.reserve (outputPortSpecs.size());
        outputPortPtrs.reserve (outputPortSpecs.size());
        clapOutputs.reserve (outputPortSpecs.size());

        for (const auto& spec : outputPortSpecs)
        {
            const int ch = juce::jmax (1, static_cast<int> (spec.channelCount));
            outputPortBuffers.emplace_back (ch, static_cast<int> (maxFrames));
            outputPortBuffers.back().clear();
            std::vector<float*> ptrs (static_cast<size_t> (ch));
            for (int c = 0; c < ch; ++c)
                ptrs[static_cast<size_t> (c)] = outputPortBuffers.back().getWritePointer (c);
            outputPortPtrs.push_back (std::move (ptrs));

            clap_audio_buffer_t ab {};
            ab.data32 = outputPortPtrs.back().data();
            ab.data64 = nullptr;
            ab.channel_count = static_cast<uint32_t> (ch);
            ab.latency = 0;
            ab.constant_mask = 0;
            clapOutputs.push_back (ab);
        }
    }

    void deactivateIfActive()
    {
        if (plugin == nullptr || ! isActive.load (std::memory_order_acquire))
            return;

        if (isProcessing.exchange (false, std::memory_order_acq_rel))
        {
            if (plugin->stop_processing != nullptr)
            {
                AudioThreadScope scope (this);
                plugin->stop_processing (plugin);
            }
        }

        if (plugin->deactivate != nullptr)
            plugin->deactivate (plugin);

        isActive.store (false, std::memory_order_release);
    }

    void refreshTailOnly() noexcept
    {
        if (plugin != nullptr && tailExt != nullptr && tailExt->get != nullptr)
        {
            const uint32_t tailSamples = tailExt->get (plugin);
            if (tailSamples >= static_cast<uint32_t> (std::numeric_limits<int32_t>::max()))
                cachedTailSeconds.store (std::numeric_limits<double>::infinity(), std::memory_order_release);
            else if (preparedSampleRate > 0.0)
                cachedTailSeconds.store (static_cast<double> (tailSamples) / preparedSampleRate, std::memory_order_release);
        }
    }

    void refreshLatencyAndTail()
    {
        if (plugin == nullptr)
            return;

        if (latencyExt != nullptr && latencyExt->get != nullptr
            && (isActive.load (std::memory_order_acquire) || beingActivated.load (std::memory_order_acquire)))
        {
            const uint32_t lat = latencyExt->get (plugin);
            const int clamped = static_cast<int> (std::min<uint32_t> (lat, static_cast<uint32_t> (std::numeric_limits<int>::max())));
            if (clamped != getLatencySamples())
                setLatencySamples (clamped);
        }

        refreshTailOnly();
    }

    const clap_event_transport_t* fillTransport (clap_event_transport_t& tr) const
    {
        auto* ph = getPlayHead();
        if (ph == nullptr)
            return nullptr;
        const auto posOpt = ph->getPosition();
        if (! posOpt.hasValue())
            return nullptr;

        const auto& pos = *posOpt;
        std::memset (&tr, 0, sizeof (tr));
        tr.header.size = sizeof (clap_event_transport_t);
        tr.header.time = 0;
        tr.header.space_id = CLAP_CORE_EVENT_SPACE_ID;
        tr.header.type = CLAP_EVENT_TRANSPORT;
        tr.header.flags = 0;

        if (pos.getIsPlaying())   tr.flags |= CLAP_TRANSPORT_IS_PLAYING;
        if (pos.getIsRecording()) tr.flags |= CLAP_TRANSPORT_IS_RECORDING;
        if (pos.getIsLooping())   tr.flags |= CLAP_TRANSPORT_IS_LOOP_ACTIVE;

        if (const auto bpm = pos.getBpm(); bpm.hasValue() && std::isfinite (*bpm) && *bpm > 0.0)
        {
            tr.flags |= CLAP_TRANSPORT_HAS_TEMPO;
            tr.tempo = *bpm;
        }
        if (const auto ppq = pos.getPpqPosition(); ppq.hasValue() && std::isfinite (*ppq))
        {
            tr.flags |= CLAP_TRANSPORT_HAS_BEATS_TIMELINE;
            tr.song_pos_beats = static_cast<clap_beattime> (std::llround (juce::jlimit (-1.0e8, 1.0e8, *ppq) * static_cast<double> (CLAP_BEATTIME_FACTOR)));
        }
        if (const auto sec = pos.getTimeInSeconds(); sec.hasValue() && std::isfinite (*sec))
        {
            tr.flags |= CLAP_TRANSPORT_HAS_SECONDS_TIMELINE;
            tr.song_pos_seconds = static_cast<clap_sectime> (std::llround (juce::jlimit (-1.0e8, 1.0e8, *sec) * static_cast<double> (CLAP_SECTIME_FACTOR)));
        }
        if (const auto ts = pos.getTimeSignature(); ts.hasValue())
        {
            tr.flags |= CLAP_TRANSPORT_HAS_TIME_SIGNATURE;
            tr.tsig_num = static_cast<uint16_t> (juce::jmax (1, ts->numerator));
            tr.tsig_denom = static_cast<uint16_t> (juce::jmax (1, ts->denominator));
        }
        if (const auto barStart = pos.getPpqPositionOfLastBarStart(); barStart.hasValue() && std::isfinite (*barStart))
            tr.bar_start = static_cast<clap_beattime> (std::llround (juce::jlimit (-1.0e8, 1.0e8, *barStart) * static_cast<double> (CLAP_BEATTIME_FACTOR)));
        if (const auto barNum = pos.getBarCount(); barNum.hasValue())
            tr.bar_number = static_cast<int32_t> (*barNum);
        if (const auto loopPts = pos.getLoopPoints(); loopPts.hasValue()
            && std::isfinite (loopPts->ppqStart) && std::isfinite (loopPts->ppqEnd))
        {
            tr.loop_start_beats = static_cast<clap_beattime> (std::llround (juce::jlimit (-1.0e8, 1.0e8, loopPts->ppqStart) * static_cast<double> (CLAP_BEATTIME_FACTOR)));
            tr.loop_end_beats = static_cast<clap_beattime> (std::llround (juce::jlimit (-1.0e8, 1.0e8, loopPts->ppqEnd) * static_cast<double> (CLAP_BEATTIME_FACTOR)));
        }

        return &tr;
    }

    clap_output_events_t makeOutputEventList() noexcept
    {
        clap_output_events_t list {};
        list.ctx = this;
        list.try_push = [] (const clap_output_events_t* l, const clap_event_header_t* ev) -> bool
        {
            auto* self = static_cast<ClapHostedPluginInstance*> (l->ctx);
            if (self == nullptr || ev == nullptr)
                return false;
            if (ev->space_id == CLAP_CORE_EVENT_SPACE_ID && ev->type == CLAP_EVENT_PARAM_VALUE
                && ev->size >= sizeof (clap_event_param_value_t))
            {
                const auto* pv = reinterpret_cast<const clap_event_param_value_t*> (ev);
                if (auto it = self->paramById.find (pv->param_id); it != self->paramById.end())
                    it->second->updatePlainFromPlugin (pv->value, false);
            }
            return true;
        };
        return list;
    }

    bool isCurrentlyMainThread() const noexcept
    {
        if (auto* mm = juce::MessageManager::getInstanceWithoutCreating())
            return mm->isThisTheMessageThread();
        return hostBox != nullptr && std::this_thread::get_id() == hostBox->mainThreadId;
    }

    void fireClapTimer (clap_id timerId)
    {
        if (plugin != nullptr && timerExt != nullptr && timerExt->on_timer != nullptr
            && alive != nullptr && alive->alive.load (std::memory_order_acquire))
        {
            ++timerCallbackDepth;
            try
            {
                timerExt->on_timer (plugin, timerId);
            }
            catch (...) {}
            --timerCallbackDepth;

            if (timerCallbackDepth == 0 && ! pendingUnregisterTimers.empty())
            {
                auto toErase = std::move (pendingUnregisterTimers);
                pendingUnregisterTimers.clear();
                for (const auto id : toErase)
                    timers.erase (id);
            }
        }
    }

    void clearAllTimers()
    {
        pendingUnregisterTimers.clear();
        timers.clear();
    }

    void dispatchOnMainThread (std::function<void (ClapHostedPluginInstance&)> fn)
    {
        auto gate = alive;
        auto* self = this;
        if (gate == nullptr)
            return;
        if (auto* mm = juce::MessageManager::getInstanceWithoutCreating())
        {
            mm->callAsync ([gate, self, func = std::move (fn)]
            {
                const juce::ScopedLock sl (gate->lock);
                if (gate->alive.load (std::memory_order_acquire))
                    func (*self);
            });
        }
    }

    //--------------------------------------------------------------------------
    // CLAP Host Callbacks & Host Extensions
    //--------------------------------------------------------------------------
    static ClapHostedPluginInstance* fromHost (const clap_host_t* h) noexcept
    {
        if (h == nullptr || h->host_data == nullptr)
            return nullptr;
        auto* box = static_cast<HostBridgeBox*> (h->host_data);
        if (box->aliveGate != nullptr && ! box->aliveGate->alive.load (std::memory_order_acquire))
            return nullptr;
        return box->owner.load (std::memory_order_acquire);
    }

    static const void* CLAP_ABI hostGetExtension (const clap_host_t* host, const char* extId)
    {
        if (extId == nullptr)
            return nullptr;

        if (std::strcmp (extId, CLAP_EXT_THREAD_CHECK) == 0)
        {
            static const clap_host_thread_check_t kThreadCheck {
                [] (const clap_host_t* h) -> bool
                {
                    if (auto* self = fromHost (h))
                        return self->isCurrentlyMainThread();
                    if (auto* mm = juce::MessageManager::getInstanceWithoutCreating())
                        return mm->isThisTheMessageThread();
                    return true;
                },
                [] (const clap_host_t* h) -> bool
                {
                    if (auto* self = fromHost (h))
                        return gClapCurrentAudioInstance == self;
                    return false;
                }
            };
            return &kThreadCheck;
        }

        if (std::strcmp (extId, CLAP_EXT_PARAMS) == 0)
        {
            static const clap_host_params_t kHostParams {
                [] (const clap_host_t* h, clap_param_rescan_flags flags)
                {
                    try
                    {
                        auto* self = fromHost (h);
                        if (self == nullptr)
                            return;
                        if ((flags & CLAP_PARAM_RESCAN_INFO) != 0 || (flags & CLAP_PARAM_RESCAN_ALL) != 0)
                            self->rescanParamInfo();
                        if ((flags & CLAP_PARAM_RESCAN_VALUES) != 0 || (flags & CLAP_PARAM_RESCAN_ALL) != 0)
                            self->rescanParamValues (true);
                    }
                    catch (...) {}
                },
                [] (const clap_host_t*, clap_id, clap_param_clear_flags) {},
                [] (const clap_host_t* h)
                {
                    try
                    {
                        if (auto* self = fromHost (h))
                        {
                            self->dispatchOnMainThread ([] (ClapHostedPluginInstance& inst)
                            {
                                inst.flushParamsInactive();
                            });
                        }
                    }
                    catch (...) {}
                }
            };
            return &kHostParams;
        }

        if (std::strcmp (extId, CLAP_EXT_LATENCY) == 0)
        {
            static const clap_host_latency_t kHostLatency {
                [] (const clap_host_t* h)
                {
                    try
                    {
                        if (auto* self = fromHost (h))
                        {
                            if (self->isCurrentlyMainThread())
                                self->refreshLatencyAndTail();
                            else
                                self->dispatchOnMainThread ([] (ClapHostedPluginInstance& inst)
                                {
                                    inst.refreshLatencyAndTail();
                                });
                        }
                    }
                    catch (...) {}
                }
            };
            return &kHostLatency;
        }

        if (std::strcmp (extId, CLAP_EXT_TAIL) == 0)
        {
            static const clap_host_tail_t kHostTail {
                [] (const clap_host_t* h)
                {
                    // Per CLAP spec clap_host_tail::changed is [audio-thread]: never call main-thread latencyExt->get here.
                    if (auto* self = fromHost (h))
                        self->refreshTailOnly();
                }
            };
            return &kHostTail;
        }

        if (std::strcmp (extId, CLAP_EXT_STATE) == 0)
        {
            static const clap_host_state_t kHostState {
                [] (const clap_host_t*) {}
            };
            return &kHostState;
        }

        if (std::strcmp (extId, CLAP_EXT_AUDIO_PORTS) == 0)
        {
            static const clap_host_audio_ports_t kHostAudioPorts {
                [] (const clap_host_t*, uint32_t flag) -> bool
                {
                    return flag == CLAP_AUDIO_PORTS_RESCAN_NAMES;
                },
                [] (const clap_host_t*, uint32_t) {}
            };
            return &kHostAudioPorts;
        }

        if (std::strcmp (extId, CLAP_EXT_TIMER_SUPPORT) == 0)
        {
            static const clap_host_timer_support_t kHostTimer {
                [] (const clap_host_t* h, uint32_t periodMs, clap_id* outTimerId) -> bool
                {
                    try
                    {
                        auto* self = fromHost (h);
                        if (self == nullptr || outTimerId == nullptr || ! self->isCurrentlyMainThread())
                            return false;
                        const clap_id id = self->nextTimerId++;
                        self->timers[id] = std::make_unique<ClapTimerEntry> (*self, id, periodMs);
                        *outTimerId = id;
                        return true;
                    }
                    catch (...) { return false; }
                },
                [] (const clap_host_t* h, clap_id timerId) -> bool
                {
                    try
                    {
                        auto* self = fromHost (h);
                        if (self == nullptr || ! self->isCurrentlyMainThread())
                            return false;
                        auto it = self->timers.find (timerId);
                        if (it == self->timers.end())
                            return false;
                        // Defer erasing ClapTimerEntry if called re-entrantly from inside on_timer() to prevent UAF.
                        if (self->timerCallbackDepth > 0)
                        {
                            it->second->cancel();
                            self->pendingUnregisterTimers.push_back (timerId);
                            return true;
                        }
                        self->timers.erase (it);
                        return true;
                    }
                    catch (...) { return false; }
                }
            };
            return &kHostTimer;
        }

        if (std::strcmp (extId, CLAP_EXT_GUI) == 0)
        {
            static const clap_host_gui_t kHostGui {
                [] (const clap_host_t*) {},
                [] (const clap_host_t* h, uint32_t width, uint32_t height) -> bool
                {
                    try
                    {
                        auto* self = fromHost (h);
                        if (self == nullptr)
                            return false;
                        if (self->isCurrentlyMainThread())
                            return self->activeEditor != nullptr && self->activeEditor->handlePluginResizeRequest (width, height);
                        self->dispatchOnMainThread ([width, height] (ClapHostedPluginInstance& inst)
                        {
                            if (inst.activeEditor != nullptr)
                                inst.activeEditor->handlePluginResizeRequest (width, height);
                        });
                        return true;
                    }
                    catch (...) { return false; }
                },
                [] (const clap_host_t*) -> bool { return true; },
                [] (const clap_host_t*) -> bool { return false; },
                [] (const clap_host_t* h, bool /*wasDestroyed*/)
                {
                    try
                    {
                        if (auto* self = fromHost (h))
                        {
                            self->dispatchOnMainThread ([] (ClapHostedPluginInstance& inst)
                            {
                                if (inst.activeEditor != nullptr)
                                    inst.activeEditor->detachAndDestroyGui();
                            });
                        }
                    }
                    catch (...) {}
                }
            };
            return &kHostGui;
        }

        (void) host;
        return nullptr;
    }

    static void CLAP_ABI hostRequestRestart (const clap_host_t* host)
    {
        try
        {
            if (auto* self = fromHost (host))
            {
                self->dispatchOnMainThread ([] (ClapHostedPluginInstance& inst)
                {
                    // Route restart through HostedSlot::prepare() (parks handle & drains audio readers) when hosted.
                    if (inst.onRestartRequested != nullptr)
                        inst.onRestartRequested();
                    else if (inst.isActive.load (std::memory_order_acquire) && inst.preparedSampleRate > 0.0)
                        inst.prepareToPlay (inst.preparedSampleRate, static_cast<int> (inst.preparedMaxFrames));
                });
            }
        }
        catch (...) {}
    }

    static void CLAP_ABI hostRequestProcess (const clap_host_t*) {}

    static void CLAP_ABI hostRequestCallback (const clap_host_t* host)
    {
        try
        {
            if (auto* self = fromHost (host))
            {
                self->dispatchOnMainThread ([] (ClapHostedPluginInstance& inst)
                {
                    if (inst.plugin != nullptr && inst.plugin->on_main_thread != nullptr)
                        inst.plugin->on_main_thread (inst.plugin);
                });
            }
        }
        catch (...) {}
    }

    std::shared_ptr<ClapModuleHandle> module;
    std::unique_ptr<HostBridgeBox> hostBox;
    std::shared_ptr<AliveGate> alive;
    std::function<void()> onRestartRequested;
    const clap_plugin_t* plugin = nullptr;
    juce::PluginDescription pluginDesc;

    const clap_plugin_params_t* paramsExt = nullptr;
    const clap_plugin_state_t* stateExt = nullptr;
    const clap_plugin_latency_t* latencyExt = nullptr;
    const clap_plugin_tail_t* tailExt = nullptr;
    const clap_plugin_gui_t* guiExt = nullptr;
    const clap_plugin_timer_support_t* timerExt = nullptr;

    std::vector<PortSpec> inputPortSpecs;
    std::vector<PortSpec> outputPortSpecs;
    std::vector<juce::AudioBuffer<float>> inputPortBuffers;
    std::vector<juce::AudioBuffer<float>> outputPortBuffers;
    std::vector<std::vector<float*>> inputPortPtrs;
    std::vector<std::vector<float*>> outputPortPtrs;
    std::vector<clap_audio_buffer_t> clapInputs;
    std::vector<clap_audio_buffer_t> clapOutputs;

    ClapInputEventList inputEventList;
    std::vector<ClapHostedParameter*> hostedParams;
    std::unordered_map<clap_id, ClapHostedParameter*> paramById;
    std::atomic<bool> anyParamDirty { false };

    double preparedSampleRate = 44100.0;
    uint32_t preparedMaxFrames = 512;
    int64_t steadySampleTime = 0;
    std::atomic<bool> beingActivated { false };
    std::atomic<bool> isActive { false };
    std::atomic<bool> isProcessing { false };
    std::atomic<double> cachedTailSeconds { 0.0 };

    clap_id nextTimerId = 1;
    int timerCallbackDepth = 0;
    std::vector<clap_id> pendingUnregisterTimers;
    std::map<clap_id, std::unique_ptr<ClapTimerEntry>> timers;

    ClapHostedEditor* activeEditor = nullptr;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ClapHostedPluginInstance)
};

//==============================================================================
// ClapHostedParameter out-of-line methods
//==============================================================================
void ClapHostedParameter::setValue (float newValue)
{
    const double plain = normToPlain (newValue);
    desiredPlain.store (plain, std::memory_order_release);
    dirtyForAudio.store (true, std::memory_order_release);
    owner.markParamDirty();
}

bool ClapHostedParameter::setModulationNormalized (float modOffsetNorm) noexcept
{
    if (! isModulatable())
        return false;
    const double clampedNorm = std::isfinite (modOffsetNorm)
                                   ? juce::jlimit (-1.0, 1.0, static_cast<double> (modOffsetNorm))
                                   : 0.0;
    const double plainDelta = (maxVal > minVal) ? (clampedNorm * (maxVal - minVal)) : 0.0;
    desiredModPlain.store (plainDelta, std::memory_order_release);
    modDirtyForAudio.store (true, std::memory_order_release);
    owner.markParamDirty();
    return true;
}

juce::String ClapHostedParameter::getText (float normalizedValue, int maximumStringLength) const
{
    return owner.formatParamValue (paramId, normToPlain (normalizedValue)).substring (0, maximumStringLength);
}

float ClapHostedParameter::getValueForText (const juce::String& text) const
{
    double plain = 0.0;
    if (owner.parseParamText (paramId, text, plain))
        return plainToNorm (plain);
    return plainToNorm (text.getDoubleValue());
}

//==============================================================================
// ClapHostedEditor implementation
//==============================================================================
ClapHostedEditor::ClapHostedEditor (ClapHostedPluginInstance& ownerInst,
                                    const clap_plugin_t* clapPlugin,
                                    const clap_plugin_gui_t* guiExtension,
                                    const char* windowApi,
                                    bool floatingMode)
    : AudioProcessorEditor (ownerInst),
      owner (ownerInst),
      plugin (clapPlugin),
      guiExt (guiExtension),
      api (windowApi),
      isFloating (floatingMode)
{
    uint32_t initW = 640;
    uint32_t initH = 420;

    if (guiExt != nullptr && plugin != nullptr && guiExt->create != nullptr)
    {
        const char* createApi = (api != nullptr && api[0] != '\0') ? api : nullptr;
        if (guiExt->create (plugin, createApi, isFloating))
        {
            guiCreated = true;

            if (isFloating)
            {
                if (guiExt->suggest_title != nullptr)
                    guiExt->suggest_title (plugin, owner.getName().toRawUTF8());
            }
            else
            {
               #if ! JUCE_MAC
                if (guiExt->set_scale != nullptr)
                    guiExt->set_scale (plugin, getNativeScale());
               #endif

                if (guiExt->can_resize != nullptr)
                    canResize = guiExt->can_resize (plugin);

                uint32_t w = 0, h = 0;
                if (guiExt->get_size != nullptr && guiExt->get_size (plugin, &w, &h) && w > 0 && h > 0)
                {
                    initW = w;
                    initH = h;
                }
            }
        }
    }

    if (isFloating)
    {
        raiseFloatingBtn.onClick = [this]
        {
            if (guiCreated && guiExt != nullptr && plugin != nullptr && guiExt->show != nullptr)
                guiShown = guiExt->show (plugin);
        };
        addAndMakeVisible (raiseFloatingBtn);
        setResizable (false, false);
        setSize (280, 96);
        return;
    }

    const double scale = getNativeScale();
    const int logicalW = juce::jlimit (120, 8192, static_cast<int> (std::lround (std::min<double> (static_cast<double> (initW) / scale, 8192.0))));
    const int logicalH = juce::jlimit (80, 8192, static_cast<int> (std::lround (std::min<double> (static_cast<double> (initH) / scale, 8192.0))));
    setResizable (canResize, false);
    setSize (logicalW, logicalH);
}

void ClapHostedEditor::paint (juce::Graphics& g)
{
    if (! isFloating)
        return;

    g.fillAll (juce::Colour (0xff1a1c1f));
    g.setColour (juce::Colour (0xffe6e8eb));
    g.setFont (juce::FontOptions (juce::Font::getDefaultSansSerifFontName(), 12.0f, juce::Font::bold));
    g.drawText (owner.getName() + " (Floating CLAP Window)", 12, 12, getWidth() - 24, 24,
                juce::Justification::centred, true);
}

ClapHostedEditor::~ClapHostedEditor()
{
    owner.clearActiveEditorIfMatches (this);
    detachAndDestroyGui();
}

double ClapHostedEditor::getNativeScale() const noexcept
{
   #if JUCE_MAC
    return 1.0; // Cocoa CLAP API uses logical points.
   #else
    if (const auto* peer = getPeer())
    {
        const double s = peer->getPlatformScaleFactor();
        if (s > 0.1)
            return s;
    }
    const double ds = juce::Desktop::getInstance().getGlobalScaleFactor();
    return ds > 0.1 ? ds : 1.0;
   #endif
}

void ClapHostedEditor::tryAttachToPeer()
{
    if (! guiCreated || guiAttached || guiExt == nullptr || plugin == nullptr)
        return;

    auto* peer = getPeer();
    void* nativeHandle = (peer != nullptr) ? peer->getNativeHandle() : nullptr;

    if (isFloating)
    {
        if (nativeHandle != nullptr && guiExt->set_transient != nullptr
            && api != nullptr && api[0] != '\0'
            && std::strcmp (api, CLAP_WINDOW_API_WAYLAND) != 0)
        {
            clap_window_t win {};
            win.api = api;
           #if JUCE_MAC
            win.cocoa = nativeHandle;
           #elif JUCE_WINDOWS
            win.win32 = nativeHandle;
           #elif JUCE_LINUX
            win.x11 = static_cast<clap_xwnd> (reinterpret_cast<uintptr_t> (nativeHandle));
           #else
            win.ptr = nativeHandle;
           #endif
            guiExt->set_transient (plugin, &win);
        }

        guiAttached = true;
        if (guiExt->show != nullptr && guiExt->show (plugin))
            guiShown = true;
        return;
    }

    if (nativeHandle == nullptr)
        return;

   #if ! JUCE_MAC
    if (guiExt->set_scale != nullptr)
        guiExt->set_scale (plugin, getNativeScale());
   #endif

    clap_window_t win {};
    win.api = api;
   #if JUCE_MAC
    win.cocoa = nativeHandle;
   #elif JUCE_WINDOWS
    win.win32 = nativeHandle;
   #elif JUCE_LINUX
    win.x11 = static_cast<clap_xwnd> (reinterpret_cast<uintptr_t> (nativeHandle));
   #else
    win.ptr = nativeHandle;
   #endif

    if (guiExt->set_parent != nullptr && guiExt->set_parent (plugin, &win))
    {
        guiAttached = true;
        if (guiExt->show != nullptr && guiExt->show (plugin))
            guiShown = true;
    }
}

void ClapHostedEditor::parentHierarchyChanged()
{
    tryAttachToPeer();
}

void ClapHostedEditor::visibilityChanged()
{
    if (isShowing())
        tryAttachToPeer();
}

void ClapHostedEditor::resized()
{
    if (isFloating)
    {
        raiseFloatingBtn.setBounds (getLocalBounds().reduced (14).removeFromBottom (28));
        return;
    }

    if (! guiAttached || ! canResize || inPluginResize || guiExt == nullptr || plugin == nullptr)
        return;

    const double scale = getNativeScale();
    uint32_t w = static_cast<uint32_t> (juce::jmax (1, static_cast<int> (std::lround (static_cast<double> (getWidth()) * scale))));
    uint32_t h = static_cast<uint32_t> (juce::jmax (1, static_cast<int> (std::lround (static_cast<double> (getHeight()) * scale))));

    if (guiExt->adjust_size != nullptr)
        guiExt->adjust_size (plugin, &w, &h);
    if (guiExt->set_size != nullptr)
        guiExt->set_size (plugin, w, h);
}

bool ClapHostedEditor::handlePluginResizeRequest (uint32_t width, uint32_t height)
{
    if (width == 0 || height == 0)
        return false;

    const double scale = getNativeScale();
    const int logicalW = juce::jlimit (120, 8192, static_cast<int> (std::lround (std::min<double> (static_cast<double> (width) / scale, 8192.0))));
    const int logicalH = juce::jlimit (80, 8192, static_cast<int> (std::lround (std::min<double> (static_cast<double> (height) / scale, 8192.0))));

    inPluginResize = true;
    setSize (logicalW, logicalH);
    if (auto* topWin = findParentComponentOfClass<juce::DocumentWindow>())
        topWin->setContentComponentSize (logicalW, logicalH);
    inPluginResize = false;
    return true;
}

void ClapHostedEditor::detachAndDestroyGui()
{
    if (! guiCreated || guiExt == nullptr || plugin == nullptr)
        return;

    if (guiShown && guiExt->hide != nullptr)
        guiExt->hide (plugin);
    guiShown = false;
    guiAttached = false;

    if (guiExt->destroy != nullptr)
        guiExt->destroy (plugin);
    guiCreated = false;
}

void collectClapFilesInDir (const juce::File& dir, bool recursive, juce::StringArray& out, int depth = 0)
{
    if (! dir.isDirectory() || depth > 16)
        return;

    const int flags = juce::File::findFilesAndDirectories | juce::File::ignoreHiddenFiles;
    for (const auto& entry : juce::RangedDirectoryIterator (dir, false, "*", flags))
    {
        const auto f = entry.getFile();
        if (isMegaDelayPathOrId (f.getFileName()))
            continue;

        if (f.hasFileExtension (".clap"))
        {
            out.addIfNotAlreadyThere (f.getFullPathName());
            // Never recurse inside a .clap bundle directory on macOS.
            continue;
        }

        if (recursive && f.isDirectory() && ! f.isSymbolicLink())
            collectClapFilesInDir (f, true, out, depth + 1);
    }
}

} // namespace

//==============================================================================
// ClapHostPluginFormat
//==============================================================================
bool ClapHostPluginFormat::fileMightContainThisPluginType (const juce::String& fileOrIdentifier)
{
    const juce::File f (fileOrIdentifier);
    if (! f.exists() || ! f.hasFileExtension (".clap"))
        return false;
    if (isMegaDelayPathOrId (f.getFileName()))
        return false;
    return true;
}

juce::String ClapHostPluginFormat::getNameOfPluginFromIdentifier (const juce::String& fileOrIdentifier)
{
    return juce::File (fileOrIdentifier).getFileNameWithoutExtension();
}

bool ClapHostPluginFormat::pluginNeedsRescanning (const juce::PluginDescription& description)
{
    const juce::File f (description.fileOrIdentifier);
    return f.getLastModificationTime() != description.lastFileModTime;
}

bool ClapHostPluginFormat::doesPluginStillExist (const juce::PluginDescription& description)
{
    return juce::File (description.fileOrIdentifier).exists();
}

juce::FileSearchPath ClapHostPluginFormat::getDefaultLocationsToSearch()
{
    juce::FileSearchPath searchPath;

    const auto clapPathEnv = juce::SystemStats::getEnvironmentVariable ("CLAP_PATH", {});
    if (clapPathEnv.isNotEmpty())
    {
       #if JUCE_WINDOWS
        const juce::String sep = ";";
       #else
        const juce::String sep = ":";
       #endif
        juce::StringArray tokens;
        tokens.addTokens (clapPathEnv, sep, "\"");
        tokens.removeEmptyStrings();
        for (const auto& tok : tokens)
        {
            const juce::File dir (tok.trim());
            if (dir.isDirectory())
                searchPath.addIfNotAlreadyThere (dir);
        }
    }

   #if JUCE_MAC
    searchPath.addIfNotAlreadyThere (juce::File ("/Library/Audio/Plug-Ins/CLAP"));
    searchPath.addIfNotAlreadyThere (juce::File::getSpecialLocation (juce::File::userHomeDirectory)
                                         .getChildFile ("Library/Audio/Plug-Ins/CLAP"));
   #elif JUCE_WINDOWS
    const auto commonProg = juce::SystemStats::getEnvironmentVariable ("COMMONPROGRAMFILES", {});
    if (commonProg.isNotEmpty())
        searchPath.addIfNotAlreadyThere (juce::File (commonProg).getChildFile ("CLAP"));
    const auto localAppData = juce::SystemStats::getEnvironmentVariable ("LOCALAPPDATA", {});
    if (localAppData.isNotEmpty())
        searchPath.addIfNotAlreadyThere (juce::File (localAppData).getChildFile ("Programs/Common/CLAP"));
   #elif JUCE_LINUX
    searchPath.addIfNotAlreadyThere (juce::File::getSpecialLocation (juce::File::userHomeDirectory).getChildFile (".clap"));
    searchPath.addIfNotAlreadyThere (juce::File ("/usr/lib/clap"));
    searchPath.addIfNotAlreadyThere (juce::File ("/usr/lib64/clap"));
    searchPath.addIfNotAlreadyThere (juce::File ("/usr/lib/x86_64-linux-gnu/clap"));
    searchPath.addIfNotAlreadyThere (juce::File ("/usr/lib/aarch64-linux-gnu/clap"));
    searchPath.addIfNotAlreadyThere (juce::File ("/usr/local/lib/clap"));
   #endif

    return searchPath;
}

juce::StringArray ClapHostPluginFormat::searchPathsForPlugins (const juce::FileSearchPath& directoriesToSearch,
                                                               bool recursive,
                                                               bool)
{
    juce::StringArray results;
    for (int i = 0; i < directoriesToSearch.getNumPaths(); ++i)
    {
        const auto dir = directoriesToSearch[i];
        if (dir.hasFileExtension (".clap") && ! isMegaDelayPathOrId (dir.getFileName()))
            results.addIfNotAlreadyThere (dir.getFullPathName());
        else
            collectClapFilesInDir (dir, recursive, results);
    }
    return results;
}

void ClapHostPluginFormat::findAllTypesForFile (juce::OwnedArray<juce::PluginDescription>& results,
                                                const juce::String& fileOrIdentifier)
{
    const juce::File f (fileOrIdentifier);
    if (! f.exists() || ! f.hasFileExtension (".clap") || isMegaDelayPathOrId (f.getFileName()))
        return;

    juce::String err;
    auto module = ClapModuleHandle::acquireFromFile (f, err);
    if (module == nullptr || module->factory == nullptr
        || module->factory->get_plugin_count == nullptr
        || module->factory->get_plugin_descriptor == nullptr)
        return;

    const uint32_t count = std::min (module->factory->get_plugin_count (module->factory), kMaxClapPluginsPerModule);
    for (uint32_t i = 0; i < count; ++i)
    {
        const auto* desc = module->factory->get_plugin_descriptor (module->factory, i);
        if (desc == nullptr || desc->id == nullptr || desc->id[0] == '\0')
            continue;
        if (isMegaDelayPathOrId (juce::String::fromUTF8 (desc->id))
            || (desc->name != nullptr && isMegaDelayPathOrId (juce::String::fromUTF8 (desc->name))))
            continue;

        results.add (new juce::PluginDescription (makePluginDescription (desc, f)));
    }
}

void ClapHostPluginFormat::createPluginInstance (const juce::PluginDescription& description,
                                                 double initialSampleRate,
                                                 int initialBufferSize,
                                                 PluginCreationCallback callback)
{
    if (description.pluginFormatName != getName())
    {
        callback ({}, "Unsupported plugin format for ClapHostPluginFormat.");
        return;
    }

    const juce::File f (description.fileOrIdentifier);
    if (! f.exists() || ! f.hasFileExtension (".clap")
        || isMegaDelayPathOrId (f.getFileName())
        || isMegaDelayPathOrId (f.getLinkedTarget().getFileName())
        || isMegaDelayPathOrId (description.descriptiveName))
    {
        callback ({}, "CLAP plugin file missing or disallowed: " + description.fileOrIdentifier);
        return;
    }

    juce::String err;
    auto module = ClapModuleHandle::acquireFromFile (f, err);
    if (module == nullptr || module->factory == nullptr
        || module->factory->get_plugin_descriptor == nullptr)
    {
        callback ({}, err.isNotEmpty() ? err : "Failed to load CLAP module.");
        return;
    }

    const auto* factory = module->factory;
    const uint32_t count = (factory->get_plugin_count != nullptr)
                               ? std::min (factory->get_plugin_count (factory), kMaxClapPluginsPerModule)
                               : 0u;
    const clap_plugin_descriptor_t* matched = nullptr;

    for (uint32_t i = 0; i < count; ++i)
    {
        const auto* desc = factory->get_plugin_descriptor (factory, i);
        if (desc == nullptr || desc->id == nullptr)
            continue;
        if (description.descriptiveName.isNotEmpty()
            && description.descriptiveName == juce::String::fromUTF8 (desc->id))
        {
            matched = desc;
            break;
        }
        if (matched == nullptr && description.uniqueId != 0
            && fnv1a32NonZero (desc->id) == description.uniqueId)
        {
            matched = desc;
        }
    }

    if (matched == nullptr && count == 1)
        matched = factory->get_plugin_descriptor (factory, 0);

    if (matched == nullptr || matched->id == nullptr
        || isMegaDelayPathOrId (juce::String::fromUTF8 (matched->id))
        || (matched->name != nullptr && isMegaDelayPathOrId (juce::String::fromUTF8 (matched->name))))
    {
        callback ({}, "CLAP plugin ID not found or disallowed: " + description.descriptiveName);
        return;
    }

    auto inst = ClapHostedPluginInstance::create (std::move (module), matched, f, initialSampleRate, initialBufferSize, err);
    callback (std::move (inst), err);
}

std::unique_ptr<juce::AudioPluginInstance> ClapHostPluginFormat::createInstanceFromEntry (
    const clap_plugin_entry_t* entry,
    const juce::String& pluginId,
    double initialSampleRate,
    int initialBufferSize,
    juce::String& errorMessage)
{
    auto module = ClapModuleHandle::acquireFromInProcessEntry (entry, errorMessage);
    if (module == nullptr || module->factory == nullptr
        || module->factory->get_plugin_descriptor == nullptr)
        return {};

    const auto* factory = module->factory;
    const uint32_t count = (factory->get_plugin_count != nullptr)
                               ? std::min (factory->get_plugin_count (factory), kMaxClapPluginsPerModule)
                               : 0u;
    const clap_plugin_descriptor_t* matched = nullptr;

    for (uint32_t i = 0; i < count; ++i)
    {
        const auto* desc = factory->get_plugin_descriptor (factory, i);
        if (desc == nullptr || desc->id == nullptr)
            continue;
        if (pluginId.isEmpty() || pluginId == juce::String::fromUTF8 (desc->id))
        {
            matched = desc;
            break;
        }
    }

    if (matched == nullptr)
    {
        errorMessage = "Requested CLAP plugin ID not found in in-process entry: " + pluginId;
        return {};
    }

    return ClapHostedPluginInstance::create (std::move (module), matched, juce::File(), initialSampleRate, initialBufferSize, errorMessage);
}

bool ClapHostPluginFormat::isClapParamModulatable (const juce::AudioProcessorParameter* param) noexcept
{
    const auto* cp = dynamic_cast<const ClapHostedParameter*> (param);
    return cp != nullptr && cp->isModulatable();
}

bool ClapHostPluginFormat::tryApplyClapParamModulation (juce::AudioProcessorParameter* param,
                                                        float modOffsetNormalized) noexcept
{
    auto* cp = dynamic_cast<ClapHostedParameter*> (param);
    return cp != nullptr && cp->setModulationNormalized (modOffsetNormalized);
}

void ClapHostPluginFormat::setRestartCallback (juce::AudioPluginInstance* instance, std::function<void()> callback)
{
    if (auto* clapInst = dynamic_cast<ClapHostedPluginInstance*> (instance))
        clapInst->setRestartCallback (std::move (callback));
}

} // namespace megadelay

#endif // HAS_CLAP_JUCE_EXTENSIONS
