#include "PluginHostSlot.h"
#if HAS_CLAP_JUCE_EXTENSIONS
 #include "ClapHostFormat.h"
#endif
#include <cmath>

#if JUCE_MAC || JUCE_IOS
 #include <mach/mach.h>
#elif JUCE_WINDOWS
 #ifndef NOMINMAX
  #define NOMINMAX 1
 #endif
 #include <windows.h>
 #include <psapi.h>
#endif

namespace
{
std::atomic<uint64_t> gNextSlotInstanceToken { 1u };

double sanitizeHostSampleRate (double sr) noexcept
{
    return (std::isfinite (sr) && sr > 0.0) ? juce::jlimit (8000.0, 384000.0, sr) : 44100.0;
}

double sanitizeTailLengthSeconds (double rawTail) noexcept
{
    // VST3 kInfiniteTail maps to +infinity in JUCE; clamp infinite tails to 60s instead of 0s.
    return (! std::isnan (rawTail) && rawTail > 0.0) ? juce::jmin (60.0, rawTail) : 0.0;
}

size_t queryProcessMemoryBytes() noexcept
{
#if JUCE_MAC || JUCE_IOS
    task_vm_info_data_t vmInfo {};
    mach_msg_type_number_t count = TASK_VM_INFO_COUNT;
    if (task_info (mach_task_self(), TASK_VM_INFO, reinterpret_cast<task_info_t> (&vmInfo), &count) == KERN_SUCCESS)
        return static_cast<size_t> (vmInfo.phys_footprint);
    return 0;
#elif JUCE_WINDOWS
    PROCESS_MEMORY_COUNTERS_EX pmc {};
    if (K32GetProcessMemoryInfo (GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*> (&pmc), sizeof (pmc)))
        return static_cast<size_t> (pmc.PrivateUsage);
    return 0;
#else
    return 0;
#endif
}
} // namespace

void LoadedPluginHandle::LatencyListener::audioProcessorChanged (juce::AudioProcessor* processor, const ChangeDetails& details)
{
    if (detached.load (std::memory_order_acquire) || owner == nullptr || processor == nullptr)
        return;

    try
    {
        owner->latencySamples.store (juce::jmax (0, processor->getLatencySamples()), std::memory_order_release);
        owner->tailLengthSeconds.store (sanitizeTailLengthSeconds (processor->getTailLengthSeconds()), std::memory_order_release);
    }
    catch (...) {}

    if (details.latencyChanged)
    {
        std::function<void()> cb;
        {
            const juce::ScopedLock sl (callbackLock);
            if (! detached.load (std::memory_order_acquire))
                cb = onLatencyChanged;
        }
        if (cb != nullptr)
        {
            try { cb(); } catch (...) {}
        }
    }
}

DeletionPool::~DeletionPool()
{
    shuttingDown.store (true, std::memory_order_release);
    stopTimer();
    {
        // Drain any in-flight timerCallback() when destroyed off the message thread.
        const juce::ScopedLock cbSl (callbackLock);
    }
    flushAll();
}

void DeletionPool::retire (LoadedPluginHandle* ptr, std::atomic<int>* activeReaders)
{
    if (ptr == nullptr)
        return;

    {
        const juce::ScopedLock sl (lock);
        pool.push_back ({ ptr, activeReaders, juce::Time::currentTimeMillis() });
    }

    if (! shuttingDown.load (std::memory_order_acquire))
        startTimerHz (30);
}

void DeletionPool::flushAll()
{
    stopTimer();
    std::vector<RetiredEntry> local;
    {
        const juce::ScopedLock sl (lock);
        local.swap (pool);
    }

    for (auto& entry : local)
    {
        if (entry.ptr != nullptr)
        {
            if (entry.activeReaders != nullptr)
            {
                while (entry.activeReaders->load (std::memory_order_seq_cst) > 0)
                    juce::Thread::sleep (1);
            }
            if (entry.ptr->plugin != nullptr)
            {
                if (entry.ptr->latencyListener != nullptr)
                    entry.ptr->plugin->removeListener (entry.ptr->latencyListener.get());
                entry.ptr->plugin->releaseResources();
            }
            delete entry.ptr;
        }
    }
}

