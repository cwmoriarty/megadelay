#include "PluginProcessor.h"
#include "ProcessorHelpers.h"
#include "PluginEditor.h"
#include "OutOfProcessScanner.h"
#if HAS_CLAP_JUCE_EXTENSIONS
 #include "ClapHostFormat.h"
#endif
#include <chrono>
#include <unordered_map>

namespace
{
class SharedAutoPluginScanner;

struct SharedPluginEnvironment : private juce::ChangeListener
{
    SharedPluginEnvironment()
    {
        juce::addDefaultFormatsToManager (formatManager);
       #if HAS_CLAP_JUCE_EXTENSIONS
        formatManager.addFormat (std::make_unique<megadelay::ClapHostPluginFormat>());
       #endif

        juce::PropertiesFile::Options propOpts;
        propOpts.applicationName = "MegaDelay";
        propOpts.filenameSuffix = ".settings";
        propOpts.folderName = "MegaDelay";
        propOpts.osxLibrarySubFolder = "Application Support";
        propOpts.storageFormat = juce::PropertiesFile::storeAsXML;

        appDataDir = propOpts.getDefaultFile().getParentDirectory();
        appDataDir.createDirectory();
        knownPluginsXmlFile = appDataDir.getChildFile ("KnownPlugins.xml");

        {
            juce::InterProcessLock ipLock ("MegaDelaySettingsLock");
            const bool gotLock = ipLock.enter (250);
            scannerProps = std::make_unique<juce::PropertiesFile> (propOpts);

            if (scannerProps != nullptr)
            {
                const juce::ScopedLock sl (prefsLock);
                const auto savedDisabled = scannerProps->getValue ("disabledPluginIds");
                if (savedDisabled.isNotEmpty())
                {
                    disabledPluginIds.addTokens (savedDisabled, "|", "");
                    disabledPluginIds.trim();
                    disabledPluginIds.removeEmptyStrings();
                }

                const auto savedFavs = scannerProps->getValue ("favoritePresetKeys");
                if (savedFavs.isNotEmpty())
                {
                    favoritePresetKeys.addTokens (savedFavs, "|", "");
                    favoritePresetKeys.trim();
                    favoritePresetKeys.removeEmptyStrings();
                }

                uiLightTheme.store (scannerProps->getBoolValue ("uiLightTheme", false), std::memory_order_release);
            }

            if (knownPluginsXmlFile.existsAsFile())
            {
                if (auto xml = parseXmlFileSafely (knownPluginsXmlFile))
                    knownPlugins.recreateFromXml (*xml);
            }

            if (gotLock)
                ipLock.exit();
        }

        knownPlugins.addChangeListener (this);
    }

    ~SharedPluginEnvironment() override;

    void saveKnownPluginsCache() const
    {
        if (! appDataDir.exists())
            appDataDir.createDirectory();

        juce::InterProcessLock ipLock ("MegaDelaySettingsLock");
        const bool gotLock = ipLock.enter (500);
        if (! gotLock)
            return;

        // Merge with any plugins added/updated by another MegaDelay instance on disk before writing.
        juce::KnownPluginList merged;
        if (knownPluginsXmlFile.existsAsFile())
        {
            if (auto diskXml = parseXmlFileSafely (knownPluginsXmlFile))
                merged.recreateFromXml (*diskXml);
        }
        for (const auto& t : knownPlugins.getTypes())
            merged.addType (t);
        for (const auto& b : knownPlugins.getBlacklistedFiles())
            merged.addToBlacklist (b);

        if (auto xml = merged.createXml())
            xml->writeTo (knownPluginsXmlFile);
        ipLock.exit();
    }

    void changeListenerCallback (juce::ChangeBroadcaster* source) override
    {
        const juce::ScopedLock sl (callbackLock);
        if (shuttingDown.load (std::memory_order_acquire))
            return;
        if (source == &knownPlugins)
            saveKnownPluginsCache();
    }

    bool isAutoScanning() const noexcept;
    void startDefaultPluginScanIfEmpty();

    struct SingleFileScanJob
    {
        juce::File file;
        juce::String path;
        int timeoutMs = 12000;
        std::function<void (megadelay::oop::ScanResult)> deliver;
    };

    class SingleFileScanWorker final : private juce::Thread
    {
    public:
        SingleFileScanWorker() : juce::Thread ("MegaDelaySingleScan") {}
        ~SingleFileScanWorker() override { shutdown(); }

        void enqueue (SingleFileScanJob job)
        {
            if (shuttingDown.load (std::memory_order_acquire))
                return;
            {
                const juce::ScopedLock sl (lock);
                queue.push_back (std::move (job));
            }
            startThread (juce::Thread::Priority::background);
            notify();
        }

        void shutdown()
        {
            shuttingDown.store (true, std::memory_order_release);
            cancelFlag.store (true, std::memory_order_release);
            signalThreadShouldExit();
            notify();
            if (isThreadRunning())
                stopThread (4000);
            const juce::ScopedLock sl (lock);
            queue.clear();
        }

    private:
        void run() override
        {
            while (! threadShouldExit() && ! shuttingDown.load (std::memory_order_acquire))
            {
                SingleFileScanJob job;
                bool hasJob = false;
                {
                    const juce::ScopedLock sl (lock);
                    if (! queue.empty())
                    {
                        job = std::move (queue.front());
                        queue.erase (queue.begin());
                        hasJob = true;
                    }
                }
                if (! hasJob)
                {
                    wait (200);
                    continue;
                }

                megadelay::oop::ScanResult res;
                if (megadelay::oop::findScannerHelperExecutable().existsAsFile())
                {
                    juce::StringArray args;
                    args.add ("--scan-any");
                    args.add (job.path);
                    res = megadelay::oop::runHelperCommand (args, job.timeoutMs, &cancelFlag);
                }
                else
                {
                    res.status = megadelay::oop::ScanResult::Status::HelperMissing;
                    res.errorMessage = "MegaDelayScanner helper not found.";
                }

                if (! shuttingDown.load (std::memory_order_acquire) && job.deliver != nullptr)
                    job.deliver (std::move (res));
            }
        }

        juce::CriticalSection lock;
        std::vector<SingleFileScanJob> queue;
        std::atomic<bool> cancelFlag { false };
        std::atomic<bool> shuttingDown { false };
    };

    juce::AudioPluginFormatManager formatManager;
    juce::KnownPluginList knownPlugins;
    std::unique_ptr<juce::PropertiesFile> scannerProps;
    juce::File appDataDir;
    juce::File knownPluginsXmlFile;
    mutable juce::CriticalSection prefsLock;
    juce::StringArray disabledPluginIds;
    juce::StringArray favoritePresetKeys;
    std::atomic<bool> uiLightTheme { false };
    juce::CriticalSection callbackLock;
    std::atomic<bool> shuttingDown { false };
    std::unique_ptr<SharedAutoPluginScanner> autoScanner;
    SingleFileScanWorker singleFileScanWorker;
};

class SharedAutoPluginScanner : private juce::Timer
{
public:
    explicit SharedAutoPluginScanner (SharedPluginEnvironment& ownerEnv)
        : env (ownerEnv)
    {
        if (megadelay::oop::findScannerHelperExecutable().existsAsFile())
        {
            oopScanner = std::make_unique<megadelay::oop::AsyncBatchScanner> (
                env.formatManager,
                env.knownPlugins,
                env.appDataDir.getChildFile ("DeadMansPedal.txt"),
                12000);
            if (oopScanner->startScanning())
            {
                scanningActive.store (true, std::memory_order_release);
                startTimer (80);
                return;
            }
            oopScanner.reset();
            return;
        }

        for (int i = 0; i < env.formatManager.getNumFormats(); ++i)
        {
            if (auto* fmt = env.formatManager.getFormat (i))
            {
                if (fmt->canScanForPlugins())
                    formatsToScan.push_back (fmt);
            }
        }

        if (! formatsToScan.empty())
        {
            advanceFormat();
            if (scanner != nullptr)
            {
                scanningActive.store (true, std::memory_order_release);
                startTimer (15);
            }
        }
    }

    ~SharedAutoPluginScanner() override
    {
        shuttingDown.store (true, std::memory_order_release);
        stopTimer();
        const juce::ScopedLock sl (callbackLock);
        scanningActive.store (false, std::memory_order_release);
        if (oopScanner != nullptr)
            oopScanner->stopScanning();
        oopScanner.reset();
        scanner.reset();
    }

    bool isScanning() const noexcept { return scanningActive.load (std::memory_order_acquire); }

private:
    void advanceFormat()
    {
        scanner.reset();
        while (formatIndex < formatsToScan.size())
        {
            auto* fmt = formatsToScan[formatIndex++];
            auto searchPaths = fmt->getDefaultLocationsToSearch();
            if (searchPaths.getNumPaths() > 0)
            {
                scanner = std::make_unique<juce::PluginDirectoryScanner> (
                    env.knownPlugins,
                    *fmt,
                    searchPaths,
                    true,
                    env.appDataDir.getChildFile ("DeadMansPedal.txt"),
                    false);
                return;
            }
        }
    }

    void timerCallback() override
    {
        const juce::ScopedLock sl (callbackLock);
        if (shuttingDown.load (std::memory_order_acquire))
            return;

        if (oopScanner != nullptr)
        {
            oopScanner->drainCompletedInto (env.knownPlugins);
            if (oopScanner->hasFinished())
            {
                oopScanner->drainCompletedInto (env.knownPlugins);
                scanningActive.store (false, std::memory_order_release);
                stopTimer();
                oopScanner.reset();
                env.saveKnownPluginsCache();
            }
            return;
        }

        if (scanner == nullptr)
        {
            scanningActive.store (false, std::memory_order_release);
            stopTimer();
            env.saveKnownPluginsCache();
            return;
        }

        const auto nextFile = scanner->getNextPluginFileThatWillBeScanned();
        if (isMegaDelayPluginIdentifier (nextFile))
        {
            scanner->skipNextFile();
            return;
        }

        juce::String pluginName;
        if (! scanner->scanNextFile (true, pluginName))
        {
            advanceFormat();
            if (scanner == nullptr)
            {
                scanningActive.store (false, std::memory_order_release);
                stopTimer();
                env.saveKnownPluginsCache();
            }
        }
    }

    SharedPluginEnvironment& env;
    juce::CriticalSection callbackLock;
    std::atomic<bool> shuttingDown { false };
    std::atomic<bool> scanningActive { false };
    std::unique_ptr<megadelay::oop::AsyncBatchScanner> oopScanner;
    std::vector<juce::AudioPluginFormat*> formatsToScan;
    size_t formatIndex = 0;
    std::unique_ptr<juce::PluginDirectoryScanner> scanner;
};

SharedPluginEnvironment::~SharedPluginEnvironment()
{
    shuttingDown.store (true, std::memory_order_release);
    singleFileScanWorker.shutdown();
    autoScanner.reset();
    knownPlugins.removeChangeListener (this);
    {
        juce::InterProcessLock ipLock ("MegaDelaySettingsLock");
        const bool gotLock = ipLock.enter (250);
        if (scannerProps != nullptr)
            scannerProps->saveIfNeeded();
        if (gotLock)
            ipLock.exit();
    }
    const juce::ScopedLock sl (callbackLock);
}

bool SharedPluginEnvironment::isAutoScanning() const noexcept
{
    return autoScanner != nullptr && autoScanner->isScanning();
}

void SharedPluginEnvironment::startDefaultPluginScanIfEmpty()
{
    if (knownPlugins.getNumTypes() > 0 || autoScanner != nullptr)
        return;

    if (auto* mm = juce::MessageManager::getInstanceWithoutCreating())
    {
        if (mm->isThisTheMessageThread())
            autoScanner = std::make_unique<SharedAutoPluginScanner> (*this);
    }
}

bool isLatencyAffectingParamId (const juce::String& id) noexcept
{
    if (id == "adtEnable" || id == "delayOff" || id == "numTaps" || id == "timeMs"
        || id == "tempoSync" || id == "leftClockDiv" || id == "rightClockDiv"
        || id == "stereoRatio" || id == "stereoSpreadMs" || id == "spacingMode"
        || id == "drag" || id == "tapSpread" || id == "tapSkew" || id == "tapRandom"
        || id == "grooveSwing" || id == "grooveFeel" || id == "netWarpAmt"
        || id == "masterWetBypass" || id == "oddInsertBypass" || id == "evenInsertBypass")
    {
        return true;
    }

    if (id.startsWith ("tap"))
    {
        return id.endsWith ("subdiv") || id.endsWith ("freeTime") || id.endsWith ("freeRatio")
            || id.endsWith ("clkRate") || id.endsWith ("serial") || id.endsWith ("bypass")
            || id.endsWith ("mute") || id.endsWith ("solo");
    }
    return false;
}

bool isLazyBufferParamId (const juce::String& id) noexcept
{
    return id == "freeze" || id == "looperPostFx" || id == "freezeMode"
        || id == "cooperMode" || id == "cooperMix"
        || id == "adtEnable"
        || id == "microLoopMix" || id == "stretchWeaveAmt"
        || id == "combEnable"
        || id == "springMode" || id == "springAmt" || id == "tubeEnsembleAmt"
        || id == "cdSkipAmt" || id == "reelSplices"
        || id == "geneSlide" || id == "sparScatter"
        || id == "ramScrub" || id == "halfSpeedBlur" || id == "motorInertia"
        || id == "tapPitchResMode" || id == "tapPitchResMix"
        || id == "fbReturnDelayMs"
        || id == "portal0Lvl" || id == "portal1Lvl" || id == "portal2Lvl"
        || id == "memScanEnable";
}

} // namespace

struct MegaDelayProcessor::SharedEnvHolder
{
    juce::SharedResourcePointer<SharedPluginEnvironment> env;
};

class MegaDelayProcessor::ParamChangeWatcher : public juce::AudioProcessorParameter::Listener
{
public:
    explicit ParamChangeWatcher (MegaDelayProcessor& ownerProc)
        : proc (ownerProc),
          latencyListener (ownerProc),
          lazyListener (ownerProc)
    {
        for (auto* p : proc.getParameters())
        {
            if (p != nullptr)
            {
                p->addListener (this);
                if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (p))
                {
                    const auto id = ranged->getParameterID();
                    if (isLatencyAffectingParamId (id))
                    {
                        latencyParamIds.add (id);
                        proc.apvts.addParameterListener (id, &latencyListener);
                    }
                    if (isLazyBufferParamId (id))
                    {
                        lazyParamIds.add (id);
                        proc.apvts.addParameterListener (id, &lazyListener);
                    }
                }
            }
        }
    }

    ~ParamChangeWatcher() override
    {
        for (const auto& id : latencyParamIds)
            proc.apvts.removeParameterListener (id, &latencyListener);
        for (const auto& id : lazyParamIds)
            proc.apvts.removeParameterListener (id, &lazyListener);
        for (auto* p : proc.getParameters())
            if (p != nullptr)
                p->removeListener (this);
    }

    void parameterValueChanged (int, float) override
    {
        proc.bumpStateRevision();
    }

    void parameterGestureChanged (int, bool) override {}

private:
    struct LatencyListener final : public juce::AudioProcessorValueTreeState::Listener
    {
        explicit LatencyListener (MegaDelayProcessor& ownerProc) : proc (ownerProc) {}
        void parameterChanged (const juce::String&, float) override
        {
            proc.bumpStateRevision();
            proc.latencySyncNeeded.store (true, std::memory_order_release);
            if (proc.suppressParamSync.load (std::memory_order_acquire) == 0
                && ! proc.inProcessBlockFlag.load (std::memory_order_relaxed))
            {
                if (auto* mm = juce::MessageManager::getInstanceWithoutCreating())
                    if (mm->isThisTheMessageThread())
                        proc.syncReportedLatencyOnMessageThread();
            }
        }
        MegaDelayProcessor& proc;
    };

    struct LazyBufferListener final : public juce::AudioProcessorValueTreeState::Listener
    {
        explicit LazyBufferListener (MegaDelayProcessor& ownerProc) : proc (ownerProc) {}
        void parameterChanged (const juce::String&, float) override
        {
            proc.bumpStateRevision();
            if (proc.suppressParamSync.load (std::memory_order_acquire) == 0
                && ! proc.inProcessBlockFlag.load (std::memory_order_relaxed))
            {
                if (auto* mm = juce::MessageManager::getInstanceWithoutCreating())
                    if (mm->isThisTheMessageThread())
                        proc.ensureActiveLazyBuffersOffThread();
            }
        }
        MegaDelayProcessor& proc;
    };

    MegaDelayProcessor& proc;
    LatencyListener latencyListener;
    LazyBufferListener lazyListener;
    juce::StringArray latencyParamIds;
    juce::StringArray lazyParamIds;
};

// Applies A/B Morph, VST Macro, Sequencer/Robots, MIDI Learn, and deferred PDC sync on the message thread.
class MegaDelayProcessor::AutomationPoller : private juce::Timer
{
public:
    explicit AutomationPoller (MegaDelayProcessor& ownerProc) : proc (ownerProc) { startTimerHz (30); }
    ~AutomationPoller() override
    {
        shuttingDown.store (true, std::memory_order_release);
        stopTimer();
        const juce::ScopedLock sl (callbackLock);
    }

private:
    void timerCallback() override
    {
        const juce::ScopedLock sl (callbackLock);
        if (shuttingDown.load (std::memory_order_acquire))
            return;

        proc.pollVstMacroAutomation();
        proc.pollMorphAutomation();
        proc.pollMetaScanAutomation();
        proc.pollRigMacroAutomation();
        proc.pollSequencerAndRobots (1.0 / 30.0);
        proc.pollMidiMappings();
        proc.commitPendingStrumCapture();
        proc.pollUndoTracker();
        if (proc.latencySyncNeeded.exchange (false, std::memory_order_acq_rel)
            || proc.pendingReportedLatency.load (std::memory_order_acquire) != proc.getLatencySamples())
        {
            proc.syncReportedLatencyOnMessageThread();
        }
        if (proc.isMemoryScanEnabled() && (! proc.isMemoryScanAllocated() || proc.needsMemoryScanRealloc()))
            proc.ensureMemoryScanReady();
        proc.serviceLazyBufferRequestsOffThread();
    }

