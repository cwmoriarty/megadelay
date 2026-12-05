#include "PluginHostSlot.h"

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
                                  || (it->activeReaders->load (std::memory_order_acquire) == 0);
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

    const double sr = sampleRate > 0.0 ? sampleRate : 44100.0;
    const int bs = juce::jmax (64, blockSize);

    juce::String err;
    auto newInst = fm.createPluginInstance (desc, sr, bs, err);
    if (newInst == nullptr)
    {
        if (errorOut != nullptr)
            *errorOut = err;
        return false;
    }

    newInst->enableAllBuses();

    juce::AudioProcessor::BusesLayout stereoLayout;
    stereoLayout.inputBuses.add (juce::AudioChannelSet::stereo());
    stereoLayout.outputBuses.add (juce::AudioChannelSet::stereo());
    if (! newInst->setBusesLayout (stereoLayout))
    {
        newInst->setChannelLayoutOfBus (true, 0, juce::AudioChannelSet::stereo());
        newInst->setChannelLayoutOfBus (false, 0, juce::AudioChannelSet::stereo());
    }

    newInst->setRateAndBufferSizeDetails (sr, bs);

    if (initialState != nullptr && initialState->getSize() > 0)
        newInst->setStateInformation (initialState->getData(), static_cast<int> (initialState->getSize()));

    newInst->prepareToPlay (sr, bs);

    const int neededChannels = juce::jmax (2, newInst->getTotalNumInputChannels(), newInst->getTotalNumOutputChannels());
    const int safeBlockSize = juce::jmax (bs, 4096);

    auto newHandle = std::make_unique<LoadedPluginHandle>();
    newHandle->scratchBuffer.setSize (neededChannels, safeBlockSize, false, true, false);
    newHandle->plugin = std::move (newInst);

    latencySamples.store (juce::jmax (0, newHandle->plugin->getLatencySamples()), std::memory_order_release);
    currentSampleRate = sr;
    currentBlockSize = bs;

    {
        const juce::ScopedLock sl (metaLock);
        description = desc;
    }

    auto* oldHandle = handle.exchange (newHandle.release(), std::memory_order_acq_rel);
    if (oldHandle != nullptr)
    {
        if (deletionPool != nullptr)
            deletionPool->retire (oldHandle, &activeReaders);
        else
        {
            if (oldHandle->plugin != nullptr)
                oldHandle->plugin->releaseResources();
            delete oldHandle;
        }
    }

    return true;
}

void HostedSlot::unload (DeletionPool* deletionPool)
{
    latencySamples.store (0, std::memory_order_release);
    {
        const juce::ScopedLock sl (metaLock);
        description.reset();
    }

    if (auto* oldHandle = handle.exchange (nullptr, std::memory_order_acq_rel))
    {
        if (deletionPool != nullptr)
            deletionPool->retire (oldHandle, &activeReaders);
        else
        {
            if (oldHandle->plugin != nullptr)
                oldHandle->plugin->releaseResources();
            delete oldHandle;
        }
    }
}

void HostedSlot::prepare (double sampleRate, int blockSize)
{
    currentSampleRate = sampleRate > 0.0 ? sampleRate : 44100.0;
    currentBlockSize = juce::jmax (64, blockSize);

    if (auto* current = handle.load (std::memory_order_acquire))
    {
        if (current->plugin != nullptr)
        {
            const int neededChannels = juce::jmax (2, current->plugin->getTotalNumInputChannels(), current->plugin->getTotalNumOutputChannels());
            const int safeBlockSize = juce::jmax (currentBlockSize, 4096);
            current->scratchBuffer.setSize (neededChannels, safeBlockSize, false, true, false);
            current->plugin->setRateAndBufferSizeDetails (currentSampleRate, currentBlockSize);
            current->plugin->prepareToPlay (currentSampleRate, currentBlockSize);
            latencySamples.store (juce::jmax (0, current->plugin->getLatencySamples()), std::memory_order_release);
        }
    }
}

void HostedSlot::releaseResources()
{
    if (auto* current = handle.load (std::memory_order_acquire))
        if (current->plugin != nullptr)
            current->plugin->releaseResources();
}

void HostedSlot::processAudio (juce::AudioBuffer<float>& stereoBuffer,
                               juce::MidiBuffer& scratchMidi,
                               juce::AudioPlayHead* playHead)
{
    activeReaders.fetch_add (1, std::memory_order_acquire);

    if (auto* current = handle.load (std::memory_order_acquire))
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
    if (auto* current = handle.load (std::memory_order_acquire))
    {
        if (current->plugin != nullptr && current->plugin->hasEditor())
        {
            if (current->plugin->getActiveEditor() != nullptr)
                return nullptr;
            return current->plugin->createEditorAndMakeActive();
        }
    }

    return nullptr;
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
    {
        const juce::ScopedLock sl (metaLock);
        if (! description.has_value())
            return false;
        outDesc = *description;
    }

    outChunk.reset();
    if (auto* current = handle.load (std::memory_order_acquire))
        if (current->plugin != nullptr)
            current->plugin->getStateInformation (outChunk);

    return true;
}
