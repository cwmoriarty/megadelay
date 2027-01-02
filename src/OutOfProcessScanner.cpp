#include "OutOfProcessScanner.h"
#include "ProcessorHelpers.h"
#if HAS_CLAP_JUCE_EXTENSIONS
 #include "ClapHostFormat.h"
#endif

#include <atomic>
#include <mutex>
#if JUCE_WINDOWS
 #ifndef NOMINMAX
  #define NOMINMAX 1
 #endif
 #include <windows.h>
#endif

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
    return isMegaDelayPluginIdentifier (fileOrId);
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

    auto xml = parseXmlFileSafely (xmlFile, 4u * 1024u * 1024u);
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
    auto isValidHelper = [] (const juce::File& f) -> bool
    {
        if (! f.exists())
            return false;
        const auto resolved = f.isSymbolicLink() ? f.getLinkedTarget() : f;
        return resolved.existsAsFile();
    };

    // 1. Inside a macOS / VST3 / AU / CLAP / Standalone bundle: <bundle>/Contents/Helpers/MegaDelayScanner
    {
        const auto inBundleHelpers = location.getChildFile ("Contents").getChildFile ("Helpers").getChildFile (bin);
        if (isValidHelper (inBundleHelpers))
            return inBundleHelpers;
    }

    // 2. Sibling of binary or bundle
    const auto dir = location.isDirectory() ? location : location.getParentDirectory();
    {
        const auto sibling = dir.getChildFile (bin);
        if (isValidHelper (sibling))
            return sibling;
    }

    // 3. Up one level in Contents/Helpers (e.g. executable inside Contents/MacOS or Contents/x86_64-win)
    {
        const auto parentHelpers = dir.getParentDirectory().getChildFile ("Helpers").getChildFile (bin);
        if (isValidHelper (parentHelpers))
            return parentHelpers;
    }

   #if JUCE_DEBUG
    // 4. Dev/Debug builds only: walk up up to 4 levels looking for MegaDelayScanner_artefacts
    auto cursor = dir;
    for (int depth = 0; depth < 4; ++depth)
    {
        const auto h1 = cursor.getChildFile ("Contents").getChildFile ("Helpers").getChildFile (bin);
        if (isValidHelper (h1))
            return h1;

        const auto h2 = cursor.getChildFile ("MegaDelayScanner_artefacts").getChildFile ("Release").getChildFile (bin);
        if (isValidHelper (h2))
            return h2;

        const auto h3 = cursor.getChildFile ("MegaDelayScanner_artefacts").getChildFile ("Debug").getChildFile (bin);
        if (isValidHelper (h3))
            return h3;

        const auto h4 = cursor.getChildFile ("MegaDelayScanner_artefacts").getChildFile (bin);
        if (isValidHelper (h4))
            return h4;

        const auto parent = cursor.getParentDirectory();
        if (parent == cursor)
            break;
        cursor = parent;
    }
   #endif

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

   #if JUCE_WINDOWS
    // Resolve our own DLL/EXE module path directly (works for CLAP even when clap-juce-extensions has no DllMain).
    {
        HMODULE hMod = nullptr;
        if (GetModuleHandleExW (GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                                reinterpret_cast<LPCWSTR> (&findScannerHelperExecutable),
                                &hMod) != 0 && hMod != nullptr)
        {
            wchar_t modPath[4096] {};
            const DWORD len = GetModuleFileNameW (hMod, modPath, static_cast<DWORD> (std::size (modPath) - 1));
            if (len > 0 && len < std::size (modPath) - 1)
            {
                if (auto found = probeHelperNear (juce::File (juce::String (modPath))); found.existsAsFile())
                    return found;
            }
        }
    }
   #endif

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

    // Canonical shared helper locations for cross-format Windows/Linux installations
    const auto bin = scannerBinaryName();
   #if JUCE_WINDOWS
    {
        const auto commonFiles = juce::SystemStats::getEnvironmentVariable ("COMMONPROGRAMFILES", {});
        if (commonFiles.isNotEmpty())
        {
            const auto shared = juce::File (commonFiles).getChildFile ("CWMFX").getChildFile ("MegaDelay").getChildFile (bin);
            if (shared.existsAsFile())
                return shared;
        }
    }
   #elif JUCE_LINUX
    {
        const juce::File candidates[] = {
            juce::File::getSpecialLocation (juce::File::userHomeDirectory).getChildFile (".local/libexec/megadelay").getChildFile (bin),
            juce::File ("/usr/local/libexec/megadelay").getChildFile (bin),
            juce::File ("/usr/libexec/megadelay").getChildFile (bin)
        };
        for (const auto& c : candidates)
            if (c.exists() && c.getLinkedTarget().existsAsFile())
                return c.getLinkedTarget();
    }
   #endif

    return {};
}

