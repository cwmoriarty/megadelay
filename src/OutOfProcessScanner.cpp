#include "OutOfProcessScanner.h"
#include "ProcessorHelpers.h"

#include <atomic>
#include <mutex>

namespace megadelay::oop
{
namespace
{
std::mutex& helperOverrideMutex()
{
    static std::mutex m;
    return m;
}

juce::File& helperOverrideFile()
{
    static juce::File f;
    return f;
}

std::atomic<uint64_t> gTempFileSeq { 1u };

juce::String scannerBinaryName()
{
   #if JUCE_WINDOWS
    return "MegaDelayScanner.exe";
   #else
    return "MegaDelayScanner";
   #endif
}

bool isDisallowedTarget (const juce::String& fileOrId)
{
    return fileOrId.containsIgnoreCase ("MegaDelay")
        || fileOrId.containsIgnoreCase ("Mdly,Cwma");
}

juce::File makeUniqueTempXmlFile()
{
    const auto seq = gTempFileSeq.fetch_add (1u, std::memory_order_relaxed);
    const auto name = "md_scan_" + juce::Uuid().toString() + "_" + juce::String (seq) + ".xml";
    return juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile (name);
}

bool parseScanResultXml (const juce::File& xmlFile, juce::OwnedArray<juce::PluginDescription>& outDescs)
{
    if (! xmlFile.existsAsFile())
        return false;

    auto xml = juce::parseXML (xmlFile);
    if (xml == nullptr || ! xml->hasTagName ("MegaDelayScanResult"))
        return false;

    for (auto* child : xml->getChildWithTagNameIterator ("PLUGIN"))
    {
        auto desc = std::make_unique<juce::PluginDescription>();
        if (desc->loadFromXml (*child) && ! isMegaDelayPluginDescription (*desc))
            outDescs.add (desc.release());
    }
    return true;
}

juce::File probeHelperNear (const juce::File& location)
{
    if (location == juce::File())
        return {};

    const auto bin = scannerBinaryName();

    // 1. Inside a macOS / VST3 / AU / CLAP / Standalone bundle: <bundle>/Contents/Helpers/MegaDelayScanner
    {
        const auto inBundleHelpers = location.getChildFile ("Contents").getChildFile ("Helpers").getChildFile (bin);
        if (inBundleHelpers.existsAsFile())
            return inBundleHelpers;
    }

    // 2. Sibling of binary or bundle
    const auto dir = location.isDirectory() ? location : location.getParentDirectory();
    {
        const auto sibling = dir.getChildFile (bin);
        if (sibling.existsAsFile())
            return sibling;
    }

    // 3. Up one level in Contents/Helpers (e.g. executable inside Contents/MacOS or Contents/x86_64-win)
    {
        const auto parentHelpers = dir.getParentDirectory().getChildFile ("Helpers").getChildFile (bin);
        if (parentHelpers.existsAsFile())
            return parentHelpers;
    }

    // 4. Walk up up to 4 levels looking for Contents/Helpers or MegaDelayScanner_artefacts (dev/test builds)
    auto cursor = dir;
    for (int depth = 0; depth < 4; ++depth)
    {
        const auto h1 = cursor.getChildFile ("Contents").getChildFile ("Helpers").getChildFile (bin);
        if (h1.existsAsFile())
            return h1;

        const auto h2 = cursor.getChildFile ("MegaDelayScanner_artefacts").getChildFile ("Release").getChildFile (bin);
        if (h2.existsAsFile())
            return h2;

        const auto h3 = cursor.getChildFile ("MegaDelayScanner_artefacts").getChildFile ("Debug").getChildFile (bin);
        if (h3.existsAsFile())
            return h3;

        const auto h4 = cursor.getChildFile ("MegaDelayScanner_artefacts").getChildFile (bin);
        if (h4.existsAsFile())
            return h4;

        const auto parent = cursor.getParentDirectory();
        if (parent == cursor)
            break;
        cursor = parent;
    }

    return {};
}

} // namespace

void setScannerHelperOverrideForTest (const juce::File& helperExe)
{
    std::lock_guard<std::mutex> lock (helperOverrideMutex());
    helperOverrideFile() = helperExe;
}

juce::File findScannerHelperExecutable()
{
    {
        std::lock_guard<std::mutex> lock (helperOverrideMutex());
        if (helperOverrideFile() != juce::File())
            return helperOverrideFile().existsAsFile() ? helperOverrideFile() : juce::File();
    }

    // Check currentApplicationFile first — for plugins (VST3/AU/CLAP), this points to OUR plugin bundle/binary,
    // NOT the host DAW executable.
    if (auto found = probeHelperNear (juce::File::getSpecialLocation (juce::File::currentApplicationFile));
        found.existsAsFile())
    {
        return found;
    }

    // Fallback to currentExecutableFile (Standalone app & MegaDelayTests)
    if (auto found = probeHelperNear (juce::File::getSpecialLocation (juce::File::currentExecutableFile));
        found.existsAsFile())
    {
        return found;
    }

    return {};
}

ScanResult runHelperCommand (const juce::StringArray& helperArgs,
                             int timeoutMs,
                             const std::atomic<bool>* cancelFlag)
{
    ScanResult result;
    const auto helperExe = findScannerHelperExecutable();
    if (! helperExe.existsAsFile())
    {
        result.status = ScanResult::Status::HelperMissing;
        result.errorMessage = "MegaDelayScanner helper executable not found.";
        return result;
    }

    result.usedOutOfProcess = true;
    const auto tmpXml = makeUniqueTempXmlFile();
    tmpXml.deleteFile();

    juce::StringArray fullArgs;
    fullArgs.add (helperExe.getFullPathName());
    fullArgs.add ("--out");
    fullArgs.add (tmpXml.getFullPathName());
    fullArgs.addArray (helperArgs);

    juce::ChildProcess child;
    // streamFlags = 0 redirects child stdout/stderr to null, avoiding pipe-buffer deadlocks from noisy plugins.
    if (! child.start (fullArgs, 0))
    {
        tmpXml.deleteFile();
        result.status = ScanResult::Status::Failed;
        result.errorMessage = "Failed to launch MegaDelayScanner process.";
        return result;
    }

    const int safeTimeoutMs = juce::jmax (100, timeoutMs);
    const double startMs = juce::Time::getMillisecondCounterHiRes();

    while (child.isRunning())
    {
        if (cancelFlag != nullptr && cancelFlag->load (std::memory_order_acquire))
        {
            child.kill();
            tmpXml.deleteFile();
            result.status = ScanResult::Status::Cancelled;
            result.errorMessage = "Plugin scan cancelled.";
            return result;
        }

        const double elapsedMs = juce::Time::getMillisecondCounterHiRes() - startMs;
        if (elapsedMs >= static_cast<double> (safeTimeoutMs))
        {
            child.kill();
            tmpXml.deleteFile();
            result.status = ScanResult::Status::TimedOut;
            result.errorMessage = "Plugin scan timed out after " + juce::String (safeTimeoutMs) + " ms.";
            return result;
        }

        juce::Thread::sleep (20);
    }

    const uint32_t rawExit = child.getExitCode();
    result.exitCode = static_cast<int> (rawExit);

    if (rawExit != 0u)
    {
        tmpXml.deleteFile();
        result.status = ScanResult::Status::Crashed;
        result.errorMessage = "Scanner process exited abnormally (code " + juce::String (result.exitCode) + ").";
        return result;
    }

    const bool parsedOk = parseScanResultXml (tmpXml, result.descriptions);
    tmpXml.deleteFile();

    if (! parsedOk)
    {
        result.status = ScanResult::Status::Failed;
        result.errorMessage = "Scanner process produced no valid XML output.";
        return result;
    }

    result.status = result.descriptions.isEmpty()
                        ? ScanResult::Status::NoPluginsFound
                        : ScanResult::Status::Success;
    return result;
}

ScanResult scanSingleFile (juce::AudioPluginFormatManager& formatManager,
                           const juce::String& formatName,
                           const juce::String& fileOrIdentifier,
                           int timeoutMs,
                           const std::atomic<bool>* cancelFlag,
                           bool allowInProcessFallback)
{
    ScanResult result;
    if (fileOrIdentifier.isEmpty() || isDisallowedTarget (fileOrIdentifier))
    {
        result.status = ScanResult::Status::NoPluginsFound;
        return result;
    }

    const auto helperExe = findScannerHelperExecutable();
    if (helperExe.existsAsFile())
    {
        juce::StringArray args;
        if (formatName.isNotEmpty() && formatName != "*")
        {
            args.add ("--scan");
            args.add (formatName);
            args.add (fileOrIdentifier);
        }
        else
        {
            args.add ("--scan-any");
            args.add (fileOrIdentifier);
        }
        return runHelperCommand (args, timeoutMs, cancelFlag);
    }

    if (! allowInProcessFallback)
    {
        result.status = ScanResult::Status::HelperMissing;
        result.errorMessage = "MegaDelayScanner helper not found.";
        return result;
    }

    // Fallback when helper executable is absent (message-thread safe callers only).
    const bool scanAny = (formatName.isEmpty() || formatName == "*");
    for (int i = 0; i < formatManager.getNumFormats(); ++i)
    {
        auto* fmt = formatManager.getFormat (i);
        if (fmt == nullptr || ! fmt->canScanForPlugins())
            continue;
        if (! scanAny && ! fmt->getName().equalsIgnoreCase (formatName))
            continue;
        if (scanAny && ! fmt->fileMightContainThisPluginType (fileOrIdentifier))
            continue;

        juce::OwnedArray<juce::PluginDescription> found;
        fmt->findAllTypesForFile (found, fileOrIdentifier);
        for (int j = found.size(); --j >= 0;)
        {
            if (found[j] == nullptr || isMegaDelayPluginDescription (*found[j]))
                found.remove (j);
        }
        while (! found.isEmpty())
            result.descriptions.add (found.removeAndReturn (0));

        if (! scanAny)
            break;
    }

    result.status = result.descriptions.isEmpty()
                        ? ScanResult::Status::NoPluginsFound
                        : ScanResult::Status::Success;
    return result;
}

//==============================================================================
// AsyncBatchScanner
//==============================================================================
AsyncBatchScanner::AsyncBatchScanner (juce::AudioPluginFormatManager& formatManager,
                                      const juce::KnownPluginList& existingPlugins,
                                      const juce::File& deadMansPedalFile,
                                      int perPluginTimeoutMs)
    : juce::Thread ("MegaDelayPluginScanner"),
      deadMansPedal (deadMansPedalFile),
      timeoutMs (juce::jmax (500, perPluginTimeoutMs)),
      helperFound (findScannerHelperExecutable().existsAsFile())
{
    const auto blacklisted = existingPlugins.getBlacklistedFiles();
    const auto existingTypes = existingPlugins.getTypes();

    for (int i = 0; i < formatManager.getNumFormats(); ++i)
    {
        auto* fmt = formatManager.getFormat (i);
        if (fmt == nullptr || ! fmt->canScanForPlugins())
            continue;

        const auto searchPaths = fmt->getDefaultLocationsToSearch();
        if (searchPaths.getNumPaths() <= 0)
            continue;

        const auto files = fmt->searchPathsForPlugins (searchPaths, true, false);
        const auto fmtName = fmt->getName();

        for (const auto& fileOrId : files)
        {
            if (fileOrId.isEmpty() || isDisallowedTarget (fileOrId))
                continue;
            if (blacklisted.contains (fileOrId))
                continue;

            bool alreadyFresh = false;
            for (const auto& known : existingTypes)
            {
                if (known.pluginFormatName == fmtName && known.fileOrIdentifier == fileOrId)
                {
                    if (! fmt->pluginNeedsRescanning (known))
                        alreadyFresh = true;
                    break;
                }
            }
            if (alreadyFresh)
                continue;

            queue.push_back ({ fmtName, fileOrId });
        }
    }

    totalItems.store (static_cast<int> (queue.size()), std::memory_order_release);
}

AsyncBatchScanner::~AsyncBatchScanner()
{
    stopScanning();
}

bool AsyncBatchScanner::startScanning()
{
    if (! helperFound || queue.empty())
    {
        finished.store (true, std::memory_order_release);
        return false;
    }

    stopRequested.store (false, std::memory_order_release);
    scanning.store (true, std::memory_order_release);
    finished.store (false, std::memory_order_release);
    startThread (juce::Thread::Priority::background);
    return true;
}

void AsyncBatchScanner::stopScanning()
{
    stopRequested.store (true, std::memory_order_release);
    signalThreadShouldExit();
    if (isThreadRunning())
        stopThread (3000);
    scanning.store (false, std::memory_order_release);
}

float AsyncBatchScanner::getProgress() const noexcept
{
    const int tot = totalItems.load (std::memory_order_acquire);
    if (tot <= 0)
        return 1.0f;
    const int done = completedItems.load (std::memory_order_acquire);
    return juce::jlimit (0.0f, 1.0f, static_cast<float> (done) / static_cast<float> (tot));
}

juce::String AsyncBatchScanner::getCurrentPluginName() const
{
    const juce::ScopedLock sl (stateLock);
    return currentItemLabel;
}

bool AsyncBatchScanner::drainCompletedInto (juce::KnownPluginList& targetList)
{
    std::vector<CompletedItem> drained;
    {
        const juce::ScopedLock sl (stateLock);
        if (pendingCompleted.empty())
            return false;
        drained.swap (pendingCompleted);
    }

    bool anyChanged = false;
    for (const auto& item : drained)
    {
        if (item.status == ScanResult::Status::Crashed || item.status == ScanResult::Status::TimedOut)
        {
            targetList.addToBlacklist (item.fileOrIdentifier);
            anyChanged = true;
        }
        else if (item.status == ScanResult::Status::Success)
        {
            for (const auto& desc : item.descriptions)
            {
                if (! isMegaDelayPluginDescription (desc))
                {
                    targetList.addType (desc);
                    anyChanged = true;
                }
            }
        }
    }
    return anyChanged;
}

void AsyncBatchScanner::run()
{
    for (size_t i = 0; i < queue.size(); ++i)
    {
        if (threadShouldExit() || stopRequested.load (std::memory_order_acquire))
            break;

        const auto& item = queue[i];
        {
            const juce::ScopedLock sl (stateLock);
            const juce::File f (item.fileOrIdentifier);
            currentItemLabel = f.exists() ? f.getFileName() : item.fileOrIdentifier;
        }

        if (deadMansPedal != juce::File())
        {
            deadMansPedal.getParentDirectory().createDirectory();
            deadMansPedal.replaceWithText (item.fileOrIdentifier);
        }

        juce::StringArray args;
        args.add ("--scan");
        args.add (item.formatName);
        args.add (item.fileOrIdentifier);

        auto res = runHelperCommand (args, timeoutMs, &stopRequested);

        if (deadMansPedal != juce::File())
            deadMansPedal.deleteFile();

        if (res.status == ScanResult::Status::Cancelled || threadShouldExit())
            break;

        CompletedItem comp;
        comp.fileOrIdentifier = item.fileOrIdentifier;
        comp.status = res.status;
        if (res.status == ScanResult::Status::Crashed || res.status == ScanResult::Status::TimedOut)
            failedCount.fetch_add (1, std::memory_order_relaxed);
        else if (res.status == ScanResult::Status::Success)
            for (const auto* d : res.descriptions)
                if (d != nullptr)
                    comp.descriptions.add (*d);

        {
            const juce::ScopedLock sl (stateLock);
            pendingCompleted.push_back (std::move (comp));
        }
        completedItems.fetch_add (1, std::memory_order_release);
    }

    scanning.store (false, std::memory_order_release);
    finished.store (true, std::memory_order_release);
}

} // namespace megadelay::oop