void DeletionPool::timerCallback()
{
    const juce::ScopedLock cbSl (callbackLock);
    if (shuttingDown.load (std::memory_order_acquire))
        return;

    const auto nowMs = juce::Time::currentTimeMillis();
    std::vector<RetiredEntry> toDelete;

    {
        const juce::ScopedLock sl (lock);
        for (auto it = pool.begin(); it != pool.end();)
        {
            const bool readersIdle = (it->activeReaders == nullptr)
                                  || (it->activeReaders->load (std::memory_order_seq_cst) == 0);
            const bool elapsedEnough = (nowMs - it->retiredTimeMs) >= 80;

            if (readersIdle && elapsedEnough)
            {
                toDelete.push_back (*it);
                it = pool.erase (it);
            }
            else
            {
                ++it;
            }
        }

        if (pool.empty())
            stopTimer();
    }

    for (auto& entry : toDelete)
    {
        if (entry.ptr != nullptr)
        {
            if (entry.ptr->plugin != nullptr)
            {
                if (entry.ptr->latencyListener != nullptr)
                    entry.ptr->plugin->removeListener (entry.ptr->latencyListener.get());
                entry.ptr->plugin->releaseResources();
            }
            delete entry.ptr;
        }
    }
}

HostedSlot::~HostedSlot()
{
    if (aliveFlag != nullptr)
        aliveFlag->store (false, std::memory_order_release);
    unload (nullptr);
}

bool HostedSlot::loadPlugin (const juce::PluginDescription& desc,
                             juce::AudioPluginFormatManager& fm,
                             double sampleRate,
                             int blockSize,
                             DeletionPool* deletionPool,
                             const juce::MemoryBlock* initialState,
                             juce::String* errorOut)
{
    jassert (juce::MessageManager::getInstance()->isThisTheMessageThread());

    const double initSr = hasPreparedRate.load (std::memory_order_acquire)
                              ? currentSampleRate.load (std::memory_order_acquire)
                              : sanitizeHostSampleRate (sampleRate);
    const int initBs = hasPreparedRate.load (std::memory_order_acquire)
                           ? currentBlockSize.load (std::memory_order_acquire)
                           : juce::jmax (64, blockSize);

    juce::String err;
    std::unique_ptr<juce::AudioPluginInstance> newInst;
    try
    {
        newInst = fm.createPluginInstance (desc, initSr, initBs, err);
    }
    catch (const std::exception& ex)
    {
        err = "Plugin threw during creation: " + juce::String::fromUTF8 (ex.what());
    }
    catch (...)
    {
        err = "Plugin threw an unknown exception during creation.";
    }
    if (newInst == nullptr)
    {
        if (errorOut != nullptr)
            *errorOut = err;
        return false;
    }

    return loadPluginInstance (std::move (newInst), desc, initSr, initBs, deletionPool, initialState);
}