    MegaDelayProcessor& proc;
    juce::CriticalSection callbackLock;
    std::atomic<bool> shuttingDown { false };
};

MegaDelayProcessor::MegaDelayProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput  ("Input",     juce::AudioChannelSet::stereo(), true)
                          .withInput  ("Sidechain", juce::AudioChannelSet::stereo(), false)
                          .withOutput ("Output",    juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, juce::Identifier ("Params"), createParameterLayout())
{
    rawGlobal.timeMs      = apvts.getRawParameterValue ("timeMs");
    rawGlobal.feedback    = apvts.getRawParameterValue ("feedback");
    rawGlobal.mix         = apvts.getRawParameterValue ("mix");
    rawGlobal.killDry     = apvts.getRawParameterValue ("killDry");
    rawGlobal.trails      = apvts.getRawParameterValue ("trails");
    rawGlobal.fbAllTaps   = apvts.getRawParameterValue ("fbAllTaps");
    rawGlobal.numTaps     = apvts.getRawParameterValue ("numTaps");
    rawGlobal.spacingMode = apvts.getRawParameterValue ("spacingMode");
    rawGlobal.taper       = apvts.getRawParameterValue ("taper");
    rawGlobal.drag        = apvts.getRawParameterValue ("drag");
    rawGlobal.preampModel = apvts.getRawParameterValue ("preampModel");
    rawGlobal.preampDrive = apvts.getRawParameterValue ("preampDrive");
    rawGlobal.inputSwell  = apvts.getRawParameterValue ("inputSwell");
    rawGlobal.dacModel    = apvts.getRawParameterValue ("dacModel");
    rawGlobal.clockMult   = apvts.getRawParameterValue ("clockMult");
    rawGlobal.duck        = apvts.getRawParameterValue ("duck");
    rawGlobal.sidechainExt = apvts.getRawParameterValue ("sidechainExt");
    rawGlobal.fbComp      = apvts.getRawParameterValue ("fbComp");
    rawGlobal.freeze      = apvts.getRawParameterValue ("freeze");
    rawGlobal.delayOff    = apvts.getRawParameterValue ("delayOff");
    rawGlobal.vstMacro    = apvts.getRawParameterValue ("vstMacro");
    rawGlobal.xoverMode     = apvts.getRawParameterValue ("xoverMode");
    rawGlobal.xoverFreq     = apvts.getRawParameterValue ("xoverFreq");
    rawGlobal.stereoMode    = apvts.getRawParameterValue ("stereoMode");
    rawGlobal.stereoWidth   = apvts.getRawParameterValue ("stereoWidth");
    rawGlobal.grooveSwing   = apvts.getRawParameterValue ("grooveSwing");
    rawGlobal.grooveFeel    = apvts.getRawParameterValue ("grooveFeel");
    rawGlobal.tapSpread     = apvts.getRawParameterValue ("tapSpread");
    rawGlobal.tapSkew       = apvts.getRawParameterValue ("tapSkew");
    rawGlobal.tapRandom     = apvts.getRawParameterValue ("tapRandom");
    rawGlobal.freezeMode    = apvts.getRawParameterValue ("freezeMode");
    rawGlobal.loopHalfSpeed = apvts.getRawParameterValue ("loopHalfSpeed");
    rawGlobal.loopReverse   = apvts.getRawParameterValue ("loopReverse");
    rawGlobal.eraMode       = apvts.getRawParameterValue ("eraMode");
    rawGlobal.echoDensity   = apvts.getRawParameterValue ("echoDensity");
    rawGlobal.abMorph       = apvts.getRawParameterValue ("abMorph");

    rawGlobal.tempoSync       = apvts.getRawParameterValue ("tempoSync");
    rawGlobal.tapTempoMode    = apvts.getRawParameterValue ("tapTempoMode");
    rawGlobal.accentCurve     = apvts.getRawParameterValue ("accentCurve");
    rawGlobal.accentDepth     = apvts.getRawParameterValue ("accentDepth");
    rawGlobal.delaySlewMs     = apvts.getRawParameterValue ("delaySlewMs");
    rawGlobal.rubberSlewMs    = apvts.getRawParameterValue ("rubberSlewMs");
    rawGlobal.mashAmount      = apvts.getRawParameterValue ("mashAmount");
    rawGlobal.scaleMode       = apvts.getRawParameterValue ("scaleMode");
    rawGlobal.scaleRoot       = apvts.getRawParameterValue ("scaleRoot");
    rawGlobal.octSubMix       = apvts.getRawParameterValue ("octSubMix");
    rawGlobal.octUp1Mix       = apvts.getRawParameterValue ("octUp1Mix");
    rawGlobal.octUp2Mix       = apvts.getRawParameterValue ("octUp2Mix");
    rawGlobal.fbEqFreq        = apvts.getRawParameterValue ("fbEqFreq");
    rawGlobal.fbEqQ           = apvts.getRawParameterValue ("fbEqQ");
    rawGlobal.fbEqGainDb      = apvts.getRawParameterValue ("fbEqGainDb");
    rawGlobal.tiltEqDb        = apvts.getRawParameterValue ("tiltEqDb");
    rawGlobal.sweepRateHz     = apvts.getRawParameterValue ("sweepRateHz");
    rawGlobal.sweepDepth      = apvts.getRawParameterValue ("sweepDepth");
    rawGlobal.autopanRateHz   = apvts.getRawParameterValue ("autopanRateHz");
    rawGlobal.autopanDepth    = apvts.getRawParameterValue ("autopanDepth");
    rawGlobal.diffSize        = apvts.getRawParameterValue ("diffSize");
    rawGlobal.diffModRate     = apvts.getRawParameterValue ("diffModRate");
    rawGlobal.diffModDepth    = apvts.getRawParameterValue ("diffModDepth");
    rawGlobal.slurmAmt        = apvts.getRawParameterValue ("slurmAmt");
    rawGlobal.recPanAmt       = apvts.getRawParameterValue ("recPanAmt");
    rawGlobal.stereoRatio     = apvts.getRawParameterValue ("stereoRatio");
    rawGlobal.stereoSpreadMs  = apvts.getRawParameterValue ("stereoSpreadMs");
    rawGlobal.wetPhaseMode    = apvts.getRawParameterValue ("wetPhaseMode");
    rawGlobal.psModMode       = apvts.getRawParameterValue ("psModMode");
    rawGlobal.psModRateHz     = apvts.getRawParameterValue ("psModRateHz");
    rawGlobal.psModDepth      = apvts.getRawParameterValue ("psModDepth");
    rawGlobal.loopTopology    = apvts.getRawParameterValue ("loopTopology");
    rawGlobal.shThreshold     = apvts.getRawParameterValue ("shThreshold");
    rawGlobal.looperPostFx    = apvts.getRawParameterValue ("looperPostFx");
    rawGlobal.tapeAge         = apvts.getRawParameterValue ("tapeAge");
    rawGlobal.driveNoise      = apvts.getRawParameterValue ("driveNoise");
    rawGlobal.companderOn     = apvts.getRawParameterValue ("companderOn");
    rawGlobal.envFollowTarget = apvts.getRawParameterValue ("envFollowTarget");
    rawGlobal.envFollowDepth  = apvts.getRawParameterValue ("envFollowDepth");
    rawGlobal.fbPolarity      = apvts.getRawParameterValue ("fbPolarity");
    rawGlobal.crossFeedback   = apvts.getRawParameterValue ("crossFeedback");
    rawGlobal.leftClockDiv    = apvts.getRawParameterValue ("leftClockDiv");
    rawGlobal.rightClockDiv   = apvts.getRawParameterValue ("rightClockDiv");
    rawGlobal.timeChangeMode  = apvts.getRawParameterValue ("timeChangeMode");
    rawGlobal.metaScan        = apvts.getRawParameterValue ("metaScan");

    rawGlobal.clockModWave     = apvts.getRawParameterValue ("clockModWave");
    rawGlobal.clockModRate     = apvts.getRawParameterValue ("clockModRate");
    rawGlobal.clockModDepth    = apvts.getRawParameterValue ("clockModDepth");
    rawGlobal.clockModShape    = apvts.getRawParameterValue ("clockModShape");
    rawGlobal.clockModRand     = apvts.getRawParameterValue ("clockModRand");
    rawGlobal.clockModGlide    = apvts.getRawParameterValue ("clockModGlide");
    rawGlobal.overModScale     = apvts.getRawParameterValue ("overModScale");
    rawGlobal.vcoFactor           = apvts.getRawParameterValue ("vcoFactor");
    rawGlobal.selfFmAmt           = apvts.getRawParameterValue ("selfFmAmt");
    rawGlobal.clockModStereoPhase = apvts.getRawParameterValue ("clockModStereoPhase");
    rawGlobal.presetLockCore      = apvts.getRawParameterValue ("presetLockCore");
    for (int m = 0; m < kNumRigMacros; ++m)
        rawGlobal.rigMacros[static_cast<size_t> (m)] = apvts.getRawParameterValue ("rigMacro" + juce::String (m));

    rawGlobal.envWarpAmt       = apvts.getRawParameterValue ("envWarpAmt");
    rawGlobal.envWarpThresh    = apvts.getRawParameterValue ("envWarpThresh");
    rawGlobal.envWarpRunaway   = apvts.getRawParameterValue ("envWarpRunaway");
    rawGlobal.degradeAmt       = apvts.getRawParameterValue ("degradeAmt");
    rawGlobal.bitCrushBits     = apvts.getRawParameterValue ("bitCrushBits");
    rawGlobal.vhsScrape        = apvts.getRawParameterValue ("vhsScrape");
    rawGlobal.burnTape         = apvts.getRawParameterValue ("burnTape");
    rawGlobal.revTremAmt       = apvts.getRawParameterValue ("revTremAmt");
    rawGlobal.spliceClick      = apvts.getRawParameterValue ("spliceClick");

    rawGlobal.freqShiftHz      = apvts.getRawParameterValue ("freqShiftHz");
    rawGlobal.freqShiftMode    = apvts.getRawParameterValue ("freqShiftMode");
    rawGlobal.freqShiftMix     = apvts.getRawParameterValue ("freqShiftMix");
    rawGlobal.ghostAmt         = apvts.getRawParameterValue ("ghostAmt");
    rawGlobal.ghostDetuneHz    = apvts.getRawParameterValue ("ghostDetuneHz");
    rawGlobal.spectralModMode  = apvts.getRawParameterValue ("spectralModMode");
    rawGlobal.spectralModRate  = apvts.getRawParameterValue ("spectralModRate");
    rawGlobal.spectralModDepth = apvts.getRawParameterValue ("spectralModDepth");
    rawGlobal.spectralModFb    = apvts.getRawParameterValue ("spectralModFb");
    rawGlobal.magicAmt         = apvts.getRawParameterValue ("magicAmt");

    rawGlobal.playheadPitchMode = apvts.getRawParameterValue ("playheadPitchMode");
    rawGlobal.cooperMode        = apvts.getRawParameterValue ("cooperMode");
    rawGlobal.cooperMix         = apvts.getRawParameterValue ("cooperMix");
    rawGlobal.adtEnable         = apvts.getRawParameterValue ("adtEnable");
    rawGlobal.adtOffsetMs       = apvts.getRawParameterValue ("adtOffsetMs");
    rawGlobal.adtRateHz         = apvts.getRawParameterValue ("adtRateHz");
    rawGlobal.adtDepth          = apvts.getRawParameterValue ("adtDepth");
    rawGlobal.steedEqAmt        = apvts.getRawParameterValue ("steedEqAmt");
    rawGlobal.satinIps          = apvts.getRawParameterValue ("satinIps");
    rawGlobal.satinAzimuthMs    = apvts.getRawParameterValue ("satinAzimuthMs");
    rawGlobal.satinCrosstalk    = apvts.getRawParameterValue ("satinCrosstalk");
    rawGlobal.satinDolbyA       = apvts.getRawParameterValue ("satinDolbyA");

    rawGlobal.memScanEnable     = apvts.getRawParameterValue ("memScanEnable");
    rawGlobal.memScanPos        = apvts.getRawParameterValue ("memScanPos");
    rawGlobal.memScanWander     = apvts.getRawParameterValue ("memScanWander");
    rawGlobal.memScanMix        = apvts.getRawParameterValue ("memScanMix");
    rawGlobal.loopEditWindow    = apvts.getRawParameterValue ("loopEditWindow");
    rawGlobal.loopStartTrimMs   = apvts.getRawParameterValue ("loopStartTrimMs");
    rawGlobal.loopEndTrimMs     = apvts.getRawParameterValue ("loopEndTrimMs");
    rawGlobal.midiPitchEnable   = apvts.getRawParameterValue ("midiPitchEnable");
    rawGlobal.midiPitchNote     = apvts.getRawParameterValue ("midiPitchNote");
    rawGlobal.midiPitchRoot     = apvts.getRawParameterValue ("midiPitchRoot");
    rawGlobal.bufJumpMode       = apvts.getRawParameterValue ("bufJumpMode");
    rawGlobal.bufJumpRate       = apvts.getRawParameterValue ("bufJumpRate");
    rawGlobal.bufJumpProb       = apvts.getRawParameterValue ("bufJumpProb");

    rawGlobal.microLoopMs       = apvts.getRawParameterValue ("microLoopMs");
    rawGlobal.microLoopMix      = apvts.getRawParameterValue ("microLoopMix");
    rawGlobal.dropperProb       = apvts.getRawParameterValue ("dropperProb");
    rawGlobal.trimmerAmt        = apvts.getRawParameterValue ("trimmerAmt");
    rawGlobal.stretchWeaveAmt   = apvts.getRawParameterValue ("stretchWeaveAmt");
    rawGlobal.slicerMode        = apvts.getRawParameterValue ("slicerMode");
    rawGlobal.slicerDepth       = apvts.getRawParameterValue ("slicerDepth");
    rawGlobal.slicerRateHz      = apvts.getRawParameterValue ("slicerRateHz");
    rawGlobal.tapScannerMode    = apvts.getRawParameterValue ("tapScannerMode");
    rawGlobal.tapScannerRateHz  = apvts.getRawParameterValue ("tapScannerRateHz");

    rawGlobal.seqMode           = apvts.getRawParameterValue ("seqMode");
    rawGlobal.seqRateHz         = apvts.getRawParameterValue ("seqRateHz");
    rawGlobal.seqSmooth         = apvts.getRawParameterValue ("seqSmooth");
    for (int r = 0; r < kNumRobots; ++r)
    {
        const auto pfx = "robot" + juce::String (r);
        rawGlobal.robotTarget[static_cast<size_t> (r)] = apvts.getRawParameterValue (pfx + "Target");
        rawGlobal.robotWave[static_cast<size_t> (r)]   = apvts.getRawParameterValue (pfx + "Wave");
        rawGlobal.robotRate[static_cast<size_t> (r)]   = apvts.getRawParameterValue (pfx + "Rate");
        rawGlobal.robotDepth[static_cast<size_t> (r)]  = apvts.getRawParameterValue (pfx + "Depth");
    }
    rawGlobal.netWarpAmt        = apvts.getRawParameterValue ("netWarpAmt");
    rawGlobal.echorecSwellAmt   = apvts.getRawParameterValue ("echorecSwellAmt");
    rawGlobal.brokenTapAmt      = apvts.getRawParameterValue ("brokenTapAmt");
    rawGlobal.masterFuzz        = apvts.getRawParameterValue ("masterFuzz");

    rawGlobal.combEnable        = apvts.getRawParameterValue ("combEnable");
    rawGlobal.combMidiNote      = apvts.getRawParameterValue ("combMidiNote");
    rawGlobal.combDecay         = apvts.getRawParameterValue ("combDecay");
    rawGlobal.combColor         = apvts.getRawParameterValue ("combColor");
    rawGlobal.combGlimmer       = apvts.getRawParameterValue ("combGlimmer");
    rawGlobal.combModalAmt      = apvts.getRawParameterValue ("combModalAmt");
    rawGlobal.bbdStages         = apvts.getRawParameterValue ("bbdStages");
    rawGlobal.bbdAaBypass       = apvts.getRawParameterValue ("bbdAaBypass");
    rawGlobal.bbdClockBleed     = apvts.getRawParameterValue ("bbdClockBleed");
    rawGlobal.springMode        = apvts.getRawParameterValue ("springMode");
    rawGlobal.springAmt         = apvts.getRawParameterValue ("springAmt");
    rawGlobal.tubeEnsembleAmt   = apvts.getRawParameterValue ("tubeEnsembleAmt");

    rawGlobal.cdSkipAmt         = apvts.getRawParameterValue ("cdSkipAmt");
    rawGlobal.cdSkipRateHz      = apvts.getRawParameterValue ("cdSkipRateHz");
    rawGlobal.cmosBendAmt       = apvts.getRawParameterValue ("cmosBendAmt");
    rawGlobal.reelSplices       = apvts.getRawParameterValue ("reelSplices");
    rawGlobal.geneSize          = apvts.getRawParameterValue ("geneSize");
    rawGlobal.geneSlide         = apvts.getRawParameterValue ("geneSlide");
    rawGlobal.sparScatter       = apvts.getRawParameterValue ("sparScatter");
    rawGlobal.ramMode           = apvts.getRawParameterValue ("ramMode");
    rawGlobal.ramScrub          = apvts.getRawParameterValue ("ramScrub");
    rawGlobal.ramBend           = apvts.getRawParameterValue ("ramBend");
    rawGlobal.halfSpeedBlur     = apvts.getRawParameterValue ("halfSpeedBlur");
    rawGlobal.overdubWear       = apvts.getRawParameterValue ("overdubWear");
    rawGlobal.motorInertia      = apvts.getRawParameterValue ("motorInertia");
    rawGlobal.dualPtChaos       = apvts.getRawParameterValue ("dualPtChaos");
    rawGlobal.chromaAmt         = apvts.getRawParameterValue ("chromaAmt");

    rawGlobal.tapPitchResMode   = apvts.getRawParameterValue ("tapPitchResMode");
    rawGlobal.tapPitchResMix    = apvts.getRawParameterValue ("tapPitchResMix");
    for (int p = 0; p < kNumPortals; ++p)
    {
        const auto pfx = "portal" + juce::String (p);
        rawGlobal.portalSrc[static_cast<size_t> (p)] = apvts.getRawParameterValue (pfx + "Src");
        rawGlobal.portalDst[static_cast<size_t> (p)] = apvts.getRawParameterValue (pfx + "Dst");
        rawGlobal.portalLvl[static_cast<size_t> (p)] = apvts.getRawParameterValue (pfx + "Lvl");
    }
    rawGlobal.fbGateThreshDb    = apvts.getRawParameterValue ("fbGateThreshDb");
    rawGlobal.fbGateHoldMs      = apvts.getRawParameterValue ("fbGateHoldMs");
    rawGlobal.fbGateRelMs       = apvts.getRawParameterValue ("fbGateRelMs");
    rawGlobal.fbReturnDelayMs   = apvts.getRawParameterValue ("fbReturnDelayMs");
    rawGlobal.fbReturnFeel      = apvts.getRawParameterValue ("fbReturnFeel");
    rawGlobal.tapeDropouts      = apvts.getRawParameterValue ("tapeDropouts");
    rawGlobal.tapeDust          = apvts.getRawParameterValue ("tapeDust");

    rawGlobal.fbInsertBypass    = apvts.getRawParameterValue ("fbInsertBypass");
    rawGlobal.fbInsertMix       = apvts.getRawParameterValue ("fbInsertMix");
    rawGlobal.fbInsertSleep     = apvts.getRawParameterValue ("fbInsertSleep");
    rawGlobal.fbInsertMacroMin  = apvts.getRawParameterValue ("fbInsertMacroMin");
    rawGlobal.fbInsertMacroMax  = apvts.getRawParameterValue ("fbInsertMacroMax");
    rawGlobal.masterWetBypass   = apvts.getRawParameterValue ("masterWetBypass");
    rawGlobal.masterWetMix      = apvts.getRawParameterValue ("masterWetMix");
    rawGlobal.masterWetSleep    = apvts.getRawParameterValue ("masterWetSleep");
    rawGlobal.masterWetMacroMin = apvts.getRawParameterValue ("masterWetMacroMin");
    rawGlobal.masterWetMacroMax = apvts.getRawParameterValue ("masterWetMacroMax");
    rawGlobal.oddInsertBypass   = apvts.getRawParameterValue ("oddInsertBypass");
    rawGlobal.oddInsertMix      = apvts.getRawParameterValue ("oddInsertMix");
    rawGlobal.oddInsertSleep    = apvts.getRawParameterValue ("oddInsertSleep");
    rawGlobal.oddInsertMacroMin = apvts.getRawParameterValue ("oddInsertMacroMin");
    rawGlobal.oddInsertMacroMax = apvts.getRawParameterValue ("oddInsertMacroMax");
    rawGlobal.evenInsertBypass  = apvts.getRawParameterValue ("evenInsertBypass");
    rawGlobal.evenInsertMix     = apvts.getRawParameterValue ("evenInsertMix");
    rawGlobal.evenInsertSleep   = apvts.getRawParameterValue ("evenInsertSleep");
    rawGlobal.evenInsertMacroMin = apvts.getRawParameterValue ("evenInsertMacroMin");
    rawGlobal.evenInsertMacroMax = apvts.getRawParameterValue ("evenInsertMacroMax");
    rawGlobal.hqMode            = apvts.getRawParameterValue ("hqMode");
    rawGlobal.bassMonoHz        = apvts.getRawParameterValue ("bassMonoHz");
    rawGlobal.duckMidFocus      = apvts.getRawParameterValue ("duckMidFocus");
    rawGlobal.outGainDb         = apvts.getRawParameterValue ("outGainDb");
    for (int g = 0; g < kNumGlobalSlots; ++g)
    {
        globalSlotMacroParamIndices[static_cast<size_t> (g)].store (-1, std::memory_order_relaxed);
        globalSlotCpuPct[static_cast<size_t> (g)].store (0.0f, std::memory_order_relaxed);
        globalSlotSleeping[static_cast<size_t> (g)].store (false, std::memory_order_relaxed);
    }

    auto findModParam = [this] (const juce::String& id) -> ClapModAudioParameterFloat*
    {
        return dynamic_cast<ClapModAudioParameterFloat*> (apvts.getParameter (id));
    };
    rawGlobal.modTimeMs       = findModParam ("timeMs");
    rawGlobal.modFeedback     = findModParam ("feedback");
    rawGlobal.modMix          = findModParam ("mix");
    rawGlobal.modTaper        = findModParam ("taper");
    rawGlobal.modDrag         = findModParam ("drag");
    rawGlobal.modPreampDrive  = findModParam ("preampDrive");
    rawGlobal.modInputSwell   = findModParam ("inputSwell");
    rawGlobal.modDuck         = findModParam ("duck");
    rawGlobal.modVstMacro     = findModParam ("vstMacro");
    rawGlobal.modXoverFreq    = findModParam ("xoverFreq");
    rawGlobal.modStereoWidth  = findModParam ("stereoWidth");
    rawGlobal.modEchoDensity  = findModParam ("echoDensity");
    for (int m = 0; m < kNumRigMacros; ++m)
        rawGlobal.modRigMacros[static_cast<size_t> (m)] = findModParam ("rigMacro" + juce::String (m));
    rawGlobal.modFbInsertMix  = findModParam ("fbInsertMix");
    rawGlobal.modMasterWetMix = findModParam ("masterWetMix");
    rawGlobal.modOddInsertMix = findModParam ("oddInsertMix");
    rawGlobal.modEvenInsertMix = findModParam ("evenInsertMix");
    rawGlobal.modBassMonoHz   = findModParam ("bassMonoHz");
    rawGlobal.modOutGainDb    = findModParam ("outGainDb");

    for (int i = 0; i < kNumTaps; ++i)
    {
        tapMacroParamIndices[static_cast<size_t> (i)].store (-1, std::memory_order_relaxed);
        auto& rt = rawTaps[static_cast<size_t> (i)];
        rt.subdiv    = apvts.getRawParameterValue (tapParamId (i, "subdiv"));
        rt.freeTime  = apvts.getRawParameterValue (tapParamId (i, "freeTime"));
        rt.freeRatio = apvts.getRawParameterValue (tapParamId (i, "freeRatio"));
        rt.bypass    = apvts.getRawParameterValue (tapParamId (i, "bypass"));
        rt.loCut     = apvts.getRawParameterValue (tapParamId (i, "loCut"));
        rt.hiCut     = apvts.getRawParameterValue (tapParamId (i, "hiCut"));
        rt.pan       = apvts.getRawParameterValue (tapParamId (i, "pan"));
        rt.phase     = apvts.getRawParameterValue (tapParamId (i, "phase"));
        rt.mute      = apvts.getRawParameterValue (tapParamId (i, "mute"));
        rt.solo      = apvts.getRawParameterValue (tapParamId (i, "solo"));
        rt.gain      = apvts.getRawParameterValue (tapParamId (i, "gain"));
        rt.autoSleep = apvts.getRawParameterValue (tapParamId (i, "autoSleep"));
        rt.serial    = apvts.getRawParameterValue (tapParamId (i, "serial"));
        rt.reverse   = apvts.getRawParameterValue (tapParamId (i, "reverse"));
        rt.pitch     = apvts.getRawParameterValue (tapParamId (i, "pitch"));
        rt.fltMode   = apvts.getRawParameterValue (tapParamId (i, "fltMode"));
        rt.res       = apvts.getRawParameterValue (tapParamId (i, "res"));
        rt.disp      = apvts.getRawParameterValue (tapParamId (i, "disp"));
        rt.attack    = apvts.getRawParameterValue (tapParamId (i, "attack"));
        rt.band      = apvts.getRawParameterValue (tapParamId (i, "band"));
        rt.msMode    = apvts.getRawParameterValue (tapParamId (i, "msMode"));
        rt.macroMin  = apvts.getRawParameterValue (tapParamId (i, "macroMin"));
        rt.macroMax  = apvts.getRawParameterValue (tapParamId (i, "macroMax"));
        rt.scaleDeg  = apvts.getRawParameterValue (tapParamId (i, "scaleDeg"));
        rt.detune    = apvts.getRawParameterValue (tapParamId (i, "detune"));
        rt.clkRate   = apvts.getRawParameterValue (tapParamId (i, "clkRate"));
        rt.transRev  = apvts.getRawParameterValue (tapParamId (i, "transRev"));
        rt.modTarget = apvts.getRawParameterValue (tapParamId (i, "modTarget"));
        rt.modWave   = apvts.getRawParameterValue (tapParamId (i, "modWave"));
        rt.modRate   = apvts.getRawParameterValue (tapParamId (i, "modRate"));
        rt.modDepth  = apvts.getRawParameterValue (tapParamId (i, "modDepth"));
        rt.vstMix    = apvts.getRawParameterValue (tapParamId (i, "vstMix"));
        rt.modLoCut  = findModParam (tapParamId (i, "loCut"));
        rt.modHiCut  = findModParam (tapParamId (i, "hiCut"));
        rt.modPan    = findModParam (tapParamId (i, "pan"));
        rt.modGain   = findModParam (tapParamId (i, "gain"));
        rt.modRes    = findModParam (tapParamId (i, "res"));
        rt.modDisp   = findModParam (tapParamId (i, "disp"));
        rt.modAttack = findModParam (tapParamId (i, "attack"));
        rt.modVstMix = findModParam (tapParamId (i, "vstMix"));
    }

    // Build immutable lock-free parameter indication & CLAP modulation table once at construction.
    const auto& allParams = getParameters();
    paramIndications.reserve (static_cast<size_t> (allParams.size()));
    for (auto* p : allParams)
    {
        if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (p))
        {
            const auto id = ranged->getParameterID().toStdString();
            auto slot = std::make_unique<AtomicParamIndication>();
            if (auto* modP = dynamic_cast<ClapModAudioParameterFloat*> (p))
            {
                modP->bindModTracker (&clapModRevision, &activeClapModCount);
                slot->modParam = modP;
                allClapModParams.push_back (modP);
            }
            paramIndicationIndex[id] = paramIndications.size();
            paramIndications.push_back (std::move (slot));
        }
    }

    for (int m = 0; m < kNumRigMacros; ++m)
        lastAppliedRigMacros[static_cast<size_t> (m)].store (0.5f, std::memory_order_relaxed);

    sharedEnv = std::make_unique<SharedEnvHolder>();

    if (auto* props = sharedEnv->env->scannerProps.get())
    {
        const juce::ScopedLock sl (sharedEnv->env->prefsLock);
        const double savedZoom = props->getDoubleValue ("uiZoom", 1.0);
        if (std::isfinite (savedZoom) && savedZoom >= 0.74 && savedZoom <= 1.51)
            uiZoomFactor.store (juce::jlimit (0.75f, 1.5f, static_cast<float> (savedZoom)), std::memory_order_release);
    }

    for (int i = 0; i < kNumTaps; ++i)
    {
        taps[static_cast<size_t> (i)].setTapIndex (i);
        auto& slot = taps[static_cast<size_t> (i)].getSlot();
        slot.onPluginReplaced = [this, i]
        {
            MegaDelayEditor::notifyTapPluginReplaced (*this, i);
        };
        slot.onLatencyChanged = [this]
        {
            latencySyncNeeded.store (true, std::memory_order_release);
            if (! inProcessBlockFlag.load (std::memory_order_relaxed))
            {
                if (auto* mm = juce::MessageManager::getInstanceWithoutCreating())
                    if (mm->isThisTheMessageThread())
                        syncReportedLatencyOnMessageThread();
            }
        };
    }

    for (int g = 0; g < kNumGlobalSlots; ++g)
    {
        auto& slot = globalSlots[static_cast<size_t> (g)];
        slot.onPluginReplaced = [this, g]
        {
            MegaDelayEditor::notifyGlobalSlotPluginReplaced (*this, g);
        };
        slot.onLatencyChanged = [this]
        {
            latencySyncNeeded.store (true, std::memory_order_release);
            if (! inProcessBlockFlag.load (std::memory_order_relaxed))
            {
                if (auto* mm = juce::MessageManager::getInstanceWithoutCreating())
                    if (mm->isThisTheMessageThread())
                        syncReportedLatencyOnMessageThread();
            }
        };
    }

    for (auto& flag : robotHasCustomTarget)
        flag.store (false, std::memory_order_relaxed);

    paramChangeWatcher = std::make_unique<ParamChangeWatcher> (*this);
    recordUndoCheckpointNow();
    automationPoller = std::make_unique<AutomationPoller> (*this);
}

