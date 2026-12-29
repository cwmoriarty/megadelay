#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <memory>
#include <vector>

// Lock-free off-thread lazy AudioBuffer allocator (zero audio-thread allocations or locks).
// - Audio thread calls getAudioThread(): acquires the published pointer if sized to spec,
//   or raises allocRequested and returns nullptr so the caller bypasses cleanly.
// - Off-thread (prepareToPlay / message thread / AutomationPoller / rig & preset loads)
//   calls ensureAllocatedOffThread() to allocate, clear, and atomically publish storage.
// - Old allocations stay alive in `retired` until reclaimRetiredOffThread() (called only
//   when audio is stopped in prepareToPlay / releaseResources / destructor).
class LazyAudioBuffer
{
public:
    struct Storage
    {
        juce::AudioBuffer<float> audio;
        int channels = 0;
        int samples = 0;
        double sampleRate = 48000.0;
    };

    LazyAudioBuffer() = default;
    ~LazyAudioBuffer() = default;
    LazyAudioBuffer (const LazyAudioBuffer&) = delete;
    LazyAudioBuffer& operator= (const LazyAudioBuffer&) = delete;

    void setSpec (int numChannels, int numSamples, double sampleRate) noexcept
    {
        const juce::ScopedLock sl (allocLock);
        specChannels.store (numChannels, std::memory_order_relaxed);
        specSamples.store (numSamples, std::memory_order_relaxed);
        specSampleRate.store (sampleRate, std::memory_order_relaxed);

        if (auto* cur = activePtr.load (std::memory_order_acquire))
        {
            if (cur->channels != numChannels || cur->samples != numSamples)
                allocRequested.store (true, std::memory_order_release);
        }
    }

    int getSpecChannels() const noexcept { return specChannels.load (std::memory_order_relaxed); }
    int getSpecSamples() const noexcept { return specSamples.load (std::memory_order_relaxed); }

    // Audio-thread safe: zero locks, zero heap allocations.
    juce::AudioBuffer<float>* getAudioThread() noexcept
    {
        auto* cur = activePtr.load (std::memory_order_acquire);
        const int ch = specChannels.load (std::memory_order_relaxed);
        const int sz = specSamples.load (std::memory_order_relaxed);
        if (cur != nullptr && cur->channels == ch && cur->samples == sz)
            return &cur->audio;

        allocRequested.store (true, std::memory_order_release);
        return nullptr;
    }

    // Audio-thread safe peek: does not trigger allocation request if unallocated.
    juce::AudioBuffer<float>* peekAudioThread() noexcept
    {
        auto* cur = activePtr.load (std::memory_order_acquire);
        const int ch = specChannels.load (std::memory_order_relaxed);
        const int sz = specSamples.load (std::memory_order_relaxed);
        if (cur != nullptr && cur->channels == ch && cur->samples == sz)
            return &cur->audio;
        return nullptr;
    }

    bool isAllocated() const noexcept { return activePtr.load (std::memory_order_acquire) != nullptr; }
    bool isAllocRequested() const noexcept { return allocRequested.load (std::memory_order_acquire); }

    size_t getAllocatedBytes() const noexcept
    {
        if (auto* cur = activePtr.load (std::memory_order_acquire))
            return static_cast<size_t> (cur->channels) * static_cast<size_t> (cur->samples) * sizeof (float);
        return 0u;
    }

    void clearAudioThread() noexcept
    {
        if (auto* cur = activePtr.load (std::memory_order_acquire))
            cur->audio.clear();
    }

    bool ensureAllocatedOffThread()
    {
        const int ch = specChannels.load (std::memory_order_relaxed);
        const int sz = specSamples.load (std::memory_order_relaxed);
        if (ch <= 0 || sz <= 0)
            return false;

        // Lock-free fast path when active storage already matches requested dimensions.
        if (auto* cur = activePtr.load (std::memory_order_acquire);
            cur != nullptr && cur->channels == ch && cur->samples == sz)
        {
            allocRequested.store (false, std::memory_order_release);
            return true;
        }

        const juce::ScopedLock sl (allocLock);
        const int curCh = specChannels.load (std::memory_order_relaxed);
        const int curSz = specSamples.load (std::memory_order_relaxed);
        const double curSr = specSampleRate.load (std::memory_order_relaxed);
        if (curCh <= 0 || curSz <= 0)
            return false;

        if (owned != nullptr && owned->channels == curCh && owned->samples == curSz)
        {
            owned->sampleRate = curSr;
            allocRequested.store (false, std::memory_order_release);
            return true;
        }

        auto fresh = std::make_shared<Storage>();
        fresh->channels = curCh;
        fresh->samples = curSz;
        fresh->sampleRate = curSr;
        fresh->audio.setSize (curCh, curSz, false, true, false);
        fresh->audio.clear();

        if (owned != nullptr)
            retired.push_back (owned);
        owned = std::move (fresh);
        activePtr.store (owned.get(), std::memory_order_release);
        allocRequested.store (false, std::memory_order_release);
        return true;
    }

    // Call only when audio thread is stopped (prepareToPlay / releaseResources / destructor).
    void reclaimRetiredOffThread() noexcept
    {
        const juce::ScopedLock sl (allocLock);
        retired.clear();
    }

private:
    std::atomic<int> specChannels { 0 };
    std::atomic<int> specSamples { 0 };
    std::atomic<double> specSampleRate { 48000.0 };
    std::atomic<bool> allocRequested { false };
    std::atomic<Storage*> activePtr { nullptr };
    juce::CriticalSection allocLock;
    std::shared_ptr<Storage> owned;
    std::vector<std::shared_ptr<Storage>> retired;
};