bool HostedSlot::loadPluginInstance (std::unique_ptr<juce::AudioPluginInstance> newInst,
                                     const juce::PluginDescription& desc,
                                     double sampleRate,
                                     int blockSize,
                                     DeletionPool* deletionPool,
                                     const juce::MemoryBlock* initialState)
{
    jassert (juce::MessageManager::getInstance()->isThisTheMessageThread());
    if (newInst == nullptr)
        return false;

    double sr = hasPreparedRate.load (std::memory_order_acquire)
                    ? currentSampleRate.load (std::memory_order_acquire)
                    : sanitizeHostSampleRate (sampleRate);
    int bs = hasPreparedRate.load (std::memory_order_acquire)
                 ? currentBlockSize.load (std::memory_order_acquire)
                 : juce::jmax (64, blockSize);
    const size_t memBefore = queryProcessMemoryBytes();

    auto tryApplyMainBusLayout = [&newInst] (const juce::AudioChannelSet& mainIn, const juce::AudioChannelSet& mainOut) -> bool
    {
        juce::AudioProcessor::BusesLayout layout;
        const int nInBuses  = newInst->getBusCount (true);
        const int nOutBuses = newInst->getBusCount (false);
        for (int b = 0; b < nInBuses; ++b)
            layout.inputBuses.add (b == 0 ? mainIn : juce::AudioChannelSet::disabled());
        for (int b = 0; b < nOutBuses; ++b)
            layout.outputBuses.add (b == 0 ? mainOut : juce::AudioChannelSet::disabled());
        return newInst->setBusesLayout (layout);
    };

    try
    {
        bool layoutOk = tryApplyMainBusLayout (juce::AudioChannelSet::stereo(), juce::AudioChannelSet::stereo());
        if (! layoutOk)
            layoutOk = tryApplyMainBusLayout (juce::AudioChannelSet::mono(), juce::AudioChannelSet::stereo());
        if (! layoutOk)
            layoutOk = tryApplyMainBusLayout (juce::AudioChannelSet::stereo(), juce::AudioChannelSet::mono());
        if (! layoutOk)
            layoutOk = tryApplyMainBusLayout (juce::AudioChannelSet::mono(), juce::AudioChannelSet::mono());
        if (! layoutOk)
        {
            newInst->disableNonMainBuses();
            if (newInst->getBusCount (true) > 0)
                newInst->setChannelLayoutOfBus (true, 0, juce::AudioChannelSet::stereo());
            if (newInst->getBusCount (false) > 0)
                newInst->setChannelLayoutOfBus (false, 0, juce::AudioChannelSet::stereo());
        }

        // The tap path is stereo (<= 2 main channels); <= 32 total channels guarantees zero audio-thread malloc in AudioBuffer view.
        if (newInst->getMainBusNumInputChannels() > 2 || newInst->getMainBusNumOutputChannels() > 2
            || newInst->getTotalNumInputChannels() > 32 || newInst->getTotalNumOutputChannels() > 32)
            return false;

        newInst->setRateAndBufferSizeDetails (sr, bs);

        if (initialState != nullptr && initialState->getSize() > 0)
            newInst->setStateInformation (initialState->getData(), static_cast<int> (initialState->getSize()));

        newInst->prepareToPlay (sr, bs);
    }
    catch (...)
    {
        return false;
    }

    const int neededChannels = juce::jmax (1, newInst->getTotalNumInputChannels(), newInst->getTotalNumOutputChannels());
    int safeBlockSize = juce::jmax (bs, kMinScratchSamples);

    auto newHandle = std::make_unique<LoadedPluginHandle>();
    newHandle->scratchBuffer.setSize (neededChannels, safeBlockSize, false, true, false);
    newHandle->description = desc;
    newHandle->instanceToken = gNextSlotInstanceToken.fetch_add (1u, std::memory_order_relaxed);
    newHandle->plugin = std::move (newInst);
    newHandle->latencyListener = std::make_unique<LoadedPluginHandle::LatencyListener>();
    newHandle->latencyListener->owner = newHandle.get();
    newHandle->latencyListener->onLatencyChanged = onLatencyChanged;
    newHandle->plugin->addListener (newHandle->latencyListener.get());
   #if HAS_CLAP_JUCE_EXTENSIONS
    megadelay::ClapHostPluginFormat::setRestartCallback (newHandle->plugin.get(), [this, flag = aliveFlag]
    {
        if (flag != nullptr && flag->load (std::memory_order_acquire))
            prepare (currentSampleRate.load (std::memory_order_acquire), currentBlockSize.load (std::memory_order_acquire));
    });
   #endif

    const size_t memAfter = queryProcessMemoryBytes();
    const size_t rssDelta = (memAfter > memBefore) ? (memAfter - memBefore) : 0;

    // Unconditionally close any open editor window (handle may be temporarily parked during prepare()).
    if (onPluginReplaced != nullptr)
        onPluginReplaced();

    LoadedPluginHandle* oldHandle = nullptr;
    {
        const juce::ScopedLock lifeSl (lifecycleLock);

        // Re-check latest prepared rate/block under lifecycleLock so prepare() cannot race with swap (TOCTOU fix).
        if (hasPreparedRate.load (std::memory_order_acquire))
        {
            const double latestSr = currentSampleRate.load (std::memory_order_acquire);
            const int latestBs = currentBlockSize.load (std::memory_order_acquire);
            if (std::abs (latestSr - sr) > 1.0e-3 || latestBs != bs)
            {
                sr = latestSr;
                bs = latestBs;
                safeBlockSize = juce::jmax (bs, kMinScratchSamples);
                newHandle->scratchBuffer.setSize (neededChannels, safeBlockSize, false, true, false);
                newHandle->plugin->setRateAndBufferSizeDetails (sr, bs);
                newHandle->plugin->prepareToPlay (sr, bs);
            }
        }
        else
        {
            currentSampleRate.store (sr, std::memory_order_release);
            currentBlockSize.store (bs, std::memory_order_release);
        }

        const int newLatency = juce::jmax (0, newHandle->plugin->getLatencySamples());
        const double newTail = sanitizeTailLengthSeconds (newHandle->plugin->getTailLengthSeconds());
        newHandle->latencySamples.store (newLatency, std::memory_order_release);
        newHandle->tailLengthSeconds.store (newTail, std::memory_order_release);

        const size_t minSlotBytes = static_cast<size_t> (neededChannels * safeBlockSize) * sizeof (float)
                                  + (initialState != nullptr ? initialState->getSize() : 0)
                                  + sizeof (LoadedPluginHandle);
        estimatedRamBytes.store (juce::jmax (minSlotBytes, rssDelta), std::memory_order_release);

        const uint64_t newToken = newHandle->instanceToken;
        {
            const juce::ScopedLock sl (metaLock);
            oldHandle = handle.exchange (newHandle.release(), std::memory_order_seq_cst);
            instanceToken.store (newToken, std::memory_order_release);
            description = desc;
            missingDescription.reset();
            missingStateChunk.reset();
            missingFlag.store (false, std::memory_order_release);
        }
    }

    if (oldHandle != nullptr)
        retireHandle (oldHandle, deletionPool);

    if (onLatencyChanged != nullptr)
        onLatencyChanged();

    return true;
}