MegaDelayProcessor::~MegaDelayProcessor()
{
    asyncLifeGate->alive.store (false, std::memory_order_release);
    {
        const juce::ScopedLock sl (asyncLifeGate->lock);
    }
    masterReference.clear();

    automationPoller.reset();
    paramChangeWatcher.reset();

    for (auto& tap : taps)
    {
        tap.getSlot().onPluginReplaced = nullptr;
        tap.getSlot().onLatencyChanged = nullptr;
        tap.getSlot().unload (nullptr);
    }

    for (auto& gSlot : globalSlots)
    {
        gSlot.onPluginReplaced = nullptr;
        gSlot.onLatencyChanged = nullptr;
        gSlot.unload (nullptr);
    }

    deletionPool.flushAll();
}

juce::AudioPluginFormatManager& MegaDelayProcessor::getFormatManager() noexcept
{
    return sharedEnv->env->formatManager;
}

juce::KnownPluginList& MegaDelayProcessor::getKnownPlugins() noexcept
{
    return sharedEnv->env->knownPlugins;
}

juce::File MegaDelayProcessor::getDeadMansPedalFile() const
{
    return sharedEnv->env->appDataDir.getChildFile ("DeadMansPedal.txt");
}

juce::File MegaDelayProcessor::getLoadCrashPedalFile() const
{
    const juce::ScopedLock sl (userPresetLock);
    if (loadCrashPedalOverride.getFullPathName().isNotEmpty())
        return loadCrashPedalOverride;
    return sharedEnv->env->appDataDir.getChildFile ("LoadCrashPedal.txt");
}

void MegaDelayProcessor::setLoadCrashPedalOverrideForTest (const juce::File& file)
{
    const juce::ScopedLock sl (userPresetLock);
    loadCrashPedalOverride = file;
    sessionCrashSkippedPlugins.clear();
    safeLoadTriggered.store (false, std::memory_order_release);
}

juce::File MegaDelayProcessor::getAppDataDir() const
{
    return sharedEnv->env->appDataDir;
}

void MegaDelayProcessor::saveKnownPluginsCache() const
{
    sharedEnv->env->saveKnownPluginsCache();
}

bool MegaDelayProcessor::scanPluginFileSafely (const juce::File& file,
                                               juce::OwnedArray<juce::PluginDescription>& outFound,
                                               juce::String* errorOut,
                                               int timeoutMs)
{
    outFound.clear();
    if (! file.exists())
    {
        if (errorOut != nullptr)
            *errorOut = "Plugin file not found.";
        return false;
    }

    const auto path = file.getFullPathName();
    const auto targetPath = file.getLinkedTarget().getFullPathName();
    if (isMegaDelayPluginIdentifier (path) || isMegaDelayPluginIdentifier (targetPath))
    {
        if (errorOut != nullptr)
            *errorOut = "MegaDelay cannot host itself.";
        return false;
    }

    auto res = megadelay::oop::scanSingleFile (getFormatManager(), "*", path, timeoutMs, nullptr, true);
    if (res.status == megadelay::oop::ScanResult::Status::Crashed
        || res.status == megadelay::oop::ScanResult::Status::TimedOut)
    {
        getKnownPlugins().addToBlacklist (path);
        saveKnownPluginsCache();
        if (errorOut != nullptr)
            *errorOut = res.errorMessage;
        return false;
    }

    bool anyAdded = false;
    while (! res.descriptions.isEmpty())
    {
        auto* d = res.descriptions.removeAndReturn (0);
        if (d == nullptr)
            continue;
        if (isMegaDelayPluginDescription (*d))
        {
            delete d;
            continue;
        }
        getKnownPlugins().addType (*d);
        setPluginEnabledForLoad (*d, true);
        outFound.add (d);
        anyAdded = true;
    }

    if (anyAdded)
        saveKnownPluginsCache();
    else if (errorOut != nullptr)
        *errorOut = res.errorMessage.isNotEmpty() ? res.errorMessage : "No supported plugins found in file.";

    return anyAdded;
}

