#include "ClapPresetDiscovery.h"
#include "PluginProcessor.h"
#include "ProcessorHelpers.h"
#include "PedalRigs.h"

#if HAS_CLAP_JUCE_EXTENSIONS

#ifdef None
 #undef None
#endif
#include <clap/clap.h>
#include <clap/factory/preset-discovery.h>
#include <clap/plugin-features.h>

#include <cerrno>
#include <cstring>
#include <memory>
#include <string>

namespace
{
constexpr const char* kMegaDelayClapPluginId = "com.cwmoriarty.MegaDelay";
constexpr const char* kPresetProviderId      = "com.cwmoriarty.MegaDelay.presets";

static const clap_preset_discovery_provider_descriptor_t kProviderDesc = {
    CLAP_VERSION,
    kPresetProviderId,
    "MegaDelay MD-1 Presets",
    "CWMFX"
};

struct ProviderInstance
{
    const clap_preset_discovery_indexer_t* indexer = nullptr;
    clap_preset_discovery_provider_t provider {};
    std::string userPresetsDirUtf8;
};

bool CLAP_ABI providerInit (const clap_preset_discovery_provider_t* provider)
{
    try
    {
        if (provider == nullptr || provider->provider_data == nullptr)
            return false;

        auto* inst = static_cast<ProviderInstance*> (provider->provider_data);
        if (inst->indexer == nullptr)
            return false;

        static const clap_preset_discovery_filetype_t kFiletype = {
            "MegaDelay Preset",
            "MegaDelay MD-1 XML Preset",
            "mdpreset"
        };
        if (inst->indexer->declare_filetype != nullptr
            && ! inst->indexer->declare_filetype (inst->indexer, &kFiletype))
        {
            return false;
        }

        static const clap_preset_discovery_location_t kPluginLocation = {
            CLAP_PRESET_DISCOVERY_IS_FACTORY_CONTENT,
            "Factory & Pedal Rigs",
            CLAP_PRESET_DISCOVERY_LOCATION_PLUGIN,
            nullptr
        };
        if (inst->indexer->declare_location != nullptr
            && ! inst->indexer->declare_location (inst->indexer, &kPluginLocation))
        {
            return false;
        }

        const auto userDir = MegaDelayProcessor::getDefaultUserPresetsDirectory();
        if (userDir.isDirectory())
        {
            inst->userPresetsDirUtf8 = userDir.getFullPathName().toStdString();
            const clap_preset_discovery_location_t userLoc = {
                CLAP_PRESET_DISCOVERY_IS_USER_CONTENT,
                "User Presets",
                CLAP_PRESET_DISCOVERY_LOCATION_FILE,
                inst->userPresetsDirUtf8.c_str()
            };
            if (inst->indexer->declare_location != nullptr
                && ! inst->indexer->declare_location (inst->indexer, &userLoc))
            {
                return false;
            }
        }

        return true;
    }
    catch (...)
    {
        return false;
    }
}

void CLAP_ABI providerDestroy (const clap_preset_discovery_provider_t* provider)
{
    if (provider == nullptr || provider->provider_data == nullptr)
        return;

    auto* inst = static_cast<ProviderInstance*> (provider->provider_data);
    delete inst;
}

bool emitSingleMetadata (const clap_preset_discovery_metadata_receiver_t* receiver,
                         const char* name,
                         const char* loadKey,
                         uint32_t flags,
                         const char* creator,
                         const char* description,
                         const char* extraFeature)
{
    if (receiver == nullptr || receiver->begin_preset == nullptr)
        return false;

    if (! receiver->begin_preset (receiver, name, loadKey))
        return false;

    static const clap_universal_plugin_id_t kPluginId = {
        "clap",
        kMegaDelayClapPluginId
    };
    if (receiver->add_plugin_id != nullptr)
        receiver->add_plugin_id (receiver, &kPluginId);
    if (receiver->set_flags != nullptr)
        receiver->set_flags (receiver, flags);
    if (creator != nullptr && creator[0] != '\0' && receiver->add_creator != nullptr)
        receiver->add_creator (receiver, creator);
    if (description != nullptr && description[0] != '\0' && receiver->set_description != nullptr)
        receiver->set_description (receiver, description);
    if (receiver->add_feature != nullptr)
    {
        receiver->add_feature (receiver, CLAP_PLUGIN_FEATURE_AUDIO_EFFECT);
        receiver->add_feature (receiver, CLAP_PLUGIN_FEATURE_DELAY);
        if (extraFeature != nullptr && extraFeature[0] != '\0')
            receiver->add_feature (receiver, extraFeature);
    }
    return true;
}

bool CLAP_ABI providerGetMetadata (const clap_preset_discovery_provider_t* provider,
                                   uint32_t location_kind,
                                   const char* location,
                                   const clap_preset_discovery_metadata_receiver_t* receiver)
{
    if (provider == nullptr || receiver == nullptr)
        return false;

    try
    {
        if (location_kind == CLAP_PRESET_DISCOVERY_LOCATION_PLUGIN)
        {
            if (location != nullptr && location[0] != '\0')
            {
                if (receiver->on_error != nullptr)
                    receiver->on_error (receiver, 0, "Plugin preset location must be null");
                return false;
            }

            const int numFactory = MegaDelayProcessor::getFactoryPresetCount();
            for (int i = 0; i < numFactory; ++i)
            {
                const auto name = MegaDelayProcessor::getFactoryPresetDisplayName (i).toStdString();
                const auto loadKey = "factory:" + std::to_string (i);
                if (! emitSingleMetadata (receiver,
                                          name.c_str(),
                                          loadKey.c_str(),
                                          CLAP_PRESET_DISCOVERY_IS_FACTORY_CONTENT,
                                          "CWMFX",
                                          "Factory multi-tap delay preset",
                                          CLAP_PLUGIN_FEATURE_MULTI_EFFECTS))
                {
                    return true; // receiver asked us to stop iterating
                }
            }

            const auto& rigs = PedalRigs::getBuiltInRigs();
            for (size_t i = 0; i < rigs.size(); ++i)
            {
                const auto& rig = rigs[i];
                const auto name = rig.name.toStdString();
                const auto sub  = rig.subtitle.toStdString();
                const auto loadKey = "rig:" + std::to_string (i);
                const char* catFeature = CLAP_PLUGIN_FEATURE_MULTI_EFFECTS;
                if (rig.category == "Avant-Garde")
                    catFeature = CLAP_PLUGIN_FEATURE_GRANULAR;
                else if (rig.name.containsIgnoreCase ("Pitch") || rig.name.containsIgnoreCase ("Octave")
                         || rig.name.containsIgnoreCase ("Choir") || rig.name.containsIgnoreCase ("Shift"))
                    catFeature = CLAP_PLUGIN_FEATURE_PITCH_SHIFTER;
                else if (rig.name.containsIgnoreCase ("Chorus") || rig.name.containsIgnoreCase ("Dimension"))
                    catFeature = CLAP_PLUGIN_FEATURE_CHORUS;

                if (! emitSingleMetadata (receiver,
                                          name.c_str(),
                                          loadKey.c_str(),
                                          CLAP_PRESET_DISCOVERY_IS_FACTORY_CONTENT,
                                          "CWMFX",
                                          sub.c_str(),
                                          catFeature))
                {
                    return true;
                }
            }

            return true;
        }

        if (location_kind == CLAP_PRESET_DISCOVERY_LOCATION_FILE)
        {
            if (location == nullptr || location[0] == '\0')
            {
                if (receiver->on_error != nullptr)
                    receiver->on_error (receiver, EINVAL, "Missing preset file path");
                return false;
            }

            const juce::File presetFile (juce::String::fromUTF8 (location));
            if (! presetFile.existsAsFile() || ! presetFile.hasFileExtension (".mdpreset"))
            {
                if (receiver->on_error != nullptr)
                    receiver->on_error (receiver, ENOENT, "Preset file does not exist or is not an .mdpreset");
                return false;
            }

            auto xml = parseXmlFileSafely (presetFile, 16u * 1024u * 1024u);
            if (xml == nullptr || ! xml->hasTagName ("MegaDelayState"))
            {
                if (receiver->on_error != nullptr)
                    receiver->on_error (receiver, 0, "Invalid MegaDelay preset file");
                return false;
            }

            juce::String displayName = xml->getStringAttribute ("presetName").trim();
            if (displayName.isEmpty())
                displayName = presetFile.getFileNameWithoutExtension().trim();
            if (displayName.isEmpty())
                displayName = "User Preset";

            const auto nameUtf8 = displayName.toStdString();
            // Single non-container preset files must pass nullptr for load_key per CLAP spec.
            emitSingleMetadata (receiver,
                                nameUtf8.c_str(),
                                nullptr,
                                CLAP_PRESET_DISCOVERY_IS_USER_CONTENT,
                                nullptr,
                                "MegaDelay user preset",
                                CLAP_PLUGIN_FEATURE_MULTI_EFFECTS);
            return true;
        }

        if (receiver->on_error != nullptr)
            receiver->on_error (receiver, EINVAL, "Unsupported preset location kind");
        return false;
    }
    catch (...)
    {
        if (receiver->on_error != nullptr)
            receiver->on_error (receiver, 0, "Unexpected error while reading preset metadata");
        return false;
    }
}

const void* CLAP_ABI providerGetExtension (const clap_preset_discovery_provider_t*, const char*)
{
    return nullptr;
}

uint32_t CLAP_ABI factoryCount (const clap_preset_discovery_factory_t*)
{
    return 1u;
}

const clap_preset_discovery_provider_descriptor_t* CLAP_ABI factoryGetDescriptor (
    const clap_preset_discovery_factory_t*, uint32_t index)
{
    return (index == 0u) ? &kProviderDesc : nullptr;
}

const clap_preset_discovery_provider_t* CLAP_ABI factoryCreate (
    const clap_preset_discovery_factory_t*,
    const clap_preset_discovery_indexer_t* indexer,
    const char* provider_id)
{
    try
    {
        if (indexer == nullptr || provider_id == nullptr || std::strcmp (provider_id, kProviderDesc.id) != 0)
            return nullptr;

        auto inst = std::make_unique<ProviderInstance>();
        inst->indexer = indexer;
        inst->provider.desc          = &kProviderDesc;
        inst->provider.provider_data = inst.get();
        inst->provider.init          = providerInit;
        inst->provider.destroy       = providerDestroy;
        inst->provider.get_metadata  = providerGetMetadata;
        inst->provider.get_extension = providerGetExtension;
        return &inst.release()->provider;
    }
    catch (...)
    {
        return nullptr;
    }
}

static const clap_preset_discovery_factory_t kPresetDiscoveryFactory = {
    factoryCount,
    factoryGetDescriptor,
    factoryCreate
};
} // namespace

const void* JUCE_CALLTYPE clapJuceExtensionCustomFactory (const char* factory_id)
{
    if (factory_id == nullptr)
        return nullptr;

    if (std::strcmp (factory_id, CLAP_PRESET_DISCOVERY_FACTORY_ID) == 0
        || std::strcmp (factory_id, CLAP_PRESET_DISCOVERY_FACTORY_ID_COMPAT) == 0)
    {
        return &kPresetDiscoveryFactory;
    }

    return nullptr;
}

#endif // HAS_CLAP_JUCE_EXTENSIONS
