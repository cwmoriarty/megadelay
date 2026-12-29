#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <memory>

#if HAS_CLAP_JUCE_EXTENSIONS
 #ifdef None
  #undef None
 #endif
 #include <clap/clap.h>
#endif

namespace megadelay
{

#if HAS_CLAP_JUCE_EXTENSIONS

class ClapHostPluginFormat final : public juce::AudioPluginFormat
{
public:
    ClapHostPluginFormat() = default;
    ~ClapHostPluginFormat() override = default;

    static juce::String getFormatName() { return "CLAP"; }

    juce::String getName() const override { return getFormatName(); }

    void findAllTypesForFile (juce::OwnedArray<juce::PluginDescription>& results,
                              const juce::String& fileOrIdentifier) override;

    bool fileMightContainThisPluginType (const juce::String& fileOrIdentifier) override;

    juce::String getNameOfPluginFromIdentifier (const juce::String& fileOrIdentifier) override;

    bool pluginNeedsRescanning (const juce::PluginDescription& description) override;

    juce::StringArray searchPathsForPlugins (const juce::FileSearchPath& directoriesToSearch,
                                             bool recursive,
                                             bool allowPluginsWhichRequireAsynchronousInstantiation = false) override;

    bool doesPluginStillExist (const juce::PluginDescription& description) override;

    juce::FileSearchPath getDefaultLocationsToSearch() override;

    bool canScanForPlugins() const override { return true; }
    bool isTrivialToScan() const override { return false; }

    // Deterministic factory entry point for unit tests (loads an in-process clap_plugin_entry_t).
    static std::unique_ptr<juce::AudioPluginInstance> createInstanceFromEntry (
        const clap_plugin_entry_t* entry,
        const juce::String& pluginId,
        double initialSampleRate,
        int initialBufferSize,
        juce::String& errorMessage);

    // Non-destructive CLAP_EVENT_PARAM_MOD forwarding for hosted CLAP plugins advertising CLAP_PARAM_IS_MODULATABLE.
    static bool isClapParamModulatable (const juce::AudioProcessorParameter* param) noexcept;
    static bool tryApplyClapParamModulation (juce::AudioProcessorParameter* param, float modOffsetNormalized) noexcept;

    // Route CLAP host->request_restart() through HostedSlot::prepare() under lifecycleLock.
    static void setRestartCallback (juce::AudioPluginInstance* instance, std::function<void()> callback);

protected:
    void createPluginInstance (const juce::PluginDescription& description,
                               double initialSampleRate,
                               int initialBufferSize,
                               PluginCreationCallback callback) override;

    bool requiresUnblockedMessageThreadDuringCreation (const juce::PluginDescription&) const override { return false; }

private:
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ClapHostPluginFormat)
};

#endif // HAS_CLAP_JUCE_EXTENSIONS

} // namespace megadelay