void MegaDelayProcessor::scanPluginFileAsync (
    const juce::File& file,
    std::function<void (bool ok, juce::Array<juce::PluginDescription> found, juce::String error)> onComplete,
    int timeoutMs)
{
    if (! file.exists())
    {
        if (onComplete != nullptr)
            onComplete (false, {}, "Plugin file not found.");
        return;
    }

    const auto path = file.getFullPathName();
    const auto targetPath = file.getLinkedTarget().getFullPathName();
    if (isMegaDelayPluginIdentifier (path) || isMegaDelayPluginIdentifier (targetPath))
    {
        if (onComplete != nullptr)
            onComplete (false, {}, "MegaDelay cannot host itself.");
        return;
    }

    // Run out-of-process scan on a tracked, cancellable worker thread owned by SharedPluginEnvironment
    // so DAW quit / DLL unload can never hit a detached thread executing unmapped code pages.
    auto gate = asyncLifeGate;
    SharedPluginEnvironment::SingleFileScanJob job;
    job.file = file;
    job.path = path;
    job.timeoutMs = timeoutMs;
    job.deliver = [this, gate, file, path, timeoutMs, cb = std::move (onComplete)] (megadelay::oop::ScanResult res) mutable
    {
        if (res.status == megadelay::oop::ScanResult::Status::Cancelled)
            return;

        const bool helperMissing = (res.status == megadelay::oop::ScanResult::Status::HelperMissing);

        juce::Array<juce::PluginDescription> scannedDescs;
        while (! res.descriptions.isEmpty())
        {
            std::unique_ptr<juce::PluginDescription> d (res.descriptions.removeAndReturn (0));
            if (d != nullptr && ! isMegaDelayPluginDescription (*d))
                scannedDescs.add (*d);
        }
        const auto status = res.status;
        const auto errMsg = res.errorMessage;

        if (auto* mm = juce::MessageManager::getInstanceWithoutCreating())
        {
            mm->callAsync ([this, gate, file, path, timeoutMs, helperMissing, status, errMsg,
                            descs = std::move (scannedDescs), doneCb = std::move (cb)]() mutable
            {
                const juce::ScopedLock sl (gate->lock);
                if (! gate->alive.load (std::memory_order_acquire))
                    return;

                if (helperMissing)
                {
                    juce::OwnedArray<juce::PluginDescription> fallbackFound;
                    juce::String fallbackErr;
                    const bool ok = scanPluginFileSafely (file, fallbackFound, &fallbackErr, timeoutMs);
                    juce::Array<juce::PluginDescription> out;
                    for (auto* d : fallbackFound)
                        if (d != nullptr) out.add (*d);
                    if (doneCb != nullptr)
                        doneCb (ok, std::move (out), fallbackErr);
                    return;
                }

                if (status == megadelay::oop::ScanResult::Status::Crashed
                    || status == megadelay::oop::ScanResult::Status::TimedOut)
                {
                    getKnownPlugins().addToBlacklist (path);
                    saveKnownPluginsCache();
                    if (doneCb != nullptr)
                        doneCb (false, {}, errMsg);
                    return;
                }

                if (status == megadelay::oop::ScanResult::Status::Failed)
                {
                    if (doneCb != nullptr)
                        doneCb (false, {}, errMsg.isNotEmpty() ? errMsg : "MegaDelayScanner failed to launch.");
                    return;
                }

                bool anyAdded = false;
                for (const auto& d : descs)
                {
                    getKnownPlugins().addType (d);
                    setPluginEnabledForLoad (d, true);
                    anyAdded = true;
                }
                if (anyAdded)
                    saveKnownPluginsCache();
                if (doneCb != nullptr)
                    doneCb (anyAdded, std::move (descs), anyAdded ? juce::String() : (errMsg.isNotEmpty() ? errMsg : "No supported plugins found in file."));
            });
        }
    };
    sharedEnv->env->singleFileScanWorker.enqueue (std::move (job));
}

bool MegaDelayProcessor::isPluginEnabledForLoad (const juce::PluginDescription& desc) const
{
    const juce::ScopedLock sl (sharedEnv->env->prefsLock);
    return ! sharedEnv->env->disabledPluginIds.contains (desc.createIdentifierString());
}

void MegaDelayProcessor::setPluginEnabledForLoad (const juce::PluginDescription& desc, bool enabled)
{
    const auto id = desc.createIdentifierString();
    if (id.isEmpty())
        return;

    {
        const juce::ScopedLock sl (sharedEnv->env->prefsLock);
        if (enabled)
            sharedEnv->env->disabledPluginIds.removeString (id);
        else if (! sharedEnv->env->disabledPluginIds.contains (id))
            sharedEnv->env->disabledPluginIds.add (id);
    }

    if (auto* props = sharedEnv->env->scannerProps.get())
    {
        juce::InterProcessLock ipLock ("MegaDelaySettingsLock");
        if (ipLock.enter (500))
        {
            props->reload();
            const juce::ScopedLock sl (sharedEnv->env->prefsLock);
            const auto serialized = sharedEnv->env->disabledPluginIds.joinIntoString ("|");
            props->setValue ("disabledPluginIds", serialized);
            props->saveIfNeeded();
            ipLock.exit();
        }
    }
}

bool MegaDelayProcessor::pluginMatchesFilter (const juce::PluginDescription& desc, const juce::String& filterText)
{
    const auto trimmed = filterText.trim();
    if (trimmed.isEmpty())
        return true;

    const auto haystack = (desc.name + " " + desc.manufacturerName + " " + desc.category + " " + desc.pluginFormatName).toLowerCase();
    juce::StringArray tokens;
    tokens.addTokens (trimmed.toLowerCase(), " \t", "");
    tokens.removeEmptyStrings();

    for (const auto& tok : tokens)
    {
        if (! haystack.contains (tok))
            return false;
    }
    return true;
}

juce::Array<juce::PluginDescription> MegaDelayProcessor::getFilteredKnownPlugins (const juce::String& filterText,
                                                                                  bool onlyEnabled) const
{
    auto allTypes = sharedEnv->env->knownPlugins.getTypes();
    juce::Array<juce::PluginDescription> out;
    out.ensureStorageAllocated (allTypes.size());

    for (const auto& desc : allTypes)
    {
        if (isMegaDelayPluginDescription (desc))
            continue;
        if (onlyEnabled && ! isPluginEnabledForLoad (desc))
            continue;
        if (! pluginMatchesFilter (desc, filterText))
            continue;
        out.add (desc);
    }

    std::sort (out.begin(), out.end(), [] (const juce::PluginDescription& a, const juce::PluginDescription& b)
    {
        const int cmp = a.name.compareIgnoreCase (b.name);
        if (cmp != 0)
            return cmp < 0;
        const int mCmp = a.manufacturerName.compareIgnoreCase (b.manufacturerName);
        if (mCmp != 0)
            return mCmp < 0;
        return a.pluginFormatName.compareIgnoreCase (b.pluginFormatName) < 0;
    });

    return out;
}

bool MegaDelayProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto& in = layouts.getMainInputChannelSet();
    const auto& out = layouts.getMainOutputChannelSet();

    const bool validMain = (in == juce::AudioChannelSet::mono()   && out == juce::AudioChannelSet::mono())
                        || (in == juce::AudioChannelSet::stereo() && out == juce::AudioChannelSet::stereo())
                        || (in == juce::AudioChannelSet::mono()   && out == juce::AudioChannelSet::stereo());
    if (! validMain)
        return false;

    if (layouts.inputBuses.size() > 1)
    {
        const auto& sc = layouts.getChannelSet (true, 1);
        if (! sc.isDisabled() && sc != juce::AudioChannelSet::mono() && sc != juce::AudioChannelSet::stereo())
            return false;
    }
    return true;
}

double MegaDelayProcessor::getTailLengthSeconds() const
{
    if (rawGlobal.freeze != nullptr && rawGlobal.freeze->load (std::memory_order_relaxed) > 0.5f)
        return 60.0;

    // Longest tap delay plus hosted plugin tails, repeated until feedback decays below about -60 dB (capped at 60 s)
    double longestSec = 0.0;
    double maxPluginTailSec = 0.0;
    const int active = getActiveTapCount();
    for (int i = 0; i < active; ++i)
    {
        longestSec = juce::jmax (longestSec, static_cast<double> (getTapEffectiveDelayMs (i)) * 0.001);
        const auto& rp = rawTaps[static_cast<size_t> (i)];
        const bool bypassed = rp.bypass != nullptr && rp.bypass->load (std::memory_order_relaxed) > 0.5f;
        if (! bypassed)
            maxPluginTailSec = juce::jmax (maxPluginTailSec, taps[static_cast<size_t> (i)].getSlot().getTailLengthSeconds());
    }

    const double fb = rawGlobal.feedback != nullptr ? static_cast<double> (rawGlobal.feedback->load (std::memory_order_relaxed)) : 0.0;
    double repeats = 1.0;
    if (fb >= 0.99)
        repeats = 60.0;
    else if (fb > 0.01)
        repeats = 1.0 + std::log (0.001) / std::log (fb);

    const double density = rawGlobal.echoDensity != nullptr ? static_cast<double> (rawGlobal.echoDensity->load (std::memory_order_relaxed)) : 0.0;
    const double springAmt = (rawGlobal.springMode != nullptr && juce::roundToInt (rawGlobal.springMode->load (std::memory_order_relaxed)) > 0
                              && rawGlobal.springAmt != nullptr)
                                 ? static_cast<double> (rawGlobal.springAmt->load (std::memory_order_relaxed))
                                 : 0.0;
    const double fxTailSec = juce::jmax (maxPluginTailSec, juce::jmax (density * 2.5, springAmt * 2.0));
    return juce::jlimit (0.0, 60.0, longestSec * repeats + fxTailSec);
}

void MegaDelayProcessor::clearAllDelayState (bool clearPdcRings) noexcept
{
    clock.clear();
    cooperCube.reset();
    adtSteed.reset();
    satinTape.reset();
    rollingMemory.clear();
    microSlicer.reset();
    echorecSwell.reset();
    karplusComb.reset();
    rawBbdStages.reset();
    springEnsemble.reset();
    circuitBentReel.reset();
    tapPitchBank.reset();
    fbGateReturn.reset();
    for (size_t p = 0; p < kNumPortals; ++p)
    {
        portalRingWrite[p] = 0;
        portalValidSamples[p] = 0;
        portalDcX1[p] = { 0.0f, 0.0f };
        portalDcY1[p] = { 0.0f, 0.0f };
    }
    for (size_t i = 0; i < kNumTaps; ++i)
    {
        portalTapHistory[i].clear();
        tapAlignWritePos[i] = 0;
        tapAlignValidSamples[i] = 0;
    }
    if (clearPdcRings)
    {
        dryPdcWritePos = 0;
        dryPdcValidSamples = 0;
        adtPdcWritePos = 0;
        adtPdcValidSamples = 0;
        bypassPdcWritePos = 0;
        bypassPdcValidSamples = 0;
    }
    trailsSilentSamples = 0;
    trailsSleeping = false;
    preVstTapBuf.clear();
    cleanWetAccum.clear();
    cleanLastTapBuf.clear();
    lastTapBuf.clear();
    feedbackBuf.clear();
    serialPrevBuf.clear();
    wetAccum.clear();
    routing.reset();
    clearTapeSignalHistory();
    clearPolyVoices();
    safety.reset();
    for (auto& tap : taps)
        tap.reset();
    for (size_t g = 0; g < kNumGlobalSlots; ++g)
    {
        globalSlotSilenceSamples[g].store (0, std::memory_order_relaxed);
        globalSlotSleeping[g].store (false, std::memory_order_relaxed);
        globalSlotMixNeedsSnap[g] = true;
    }
    portalLvlNeedsSnap.fill (true);
    brokenTapNeedsSnap = true;
    globalSlotPreBuf.clear();
    oddBusAccum.clear();
    evenBusAccum.clear();
    for (size_t g = 0; g < kNumGlobalSlots; ++g)
    {
        globalSlotDryAlignWritePos[g] = 0;
        globalSlotDryAlignValidSamples[g] = 0;
    }
    for (size_t b = 0; b < 2; ++b)
    {
        oddEvenAlignWritePos[b] = 0;
        oddEvenAlignValidSamples[b] = 0;
    }
}

void MegaDelayProcessor::reset()
{
    // Safe from any thread (including real-time CLAP/VST3/AU reset calls): consumed at top of next processChunk().
    resetRequested.store (true, std::memory_order_release);
}

void MegaDelayProcessor::syncReportedLatencyOnMessageThread()
{
    const juce::ScopedLock sl (latencyReportLock);
    latencySyncNeeded.store (false, std::memory_order_release);
    int adtLa = 0;
    const int hostPdc = computeStablePdcSamples (adtLa);
    const int total = hostPdc + adtLa;
    pendingReportedLatency.store (total, std::memory_order_release);
    if (getLatencySamples() != total)
        setLatencySamples (total);

    // Ensure lazy PDC & alignment buffers are ready off-thread whenever plugins or ADT report latency
    if (total > 0 || hostPdc > 0 || adtLa > 0)
    {
        dryPdcRing.ensureAllocatedOffThread();
        bypassPdcRing.ensureAllocatedOffThread();
        if (adtLa > 0)
        {
            adtPdcRing.ensureAllocatedOffThread();
            adtSteed.ensureAllocatedOffThread();
        }
    }
    bool anyTapPlugin = false;
    for (size_t i = 0; i < kNumTaps; ++i)
        if (taps[i].getSlot().hasInstance())
            anyTapPlugin = true;
    if (anyTapPlugin)
        for (size_t i = 0; i < kNumTaps; ++i)
            tapAlignRings[i].ensureAllocatedOffThread();
    for (size_t g = 0; g < kNumGlobalSlots; ++g)
        if (globalSlots[g].hasInstance())
            globalSlotDryAlignRings[g].ensureAllocatedOffThread();
    if (globalSlots[static_cast<size_t> (kGlobalSlotOdd)].hasInstance()
        || globalSlots[static_cast<size_t> (kGlobalSlotEven)].hasInstance())
    {
        oddEvenAlignRings[0].ensureAllocatedOffThread();
        oddEvenAlignRings[1].ensureAllocatedOffThread();
    }
}

void MegaDelayProcessor::ensureActiveLazyBuffersOffThread()
{
    auto rf = [] (const std::atomic<float>* p, float fb = 0.0f) noexcept -> float
    {
        return p != nullptr ? p->load (std::memory_order_relaxed) : fb;
    };

    if (rf (rawGlobal.freeze) > 0.5f || rf (rawGlobal.looperPostFx) > 0.5f)
        clock.ensureFreezeBufferOffThread();

    if (juce::roundToInt (rf (rawGlobal.cooperMode)) > 0 && rf (rawGlobal.cooperMix) > 0.0005f)
        cooperCube.ensureAllocatedOffThread();

    if (rf (rawGlobal.adtEnable) > 0.5f)
    {
        adtSteed.ensureAllocatedOffThread();
        dryPdcRing.ensureAllocatedOffThread();
        adtPdcRing.ensureAllocatedOffThread();
        bypassPdcRing.ensureAllocatedOffThread();
    }

    if (rf (rawGlobal.microLoopMix) > 0.0005f)
        microSlicer.ensureMicroAllocatedOffThread();
    if (rf (rawGlobal.stretchWeaveAmt) > 0.001f)
        microSlicer.ensureWeaveAllocatedOffThread();

    if (rf (rawGlobal.combEnable) > 0.5f)
        karplusComb.ensureAllocatedOffThread();

    if (juce::roundToInt (rf (rawGlobal.springMode)) > 0 && rf (rawGlobal.springAmt) > 0.001f)
        springEnsemble.ensureSpringAllocatedOffThread();
    if (rf (rawGlobal.tubeEnsembleAmt) > 0.001f)
        springEnsemble.ensureEnsembleAllocatedOffThread();

    const bool reelNeeded = rf (rawGlobal.cdSkipAmt) > 0.001f
                         || juce::roundToInt (rf (rawGlobal.reelSplices, 1.0f)) > 1
                         || rf (rawGlobal.geneSlide) > 0.005f
                         || rf (rawGlobal.sparScatter) > 0.005f
                         || rf (rawGlobal.ramScrub) > 0.001f
                         || rf (rawGlobal.halfSpeedBlur) > 0.001f
                         || rf (rawGlobal.motorInertia) > 0.001f;
    if (reelNeeded)
        circuitBentReel.ensureAllocatedOffThread();

    if (juce::roundToInt (rf (rawGlobal.tapPitchResMode)) == 3 && rf (rawGlobal.tapPitchResMix) > 0.0005f)
        tapPitchBank.ensureCombAllocatedOffThread();

    if (rf (rawGlobal.fbReturnDelayMs) > 0.5f)
        fbGateReturn.ensureAllocatedOffThread();

    for (size_t p = 0; p < kNumPortals; ++p)
        if (rf (rawGlobal.portalLvl[p]) > 0.001f)
            portalDelayRings[p].ensureAllocatedOffThread();

    if (isMemoryScanEnabled())
        rollingMemory.ensureAllocatedOffThread();
}