void HostedSlot::unload (DeletionPool* deletionPool)
{
    if (onPluginReplaced != nullptr)
        onPluginReplaced();

    LoadedPluginHandle* oldHandle = nullptr;
    {
        const juce::ScopedLock lifeSl (lifecycleLock);
        {
            const juce::ScopedLock sl (metaLock);
            description.reset();
            missingDescription.reset();
            missingStateChunk.reset();
            missingFlag.store (false, std::memory_order_release);
            oldHandle = handle.exchange (nullptr, std::memory_order_seq_cst);
            instanceToken.store (0u, std::memory_order_release);
        }
        estimatedRamBytes.store (0, std::memory_order_release);
    }

    if (oldHandle != nullptr)
        retireHandle (oldHandle, deletionPool);

    if (onLatencyChanged != nullptr)
        onLatencyChanged();
}

void HostedSlot::setMissingPlugin (const juce::PluginDescription& desc,
                                   const juce::MemoryBlock* savedState,
                                   DeletionPool* deletionPool)
{
    if (onPluginReplaced != nullptr)
        onPluginReplaced();

    LoadedPluginHandle* oldHandle = nullptr;
    {
        const juce::ScopedLock lifeSl (lifecycleLock);
        {
            const juce::ScopedLock sl (metaLock);
            description.reset();
            missingDescription = desc;
            if (savedState != nullptr && savedState->getSize() > 0)
                missingStateChunk = *savedState;
            else
                missingStateChunk.reset();
            missingFlag.store (true, std::memory_order_release);
            oldHandle = handle.exchange (nullptr, std::memory_order_seq_cst);
            instanceToken.store (0u, std::memory_order_release);
        }
        estimatedRamBytes.store (0, std::memory_order_release);
    }

    if (oldHandle != nullptr)
        retireHandle (oldHandle, deletionPool);

    if (onLatencyChanged != nullptr)
        onLatencyChanged();
}