bool checkScannerHelperHealth (juce::String* errorOut)
{
    juce::StringArray args;
    args.add ("--health-check");
    const auto res = runHelperCommand (args, 5000, nullptr);
    const bool ok = (res.status == ScanResult::Status::NoPluginsFound || res.status == ScanResult::Status::Success);
    if (! ok && errorOut != nullptr)
        *errorOut = res.errorMessage.isNotEmpty() ? res.errorMessage : "MegaDelayScanner failed health check.";
    return ok;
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
      initialBlacklisted (existingPlugins.getBlacklistedFiles()),
      initialKnownTypes (existingPlugins.getTypes()),
      deadMansPedal (deadMansPedalFile),
      timeoutMs (juce::jmax (500, perPluginTimeoutMs)),
      helperFound (findScannerHelperExecutable().existsAsFile())
{
    // Capture search plans quickly on the caller thread; perform directory walking off the UI thread in run().
    for (int i = 0; i < formatManager.getNumFormats(); ++i)
    {
        auto* fmt = formatManager.getFormat (i);
        if (fmt == nullptr || ! fmt->canScanForPlugins())
            continue;

        const auto searchPaths = fmt->getDefaultLocationsToSearch();
        if (searchPaths.getNumPaths() <= 0)
            continue;

        formatPlans.push_back ({ fmt->getName(), searchPaths });
    }
}

AsyncBatchScanner::~AsyncBatchScanner()
{
    stopScanning();
}

bool AsyncBatchScanner::startScanning()
{
    if (! helperFound || formatPlans.empty())
    {
        finished.store (true, std::memory_order_release);
        return false;
    }

    stopRequested.store (false, std::memory_order_release);
    helperBlocked.store (false, std::memory_order_release);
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
        return finished.load (std::memory_order_acquire) ? 1.0f : 0.0f;
    const int done = completedItems.load (std::memory_order_acquire);
    return juce::jlimit (0.0f, 1.0f, static_cast<float> (done) / static_cast<float> (tot));
}

juce::String AsyncBatchScanner::getCurrentPluginName() const
{
    const juce::ScopedLock sl (stateLock);
    return currentItemLabel;
}

juce::String AsyncBatchScanner::getHelperError() const
{
    const juce::ScopedLock sl (stateLock);
    return helperErrorMessage;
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
    // 1. Verify MegaDelayScanner can actually launch before scanning so Gatekeeper/AV/sandbox
    //    blocks never poison the user's entire plugin blacklist.
    juce::String healthErr;
    if (! checkScannerHelperHealth (&healthErr))
    {
        {
            const juce::ScopedLock sl (stateLock);
            helperErrorMessage = healthErr;
            currentItemLabel = "Scanner blocked: " + healthErr;
        }
        helperBlocked.store (true, std::memory_order_release);
        scanning.store (false, std::memory_order_release);
        finished.store (true, std::memory_order_release);
        return;
    }

    // 2. Discover candidate plugin files off the UI thread.
    {
        const juce::ScopedLock sl (stateLock);
        currentItemLabel = "Discovering plugin folders...";
    }
    juce::AudioPluginFormatManager workerFm;
    juce::addDefaultFormatsToManager (workerFm);
   #if HAS_CLAP_JUCE_EXTENSIONS
    workerFm.addFormat (std::make_unique<megadelay::ClapHostPluginFormat>());
   #endif

    queue.clear();
    for (const auto& plan : formatPlans)
    {
        if (threadShouldExit() || stopRequested.load (std::memory_order_acquire))
            break;

        juce::AudioPluginFormat* fmt = nullptr;
        for (int i = 0; i < workerFm.getNumFormats(); ++i)
        {
            if (auto* cand = workerFm.getFormat (i); cand != nullptr && cand->getName() == plan.formatName)
            {
                fmt = cand;
                break;
            }
        }
        if (fmt == nullptr || ! fmt->canScanForPlugins())
            continue;

        const auto files = fmt->searchPathsForPlugins (plan.searchPaths, true, false);
        for (const auto& fileOrId : files)
        {
            if (threadShouldExit() || stopRequested.load (std::memory_order_acquire))
                break;
            if (fileOrId.isEmpty() || isDisallowedTarget (fileOrId))
                continue;
            if (initialBlacklisted.contains (fileOrId))
                continue;

            bool alreadyFresh = false;
            for (const auto& known : initialKnownTypes)
            {
                if (known.pluginFormatName == plan.formatName && known.fileOrIdentifier == fileOrId)
                {
                    if (! fmt->pluginNeedsRescanning (known))
                        alreadyFresh = true;
                    break;
                }
            }
            if (alreadyFresh)
                continue;

            queue.push_back ({ plan.formatName, fileOrId });
        }
    }

    totalItems.store (static_cast<int> (queue.size()), std::memory_order_release);

    // 3. Scan each candidate out-of-process with timeout/crash isolation.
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

        juce::StringArray args;
        args.add ("--scan");
        args.add (item.formatName);
        args.add (item.fileOrIdentifier);

        auto res = runHelperCommand (args, timeoutMs, &stopRequested);

        if (res.status == ScanResult::Status::Cancelled || threadShouldExit())
            break;

        if (res.status == ScanResult::Status::HelperMissing || res.status == ScanResult::Status::Failed)
        {
            // Launch failure (e.g. sandbox EPERM or AV block): count failure without blacklisting healthy plugins.
            failedCount.fetch_add (1, std::memory_order_relaxed);
            completedItems.fetch_add (1, std::memory_order_release);
            continue;
        }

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