void MegaDelayProcessor::serviceLazyBufferRequestsOffThread()
{
    if (clock.isFreezeAllocRequested())              clock.ensureFreezeBufferOffThread();
    if (cooperCube.isAllocRequested())               cooperCube.ensureAllocatedOffThread();
    if (adtSteed.isAllocRequested())                 adtSteed.ensureAllocatedOffThread();
    if (microSlicer.isMicroAllocRequested())         microSlicer.ensureMicroAllocatedOffThread();
    if (microSlicer.isWeaveAllocRequested())         microSlicer.ensureWeaveAllocatedOffThread();
    if (karplusComb.isAllocRequested())              karplusComb.ensureAllocatedOffThread();
    if (springEnsemble.isSpringAllocRequested())     springEnsemble.ensureSpringAllocatedOffThread();
    if (springEnsemble.isEnsembleAllocRequested())   springEnsemble.ensureEnsembleAllocatedOffThread();
    if (circuitBentReel.isAllocRequested())          circuitBentReel.ensureAllocatedOffThread();
    if (tapPitchBank.isCombAllocRequested())         tapPitchBank.ensureCombAllocatedOffThread();
    if (fbGateReturn.isAllocRequested())             fbGateReturn.ensureAllocatedOffThread();
    if (dryPdcRing.isAllocRequested())               dryPdcRing.ensureAllocatedOffThread();
    if (adtPdcRing.isAllocRequested())               adtPdcRing.ensureAllocatedOffThread();
    if (bypassPdcRing.isAllocRequested())            bypassPdcRing.ensureAllocatedOffThread();
    for (auto& r : portalDelayRings)
        if (r.isAllocRequested()) r.ensureAllocatedOffThread();
    for (auto& r : tapAlignRings)
        if (r.isAllocRequested()) r.ensureAllocatedOffThread();
    for (auto& r : globalSlotDryAlignRings)
        if (r.isAllocRequested()) r.ensureAllocatedOffThread();
    for (auto& r : oddEvenAlignRings)
        if (r.isAllocRequested()) r.ensureAllocatedOffThread();
}

void MegaDelayProcessor::reclaimLazyBuffersOffThread() noexcept
{
    clock.reclaimLazyBuffersOffThread();
    cooperCube.reclaimRetiredOffThread();
    adtSteed.reclaimRetiredOffThread();
    rollingMemory.reclaimRetiredOffThread();
    microSlicer.reclaimRetiredOffThread();
    karplusComb.reclaimRetiredOffThread();
    springEnsemble.reclaimRetiredOffThread();
    circuitBentReel.reclaimRetiredOffThread();
    tapPitchBank.reclaimRetiredOffThread();
    fbGateReturn.reclaimRetiredOffThread();
    dryPdcRing.reclaimRetiredOffThread();
    adtPdcRing.reclaimRetiredOffThread();
    bypassPdcRing.reclaimRetiredOffThread();
    for (auto& r : portalDelayRings)        r.reclaimRetiredOffThread();
    for (auto& r : tapAlignRings)           r.reclaimRetiredOffThread();
    for (auto& r : globalSlotDryAlignRings) r.reclaimRetiredOffThread();
    for (auto& r : oddEvenAlignRings)       r.reclaimRetiredOffThread();
}

size_t MegaDelayProcessor::getLazyBufferBytes() const noexcept
{
    size_t total = clock.getLazyAllocatedBytes()
                 + cooperCube.getAllocatedBytes()
                 + adtSteed.getAllocatedBytes()
                 + microSlicer.getAllocatedBytes()
                 + karplusComb.getAllocatedBytes()
                 + springEnsemble.getAllocatedBytes()
                 + circuitBentReel.getAllocatedBytes()
                 + tapPitchBank.getAllocatedBytes()
                 + fbGateReturn.getAllocatedBytes()
                 + dryPdcRing.getAllocatedBytes()
                 + adtPdcRing.getAllocatedBytes()
                 + bypassPdcRing.getAllocatedBytes();
    for (const auto& r : portalDelayRings)        total += r.getAllocatedBytes();
    for (const auto& r : tapAlignRings)           total += r.getAllocatedBytes();
    for (const auto& r : globalSlotDryAlignRings) total += r.getAllocatedBytes();
    for (const auto& r : oddEvenAlignRings)       total += r.getAllocatedBytes();
    return total;
}

void MegaDelayProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    const double sr = (std::isfinite (sampleRate) && sampleRate > 0.0)
                          ? juce::jlimit (8000.0, 384000.0, sampleRate)
                          : 44100.0;
    const int safeBlock = juce::jmax (64, samplesPerBlock);
    constexpr int kChunkCap = kMaxInternalChunk;

    resourcesReleased.store (false, std::memory_order_release);
    resetRequested.store (false, std::memory_order_release);
    preparedSampleRate.store (sr, std::memory_order_release);
    preparedBlockSize.store (samplesPerBlock > 0 ? samplesPerBlock : 512, std::memory_order_release);
    allocatedBlockSize = safeBlock;
    scratchMidi.ensureSize (2048);

    dryPdcRing.reclaimRetiredOffThread();
    dryPdcRing.setSpec (2, kMaxPdcRingSamples, sr);
    dryPdcRing.clearAudioThread();
    dryPdcWritePos = 0;
    adtPdcRing.reclaimRetiredOffThread();
    adtPdcRing.setSpec (2, kMaxPdcRingSamples, sr);
    adtPdcRing.clearAudioThread();
    adtPdcWritePos = 0;
    bypassPdcRing.reclaimRetiredOffThread();
    bypassPdcRing.setSpec (2, kMaxPdcRingSamples, sr);
    bypassPdcRing.clearAudioThread();
    bypassPdcWritePos = 0;
    for (size_t i = 0; i < kNumTaps; ++i)
    {
        tapAlignRings[i].reclaimRetiredOffThread();
        tapAlignRings[i].setSpec (2, kMaxSerialAlignSamples, sr);
        tapAlignRings[i].clearAudioThread();
        tapAlignWritePos[i] = 0;
    }

    // Internal processing always runs in chunks of <= kMaxInternalChunk (128) samples (P6 RAM savings).
    dryBuf.setSize (2, kChunkCap, false, true, false);
    sidechainBuf.setSize (2, kChunkCap, false, true, false);
    clockInBuf.setSize (2, kChunkCap, false, true, false);
    adtScratchBuf.setSize (2, kChunkCap, false, true, false);
    swellSumBuf.setSize (2, kChunkCap, false, true, false);
    tapBuf.setSize (2, kChunkCap, false, true, false);
    preVstTapBuf.setSize (2, kChunkCap, false, true, false);
    cleanWetAccum.setSize (2, kChunkCap, false, true, false);
    cleanLastTapBuf.setSize (2, kChunkCap, false, true, false);
    wetAccum.setSize (2, kChunkCap, false, true, false);
    lastTapBuf.setSize (2, kChunkCap, false, true, false);
    feedbackBuf.setSize (2, kChunkCap, false, true, false);
    serialPrevBuf.setSize (2, kChunkCap, false, true, false);
    outScratchBuf.setSize (2, kChunkCap, false, true, false);
    globalSlotPreBuf.setSize (2, kChunkCap, false, true, false);
    oddBusAccum.setSize (2, kChunkCap, false, true, false);
    evenBusAccum.setSize (2, kChunkCap, false, true, false);
    oddBusAccum.clear();
    evenBusAccum.clear();
    for (size_t g = 0; g < kNumGlobalSlots; ++g)
    {
        globalSlotDryAlignRings[g].reclaimRetiredOffThread();
        globalSlotDryAlignRings[g].setSpec (2, kMaxSerialAlignSamples, sr);
        globalSlotDryAlignRings[g].clearAudioThread();
        globalSlotDryAlignWritePos[g] = 0;
    }
    for (size_t b = 0; b < 2; ++b)
    {
        oddEvenAlignRings[b].reclaimRetiredOffThread();
        oddEvenAlignRings[b].setSpec (2, kMaxSerialAlignSamples, sr);
        oddEvenAlignRings[b].clearAudioThread();
        oddEvenAlignWritePos[b] = 0;
    }

    dryBuf.clear();
    sidechainBuf.clear();
    chunkHasExternalSidechain = false;
    clockInBuf.clear();
    adtScratchBuf.clear();
    swellSumBuf.clear();
    tapBuf.clear();
    preVstTapBuf.clear();
    cleanWetAccum.clear();
    cleanLastTapBuf.clear();
    wetAccum.clear();
    lastTapBuf.clear();
    feedbackBuf.clear();
    serialPrevBuf.clear();
    outScratchBuf.clear();
    psModLfoPhase = 0.0;
    psModEnvState = 0.0f;

    clock.prepare (sr, kChunkCap);
    routing.prepare (sr);
    safety.prepare (sr, kChunkCap);
    cooperCube.prepare (sr);
    adtSteed.prepare (sr);
    satinTape.prepare (sr);
    rollingMemory.reclaimRetiredOffThread();
    rollingMemory.prepare (sr);
    microSlicer.prepare (sr);
    echorecSwell.prepare (sr);
    karplusComb.prepare (sr);
    rawBbdStages.prepare (sr);
    springEnsemble.prepare (sr);
    circuitBentReel.prepare (sr);
    tapPitchBank.prepare (sr);
    fbGateReturn.prepare (sr);
    portalRingSize = juce::jmax (4096, static_cast<int> (std::ceil (sr * 2.0)) + kChunkCap + 32);
    for (size_t p = 0; p < kNumPortals; ++p)
    {
        portalDelayRings[p].reclaimRetiredOffThread();
        portalDelayRings[p].setSpec (2, portalRingSize, sr);
        portalDelayRings[p].clearAudioThread();
        portalRingWrite[p] = 0;
        portalValidSamples[p] = 0;
        portalDcX1[p] = { 0.0f, 0.0f };
        portalDcY1[p] = { 0.0f, 0.0f };
    }
    dryPdcValidSamples = 0;
    dryPdcLastDelay = 0;
    adtPdcValidSamples = 0;
    adtPdcLastDelay = 0;
    bypassPdcValidSamples = 0;
    bypassPdcLastDelay = 0;
    tapAlignValidSamples.fill (0);
    tapAlignLastDelay.fill (0);
    globalSlotDryAlignValidSamples.fill (0);
    globalSlotDryAlignLastDelay.fill (0);
    oddEvenAlignValidSamples.fill (0);
    oddEvenAlignLastDelay.fill (0);
    hostBpmEverSeen = false;
    trailsSilentSamples = 0;
    trailsSleeping = false;
    for (size_t i = 0; i < kNumTaps; ++i)
    {
        portalTapHistory[i].setSize (2, kChunkCap, false, true, false);
        portalTapHistory[i].clear();
    }
    ensureActiveLazyBuffersOffThread();
    wasAdtEnabled = false;
    for (auto& tap : taps)
        tap.prepare (sr, kChunkCap);
    for (size_t i = 0; i < kNumTaps; ++i)
    {
        tapCpuSmoothed[i] = 0.0f;
        tapCpuPct[i].store (0.0f, std::memory_order_relaxed);
    }
    for (size_t g = 0; g < kNumGlobalSlots; ++g)
    {
        globalSlots[g].prepare (sr, kChunkCap);
        globalSlotCpuSmoothed[g] = 0.0f;
        globalSlotSeenTokens[g] = globalSlots[g].getInstanceToken();
        globalSlotCpuPct[g].store (0.0f, std::memory_order_relaxed);
        globalSlotSilenceSamples[g].store (0, std::memory_order_relaxed);
        globalSlotSleeping[g].store (false, std::memory_order_relaxed);
    }

    inputSendSmoother.reset (sr, 0.015);
    inputSendNeedsSnap = true;
    for (size_t g = 0; g < kNumGlobalSlots; ++g)
    {
        globalSlotMixSmoothers[g].reset (sr, 0.015);
        globalSlotMixNeedsSnap[g] = true;
    }
    for (size_t p = 0; p < kNumPortals; ++p)
    {
        portalLvlSmoothers[p].reset (sr, 0.015);
        portalLvlNeedsSnap[p] = true;
    }
    brokenTapSmoother.reset (sr, 0.015);
    brokenTapNeedsSnap = true;
    cachedBpValid = false;
    wasBypassedLastBlock = false;
    if (auto* mm = juce::MessageManager::getInstanceWithoutCreating(); mm != nullptr && mm->isThisTheMessageThread())
        syncReportedLatencyOnMessageThread();
    else
        latencySyncNeeded.store (true, std::memory_order_release);
    lastReportedHostLatency = pendingReportedLatency.load (std::memory_order_acquire);
}

void MegaDelayProcessor::releaseResources()
{
    resourcesReleased.store (true, std::memory_order_release);
    resetAllClapModulation();
    clearAllDelayState (true);
    reclaimLazyBuffersOffThread();
    for (auto& tap : taps)
        tap.getSlot().releaseResources();
    for (auto& gSlot : globalSlots)
        gSlot.releaseResources();
}

bool MegaDelayProcessor::loadPluginOnTap (int tapIndex, const juce::PluginDescription& desc, juce::String* errorOut)
{
    if (tapIndex < 0 || tapIndex >= kNumTaps)
        return false;
    if (isMegaDelayPluginDescription (desc))
    {
        if (errorOut != nullptr)
            *errorOut = "MegaDelay cannot host itself recursively.";
        return false;
    }

    tapRestoreGen.fetch_add (1u, std::memory_order_acq_rel);
    const bool ok = taps[static_cast<size_t> (tapIndex)].getSlot().loadPlugin (
        desc, getFormatManager(), getPreparedSampleRate(), kMaxInternalChunk,
        &deletionPool, nullptr, errorOut);
    if (ok)
    {
        tapMacroParamIndices[static_cast<size_t> (tapIndex)].store (-1, std::memory_order_release);
        bumpStateRevision();
    }
    return ok;
}

void MegaDelayProcessor::clearPluginOnTap (int tapIndex)
{
    if (tapIndex < 0 || tapIndex >= kNumTaps)
        return;

    tapRestoreGen.fetch_add (1u, std::memory_order_acq_rel);
    tapMacroParamIndices[static_cast<size_t> (tapIndex)].store (-1, std::memory_order_release);
    taps[static_cast<size_t> (tapIndex)].getSlot().unload (&deletionPool);
    bumpStateRevision();
}

bool MegaDelayProcessor::loadPluginOnGlobalSlot (int slotIndex, const juce::PluginDescription& desc, juce::String* errorOut)
{
    if (slotIndex < 0 || slotIndex >= kNumGlobalSlots)
        return false;
    if (isMegaDelayPluginDescription (desc))
    {
        if (errorOut != nullptr)
            *errorOut = "MegaDelay cannot host itself recursively.";
        return false;
    }

    tapRestoreGen.fetch_add (1u, std::memory_order_acq_rel);
    const auto idx = static_cast<size_t> (slotIndex);
    const bool ok = globalSlots[idx].loadPlugin (
        desc, getFormatManager(), getPreparedSampleRate(), kMaxInternalChunk,
        &deletionPool, nullptr, errorOut);
    if (ok)
    {
        globalSlotMacroParamIndices[idx].store (-1, std::memory_order_release);
        globalSlotSilenceSamples[idx].store (0, std::memory_order_relaxed);
        globalSlotSleeping[idx].store (false, std::memory_order_relaxed);
        bumpStateRevision();
        if (auto* mm = juce::MessageManager::getInstanceWithoutCreating())
            if (mm->isThisTheMessageThread())
                syncReportedLatencyOnMessageThread();
    }
    return ok;
}

void MegaDelayProcessor::clearPluginOnGlobalSlot (int slotIndex)
{
    if (slotIndex < 0 || slotIndex >= kNumGlobalSlots)
        return;

    tapRestoreGen.fetch_add (1u, std::memory_order_acq_rel);
    const auto idx = static_cast<size_t> (slotIndex);
    globalSlotMacroParamIndices[idx].store (-1, std::memory_order_release);
    globalSlots[idx].unload (&deletionPool);
    globalSlotCpuPct[idx].store (0.0f, std::memory_order_relaxed);
    globalSlotSilenceSamples[idx].store (0, std::memory_order_relaxed);
    globalSlotSleeping[idx].store (false, std::memory_order_relaxed);
    bumpStateRevision();
    if (auto* mm = juce::MessageManager::getInstanceWithoutCreating())
        if (mm->isThisTheMessageThread())
            syncReportedLatencyOnMessageThread();
}

bool MegaDelayProcessor::hasActiveGlobalInserts() const noexcept
{
    for (const auto& s : globalSlots)
        if (s.hasInstance() || s.isMissing())
            return true;
    return false;
}

bool MegaDelayProcessor::isGlobalSlotSleeping (int slotIndex) const noexcept
{
    if (slotIndex < 0 || slotIndex >= kNumGlobalSlots)
        return false;
    return globalSlotSleeping[static_cast<size_t> (slotIndex)].load (std::memory_order_relaxed);
}

float MegaDelayProcessor::getGlobalSlotCpuPercent (int slotIndex) const noexcept
{
    if (slotIndex < 0 || slotIndex >= kNumGlobalSlots)
        return 0.0f;
    return globalSlotCpuPct[static_cast<size_t> (slotIndex)].load (std::memory_order_relaxed);
}

size_t MegaDelayProcessor::getGlobalSlotMemoryBytes (int slotIndex) const noexcept
{
    if (slotIndex < 0 || slotIndex >= kNumGlobalSlots)
        return 0;
    return globalSlots[static_cast<size_t> (slotIndex)].getEstimatedRamBytes();
}

int MegaDelayProcessor::getGlobalSlotMacroParamIndex (int slotIndex) const noexcept
{
    if (slotIndex < 0 || slotIndex >= kNumGlobalSlots)
        return -1;
    return globalSlotMacroParamIndices[static_cast<size_t> (slotIndex)].load (std::memory_order_acquire);
}