void HostedSlot::swapWith (HostedSlot& other)
{
    if (this == &other)
        return;

    jassert (juce::MessageManager::getInstance()->isThisTheMessageThread());

    if (onPluginReplaced != nullptr)
        onPluginReplaced();
    if (other.onPluginReplaced != nullptr)
        other.onPluginReplaced();

    // Acquire lifecycleLocks in pointer address order to guarantee deadlock freedom.
    auto* first = (this < &other) ? this : &other;
    auto* second = (this < &other) ? &other : this;
    {
        const juce::ScopedLock life1 (first->lifecycleLock);
        const juce::ScopedLock life2 (second->lifecycleLock);

        // Park both handles to nullptr and wait for any in-flight processAudio() to exit before swapping ownership.
        LoadedPluginHandle* hA = handle.exchange (nullptr, std::memory_order_seq_cst);
        LoadedPluginHandle* hB = other.handle.exchange (nullptr, std::memory_order_seq_cst);

        while (activeReaders.load (std::memory_order_seq_cst) > 0
               || other.activeReaders.load (std::memory_order_seq_cst) > 0)
        {
            juce::Thread::sleep (1);
        }

        {
            const juce::ScopedLock meta1 (first->metaLock);
            const juce::ScopedLock meta2 (second->metaLock);
            std::swap (description, other.description);
            std::swap (missingDescription, other.missingDescription);
            std::swap (missingStateChunk, other.missingStateChunk);
            const bool mA = missingFlag.load (std::memory_order_relaxed);
            const bool mB = other.missingFlag.load (std::memory_order_relaxed);
            missingFlag.store (mB, std::memory_order_release);
            other.missingFlag.store (mA, std::memory_order_release);
        }

        const size_t ramA = estimatedRamBytes.load (std::memory_order_relaxed);
        const size_t ramB = other.estimatedRamBytes.load (std::memory_order_relaxed);
        estimatedRamBytes.store (ramB, std::memory_order_release);
        other.estimatedRamBytes.store (ramA, std::memory_order_release);

        const uint64_t tokA = instanceToken.load (std::memory_order_relaxed);
        const uint64_t tokB = other.instanceToken.load (std::memory_order_relaxed);
        instanceToken.store (tokB, std::memory_order_release);
        other.instanceToken.store (tokA, std::memory_order_release);

        auto rebindCallbacks = [] (HostedSlot& slot, LoadedPluginHandle* h)
        {
            if (h == nullptr)
                return;
            if (h->latencyListener != nullptr)
            {
                const juce::ScopedLock cbSl (h->latencyListener->callbackLock);
                h->latencyListener->onLatencyChanged = slot.onLatencyChanged;
            }
           #if HAS_CLAP_JUCE_EXTENSIONS
            if (h->plugin != nullptr)
            {
                megadelay::ClapHostPluginFormat::setRestartCallback (h->plugin.get(), [&slot, flag = slot.aliveFlag]
                {
                    if (flag != nullptr && flag->load (std::memory_order_acquire))
                        slot.prepare (slot.currentSampleRate.load (std::memory_order_acquire),
                                      slot.currentBlockSize.load (std::memory_order_acquire));
                });
            }
           #endif
        };

        rebindCallbacks (*this, hB);
        rebindCallbacks (other, hA);

        handle.store (hB, std::memory_order_seq_cst);
        other.handle.store (hA, std::memory_order_seq_cst);
    }

    if (onLatencyChanged != nullptr)
        onLatencyChanged();
    if (other.onLatencyChanged != nullptr)
        other.onLatencyChanged();
}

void HostedSlot::retireHandle (LoadedPluginHandle* oldHandle, DeletionPool* deletionPool)
{
    if (oldHandle != nullptr)
    {
        if (oldHandle->latencyListener != nullptr)
        {
            oldHandle->latencyListener->detached.store (true, std::memory_order_release);
            const juce::ScopedLock cbSl (oldHandle->latencyListener->callbackLock);
            oldHandle->latencyListener->onLatencyChanged = nullptr;
        }
       #if HAS_CLAP_JUCE_EXTENSIONS
        if (oldHandle->plugin != nullptr)
            megadelay::ClapHostPluginFormat::setRestartCallback (oldHandle->plugin.get(), nullptr);
       #endif
    }

    if (deletionPool != nullptr)
    {
        deletionPool->retire (oldHandle, &activeReaders);
        return;
    }

    // No pool: wait for the audio thread to leave the old plugin before deleting it
    while (activeReaders.load (std::memory_order_seq_cst) > 0)
        juce::Thread::sleep (1);

    if (oldHandle->plugin != nullptr)
    {
        try
        {
            if (oldHandle->latencyListener != nullptr)
                oldHandle->plugin->removeListener (oldHandle->latencyListener.get());
            oldHandle->plugin->releaseResources();
        }
        catch (...) {}
    }
    delete oldHandle;
}

