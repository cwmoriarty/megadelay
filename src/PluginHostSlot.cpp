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

    // If prepare() ran concurrently with a newer rate/block size while the plugin was initializing, re-prepare before swap.
    if (hasPreparedRate.load (std::memory_order_acquire))
    {
        const double latestSr = currentSampleRate.load (std::memory_order_acquire);
        const int latestBs = currentBlockSize.load (std::memory_order_acquire);
        if (std::abs (latestSr - sr) > 1.0e-3 || latestBs != bs)
        {
            sr = latestSr;
            bs = latestBs;
            newInst->setRateAndBufferSizeDetails (sr, bs);
            newInst->prepareToPlay (sr, bs);
        }
    }
    else
    {
        currentSampleRate.store (sr, std::memory_order_release);
        currentBlockSize.store (bs, std::memory_order_release);
    }

    const int neededChannels = juce::jmax (2, newInst->getTotalNumInputChannels(), newInst->getTotalNumOutputChannels());
    const int safeBlockSize = juce::jmax (bs, 4096);

    auto newHandle = std::make_unique<LoadedPluginHandle>();
    newHandle->scratchBuffer.setSize (neededChannels, safeBlockSize, false, true, false);
    newHandle->description = desc;
    newHandle->plugin = std::move (newInst);

    const size_t memAfter = queryProcessMemoryBytes();
    const size_t rssDelta = (memAfter > memBefore) ? (memAfter - memBefore) : 0;
    const size_t minSlotBytes = static_cast<size_t> (neededChannels * safeBlockSize) * sizeof (float)
                              + (initialState != nullptr ? initialState->getSize() : 0)
                              + sizeof (LoadedPluginHandle);
    estimatedRamBytes.store (juce::jmax (minSlotBytes, rssDelta), std::memory_order_release);

    const int newLatency = juce::jmax (0, newHandle->plugin->getLatencySamples());

    if (onPluginReplaced != nullptr && handle.load (std::memory_order_acquire) != nullptr)
        onPluginReplaced();

    LoadedPluginHandle* oldHandle = nullptr;
    {
        const juce::ScopedLock sl (metaLock);
        oldHandle = handle.exchange (newHandle.release(), std::memory_order_seq_cst);
        description = desc;
    }
    latencySamples.store (newLatency, std::memory_order_release);

    if (oldHandle != nullptr)
        retireHandle (oldHandle, deletionPool);

    return true;
}

void HostedSlot::unload (DeletionPool* deletionPool)
{
    if (onPluginReplaced != nullptr && handle.load (std::memory_order_acquire) != nullptr)
        onPluginReplaced();

    {
        const juce::ScopedLock sl (metaLock);
        description.reset();
    }

    if (auto* oldHandle = handle.exchange (nullptr, std::memory_order_seq_cst))
        retireHandle (oldHandle, deletionPool);

    latencySamples.store (0, std::memory_order_release);
    estimatedRamBytes.store (0, std::memory_order_release);
}

void HostedSlot::retireHandle (LoadedPluginHandle* oldHandle, DeletionPool* deletionPool)
{
    if (deletionPool != nullptr)
    {
        deletionPool->retire (oldHandle, &activeReaders);
        return;
    }

    // No pool: wait (briefly) for the audio thread to leave the old plugin before deleting it
    for (int i = 0; i < 200 && activeReaders.load (std::memory_order_seq_cst) > 0; ++i)
        juce::Thread::sleep (1);

    if (oldHandle->plugin != nullptr)
        oldHandle->plugin->releaseResources();
    delete oldHandle;
}

void HostedSlot::prepare (double sampleRate, int blockSize)
{
    const double sr = sampleRate > 0.0 ? sampleRate : 44100.0;
    const int bs = juce::jmax (64, blockSize);
    currentSampleRate.store (sr, std::memory_order_release);
    currentBlockSize.store (bs, std::memory_order_release);
    hasPreparedRate.store (true, std::memory_order_release);

    activeReaders.fetch_add (1, std::memory_order_seq_cst);
    if (auto* current = handle.load (std::memory_order_seq_cst))
    {
        if (current->plugin != nullptr)
        {
            const int neededChannels = juce::jmax (2, current->plugin->getTotalNumInputChannels(), current->plugin->getTotalNumOutputChannels());
            const int safeBlockSize = juce::jmax (bs, 4096);
            current->scratchBuffer.setSize (neededChannels, safeBlockSize, false, true, false);
            current->plugin->setRateAndBufferSizeDetails (sr, bs);
            current->plugin->prepareToPlay (sr, bs);
            latencySamples.store (juce::jmax (0, current->plugin->getLatencySamples()), std::memory_order_release);
            const size_t minSlotBytes = static_cast<size_t> (neededChannels * safeBlockSize) * sizeof (float) + sizeof (LoadedPluginHandle);
            if (estimatedRamBytes.load (std::memory_order_relaxed) < minSlotBytes)
                estimatedRamBytes.store (minSlotBytes, std::memory_order_release);
        }
    }
    activeReaders.fetch_sub (1, std::memory_order_release);
}

void HostedSlot::releaseResources()
{
    activeReaders.fetch_add (1, std::memory_order_seq_cst);
    if (auto* current = handle.load (std::memory_order_seq_cst))
        if (current->plugin != nullptr)
            current->plugin->releaseResources();
    activeReaders.fetch_sub (1, std::memory_order_release);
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
            const int pluginCh = juce::jmax (inst->getTotalNumInputChannels(), inst->getTotalNumOutputChannels());
            const int usedCh = juce::jmax (2, pluginCh);

            if (n > 0 && usedCh <= current->scratchBuffer.getNumChannels() && n <= current->scratchBuffer.getNumSamples())
            {
                current->scratchBuffer.clear (0, n);
                current->scratchBuffer.copyFrom (0, 0, stereoBuffer, 0, 0, n);
                if (usedCh >= 2)
                    current->scratchBuffer.copyFrom (1, 0, stereoBuffer, 1, 0, n);

                scratchMidi.clear();
                inst->setPlayHead (playHead);

                juce::AudioBuffer<float> pluginView (current->scratchBuffer.getArrayOfWritePointers(), usedCh, n);
                inst->processBlock (pluginView, scratchMidi);

                if (handle.load (std::memory_order_acquire) == current)
                    latencySamples.store (juce::jmax (0, inst->getLatencySamples()), std::memory_order_release);

                const int outCh = inst->getTotalNumOutputChannels();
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