void MegaDelayProcessor::setGlobalSlotMacroParamIndex (int slotIndex, int paramIndex) noexcept
{
    if (slotIndex < 0 || slotIndex >= kNumGlobalSlots)
        return;
    globalSlotMacroParamIndices[static_cast<size_t> (slotIndex)].store (juce::jmax (-1, paramIndex), std::memory_order_release);
    bumpStateRevision();
}

float MegaDelayProcessor::getGlobalSlotMacroMin (int slotIndex) const noexcept
{
    const auto* ptr = (slotIndex == kGlobalSlotFeedback)  ? rawGlobal.fbInsertMacroMin
                    : (slotIndex == kGlobalSlotMasterWet) ? rawGlobal.masterWetMacroMin
                    : (slotIndex == kGlobalSlotOdd)       ? rawGlobal.oddInsertMacroMin
                    : (slotIndex == kGlobalSlotEven)      ? rawGlobal.evenInsertMacroMin
                                                          : nullptr;
    return ptr != nullptr ? juce::jlimit (0.0f, 1.0f, ptr->load (std::memory_order_relaxed)) : 0.0f;
}

float MegaDelayProcessor::getGlobalSlotMacroMax (int slotIndex) const noexcept
{
    const auto* ptr = (slotIndex == kGlobalSlotFeedback)  ? rawGlobal.fbInsertMacroMax
                    : (slotIndex == kGlobalSlotMasterWet) ? rawGlobal.masterWetMacroMax
                    : (slotIndex == kGlobalSlotOdd)       ? rawGlobal.oddInsertMacroMax
                    : (slotIndex == kGlobalSlotEven)      ? rawGlobal.evenInsertMacroMax
                                                          : nullptr;
    return ptr != nullptr ? juce::jlimit (0.0f, 1.0f, ptr->load (std::memory_order_relaxed)) : 1.0f;
}

int MegaDelayProcessor::getActiveTapCount() const noexcept
{
    if (rawGlobal.numTaps == nullptr)
        return kDefaultTaps;

    return juce::jlimit (kMinTaps, kMaxTaps, juce::roundToInt (rawGlobal.numTaps->load (std::memory_order_relaxed)));
}

void MegaDelayProcessor::setActiveTapCount (int count)
{
    const int clamped = juce::jlimit (kMinTaps, kMaxTaps, count);
    if (auto* param = apvts.getParameter ("numTaps"))
    {
        param->beginChangeGesture();
        param->setValueNotifyingHost (param->convertTo0to1 (static_cast<float> (clamped)));
        param->endChangeGesture();
    }
}

bool MegaDelayProcessor::isAutoScanning() const noexcept
{
    return sharedEnv != nullptr && sharedEnv->env->isAutoScanning();
}

void MegaDelayProcessor::startDefaultPluginScanIfEmpty()
{
    if (sharedEnv == nullptr || sharedEnv->env->knownPlugins.getNumTypes() > 0)
        return;

    if (auto* mm = juce::MessageManager::getInstanceWithoutCreating())
    {
        mm->callAsync ([this, gate = asyncLifeGate]
        {
            const juce::ScopedLock sl (gate->lock);
            if (! gate->alive.load (std::memory_order_acquire) || sharedEnv == nullptr)
                return;
            sharedEnv->env->startDefaultPluginScanIfEmpty();
        });
    }
}

void MegaDelayProcessor::setAllTapsSerialBlend (float blend)
{
    const float clamped = juce::jlimit (0.0f, 1.0f, blend);
    for (int i = 1; i < kNumTaps; ++i)
        setTapSerialBlendParam (i, clamped);
}

bool MegaDelayProcessor::areAllActiveTapsSerial() const noexcept
{
    const int active = getActiveTapCount();
    if (active <= 1)
        return false;

    for (int i = 1; i < active; ++i)
    {
        if (getTapSerialBlend (i) < 0.5f)
            return false;
    }
    return true;
}

float MegaDelayProcessor::getTapSerialBlend (int tapIndex) const noexcept
{
    if (tapIndex <= 0 || tapIndex >= kNumTaps)
        return 0.0f;

    const auto* ptr = rawTaps[static_cast<size_t> (tapIndex)].serial;
    return ptr != nullptr ? juce::jlimit (0.0f, 1.0f, ptr->load (std::memory_order_relaxed)) : 0.0f;
}

void MegaDelayProcessor::setTapSerialBlendParam (int tapIndex, float blend)
{
    if (tapIndex <= 0 || tapIndex >= kNumTaps)
        return;

    const float clamped = juce::jlimit (0.0f, 1.0f, blend);
    if (auto* param = apvts.getParameter (tapParamId (tapIndex, "serial")))
    {
        param->beginChangeGesture();
        param->setValueNotifyingHost (param->convertTo0to1 (clamped));
        param->endChangeGesture();
    }
}

bool MegaDelayProcessor::isFeedbackAllTaps() const noexcept
{
    return rawGlobal.fbAllTaps != nullptr && rawGlobal.fbAllTaps->load (std::memory_order_relaxed) > 0.5f;
}

void MegaDelayProcessor::setFeedbackAllTaps (bool allTaps)
{
    if (auto* param = apvts.getParameter ("fbAllTaps"))
    {
        param->beginChangeGesture();
        param->setValueNotifyingHost (allTaps ? 1.0f : 0.0f);
        param->endChangeGesture();
    }
}

int MegaDelayProcessor::getTapMacroParamIndex (int tapIndex) const noexcept
{
    if (tapIndex < 0 || tapIndex >= kNumTaps)
        return -1;
    return tapMacroParamIndices[static_cast<size_t> (tapIndex)].load (std::memory_order_acquire);
}

void MegaDelayProcessor::setTapMacroParamIndex (int tapIndex, int paramIndex) noexcept
{
    if (tapIndex < 0 || tapIndex >= kNumTaps)
        return;
    tapMacroParamIndices[static_cast<size_t> (tapIndex)].store (juce::jmax (-1, paramIndex), std::memory_order_release);
    bumpStateRevision();
}

float MegaDelayProcessor::getTapMacroMin (int tapIndex) const noexcept
{
    if (tapIndex < 0 || tapIndex >= kNumTaps)
        return 0.0f;
    const auto* ptr = rawTaps[static_cast<size_t> (tapIndex)].macroMin;
    return ptr != nullptr ? juce::jlimit (0.0f, 1.0f, ptr->load (std::memory_order_relaxed)) : 0.0f;
}

float MegaDelayProcessor::getTapMacroMax (int tapIndex) const noexcept
{
    if (tapIndex < 0 || tapIndex >= kNumTaps)
        return 1.0f;
    const auto* ptr = rawTaps[static_cast<size_t> (tapIndex)].macroMax;
    return ptr != nullptr ? juce::jlimit (0.0f, 1.0f, ptr->load (std::memory_order_relaxed)) : 1.0f;
}

bool MegaDelayProcessor::hasActiveTapZoneBEffects (int tapIndex) const noexcept
{
    if (tapIndex < 0 || tapIndex >= kNumTaps)
        return false;

    const auto& rp = rawTaps[static_cast<size_t> (tapIndex)];
    const bool rev   = rp.reverse != nullptr && rp.reverse->load (std::memory_order_relaxed) > 0.5f;
    const int pitch  = rp.pitch != nullptr ? juce::roundToInt (rp.pitch->load (std::memory_order_relaxed)) : 3;
    const int flt    = rp.fltMode != nullptr ? juce::roundToInt (rp.fltMode->load (std::memory_order_relaxed)) : 0;
    const float disp = rp.disp != nullptr ? rp.disp->load (std::memory_order_relaxed) : 0.0f;
    const float atk  = rp.attack != nullptr ? rp.attack->load (std::memory_order_relaxed) : 0.0f;
    const int band   = rp.band != nullptr ? juce::roundToInt (rp.band->load (std::memory_order_relaxed)) : 0;
    const int msMode = rp.msMode != nullptr ? juce::roundToInt (rp.msMode->load (std::memory_order_relaxed)) : 0;
    const int sDeg   = rp.scaleDeg != nullptr ? juce::roundToInt (rp.scaleDeg->load (std::memory_order_relaxed)) : 0;
    const float det  = rp.detune != nullptr ? rp.detune->load (std::memory_order_relaxed) : 0.0f;
    const int clkR   = rp.clkRate != nullptr ? juce::roundToInt (rp.clkRate->load (std::memory_order_relaxed)) : 3;
    const bool tRev  = rp.transRev != nullptr && rp.transRev->load (std::memory_order_relaxed) > 0.5f;
    const int modTgt = rp.modTarget != nullptr ? juce::roundToInt (rp.modTarget->load (std::memory_order_relaxed)) : 0;
    const float modD = rp.modDepth != nullptr ? rp.modDepth->load (std::memory_order_relaxed) : 0.0f;
    const float vMix = rp.vstMix != nullptr ? rp.vstMix->load (std::memory_order_relaxed) : 1.0f;

    return rev || (pitch != 3) || (flt != 0) || (disp > 0.01f) || (atk > 0.01f)
        || (band != 0) || (msMode != 0) || (sDeg != 0) || (std::abs (det) > 0.1f)
        || (clkR != 3) || tRev || (modTgt > 0 && modD > 0.005f) || (vMix < 0.995f)
        || (getTapMacroParamIndex (tapIndex) >= 0)
        || (getTapMacroMin (tapIndex) > 0.005f) || (getTapMacroMax (tapIndex) < 0.995f);
}

bool MegaDelayProcessor::hasActiveGlobalZoneBEffects() const
{
    const int sp     = rawGlobal.spacingMode != nullptr ? juce::roundToInt (rawGlobal.spacingMode->load (std::memory_order_relaxed)) : 0;
    const float tapr = rawGlobal.taper != nullptr ? rawGlobal.taper->load (std::memory_order_relaxed) : 0.0f;
    const float drg  = rawGlobal.drag != nullptr ? rawGlobal.drag->load (std::memory_order_relaxed) : 0.0f;
    const int pre    = rawGlobal.preampModel != nullptr ? juce::roundToInt (rawGlobal.preampModel->load (std::memory_order_relaxed)) : 0;
    const float swl  = rawGlobal.inputSwell != nullptr ? rawGlobal.inputSwell->load (std::memory_order_relaxed) : 0.0f;
    const int dac    = rawGlobal.dacModel != nullptr ? juce::roundToInt (rawGlobal.dacModel->load (std::memory_order_relaxed)) : 0;
    const int clk    = rawGlobal.clockMult != nullptr ? juce::roundToInt (rawGlobal.clockMult->load (std::memory_order_relaxed)) : 0;
    const float dck  = rawGlobal.duck != nullptr ? rawGlobal.duck->load (std::memory_order_relaxed) : 0.0f;
    const bool fbc   = rawGlobal.fbComp != nullptr && rawGlobal.fbComp->load (std::memory_order_relaxed) > 0.5f;
    const bool frz   = rawGlobal.freeze != nullptr && rawGlobal.freeze->load (std::memory_order_relaxed) > 0.5f;
    const bool doff  = rawGlobal.delayOff != nullptr && rawGlobal.delayOff->load (std::memory_order_relaxed) > 0.5f;
    const int xov    = rawGlobal.xoverMode != nullptr ? juce::roundToInt (rawGlobal.xoverMode->load (std::memory_order_relaxed)) : 0;
    const int st     = rawGlobal.stereoMode != nullptr ? juce::roundToInt (rawGlobal.stereoMode->load (std::memory_order_relaxed)) : 0;
    const float wid  = rawGlobal.stereoWidth != nullptr ? rawGlobal.stereoWidth->load (std::memory_order_relaxed) : 1.0f;
    const int era    = rawGlobal.eraMode != nullptr ? juce::roundToInt (rawGlobal.eraMode->load (std::memory_order_relaxed)) : 0;
    const float dens = rawGlobal.echoDensity != nullptr ? rawGlobal.echoDensity->load (std::memory_order_relaxed) : 0.0f;

    return (sp != 0) || (std::abs (tapr) > 0.005f) || (drg > 0.005f) || (pre != 0)
        || (swl > 0.005f) || (dac != 0) || (clk != 0) || (dck > 0.005f)
        || fbc || frz || doff || (xov != 0) || (st != 0) || (std::abs (wid - 1.0f) > 0.005f)
        || (era != 0) || (dens > 0.005f)
        || hasActiveTapShapeSettings() || hasActiveLooperSettings()
        || hasActiveTempoSettings() || hasActiveToneSettings()
        || hasActiveWearSettings() || hasActiveHarmonySettings()
        || hasActiveClockModSettings() || hasActiveSpectralFxSettings()
        || hasActiveZoneCLabSettings() || hasActiveGlobalInserts()
        || hasMorphSnapshot (0) || hasMorphSnapshot (1);
}

bool MegaDelayProcessor::hasActiveTapShapeSettings() const noexcept
{
    const float sw = rawGlobal.grooveSwing != nullptr ? rawGlobal.grooveSwing->load (std::memory_order_relaxed) : 0.0f;
    const float fl = rawGlobal.grooveFeel != nullptr ? rawGlobal.grooveFeel->load (std::memory_order_relaxed) : 0.0f;
    const float sp = rawGlobal.tapSpread != nullptr ? rawGlobal.tapSpread->load (std::memory_order_relaxed) : 1.0f;
    const float sk = rawGlobal.tapSkew != nullptr ? rawGlobal.tapSkew->load (std::memory_order_relaxed) : 0.0f;
    const float rn = rawGlobal.tapRandom != nullptr ? rawGlobal.tapRandom->load (std::memory_order_relaxed) : 0.0f;
    const int acc  = rawGlobal.accentCurve != nullptr ? juce::roundToInt (rawGlobal.accentCurve->load (std::memory_order_relaxed)) : 0;
    const int psm  = rawGlobal.psModMode != nullptr ? juce::roundToInt (rawGlobal.psModMode->load (std::memory_order_relaxed)) : 0;
    const int topo = rawGlobal.loopTopology != nullptr ? juce::roundToInt (rawGlobal.loopTopology->load (std::memory_order_relaxed)) : 0;
    return (std::abs (sw) > 0.005f) || (std::abs (fl) > 0.005f)
        || (sp < 0.995f) || (std::abs (sk) > 0.005f) || (rn > 0.005f)
        || (acc != 0) || (psm != 0) || (topo != 0);
}

bool MegaDelayProcessor::hasActiveLooperSettings() const noexcept
{
    const int fm    = rawGlobal.freezeMode != nullptr ? juce::roundToInt (rawGlobal.freezeMode->load (std::memory_order_relaxed)) : 0;
    const bool hs   = rawGlobal.loopHalfSpeed != nullptr && rawGlobal.loopHalfSpeed->load (std::memory_order_relaxed) > 0.5f;
    const bool rev  = rawGlobal.loopReverse != nullptr && rawGlobal.loopReverse->load (std::memory_order_relaxed) > 0.5f;
    const bool post = rawGlobal.looperPostFx != nullptr && rawGlobal.looperPostFx->load (std::memory_order_relaxed) > 0.5f;
    return (fm != 0) || hs || rev || post;
}

bool MegaDelayProcessor::hasActiveTempoSettings() const noexcept
{
    const bool sync  = rawGlobal.tempoSync != nullptr && rawGlobal.tempoSync->load (std::memory_order_relaxed) > 0.5f;
    const float slew = rawGlobal.delaySlewMs != nullptr ? rawGlobal.delaySlewMs->load (std::memory_order_relaxed) : 50.0f;
    const float rub  = rawGlobal.rubberSlewMs != nullptr ? rawGlobal.rubberSlewMs->load (std::memory_order_relaxed) : 140.0f;
    const float mash = rawGlobal.mashAmount != nullptr ? rawGlobal.mashAmount->load (std::memory_order_relaxed) : 0.0f;
    const int tcm    = rawGlobal.timeChangeMode != nullptr ? juce::roundToInt (rawGlobal.timeChangeMode->load (std::memory_order_relaxed)) : 0;
    return sync || isStrumCaptureArmed()
        || std::abs (slew - 50.0f) > 1.0f || std::abs (rub - 140.0f) > 2.0f
        || mash > 0.005f || (tcm != 0);
}

