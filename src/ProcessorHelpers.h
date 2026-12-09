#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

inline juce::String tapParamId (int tapIndex, const char* suffix)
{
    return "tap" + juce::String (tapIndex) + suffix;
}

inline juce::String tapParamName (int tapIndex, const char* suffix)
{
    return "Tap " + juce::String (tapIndex + 1) + " " + suffix;
}

inline void setPresetFloat (juce::AudioProcessorValueTreeState& apvts, const juce::String& id, float plainVal)
{
    if (auto* p = apvts.getParameter (id))
        p->setValueNotifyingHost (p->convertTo0to1 (plainVal));
}

inline void setPresetBool (juce::AudioProcessorValueTreeState& apvts, const juce::String& id, bool val)
{
    if (auto* p = apvts.getParameter (id))
        p->setValueNotifyingHost (val ? 1.0f : 0.0f);
}

inline void setPresetInt (juce::AudioProcessorValueTreeState& apvts, const juce::String& id, int val)
{
    if (auto* p = apvts.getParameter (id))
        p->setValueNotifyingHost (p->convertTo0to1 (static_cast<float> (val)));
}

inline void setPresetAny (juce::AudioProcessorValueTreeState& apvts, const juce::String& id, float plainVal)
{
    if (auto* p = apvts.getParameter (id))
    {
        if (dynamic_cast<juce::AudioParameterBool*> (p) != nullptr)
            p->setValueNotifyingHost (plainVal > 0.5f ? 1.0f : 0.0f);
        else
            p->setValueNotifyingHost (p->convertTo0to1 (plainVal));
    }
}
