#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <atomic>
#include <functional>
#include <memory>
#include <vector>

namespace megadelay::oop
{

struct ScanResult
{
    enum class Status
    {
        Success,
        NoPluginsFound,
        Crashed,
        TimedOut,
        Cancelled,
        HelperMissing,
        Failed
    };

    Status status = Status::Failed;
    juce::OwnedArray<juce::PluginDescription> descriptions;
    juce::String errorMessage;
    int exitCode = 0;
    bool usedOutOfProcess = false;
};

juce::File findScannerHelperExecutable();
void setScannerHelperOverrideForTest (const juce::File& helperExe);
bool checkScannerHelperHealth (juce::String* errorOut = nullptr);

ScanResult runHelperCommand (const juce::StringArray& helperArgs,
                             int timeoutMs = 12000,
                             const std::atomic<bool>* cancelFlag = nullptr);

ScanResult scanSingleFile (juce::AudioPluginFormatManager& formatManager,
                           const juce::String& formatName,
                           const juce::String& fileOrIdentifier,
                           int timeoutMs = 12000,
                           const std::atomic<bool>* cancelFlag = nullptr,
                           bool allowInProcessFallback = true);

class AsyncBatchScanner final : private juce::Thread
{
public:
    struct WorkItem
    {
        juce::String formatName;
        juce::String fileOrIdentifier;
    };

    struct CompletedItem
    {
        juce::String fileOrIdentifier;
        ScanResult::Status status = ScanResult::Status::Failed;
        juce::Array<juce::PluginDescription> descriptions;
    };

    AsyncBatchScanner (juce::AudioPluginFormatManager& formatManager,
                       const juce::KnownPluginList& existingPlugins,
                       const juce::File& deadMansPedalFile,
                       int perPluginTimeoutMs = 12000);
    ~AsyncBatchScanner() override;

    bool startScanning();
    void stopScanning();

    bool isScanning() const noexcept { return scanning.load (std::memory_order_acquire); }
    bool hasFinished() const noexcept { return finished.load (std::memory_order_acquire); }
    bool wasHelperBlocked() const noexcept { return helperBlocked.load (std::memory_order_acquire); }
    juce::String getHelperError() const;
    float getProgress() const noexcept;
    int getTotalCount() const noexcept { return totalItems.load (std::memory_order_acquire); }
    int getCompletedCount() const noexcept { return completedItems.load (std::memory_order_acquire); }
    int getCrashedOrTimedOutCount() const noexcept { return failedCount.load (std::memory_order_acquire); }
    juce::String getCurrentPluginName() const;

    // Must be called on the JUCE message thread to fold completed items into KnownPluginList safely.
    bool drainCompletedInto (juce::KnownPluginList& targetList);

private:
    void run() override;

    struct FormatScanPlan
    {
        juce::String formatName;
        juce::FileSearchPath searchPaths;
    };

    std::vector<FormatScanPlan> formatPlans;
    juce::StringArray initialBlacklisted;
    juce::Array<juce::PluginDescription> initialKnownTypes;
    std::vector<WorkItem> queue;
    juce::File deadMansPedal;
    int timeoutMs = 12000;
    bool helperFound = false;

    std::atomic<bool> stopRequested { false };
    std::atomic<bool> helperBlocked { false };
    std::atomic<bool> scanning { false };
    std::atomic<bool> finished { false };
    std::atomic<int> totalItems { 0 };
    std::atomic<int> completedItems { 0 };
    std::atomic<int> failedCount { 0 };

    mutable juce::CriticalSection stateLock;
    juce::String currentItemLabel;
    juce::String helperErrorMessage;
    std::vector<CompletedItem> pendingCompleted;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (AsyncBatchScanner)
};

} // namespace megadelay::oop