bool MegaDelayProcessor::hasActiveToneSettings() const noexcept
{
    const float eqG  = rawGlobal.fbEqGainDb != nullptr ? rawGlobal.fbEqGainDb->load (std::memory_order_relaxed) : 0.0f;
    const float tilt = rawGlobal.tiltEqDb != nullptr ? rawGlobal.tiltEqDb->load (std::memory_order_relaxed) : 0.0f;
    const float swp  = rawGlobal.sweepDepth != nullptr ? rawGlobal.sweepDepth->load (std::memory_order_relaxed) : 0.0f;
    const float ap   = rawGlobal.autopanDepth != nullptr ? rawGlobal.autopanDepth->load (std::memory_order_relaxed) : 0.0f;
    const float rat  = rawGlobal.stereoRatio != nullptr ? rawGlobal.stereoRatio->load (std::memory_order_relaxed) : 1.0f;
    const float spr  = rawGlobal.stereoSpreadMs != nullptr ? rawGlobal.stereoSpreadMs->load (std::memory_order_relaxed) : 0.0f;
    const int phm    = rawGlobal.wetPhaseMode != nullptr ? juce::roundToInt (rawGlobal.wetPhaseMode->load (std::memory_order_relaxed)) : 0;
    const float pol  = rawGlobal.fbPolarity != nullptr ? rawGlobal.fbPolarity->load (std::memory_order_relaxed) : 1.0f;
    const float xfb  = rawGlobal.crossFeedback != nullptr ? rawGlobal.crossFeedback->load (std::memory_order_relaxed) : 0.0f;
    const int lDiv   = rawGlobal.leftClockDiv != nullptr ? juce::roundToInt (rawGlobal.leftClockDiv->load (std::memory_order_relaxed)) : 3;
    const int rDiv   = rawGlobal.rightClockDiv != nullptr ? juce::roundToInt (rawGlobal.rightClockDiv->load (std::memory_order_relaxed)) : 3;
    const float bMon = rawGlobal.bassMonoHz != nullptr ? rawGlobal.bassMonoHz->load (std::memory_order_relaxed) : 0.0f;
    const bool hq    = rawGlobal.hqMode != nullptr && rawGlobal.hqMode->load (std::memory_order_relaxed) > 0.5f;
    const bool dMid  = rawGlobal.duckMidFocus != nullptr && rawGlobal.duckMidFocus->load (std::memory_order_relaxed) > 0.5f;
    const float outG = rawGlobal.outGainDb != nullptr ? rawGlobal.outGainDb->load (std::memory_order_relaxed) : 0.0f;
    return std::abs (eqG) > 0.05f || std::abs (tilt) > 0.05f || swp > 0.005f || ap > 0.005f
        || std::abs (rat - 1.0f) > 0.005f || std::abs (spr) > 0.05f || phm != 0
        || std::abs (pol - 1.0f) > 0.01f || xfb > 0.005f || lDiv != 3 || rDiv != 3
        || bMon >= 15.0f || hq || dMid || std::abs (outG) > 0.05f;
}

bool MegaDelayProcessor::hasActiveWearSettings() const noexcept
{
    const float age  = rawGlobal.tapeAge != nullptr ? rawGlobal.tapeAge->load (std::memory_order_relaxed) : 0.0f;
    const float nse  = rawGlobal.driveNoise != nullptr ? rawGlobal.driveNoise->load (std::memory_order_relaxed) : 0.0f;
    const bool comp  = rawGlobal.companderOn != nullptr && rawGlobal.companderOn->load (std::memory_order_relaxed) > 0.5f;
    const float ew   = rawGlobal.envWarpAmt != nullptr ? rawGlobal.envWarpAmt->load (std::memory_order_relaxed) : 0.0f;
    const float deg  = rawGlobal.degradeAmt != nullptr ? rawGlobal.degradeAmt->load (std::memory_order_relaxed) : 0.0f;
    const float bits = rawGlobal.bitCrushBits != nullptr ? rawGlobal.bitCrushBits->load (std::memory_order_relaxed) : 24.0f;
    const float vhs  = rawGlobal.vhsScrape != nullptr ? rawGlobal.vhsScrape->load (std::memory_order_relaxed) : 0.0f;
    const float burn = rawGlobal.burnTape != nullptr ? rawGlobal.burnTape->load (std::memory_order_relaxed) : 0.0f;
    const float rtr  = rawGlobal.revTremAmt != nullptr ? rawGlobal.revTremAmt->load (std::memory_order_relaxed) : 0.0f;
    const float spl  = rawGlobal.spliceClick != nullptr ? rawGlobal.spliceClick->load (std::memory_order_relaxed) : 0.0f;
    return age > 0.005f || nse > 0.005f || comp
        || ew > 0.005f || deg > 0.005f || bits < 23.5f
        || vhs > 0.005f || burn > 0.005f || rtr > 0.005f || spl > 0.005f
        || momentaryFsrDrop.load (std::memory_order_relaxed);
}

bool MegaDelayProcessor::hasActiveClockModSettings() const noexcept
{
    const int wave  = rawGlobal.clockModWave != nullptr ? juce::roundToInt (rawGlobal.clockModWave->load (std::memory_order_relaxed)) : 0;
    const float dep = rawGlobal.clockModDepth != nullptr ? rawGlobal.clockModDepth->load (std::memory_order_relaxed) : 0.0f;
    const int om    = rawGlobal.overModScale != nullptr ? juce::roundToInt (rawGlobal.overModScale->load (std::memory_order_relaxed)) : 0;
    const float vco = rawGlobal.vcoFactor != nullptr ? rawGlobal.vcoFactor->load (std::memory_order_relaxed) : 1.0f;
    const float sfm = rawGlobal.selfFmAmt != nullptr ? rawGlobal.selfFmAmt->load (std::memory_order_relaxed) : 0.0f;
    return (wave != 0 && dep > 0.005f) || om != 0 || std::abs (vco - 1.0f) > 0.005f || sfm > 0.005f;
}

bool MegaDelayProcessor::hasActiveSpectralFxSettings() const noexcept
{
    const float hz  = rawGlobal.freqShiftHz != nullptr ? rawGlobal.freqShiftHz->load (std::memory_order_relaxed) : 0.0f;
    const float mix = rawGlobal.freqShiftMix != nullptr ? rawGlobal.freqShiftMix->load (std::memory_order_relaxed) : 1.0f;
    const float gh  = rawGlobal.ghostAmt != nullptr ? rawGlobal.ghostAmt->load (std::memory_order_relaxed) : 0.0f;
    const int mm    = rawGlobal.spectralModMode != nullptr ? juce::roundToInt (rawGlobal.spectralModMode->load (std::memory_order_relaxed)) : 0;
    const float md  = rawGlobal.spectralModDepth != nullptr ? rawGlobal.spectralModDepth->load (std::memory_order_relaxed) : 0.0f;
    const float mg  = rawGlobal.magicAmt != nullptr ? rawGlobal.magicAmt->load (std::memory_order_relaxed) : 0.0f;
    return (std::abs (hz) > 0.05f && mix > 0.005f) || gh > 0.005f || (mm != 0 && md > 0.005f) || mg > 0.005f;
}

bool MegaDelayProcessor::hasActiveZoneCLabSettings() const noexcept
{
    const int pm    = rawGlobal.playheadPitchMode != nullptr ? juce::roundToInt (rawGlobal.playheadPitchMode->load (std::memory_order_relaxed)) : 0;
    const int cm    = rawGlobal.cooperMode != nullptr ? juce::roundToInt (rawGlobal.cooperMode->load (std::memory_order_relaxed)) : 0;
    const float cmx = rawGlobal.cooperMix != nullptr ? rawGlobal.cooperMix->load (std::memory_order_relaxed) : 0.0f;
    const bool adt  = rawGlobal.adtEnable != nullptr && rawGlobal.adtEnable->load (std::memory_order_relaxed) > 0.5f;
    const float std = rawGlobal.steedEqAmt != nullptr ? rawGlobal.steedEqAmt->load (std::memory_order_relaxed) : 0.0f;
    const int ips   = rawGlobal.satinIps != nullptr ? juce::roundToInt (rawGlobal.satinIps->load (std::memory_order_relaxed)) : 0;
    const float az  = rawGlobal.satinAzimuthMs != nullptr ? rawGlobal.satinAzimuthMs->load (std::memory_order_relaxed) : 0.0f;
    const float xt  = rawGlobal.satinCrosstalk != nullptr ? rawGlobal.satinCrosstalk->load (std::memory_order_relaxed) : 0.0f;
    const bool dolb = rawGlobal.satinDolbyA != nullptr && rawGlobal.satinDolbyA->load (std::memory_order_relaxed) > 0.5f;
    const bool mem  = isMemoryScanEnabled();
    const bool led  = rawGlobal.loopEditWindow != nullptr && rawGlobal.loopEditWindow->load (std::memory_order_relaxed) > 0.5f;
    const float lst = rawGlobal.loopStartTrimMs != nullptr ? rawGlobal.loopStartTrimMs->load (std::memory_order_relaxed) : 0.0f;
    const float let = rawGlobal.loopEndTrimMs != nullptr ? rawGlobal.loopEndTrimMs->load (std::memory_order_relaxed) : 0.0f;
    const bool mpe  = rawGlobal.midiPitchEnable != nullptr && rawGlobal.midiPitchEnable->load (std::memory_order_relaxed) > 0.5f;
    const int bjm   = rawGlobal.bufJumpMode != nullptr ? juce::roundToInt (rawGlobal.bufJumpMode->load (std::memory_order_relaxed)) : 0;
    const float mlm = rawGlobal.microLoopMix != nullptr ? rawGlobal.microLoopMix->load (std::memory_order_relaxed) : 0.0f;
    const float drp = rawGlobal.dropperProb != nullptr ? rawGlobal.dropperProb->load (std::memory_order_relaxed) : 0.0f;
    const float trm = rawGlobal.trimmerAmt != nullptr ? rawGlobal.trimmerAmt->load (std::memory_order_relaxed) : 0.0f;
    const float swv = rawGlobal.stretchWeaveAmt != nullptr ? rawGlobal.stretchWeaveAmt->load (std::memory_order_relaxed) : 0.0f;
    const int slm   = rawGlobal.slicerMode != nullptr ? juce::roundToInt (rawGlobal.slicerMode->load (std::memory_order_relaxed)) : 0;
    const float sld = rawGlobal.slicerDepth != nullptr ? rawGlobal.slicerDepth->load (std::memory_order_relaxed) : 0.0f;
    const int tsm   = rawGlobal.tapScannerMode != nullptr ? juce::roundToInt (rawGlobal.tapScannerMode->load (std::memory_order_relaxed)) : 0;
    const int sqm   = rawGlobal.seqMode != nullptr ? juce::roundToInt (rawGlobal.seqMode->load (std::memory_order_relaxed)) : 0;
    const float nwp = rawGlobal.netWarpAmt != nullptr ? rawGlobal.netWarpAmt->load (std::memory_order_relaxed) : 0.0f;
    const float esw = rawGlobal.echorecSwellAmt != nullptr ? rawGlobal.echorecSwellAmt->load (std::memory_order_relaxed) : 0.0f;
    const float brk = rawGlobal.brokenTapAmt != nullptr ? rawGlobal.brokenTapAmt->load (std::memory_order_relaxed) : 0.0f;
    const float mfz = rawGlobal.masterFuzz != nullptr ? rawGlobal.masterFuzz->load (std::memory_order_relaxed) : 0.0f;
    bool anyRobot = false;
    for (int r = 0; r < kNumRobots; ++r)
    {
        const auto idx = static_cast<size_t> (r);
        const int rt = rawGlobal.robotTarget[idx] != nullptr ? juce::roundToInt (rawGlobal.robotTarget[idx]->load (std::memory_order_relaxed)) : 0;
        const float rd = rawGlobal.robotDepth[idx] != nullptr ? rawGlobal.robotDepth[idx]->load (std::memory_order_relaxed) : 0.0f;
        if ((rt != 0 || robotHasCustomTarget[idx].load (std::memory_order_relaxed)) && std::abs (rd) > 0.005f)
            anyRobot = true;
    }
    const bool combOn = rawGlobal.combEnable != nullptr && rawGlobal.combEnable->load (std::memory_order_relaxed) > 0.5f;
    const int bbdSt   = rawGlobal.bbdStages != nullptr ? juce::roundToInt (rawGlobal.bbdStages->load (std::memory_order_relaxed)) : 0;
    const int sprM    = rawGlobal.springMode != nullptr ? juce::roundToInt (rawGlobal.springMode->load (std::memory_order_relaxed)) : 0;
    const float sprA  = rawGlobal.springAmt != nullptr ? rawGlobal.springAmt->load (std::memory_order_relaxed) : 0.0f;
    const float ensA  = rawGlobal.tubeEnsembleAmt != nullptr ? rawGlobal.tubeEnsembleAmt->load (std::memory_order_relaxed) : 0.0f;
    const float cdA   = rawGlobal.cdSkipAmt != nullptr ? rawGlobal.cdSkipAmt->load (std::memory_order_relaxed) : 0.0f;
    const float cmosA = rawGlobal.cmosBendAmt != nullptr ? rawGlobal.cmosBendAmt->load (std::memory_order_relaxed) : 0.0f;
    const int splN    = rawGlobal.reelSplices != nullptr ? juce::roundToInt (rawGlobal.reelSplices->load (std::memory_order_relaxed)) : 1;
    const float gSl   = rawGlobal.geneSlide != nullptr ? rawGlobal.geneSlide->load (std::memory_order_relaxed) : 0.0f;
    const float gSp   = rawGlobal.sparScatter != nullptr ? rawGlobal.sparScatter->load (std::memory_order_relaxed) : 0.0f;
    const int ramM    = rawGlobal.ramMode != nullptr ? juce::roundToInt (rawGlobal.ramMode->load (std::memory_order_relaxed)) : 0;
    const float blurA = rawGlobal.halfSpeedBlur != nullptr ? rawGlobal.halfSpeedBlur->load (std::memory_order_relaxed) : 0.0f;
    const float wearA = rawGlobal.overdubWear != nullptr ? rawGlobal.overdubWear->load (std::memory_order_relaxed) : 0.0f;
    const float inrA  = rawGlobal.motorInertia != nullptr ? rawGlobal.motorInertia->load (std::memory_order_relaxed) : 0.0f;
    const float ptA   = rawGlobal.dualPtChaos != nullptr ? rawGlobal.dualPtChaos->load (std::memory_order_relaxed) : 0.0f;
    const float chrA  = rawGlobal.chromaAmt != nullptr ? rawGlobal.chromaAmt->load (std::memory_order_relaxed) : 0.0f;
    const int tprM    = rawGlobal.tapPitchResMode != nullptr ? juce::roundToInt (rawGlobal.tapPitchResMode->load (std::memory_order_relaxed)) : 0;
    const float tprX  = rawGlobal.tapPitchResMix != nullptr ? rawGlobal.tapPitchResMix->load (std::memory_order_relaxed) : 0.0f;
    const float fgT   = rawGlobal.fbGateThreshDb != nullptr ? rawGlobal.fbGateThreshDb->load (std::memory_order_relaxed) : -72.0f;
    const float frD   = rawGlobal.fbReturnDelayMs != nullptr ? rawGlobal.fbReturnDelayMs->load (std::memory_order_relaxed) : 0.0f;
    const float tDrp  = rawGlobal.tapeDropouts != nullptr ? rawGlobal.tapeDropouts->load (std::memory_order_relaxed) : 0.0f;
    const float tDst  = rawGlobal.tapeDust != nullptr ? rawGlobal.tapeDust->load (std::memory_order_relaxed) : 0.0f;
    bool anyPortal = false;
    for (int p = 0; p < kNumPortals; ++p)
        if (rawGlobal.portalLvl[static_cast<size_t> (p)] != nullptr && rawGlobal.portalLvl[static_cast<size_t> (p)]->load (std::memory_order_relaxed) > 0.005f)
            anyPortal = true;

    return pm != 0 || (cm != 0 && cmx > 0.005f) || adt || std > 0.005f
        || ips != 0 || std::abs (az) > 0.005f || xt > 0.005f || dolb
        || mem || led || lst > 0.5f || let > 0.5f || mpe || bjm != 0
        || mlm > 0.005f || drp > 0.005f || trm > 0.005f || swv > 0.005f
        || (slm != 0 && sld > 0.005f) || tsm != 0 || sqm != 0 || anyRobot
        || nwp > 0.005f || esw > 0.005f || brk > 0.005f || mfz > 0.005f
        || combOn || bbdSt != 0 || (sprM != 0 && sprA > 0.005f) || ensA > 0.005f
        || cdA > 0.005f || cmosA > 0.005f || splN > 1 || gSl > 0.005f || gSp > 0.005f
        || ramM != 0 || blurA > 0.005f || wearA > 0.005f || inrA > 0.005f
        || ptA > 0.005f || chrA > 0.005f || (tprM != 0 && tprX > 0.005f)
        || anyPortal || fgT > -71.5f || frD > 0.5f || tDrp > 0.005f || tDst > 0.005f;
}

bool MegaDelayProcessor::isMemoryScanEnabled() const noexcept
{
    return rawGlobal.memScanEnable != nullptr && rawGlobal.memScanEnable->load (std::memory_order_relaxed) > 0.5f;
}

void MegaDelayProcessor::ensureMemoryScanReady()
{
    rollingMemory.ensureAllocatedOffThread();
}

void MegaDelayProcessor::scaleBaseTimeByFactor (float factor)
{
    const float safeF = juce::jlimit (0.125f, 8.0f, factor);
    if (! isTempoSyncEnabled())
    {
        if (auto* p = apvts.getParameter ("timeMs"))
        {
            const float cur = rawGlobal.timeMs != nullptr ? rawGlobal.timeMs->load (std::memory_order_relaxed) : 500.0f;
            const float next = juce::jlimit (1.0f, static_cast<float> (kMaxDelaySec * 1000.0), cur * safeF);
            p->beginChangeGesture();
            p->setValueNotifyingHost (p->convertTo0to1 (next));
            p->endChangeGesture();
        }
        return;
    }

    // In DAW Tempo Sync mode, halve or double every active tap's subdivision / free ratio
    const int active = getActiveTapCount();
    for (int t = 0; t < active; ++t)
    {
        const auto& rp = rawTaps[static_cast<size_t> (t)];
        const bool isFree = rp.freeTime != nullptr && rp.freeTime->load (std::memory_order_relaxed) > 0.5f;
        if (isFree)
        {
            const float curR = rp.freeRatio != nullptr ? rp.freeRatio->load (std::memory_order_relaxed) : 1.0f;
            const float nextR = juce::jlimit (0.0005f, 18.0f, curR * safeF);
            if (auto* fr = apvts.getParameter (tapParamId (t, "freeRatio")))
            {
                fr->beginChangeGesture();
                fr->setValueNotifyingHost (fr->convertTo0to1 (nextR));
                fr->endChangeGesture();
            }
        }
        else
        {
            const int curIdx = rp.subdiv != nullptr ? juce::jlimit (0, kNumSubdivs - 1, juce::roundToInt (rp.subdiv->load (std::memory_order_relaxed))) : 8;
            const float targetMult = kSubdivTable[static_cast<size_t> (curIdx)].multiplier * safeF;
            int bestIdx = curIdx;
            float bestDist = 1.0e9f;
            for (int s = 0; s < kNumSubdivs; ++s)
            {
                const float d = std::abs (kSubdivTable[static_cast<size_t> (s)].multiplier - targetMult);
                if (d < bestDist)
                {
                    bestDist = d;
                    bestIdx = s;
                }
            }
            if (auto* sp = apvts.getParameter (tapParamId (t, "subdiv")))
            {
                sp->beginChangeGesture();
                sp->setValueNotifyingHost (sp->convertTo0to1 (static_cast<float> (bestIdx)));
                sp->endChangeGesture();
            }
        }
    }
}

