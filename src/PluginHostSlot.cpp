#include "PluginHostSlot.h"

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

DeletionPool::~DeletionPool()
{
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
                for (int i = 0; i < 1000 && entry.activeReaders->load (std::memory_order_seq_cst) > 0; ++i)
                    juce::Thread::sleep (1);
                jassert (entry.activeReaders->load (std::memory_order_seq_cst) == 0);
            }
            if (entry.ptr->plugin != nullptr)
                entry.ptr->plugin->releaseResources();
            delete entry.ptr;
        }
    }
}

void DeletionPool::timerCallback()
{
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
                entry.ptr->plugin->releaseResources();
            delete entry.ptr;
        }
    }
}

HostedSlot::~HostedSlot()
{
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
                              : (sampleRate > 0.0 ? sampleRate : 44100.0);
    const int initBs = hasPreparedRate.load (std::memory_order_acquire)
                           ? currentBlockSize.load (std::memory_order_acquire)
                           : juce::jmax (64, blockSize);

    juce::String err;
    auto newInst = fm.createPluginInstance (desc, initSr, initBs, err);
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
                    : (sampleRate > 0.0 ? sampleRate : 44100.0);
    int bs = hasPreparedRate.load (std::memory_order_acquire)
                 ? currentBlockSize.load (std::memory_order_acquire)
                 : juce::jmax (64, blockSize);
    const size_t memBefore = queryProcessMemoryBytes();

    newInst->enableAllBuses();

    juce::AudioProcessor::BusesLayout stereoLayout;
    stereoLayout.inputBuses.add (juce::AudioChannelSet::stereo());
    stereoLayout.outputBuses.add (juce::AudioChannelSet::stereo());
    if (! newInst->setBusesLayout (stereoLayout))
    {
        newInst->setChannelLayoutOfBus (true, 0, juce::AudioChannelSet::stereo());
        newInst->setChannelLayoutOfBus (false, 0, juce::AudioChannelSet::stereo());
    }

    // The tap path is stereo. Refuse plugins whose main buses ended up wider than that.
    if (newInst->getMainBusNumInputChannels() > 2 || newInst->getMainBusNumOutputChannels() > 2)
        return false;

    newInst->setRateAndBufferSizeDetails (sr, bs);

    if (initialState != nullptr && initialState->getSize() > 0)
        newInst->setStateInformation (initialState->getData(), static_cast<int> (initialState->getSize()));

    newInst->prepareToPlay (sr, bs);

    const int neededChannels = juce::jmax (1, newInst->getTotalNumInputChannels(), newInst->getTotalNumOutputChannels());
    int safeBlockSize = juce::jmax (bs, kMinScratchSamples);

    auto newHandle = std::make_unique<LoadedPluginHandle>();
    newHandle->scratchBuffer.setSize (neededChannels, safeBlockSize, false, true, false);
    newHandle->description = desc;
    newHandle->plugin = std::move (newInst);

    const size_t memAfter = queryProcessMemoryBytes();
    const size_t rssDelta = (memAfter > memBefore) ? (memAfter - memBefore) : 0;

    if (onPluginReplaced != nullptr && handle.load (std::memory_order_acquire) != nullptr)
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
        const double rawTail = newHandle->plugin->getTailLengthSeconds();
        const double newTail = (std::isfinite (rawTail) && rawTail > 0.0) ? juce::jmin (60.0, rawTail) : 0.0;
        newHandle->latencySamples.store (newLatency, std::memory_order_release);
        newHandle->tailLengthSeconds.store (newTail, std::memory_order_release);

        const size_t minSlotBytes = static_cast<size_t> (neededChannels * safeBlockSize) * sizeof (float)
                                  + (initialState != nullptr ? initialState->getSize() : 0)
                                  + sizeof (LoadedPluginHandle);
        estimatedRamBytes.store (juce::jmax (minSlotBytes, rssDelta), std::memory_order_release);

        {
            const juce::ScopedLock sl (metaLock);
            oldHandle = handle.exchange (newHandle.release(), std::memory_order_seq_cst);
            description = desc;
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
    if (onPluginReplaced != nullptr && handle.load (std::memory_order_acquire) != nullptr)
        onPluginReplaced();

    LoadedPluginHandle* oldHandle = nullptr;
    {
        const juce::ScopedLock lifeSl (lifecycleLock);
        {
            const juce::ScopedLock sl (metaLock);
            description.reset();
            oldHandle = handle.exchange (nullptr, std::memory_order_seq_cst);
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

    if (onPluginReplaced != nullptr && handle.load (std::memory_order_acquire) != nullptr)
        onPluginReplaced();
    if (other.onPluginReplaced != nullptr && other.handle.load (std::memory_order_acquire) != nullptr)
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

        for (int i = 0; i < 1000
                        && (activeReaders.load (std::memory_order_seq_cst) > 0
                            || other.activeReaders.load (std::memory_order_seq_cst) > 0);
             ++i)
        {
            juce::Thread::sleep (1);
        }

        {
            const juce::ScopedLock meta1 (first->metaLock);
            const juce::ScopedLock meta2 (second->metaLock);
            std::swap (description, other.description);
        }

        const size_t ramA = estimatedRamBytes.load (std::memory_order_relaxed);
        const size_t ramB = other.estimatedRamBytes.load (std::memory_order_relaxed);
        estimatedRamBytes.store (ramB, std::memory_order_release);
        other.estimatedRamBytes.store (ramA, std::memory_order_release);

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
    if (deletionPool != nullptr)
    {
        deletionPool->retire (oldHandle, &activeReaders);
        return;
    }

    // No pool: wait for the audio thread to leave the old plugin before deleting it
    for (int i = 0; i < 1000 && activeReaders.load (std::memory_order_seq_cst) > 0; ++i)
        juce::Thread::sleep (1);
    jassert (activeReaders.load (std::memory_order_seq_cst) == 0);

    if (oldHandle->plugin != nullptr)
        oldHandle->plugin->releaseResources();
    delete oldHandle;
}

void HostedSlot::prepare (double sampleRate, int blockSize)
{
    const double sr = sampleRate > 0.0 ? sampleRate : 44100.0;
    const int bs = juce::jmax (64, blockSize);
    bool latencyUpdated = false;
    {
        const juce::ScopedLock lifeSl (lifecycleLock);
        currentSampleRate.store (sr, std::memory_order_release);
        currentBlockSize.store (bs, std::memory_order_release);
        hasPreparedRate.store (true, std::memory_order_release);

        activeReaders.fetch_add (1, std::memory_order_seq_cst);
        if (auto* current = handle.load (std::memory_order_seq_cst))
        {
            if (current->plugin != nullptr)
            {
                const int neededChannels = juce::jmax (1, current->plugin->getTotalNumInputChannels(), current->plugin->getTotalNumOutputChannels());
                const int safeBlockSize = juce::jmax (bs, kMinScratchSamples);
                current->scratchBuffer.setSize (neededChannels, safeBlockSize, false, true, false);
                current->plugin->setRateAndBufferSizeDetails (sr, bs);
                current->plugin->prepareToPlay (sr, bs);
                current->latencySamples.store (juce::jmax (0, current->plugin->getLatencySamples()), std::memory_order_release);
                const double rawTail = current->plugin->getTailLengthSeconds();
                current->tailLengthSeconds.store ((std::isfinite (rawTail) && rawTail > 0.0) ? juce::jmin (60.0, rawTail) : 0.0,
                                                  std::memory_order_release);
                const size_t minSlotBytes = static_cast<size_t> (neededChannels * safeBlockSize) * sizeof (float) + sizeof (LoadedPluginHandle);
                if (estimatedRamBytes.load (std::memory_order_relaxed) < minSlotBytes)
                    estimatedRamBytes.store (minSlotBytes, std::memory_order_release);
                latencyUpdated = true;
            }
        }
        activeReaders.fetch_sub (1, std::memory_order_release);
    }

    if (latencyUpdated && onLatencyChanged != nullptr)
        onLatencyChanged();
}

void HostedSlot::releaseResources()
{
    const juce::ScopedLock lifeSl (lifecycleLock);
    activeReaders.fetch_add (1, std::memory_order_seq_cst);
    if (auto* current = handle.load (std::memory_order_seq_cst))
        if (current->plugin != nullptr)
            current->plugin->releaseResources();
    activeReaders.fetch_sub (1, std::memory_order_release);
}

int HostedSlot::getLatencySamples() const noexcept
{
    if (handle.load (std::memory_order_acquire) == nullptr)
        return 0;

    int lat = 0;
    activeReaders.fetch_add (1, std::memory_order_seq_cst);
    if (auto* current = handle.load (std::memory_order_seq_cst))
        lat = current->latencySamples.load (std::memory_order_acquire);
    activeReaders.fetch_sub (1, std::memory_order_release);
    return lat;
}

double HostedSlot::getTailLengthSeconds() const noexcept
{
    if (handle.load (std::memory_order_acquire) == nullptr)
        return 0.0;

    double tail = 0.0;
    activeReaders.fetch_add (1, std::memory_order_seq_cst);
    if (auto* current = handle.load (std::memory_order_seq_cst))
        tail = current->tailLengthSeconds.load (std::memory_order_acquire);
    activeReaders.fetch_sub (1, std::memory_order_release);
    return tail;
}

void HostedSlot::processAudio (juce::AudioBuffer<float>& stereoBuffer,
                               juce::MidiBuffer& scratchMidi,
                               juce::AudioPlayHead* playHead)
{
    activeReaders.fetch_add (1, std::memory_order_seq_cst);

    if (auto* current = handle.load (std::memory_order_seq_cst))
    {
        if (auto* inst = current->plugin.get())
        {
            const int n = stereoBuffer.getNumSamples();
            const int inCh = inst->getTotalNumInputChannels();
            const int outCh = inst->getTotalNumOutputChannels();
            const int pluginCh = juce::jmax (inCh, outCh);
            const int usedCh = juce::jmax (1, pluginCh);

            if (n > 0 && usedCh <= current->scratchBuffer.getNumChannels() && n <= current->scratchBuffer.getNumSamples())
            {
                const int filledCh = (inCh >= 2) ? 2 : (inCh == 1 ? 1 : 0);
                for (int ch = filledCh; ch < usedCh; ++ch)
                    current->scratchBuffer.clear (ch, 0, n);

                if (inCh == 1)
                {
                    const float* srcL = stereoBuffer.getReadPointer (0);
                    const float* srcR = stereoBuffer.getReadPointer (1);
                    float* dst0 = current->scratchBuffer.getWritePointer (0);
                    for (int s = 0; s < n; ++s)
                        dst0[s] = 0.5f * (srcL[s] + srcR[s]);
                }
                else if (inCh >= 2)
                {
                    current->scratchBuffer.copyFrom (0, 0, stereoBuffer, 0, 0, n);
                    current->scratchBuffer.copyFrom (1, 0, stereoBuffer, 1, 0, n);
                }

                scratchMidi.clear();
                inst->setPlayHead (playHead);

                juce::AudioBuffer<float> pluginView (current->scratchBuffer.getArrayOfWritePointers(), usedCh, n);
                inst->processBlock (pluginView, scratchMidi);

                // Latency lives inside the handle so a concurrent slot swap can never overwrite the new plugin's latency.
                current->latencySamples.store (juce::jmax (0, inst->getLatencySamples()), std::memory_order_release);

                if (outCh >= 2)
                {
                    stereoBuffer.copyFrom (0, 0, current->scratchBuffer, 0, 0, n);
                    stereoBuffer.copyFrom (1, 0, current->scratchBuffer, 1, 0, n);
                }
                else if (outCh == 1)
                {
                    stereoBuffer.copyFrom (0, 0, current->scratchBuffer, 0, 0, n);
                    stereoBuffer.copyFrom (1, 0, current->scratchBuffer, 0, 0, n);
                }
                else
                {
                    stereoBuffer.clear();
                }
            }
        }
    }

    activeReaders.fetch_sub (1, std::memory_order_release);
}

juce::AudioProcessorEditor* HostedSlot::createEditor()
{
    const juce::ScopedLock lifeSl (lifecycleLock);
    juce::AudioProcessorEditor* created = nullptr;
    activeReaders.fetch_add (1, std::memory_order_seq_cst);
    if (auto* current = handle.load (std::memory_order_seq_cst))
    {
        if (current->plugin != nullptr && current->plugin->hasEditor())
        {
            if (current->plugin->getActiveEditor() == nullptr)
                created = current->plugin->createEditorAndMakeActive();
        }
    }
    activeReaders.fetch_sub (1, std::memory_order_release);

    return created;
}

juce::String HostedSlot::getPluginName() const
{
    const juce::ScopedLock sl (metaLock);
    return description.has_value() ? description->name : juce::String();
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
    activeReaders.fetch_add (1, std::memory_order_seq_cst);
    if (auto* current = handle.load (std::memory_order_seq_cst))
    {
        if (current->plugin != nullptr)
        {
            outDesc = current->description;
            current->plugin->getStateInformation (outChunk);
            ok = true;
        }
    }
    activeReaders.fetch_sub (1, std::memory_order_release);

    return ok;
}

std::vector<HostedSlot::HostedParamInfo> HostedSlot::getAutomatableParameters() const
{
    const juce::ScopedLock lifeSl (lifecycleLock);
    std::vector<HostedParamInfo> result;
    activeReaders.fetch_add (1, std::memory_order_seq_cst);

    if (auto* current = handle.load (std::memory_order_seq_cst))
    {
        if (auto* inst = current->plugin.get())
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
    }

    activeReaders.fetch_sub (1, std::memory_order_release);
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
    activeReaders.fetch_add (1, std::memory_order_seq_cst);

    if (auto* current = handle.load (std::memory_order_seq_cst))
    {
        if (auto* inst = current->plugin.get())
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
    }

    activeReaders.fetch_sub (1, std::memory_order_release);
}

void HostedSlot::applyMacroToPrimaryParameter (float normalizedValue)
{
    applyMacroToParameter (-1, normalizedValue, 0.0f, 1.0f);
}