void HostedSlot::prepare (double sampleRate, int blockSize)
{
    const double sr = sanitizeHostSampleRate (sampleRate);
    const int bs = juce::jmax (64, blockSize);
    bool latencyUpdated = false;
    {
        const juce::ScopedLock lifeSl (lifecycleLock);
        currentSampleRate.store (sr, std::memory_order_release);
        currentBlockSize.store (bs, std::memory_order_release);
        hasPreparedRate.store (true, std::memory_order_release);

        // Park handle and drain active audio readers before resizing scratchBuffer or re-preparing plugin.
        if (auto* parked = handle.exchange (nullptr, std::memory_order_seq_cst))
        {
            while (activeReaders.load (std::memory_order_seq_cst) > 0)
                juce::Thread::sleep (1);

            if (parked->plugin != nullptr)
            {
                try
                {
                    const int neededChannels = juce::jmax (1, parked->plugin->getTotalNumInputChannels(), parked->plugin->getTotalNumOutputChannels());
                    const int safeBlockSize = juce::jmax (bs, kMinScratchSamples);
                    parked->scratchBuffer.setSize (neededChannels, safeBlockSize, false, true, false);
                    parked->plugin->setRateAndBufferSizeDetails (sr, bs);
                    parked->plugin->prepareToPlay (sr, bs);
                    parked->latencySamples.store (juce::jmax (0, parked->plugin->getLatencySamples()), std::memory_order_release);
                    parked->tailLengthSeconds.store (sanitizeTailLengthSeconds (parked->plugin->getTailLengthSeconds()),
                                                     std::memory_order_release);
                    const size_t minSlotBytes = static_cast<size_t> (neededChannels * safeBlockSize) * sizeof (float) + sizeof (LoadedPluginHandle);
                    if (estimatedRamBytes.load (std::memory_order_relaxed) < minSlotBytes)
                        estimatedRamBytes.store (minSlotBytes, std::memory_order_release);
                    latencyUpdated = true;
                }
                catch (...) {}
            }
            handle.store (parked, std::memory_order_seq_cst);
        }
    }

    if (latencyUpdated && onLatencyChanged != nullptr)
        onLatencyChanged();
}

void HostedSlot::releaseResources()
{
    const juce::ScopedLock lifeSl (lifecycleLock);
    if (auto* parked = handle.exchange (nullptr, std::memory_order_seq_cst))
    {
        while (activeReaders.load (std::memory_order_seq_cst) > 0)
            juce::Thread::sleep (1);

        if (parked->plugin != nullptr)
        {
            try { parked->plugin->releaseResources(); } catch (...) {}
        }

        handle.store (parked, std::memory_order_seq_cst);
    }
}

int HostedSlot::getLatencySamples() const noexcept
{
    if (handle.load (std::memory_order_acquire) == nullptr)
        return 0;

    const ScopedReader guard (activeReaders);
    if (auto* current = handle.load (std::memory_order_seq_cst))
        return current->latencySamples.load (std::memory_order_acquire);
    return 0;
}

double HostedSlot::getTailLengthSeconds() const noexcept
{
    if (handle.load (std::memory_order_acquire) == nullptr)
        return 0.0;

    const ScopedReader guard (activeReaders);
    if (auto* current = handle.load (std::memory_order_seq_cst))
        return current->tailLengthSeconds.load (std::memory_order_acquire);
    return 0.0;
}