bool MegaDelayProcessor::hasActiveHarmonySettings() const
{
    const int sm     = rawGlobal.scaleMode != nullptr ? juce::roundToInt (rawGlobal.scaleMode->load (std::memory_order_relaxed)) : 0;
    const float oSub = rawGlobal.octSubMix != nullptr ? rawGlobal.octSubMix->load (std::memory_order_relaxed) : 0.0f;
    const float oUp1 = rawGlobal.octUp1Mix != nullptr ? rawGlobal.octUp1Mix->load (std::memory_order_relaxed) : 0.0f;
    const float oUp2 = rawGlobal.octUp2Mix != nullptr ? rawGlobal.octUp2Mix->load (std::memory_order_relaxed) : 0.0f;
    const float dSz  = rawGlobal.diffSize != nullptr ? rawGlobal.diffSize->load (std::memory_order_relaxed) : 1.0f;
    const float slm  = rawGlobal.slurmAmt != nullptr ? rawGlobal.slurmAmt->load (std::memory_order_relaxed) : 0.0f;
    const float rpn  = rawGlobal.recPanAmt != nullptr ? rawGlobal.recPanAmt->load (std::memory_order_relaxed) : 0.0f;
    const int envT   = rawGlobal.envFollowTarget != nullptr ? juce::roundToInt (rawGlobal.envFollowTarget->load (std::memory_order_relaxed)) : 0;
    const float envD = rawGlobal.envFollowDepth != nullptr ? rawGlobal.envFollowDepth->load (std::memory_order_relaxed) : 0.0f;
    bool anyMeta = false;
    for (int s = 0; s < kNumMetaSlots; ++s)
        if (hasMetaSnapshot (s))
            anyMeta = true;
    return sm != 0 || oSub > 0.005f || oUp1 > 0.005f || oUp2 > 0.005f
        || std::abs (dSz - 1.0f) > 0.01f || slm > 0.005f || std::abs (rpn) > 0.005f
        || (envT != 0 && std::abs (envD) > 0.005f) || anyMeta;
}

//==============================================================================
// Zone B Performance: Tempo Sync, Tap Tempo, Strum Capture, Tapography, Patterns
//==============================================================================
bool MegaDelayProcessor::isTempoSyncEnabled() const noexcept
{
    return rawGlobal.tempoSync != nullptr && rawGlobal.tempoSync->load (std::memory_order_relaxed) > 0.5f;
}

float MegaDelayProcessor::getEffectiveBaseTimeMs() const noexcept
{
    const float masterMs = rawGlobal.timeMs != nullptr
                               ? juce::jmax (1.0f, rawGlobal.timeMs->load (std::memory_order_relaxed))
                               : 500.0f;
    if (isTempoSyncEnabled() && hostBpmValid.load (std::memory_order_acquire))
    {
        const double bpm = juce::jlimit (20.0, 400.0, lastHostBpm.load (std::memory_order_relaxed));
        return static_cast<float> (60000.0 / bpm);
    }
    return masterMs;
}

juce::String MegaDelayProcessor::getTapCustomName (int tapIndex) const
{
    if (tapIndex < 0 || tapIndex >= kNumTaps)
        return {};

    const juce::ScopedLock sl (tapNamesLock);
    return customTapNames[static_cast<size_t> (tapIndex)];
}

void MegaDelayProcessor::setTapCustomName (int tapIndex, const juce::String& newName)
{
    if (tapIndex < 0 || tapIndex >= kNumTaps)
        return;

    auto trimmed = newName.trim().substring (0, 32);
    if (trimmed == juce::String (tapIndex + 1)
        || trimmed.equalsIgnoreCase ("T" + juce::String (tapIndex + 1))
        || trimmed.equalsIgnoreCase ("Tap " + juce::String (tapIndex + 1)))
    {
        trimmed.clear();
    }

    const juce::ScopedLock sl (tapNamesLock);
    customTapNames[static_cast<size_t> (tapIndex)] = trimmed;
    bumpStateRevision();
}

bool MegaDelayProcessor::isTapUsingFreeTime (int index) const noexcept
{
    if (index < 0 || index >= kNumTaps)
        return false;
    const auto* ptr = rawTaps[static_cast<size_t> (index)].freeTime;
    return ptr != nullptr && ptr->load (std::memory_order_relaxed) > 0.5f;
}

void MegaDelayProcessor::setTapFreeDelayMs (int index, float delayMs)
{
    if (index < 0 || index >= kNumTaps)
        return;

    const float baseMs = juce::jmax (1.0f, getEffectiveBaseTimeMs());
    const float clampedMs = juce::jlimit (0.5f, static_cast<float> (kMaxDelaySec * 1000.0), delayMs);
    const auto& rp = rawTaps[static_cast<size_t> (index)];
    const int clkIdx = rp.clkRate != nullptr ? juce::jlimit (0, kNumTapClockRates - 1, juce::roundToInt (rp.clkRate->load (std::memory_order_relaxed))) : 3;
    const float tapClk = kTapClockRateTable[static_cast<size_t> (clkIdx)].multiplier;
    const float ratio = juce::jlimit (0.0005f, 18.0f, (clampedMs * tapClk) / baseMs);

    if (auto* ft = apvts.getParameter (tapParamId (index, "freeTime")))
        ft->setValueNotifyingHost (1.0f);
    if (auto* fr = apvts.getParameter (tapParamId (index, "freeRatio")))
        fr->setValueNotifyingHost (fr->convertTo0to1 (ratio));
}

void MegaDelayProcessor::clearTapFreeTime (int index, bool wrapGesture)
{
    if (index < 0 || index >= kNumTaps)
        return;

    if (auto* ft = apvts.getParameter (tapParamId (index, "freeTime")))
    {
        if (wrapGesture)
            ft->beginChangeGesture();
        ft->setValueNotifyingHost (0.0f);
        if (wrapGesture)
            ft->endChangeGesture();
    }
}

float MegaDelayProcessor::getTapEffectiveDelayMs (int index) const noexcept
{
    if (index < 0 || index >= kNumTaps)
        return 0.0f;

    const double sr = preparedSampleRate.load (std::memory_order_acquire);
    if (sr <= 0.0)
        return 0.0f;

    const auto& rp = rawTaps[static_cast<size_t> (index)];
    const int subdivIdx = juce::jlimit (0, kNumSubdivs - 1, juce::roundToInt (rp.subdiv->load (std::memory_order_relaxed)));
    const bool useFree = rp.freeTime != nullptr && rp.freeTime->load (std::memory_order_relaxed) > 0.5f;
    const float subdivMult = (useFree && rp.freeRatio != nullptr)
                                 ? rp.freeRatio->load (std::memory_order_relaxed)
                                 : kSubdivTable[static_cast<size_t> (subdivIdx)].multiplier;

    const float masterTimeMs = rawGlobal.timeMs->load (std::memory_order_relaxed);
    const bool useHostSync = isTempoSyncEnabled() && hostBpmValid.load (std::memory_order_acquire);
    const double hostBpm = lastHostBpm.load (std::memory_order_relaxed);
    const int clkIdx = rp.clkRate != nullptr ? juce::jlimit (0, kNumTapClockRates - 1, juce::roundToInt (rp.clkRate->load (std::memory_order_relaxed))) : 3;
    const float tapClk = kTapClockRateTable[static_cast<size_t> (clkIdx)].multiplier;
    const int spacingMode = rawGlobal.spacingMode != nullptr ? juce::roundToInt (rawGlobal.spacingMode->load (std::memory_order_relaxed)) : 0;
    const float dragAmt = rawGlobal.drag != nullptr ? rawGlobal.drag->load (std::memory_order_relaxed) : 0.0f;
    const bool delayOff = rawGlobal.delayOff != nullptr && rawGlobal.delayOff->load (std::memory_order_relaxed) > 0.5f;
    const float grooveSwing = rawGlobal.grooveSwing != nullptr ? rawGlobal.grooveSwing->load (std::memory_order_relaxed) : 0.0f;
    const float grooveFeel  = rawGlobal.grooveFeel != nullptr ? rawGlobal.grooveFeel->load (std::memory_order_relaxed) : 0.0f;
    const float tapSpread   = rawGlobal.tapSpread != nullptr ? rawGlobal.tapSpread->load (std::memory_order_relaxed) : 1.0f;
    const float tapSkew     = rawGlobal.tapSkew != nullptr ? rawGlobal.tapSkew->load (std::memory_order_relaxed) : 0.0f;
    const float tapRandom   = rawGlobal.tapRandom != nullptr ? rawGlobal.tapRandom->load (std::memory_order_relaxed) : 0.0f;
    const float netWarp     = rawGlobal.netWarpAmt != nullptr ? rawGlobal.netWarpAmt->load (std::memory_order_relaxed) : 0.0f;
    const int activeTaps = getActiveTapCount();

    // Pass 0, false for plugin latency to match processChunk(), which aligns plugin latency via hostPdcSamples/pdcClockOffset.
    const float delaySamples = routing.computeTapDelaySamples (
        sr, masterTimeMs, useHostSync, hostBpm, subdivMult,
        0, false, clock.getMaxDelaySamples(),
        spacingMode, index, activeTaps, dragAmt, delayOff, clock.getPerformanceTimeScale(),
        grooveSwing, grooveFeel, tapSpread, tapSkew, tapRandom, tapClk, netWarp);

    return static_cast<float> ((static_cast<double> (delaySamples) / sr) * 1000.0);
}

float MegaDelayProcessor::getTapTaperedGain (int index) const noexcept
{
    if (index < 0 || index >= kNumTaps)
        return 0.75f;

    const auto* gPtr = rawTaps[static_cast<size_t> (index)].gain;
    const float rawGain = gPtr != nullptr ? gPtr->load (std::memory_order_relaxed) : 0.75f;
    const float taperAmt = rawGlobal.taper != nullptr ? rawGlobal.taper->load (std::memory_order_relaxed) : 0.0f;
    const int accCurve = rawGlobal.accentCurve != nullptr ? juce::roundToInt (rawGlobal.accentCurve->load (std::memory_order_relaxed)) : 0;
    const float accDepth = rawGlobal.accentDepth != nullptr ? rawGlobal.accentDepth->load (std::memory_order_relaxed) : 0.5f;
    const int active = getActiveTapCount();
    return juce::jlimit (0.0f, 2.0f, rawGain * Layer2Routing::computeTaperGain (taperAmt, index, active)
                                             * Layer2Routing::computeAccentGain (accCurve, accDepth, index, active));
}

float MegaDelayProcessor::getTapCpuPercent (int index) const noexcept
{
    if (index < 0 || index >= kNumTaps)
        return 0.0f;

    return juce::jlimit (0.0f, 999.0f, tapCpuPct[static_cast<size_t> (index)].load (std::memory_order_relaxed));
}

uint64_t MegaDelayProcessor::getVisualStateHash (bool includeStats) const noexcept
{
    uint64_t h = 1469598103934665603ull;
    const auto mix = [&h] (uint64_t v) noexcept
    {
        h ^= v;
        h *= 1099511628211ull;
    };

    mix (stateRevision.load (std::memory_order_acquire));
    mix (rigVersion.load (std::memory_order_acquire));
    mix (clapModRevision.load (std::memory_order_acquire));
    mix (static_cast<uint64_t> (hostBpmValid.load (std::memory_order_acquire)));
    mix (static_cast<uint64_t> (std::llround (lastHostBpm.load (std::memory_order_relaxed) * 100.0)));
    mix (static_cast<uint64_t> (std::llround (clock.getPerformanceTimeScale() * 1.0e4)));

    const int active = getActiveTapCount();
    mix (static_cast<uint64_t> (active));

    uint32_t sleepMask = 0u;
    uint32_t missingMask = 0u;
    for (int i = 0; i < active; ++i)
    {
        const auto& tap = taps[static_cast<size_t> (i)];
        const auto& slot = tap.getSlot();
        if (tap.isSleeping())
            sleepMask |= (1u << static_cast<uint32_t> (i));
        if (slot.isMissing())
            missingMask |= (1u << static_cast<uint32_t> (i));
        mix (slot.getInstanceToken());

        if (includeStats)
        {
            mix (static_cast<uint64_t> (std::llround (getTapCpuPercent (i))));
            mix (static_cast<uint64_t> (getTapMemoryBytes (i) >> 18));
        }
    }
    mix (static_cast<uint64_t> (sleepMask) | (static_cast<uint64_t> (missingMask) << 16));

    for (int g = 0; g < kNumGlobalSlots; ++g)
    {
        const auto& gs = globalSlots[static_cast<size_t> (g)];
        mix (gs.getInstanceToken());
        mix (static_cast<uint64_t> (gs.isMissing()) | (static_cast<uint64_t> (globalSlotSleeping[static_cast<size_t> (g)].load (std::memory_order_relaxed)) << 1));
    }

    return h;
}

size_t MegaDelayProcessor::getTapMemoryBytes (int index) const noexcept
{
    if (index < 0 || index >= kNumTaps)
        return 0;

    const double sr = juce::jmax (1.0, preparedSampleRate.load (std::memory_order_acquire));
    const double delaySec = static_cast<double> (getTapEffectiveDelayMs (index)) * 0.001;
    const size_t delayWindowBytes = static_cast<size_t> (std::ceil (delaySec * sr)) * 2u * sizeof (float);
    const auto& tap = taps[static_cast<size_t> (index)];

    return tap.getBufferBytes() + tap.getSlot().getEstimatedRamBytes() + delayWindowBytes;
}

juce::AudioProcessorEditor* MegaDelayProcessor::createEditor()
{
    return new MegaDelayEditor (*this);
}

bool MegaDelayProcessor::isPresetFavorite (const juce::String& presetKey) const
{
    const juce::ScopedLock sl (sharedEnv->env->prefsLock);
    return sharedEnv->env->favoritePresetKeys.contains (presetKey);
}

void MegaDelayProcessor::togglePresetFavorite (const juce::String& presetKey)
{
    const auto clean = presetKey.trim();
    if (clean.isEmpty())
        return;

    {
        const juce::ScopedLock sl (sharedEnv->env->prefsLock);
        const int idx = sharedEnv->env->favoritePresetKeys.indexOf (clean);
        if (idx >= 0)
            sharedEnv->env->favoritePresetKeys.remove (idx);
        else
            sharedEnv->env->favoritePresetKeys.add (clean);
    }

    if (auto* props = sharedEnv->env->scannerProps.get())
    {
        juce::InterProcessLock ipLock ("MegaDelaySettingsLock");
        if (ipLock.enter (500))
        {
            props->reload();
            const juce::ScopedLock sl (sharedEnv->env->prefsLock);
            const auto serialized = sharedEnv->env->favoritePresetKeys.joinIntoString ("|");
            props->setValue ("favoritePresetKeys", serialized);
            props->saveIfNeeded();
            ipLock.exit();
        }
    }
}

void MegaDelayProcessor::setUiZoomFactor (float zoom, bool persist)
{
    const float clamped = std::isfinite (zoom) ? juce::jlimit (0.75f, 1.5f, zoom) : 1.0f;
    uiZoomFactor.store (clamped, std::memory_order_release);
    if (persist)
    {
        if (auto* props = sharedEnv->env->scannerProps.get())
        {
            juce::InterProcessLock ipLock ("MegaDelaySettingsLock");
            if (ipLock.enter (500))
            {
                props->reload();
                const juce::ScopedLock sl (sharedEnv->env->prefsLock);
                props->setValue ("uiZoom", static_cast<double> (clamped));
                props->saveIfNeeded();
                ipLock.exit();
            }
        }
    }
}

bool MegaDelayProcessor::isLightThemeEnabled() const noexcept
{
    return sharedEnv != nullptr && sharedEnv->env->uiLightTheme.load (std::memory_order_acquire);
}

void MegaDelayProcessor::setLightThemeEnabled (bool light, bool persist)
{
    if (sharedEnv != nullptr)
        sharedEnv->env->uiLightTheme.store (light, std::memory_order_release);
    if (persist)
    {
        if (auto* props = sharedEnv->env->scannerProps.get())
        {
            juce::InterProcessLock ipLock ("MegaDelaySettingsLock");
            if (ipLock.enter (500))
            {
                props->reload();
                const juce::ScopedLock sl (sharedEnv->env->prefsLock);
                props->setValue ("uiLightTheme", light);
                props->saveIfNeeded();
                ipLock.exit();
            }
        }
    }
}

//==============================================================================
// MIDI Learn & Expression Pedal CC Mapping
//==============================================================================
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new MegaDelayProcessor();
}
