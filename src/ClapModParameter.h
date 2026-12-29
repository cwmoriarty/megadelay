#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#if HAS_CLAP_JUCE_EXTENSIONS
 #include <clap-juce-extensions/clap-juce-extensions.h>
#endif
#include <atomic>
#include <cmath>

class ClapModAudioParameterFloat : public juce::AudioParameterFloat
#if HAS_CLAP_JUCE_EXTENSIONS
                                 , public clap_juce_extensions::clap_juce_parameter_capabilities
#endif
{
public:
    ClapModAudioParameterFloat (const juce::ParameterID& parameterID,
                                const juce::String& parameterName,
                                juce::NormalisableRange<float> normalisableRange,
                                float defaultValue)
        : juce::AudioParameterFloat (parameterID, parameterName, std::move (normalisableRange), defaultValue)
    {
    }

   #if HAS_CLAP_JUCE_EXTENSIONS
    bool supportsMonophonicModulation() override { return true; }

    void applyMonophonicModulation (double amount) override
    {
        // CLAP_USE_JUCE_PARAMETER_RANGES is OFF ([0, 1] normalized CLAP range),
        // so CLAP_EVENT_PARAM_MOD carries normalized delta in [-1, 1].
        const float clamped = std::isfinite (amount)
                                  ? static_cast<float> (juce::jlimit (-1.0, 1.0, amount))
                                  : 0.0f;
        updateModOffset (clamped);
    }
   #endif

    void bindModTracker (std::atomic<uint64_t>* revCounter, std::atomic<int>* activeCounter) noexcept
    {
        modRevPtr = revCounter;
        activeModCountPtr = activeCounter;
    }

    void setModulationOffsetForTest (float normalizedOffset) noexcept
    {
        const float clamped = std::isfinite (normalizedOffset)
                                  ? juce::jlimit (-1.0f, 1.0f, normalizedOffset)
                                  : 0.0f;
        updateModOffset (clamped);
    }

    void resetModulation() noexcept
    {
        updateModOffset (0.0f);
    }

    float getModulationOffsetNormalized() const noexcept
    {
        return modOffsetNorm.load (std::memory_order_relaxed);
    }

    float getEffectiveNormalized() const noexcept
    {
        return juce::jlimit (0.0f, 1.0f, convertTo0to1 (get()) + modOffsetNorm.load (std::memory_order_relaxed));
    }

    float getEffectivePlain() const noexcept
    {
        const float offset = modOffsetNorm.load (std::memory_order_relaxed);
        if (std::abs (offset) < 1.0e-6f)
            return get();
        const float effNorm = juce::jlimit (0.0f, 1.0f, convertTo0to1 (get()) + offset);
        return convertFrom0to1 (effNorm);
    }

private:
    void updateModOffset (float next) noexcept
    {
        const float prev = modOffsetNorm.exchange (next, std::memory_order_relaxed);
        if (std::abs (prev - next) > 1.0e-7f)
        {
            if (activeModCountPtr != nullptr)
            {
                const bool wasActive = std::abs (prev) > 1.0e-5f;
                const bool nowActive = std::abs (next) > 1.0e-5f;
                if (nowActive && ! wasActive)
                    activeModCountPtr->fetch_add (1, std::memory_order_relaxed);
                else if (! nowActive && wasActive)
                    activeModCountPtr->fetch_sub (1, std::memory_order_relaxed);
            }
            if (modRevPtr != nullptr)
                modRevPtr->fetch_add (1, std::memory_order_release);
        }
    }

    std::atomic<float> modOffsetNorm { 0.0f };
    std::atomic<uint64_t>* modRevPtr = nullptr;
    std::atomic<int>* activeModCountPtr = nullptr;
};