void HostedSlot::processAudio (juce::AudioBuffer<float>& stereoBuffer,
                               juce::MidiBuffer& scratchMidi,
                               juce::AudioPlayHead* playHead)
{
    const ScopedReader guard (activeReaders);

    if (auto* current = handle.load (std::memory_order_seq_cst))
    {
        if (auto* inst = current->plugin.get())
        {
            const int n = stereoBuffer.getNumSamples();
            const int mainInCh  = inst->getMainBusNumInputChannels();
            const int mainOutCh = inst->getMainBusNumOutputChannels();
            const int totalInCh  = inst->getTotalNumInputChannels();
            const int totalOutCh = inst->getTotalNumOutputChannels();
            const int usedCh = juce::jmax (1, totalInCh, totalOutCh);

            if (n > 0 && usedCh <= 32 && usedCh <= current->scratchBuffer.getNumChannels() && n <= current->scratchBuffer.getNumSamples())
            {
                const int filledCh = (mainInCh >= 2) ? 2 : (mainInCh == 1 ? 1 : 0);
                for (int ch = filledCh; ch < usedCh; ++ch)
                    current->scratchBuffer.clear (ch, 0, n);

                if (mainInCh == 1)
                {
                    const float* srcL = stereoBuffer.getReadPointer (0);
                    const float* srcR = stereoBuffer.getReadPointer (1);
                    float* dst0 = current->scratchBuffer.getWritePointer (0);
                    for (int s = 0; s < n; ++s)
                        dst0[s] = 0.5f * (srcL[s] + srcR[s]);
                }
                else if (mainInCh >= 2)
                {
                    current->scratchBuffer.copyFrom (0, 0, stereoBuffer, 0, 0, n);
                    current->scratchBuffer.copyFrom (1, 0, stereoBuffer, 1, 0, n);
                }

                scratchMidi.clear();
                inst->setPlayHead (playHead);

                juce::AudioBuffer<float> pluginView (current->scratchBuffer.getArrayOfWritePointers(), usedCh, n);
                bool processOk = true;
                try
                {
                    // Restore FTZ/DAZ on return in case a hosted third-party plugin alters MXCSR/FPCR.
                    juce::ScopedNoDenormals hostDenormalGuard;
                    inst->processBlock (pluginView, scratchMidi);
                }
                catch (...)
                {
                    processOk = false;
                }

                if (! processOk)
                {
                    stereoBuffer.clear();
                }
                else if (mainOutCh >= 2)
                {
                    stereoBuffer.copyFrom (0, 0, current->scratchBuffer, 0, 0, n);
                    stereoBuffer.copyFrom (1, 0, current->scratchBuffer, 1, 0, n);
                }
                else if (mainOutCh == 1)
                {
                    stereoBuffer.copyFrom (0, 0, current->scratchBuffer, 0, 0, n);
                    stereoBuffer.copyFrom (1, 0, current->scratchBuffer, 0, 0, n);
                }
                // If mainOutCh == 0 (e.g. analyzer/meter plugin), pass stereo audio through untouched.
            }
        }
    }
}

juce::AudioProcessorEditor* HostedSlot::createEditor()
{
    // lifecycleLock already prevents handle retirement; never take activeReaders on the message thread
    // because hosted plugin editor creation can pump the OS runloop and re-enter prepare()/unload().
    const juce::ScopedLock lifeSl (lifecycleLock);
    if (auto* current = handle.load (std::memory_order_seq_cst))
    {
        if (current->plugin != nullptr && current->plugin->hasEditor())
        {
            if (current->plugin->getActiveEditor() == nullptr)
            {
                try { return current->plugin->createEditorAndMakeActive(); }
                catch (...) { return nullptr; }
            }
        }
    }
    return nullptr;
}

juce::String HostedSlot::getPluginName() const
{
    const juce::ScopedLock sl (metaLock);
    return description.has_value() ? description->name : juce::String();
}

juce::String HostedSlot::getMissingPluginName() const
{
    const juce::ScopedLock sl (metaLock);
    return missingDescription.has_value() ? missingDescription->name : juce::String();
}

std::optional<juce::PluginDescription> HostedSlot::getDescription() const
{
    const juce::ScopedLock sl (metaLock);
    return description;
}

bool HostedSlot::getState (juce::PluginDescription& outDesc, juce::MemoryBlock& outChunk) const
{
    const juce::ScopedLock lifeSl (lifecycleLock);
    outChunk.reset();
    bool ok = false;
    if (auto* current = handle.load (std::memory_order_seq_cst))
    {
        if (current->plugin != nullptr)
        {
            outDesc = current->description;
            try
            {
                current->plugin->getStateInformation (outChunk);
                ok = true;
            }
            catch (...)
            {
                outChunk.reset();
                ok = true; // Preserve descriptor even if plugin state serialization throws
            }
        }
    }

    if (! ok)
    {
        const juce::ScopedLock sl (metaLock);
        if (missingDescription.has_value())
        {
            outDesc = *missingDescription;
            outChunk = missingStateChunk;
            ok = true;
        }
    }

    return ok;
}

