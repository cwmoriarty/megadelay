#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <cmath>

inline juce::String tapParamId (int tapIndex, const char* suffix)
{
    return "tap" + juce::String (tapIndex) + suffix;
}

inline juce::String tapParamName (int tapIndex, const char* suffix)
{
    return "Tap " + juce::String (tapIndex + 1) + " " + suffix;
}

inline bool isMegaDelayPluginDescription (const juce::PluginDescription& desc)
{
    if (desc.name.containsIgnoreCase ("MegaDelay")
        || desc.descriptiveName.containsIgnoreCase ("MegaDelay"))
    {
        return true;
    }

    if (desc.fileOrIdentifier.isNotEmpty())
    {
        const auto leaf = juce::File::createFileWithoutCheckingPath (desc.fileOrIdentifier).getFileName();
        if (leaf.containsIgnoreCase ("MegaDelay"))
            return true;
    }
    return false;
}

inline void setPresetFloat (juce::AudioProcessorValueTreeState& apvts, const juce::String& id, float plainVal)
{
    if (! std::isfinite (plainVal))
        return;
    if (auto* p = apvts.getParameter (id))
    {
        const auto& r = p->getNormalisableRange();
        const float clamped = juce::jlimit (r.start, r.end, plainVal);
        p->setValueNotifyingHost (juce::jlimit (0.0f, 1.0f, p->convertTo0to1 (clamped)));
    }
}

inline void setPresetBool (juce::AudioProcessorValueTreeState& apvts, const juce::String& id, bool val)
{
    if (auto* p = apvts.getParameter (id))
        p->setValueNotifyingHost (val ? 1.0f : 0.0f);
}

inline void setPresetInt (juce::AudioProcessorValueTreeState& apvts, const juce::String& id, int val)
{
    if (auto* p = apvts.getParameter (id))
    {
        const auto& r = p->getNormalisableRange();
        const float clamped = juce::jlimit (r.start, r.end, static_cast<float> (val));
        p->setValueNotifyingHost (juce::jlimit (0.0f, 1.0f, p->convertTo0to1 (clamped)));
    }
}

inline void setPresetAny (juce::AudioProcessorValueTreeState& apvts, const juce::String& id, float plainVal)
{
    if (! std::isfinite (plainVal))
        return;
    if (auto* p = apvts.getParameter (id))
    {
        if (dynamic_cast<juce::AudioParameterBool*> (p) != nullptr)
        {
            p->setValueNotifyingHost (plainVal > 0.5f ? 1.0f : 0.0f);
        }
        else
        {
            const auto& r = p->getNormalisableRange();
            const float clamped = juce::jlimit (r.start, r.end, plainVal);
            p->setValueNotifyingHost (juce::jlimit (0.0f, 1.0f, p->convertTo0to1 (clamped)));
        }
    }
}
