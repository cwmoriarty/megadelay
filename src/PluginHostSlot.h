#pragma once

#include <functional>

#include <juce_audio_processors/juce_audio_processors.h>
#include <atomic>
#include <memory>
#include <optional>
#include <vector>

struct LoadedPluginHandle
{
    struct LatencyListener : public juce::AudioProcessorListener
    {
        LoadedPluginHandle* owner = nullptr;
        std::atomic<bool> detached { false };
        juce::CriticalSection callbackLock;
        std::function<void()> onLatencyChanged;

        void audioProcessorParameterChanged (juce::AudioProcessor*, int, float) override {}
        void audioProcessorChanged (juce::AudioProcessor* processor, const ChangeDetails& details) override;
    };

    ~LoadedPluginHandle()
    {
        if (plugin != nullptr && latencyListener != nullptr)
            plugin->removeListener (latencyListener.get());
    }

    std::unique_ptr<juce::AudioPluginInstance> plugin;
    std::unique_ptr<LatencyListener> latencyListener;
    juce::AudioBuffer<float> scratchBuffer;
    juce::PluginDescription description;
    uint64_t instanceToken = 0;
    std::atomic<int> latencySamples { 0 };
    std::atomic<double> tailLengthSeconds { 0.0 };
};

class DeletionPool : private juce::Timer
{
public:
    DeletionPool() = default;
    ~DeletionPool() override;

    void retire (LoadedPluginHandle* ptr, std::atomic<int>* activeReaders);
    void flushAll();

private:
    struct RetiredEntry
    {
        LoadedPluginHandle* ptr = nullptr;
        std::atomic<int>* activeReaders = nullptr;
        juce::int64 retiredTimeMs = 0;
    };

    void timerCallback() override;

    juce::CriticalSection callbackLock;
    std::atomic<bool> shuttingDown { false };
    juce::CriticalSection lock;
    std::vector<RetiredEntry> pool;
};

class HostedSlot
{
public:
    static constexpr int kMinScratchSamples = 128;

    struct HostedParamInfo
    {
        int index = 0;
        juce::String name;
    };

    HostedSlot() = default;

    // Called on the message thread just before the loaded plugin is replaced or unloaded,
    // so the editor can close windows that show the old plugin.
    std::function<void()> onPluginReplaced;
    // Called on the non-audio thread after a slot's loaded plugin or reported latency changes.
    std::function<void()> onLatencyChanged;
    ~HostedSlot();

    bool loadPlugin (const juce::PluginDescription& desc,
                     juce::AudioPluginFormatManager& fm,
                     double sampleRate,
                     int blockSize,
                     DeletionPool* deletionPool,
                     const juce::MemoryBlock* initialState = nullptr,
                     juce::String* errorOut = nullptr);

    bool loadPluginInstance (std::unique_ptr<juce::AudioPluginInstance> newInst,
                             const juce::PluginDescription& desc,
                             double sampleRate,
                             int blockSize,
                             DeletionPool* deletionPool,
                             const juce::MemoryBlock* initialState = nullptr);

    void unload (DeletionPool* deletionPool);
    void setMissingPlugin (const juce::PluginDescription& desc,
                           const juce::MemoryBlock* savedState,
                           DeletionPool* deletionPool);
    void swapWith (HostedSlot& other);
    void prepare (double sampleRate, int blockSize);
    void releaseResources();

    // Real-time audio thread entry point: lock-free, allocation-free.
    void processAudio (juce::AudioBuffer<float>& stereoBuffer,
                       juce::MidiBuffer& scratchMidi,
                       juce::AudioPlayHead* playHead);

    juce::AudioProcessorEditor* createEditor();
    bool hasInstance() const noexcept { return handle.load (std::memory_order_acquire) != nullptr; }
    bool isMissing() const noexcept { return missingFlag.load (std::memory_order_acquire); }
    juce::String getMissingPluginName() const;
    uint64_t getInstanceToken() const noexcept { return instanceToken.load (std::memory_order_acquire); }
    int getLatencySamples() const noexcept;
    double getTailLengthSeconds() const noexcept;
    size_t getEstimatedRamBytes() const noexcept { return estimatedRamBytes.load (std::memory_order_relaxed); }
    juce::String getPluginName() const;
    std::optional<juce::PluginDescription> getDescription() const;

    bool getState (juce::PluginDescription& outDesc, juce::MemoryBlock& outChunk) const;
    std::vector<HostedParamInfo> getAutomatableParameters() const;
    juce::String getMacroTargetLabel (int targetParamIndex) const;
    void applyMacroToParameter (int targetParamIndex, float macroNormalized, float minRange = 0.0f, float maxRange = 1.0f);
    bool applyModulationToParameter (int targetParamIndex, float modOffsetNormalized);

private:
    struct ScopedReader final
    {
        std::atomic<int>& counter;
        explicit ScopedReader (std::atomic<int>& c) noexcept : counter (c) { counter.fetch_add (1, std::memory_order_seq_cst); }
        ~ScopedReader() noexcept { counter.fetch_sub (1, std::memory_order_release); }
        ScopedReader (const ScopedReader&) = delete;
        ScopedReader& operator= (const ScopedReader&) = delete;
    };

    // Serializes non-audio lifecycle methods (load/unload/swap/prepare/release/state/editor/params).
    // NEVER acquired inside processAudio(). Lock order: lifecycleLock before metaLock.
    mutable juce::CriticalSection lifecycleLock;
    mutable juce::CriticalSection metaLock;
    std::optional<juce::PluginDescription> description;
    std::optional<juce::PluginDescription> missingDescription;
    juce::MemoryBlock missingStateChunk;
    std::atomic<bool> missingFlag { false };

    void retireHandle (LoadedPluginHandle* oldHandle, DeletionPool* deletionPool);

    std::atomic<LoadedPluginHandle*> handle { nullptr };
    std::atomic<uint64_t> instanceToken { 0u };
    mutable std::atomic<int> activeReaders { 0 };
    std::atomic<size_t> estimatedRamBytes { 0 };

    std::atomic<double> currentSampleRate { 44100.0 };
    std::atomic<int> currentBlockSize { 512 };
    std::atomic<bool> hasPreparedRate { false };
    std::shared_ptr<std::atomic<bool>> aliveFlag { std::make_shared<std::atomic<bool>> (true) };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (HostedSlot)
};