std::vector<HostedSlot::HostedParamInfo> HostedSlot::getAutomatableParameters() const
{
    const juce::ScopedLock lifeSl (lifecycleLock);
    std::vector<HostedParamInfo> result;

    if (auto* current = handle.load (std::memory_order_seq_cst))
    {
        if (auto* inst = current->plugin.get())
        {
            try
            {
                const auto& params = inst->getParameters();
                result.reserve (static_cast<size_t> (params.size()));
                for (int idx = 0; idx < params.size(); ++idx)
                {
                    auto* p = params[idx];
                    if (p != nullptr && p->isAutomatable() && ! p->isMetaParameter())
                    {
                        auto label = p->getName (64).trim();
                        if (label.isEmpty())
                            label = "Param " + juce::String (idx + 1);
                        result.push_back ({ idx, label });
                    }
                }
            }
            catch (...) {}
        }
    }

    return result;
}

juce::String HostedSlot::getMacroTargetLabel (int targetParamIndex) const
{
    if (! hasInstance())
        return "No Plugin";

    const auto list = getAutomatableParameters();
    if (list.empty())
        return "None";

    if (targetParamIndex < 0)
        return "Auto (" + list.front().name + ")";

    for (const auto& info : list)
        if (info.index == targetParamIndex)
            return info.name;

    return "Auto (" + list.front().name + ")";
}

void HostedSlot::applyMacroToParameter (int targetParamIndex, float macroNormalized, float minRange, float maxRange)
{
    const float clampedMacro = juce::jlimit (0.0f, 1.0f, macroNormalized);
    const float lo = juce::jlimit (0.0f, 1.0f, minRange);
    const float hi = juce::jlimit (0.0f, 1.0f, maxRange);
    const float outVal = juce::jlimit (0.0f, 1.0f, lo + clampedMacro * (hi - lo));

    const juce::ScopedLock lifeSl (lifecycleLock);

    if (auto* current = handle.load (std::memory_order_seq_cst))
    {
        if (auto* inst = current->plugin.get())
        {
            try
            {
                const auto& params = inst->getParameters();
                juce::AudioProcessorParameter* chosen = nullptr;

                if (targetParamIndex >= 0 && targetParamIndex < params.size())
                {
                    auto* cand = params[targetParamIndex];
                    if (cand != nullptr && cand->isAutomatable() && ! cand->isMetaParameter())
                        chosen = cand;
                }

                if (chosen == nullptr)
                {
                    for (auto* p : params)
                    {
                        if (p != nullptr && p->isAutomatable() && ! p->isMetaParameter())
                        {
                            chosen = p;
                            break;
                        }
                    }
                }

                if (chosen != nullptr)
                    chosen->setValueNotifyingHost (outVal);
            }
            catch (...) {}
        }
    }
}

bool HostedSlot::applyModulationToParameter (int targetParamIndex, float modOffsetNormalized)
{
   #if HAS_CLAP_JUCE_EXTENSIONS
    bool applied = false;
    const juce::ScopedLock lifeSl (lifecycleLock);

    if (auto* current = handle.load (std::memory_order_seq_cst))
    {
        if (auto* inst = current->plugin.get())
        {
            try
            {
                const auto& params = inst->getParameters();
                juce::AudioProcessorParameter* chosen = nullptr;
                if (targetParamIndex >= 0 && targetParamIndex < params.size())
                {
                    auto* cand = params[targetParamIndex];
                    if (megadelay::ClapHostPluginFormat::isClapParamModulatable (cand))
                        chosen = cand;
                }
                if (chosen == nullptr)
                {
                    for (auto* p : params)
                    {
                        if (megadelay::ClapHostPluginFormat::isClapParamModulatable (p))
                        {
                            chosen = p;
                            break;
                        }
                    }
                }
                if (chosen != nullptr)
                    applied = megadelay::ClapHostPluginFormat::tryApplyClapParamModulation (chosen, modOffsetNormalized);
            }
            catch (...) { applied = false; }
        }
    }

    return applied;
   #else
    (void) targetParamIndex;
    (void) modOffsetNormalized;
    return false;
   #endif
}
