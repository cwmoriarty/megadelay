#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "ClapModParameter.h"
#include <atomic>
#include <cmath>
#include <cstring>
#include <memory>

inline juce::String tapParamId (int tapIndex, const char* suffix)
{
    return "tap" + juce::String (tapIndex) + suffix;
}

inline juce::String tapParamName (int tapIndex, const char* suffix)
{
    return "Tap " + juce::String (tapIndex + 1) + " " + suffix;
}

inline bool isMegaDelayPluginIdentifier (const juce::String& text)
{
    if (text.isEmpty())
        return false;
    return text.containsIgnoreCase ("MegaDelay")
        || text.containsIgnoreCase ("Mdly,Cwma")
        || text.containsIgnoreCase ("com.cwmoriarty.MegaDelay");
}

inline bool isMegaDelayPluginDescription (const juce::PluginDescription& desc)
{
    if (isMegaDelayPluginIdentifier (desc.name)
        || isMegaDelayPluginIdentifier (desc.descriptiveName)
        || isMegaDelayPluginIdentifier (desc.fileOrIdentifier))
    {
        return true;
    }

    if (desc.fileOrIdentifier.isNotEmpty())
    {
        const auto f = juce::File::createFileWithoutCheckingPath (desc.fileOrIdentifier);
        if (isMegaDelayPluginIdentifier (f.getFileName()))
            return true;
        if (f.exists())
        {
            const auto target = f.getLinkedTarget();
            if (isMegaDelayPluginIdentifier (target.getFileName())
                || isMegaDelayPluginIdentifier (target.getFullPathName()))
                return true;
        }
    }
    return false;
}

// Bounded XML file reader rejecting DTD / entity-expansion bombs and oversized files.
inline std::unique_ptr<juce::XmlElement> parseXmlFileSafely (const juce::File& file,
                                                             size_t maxBytes = 16u * 1024u * 1024u)
{
    if (! file.existsAsFile())
        return nullptr;

    std::unique_ptr<juce::FileInputStream> stream (file.createInputStream());
    if (stream == nullptr || ! stream->openedOk())
        return nullptr;

    const auto totalLen = stream->getTotalLength();
    if (totalLen <= 0 || static_cast<size_t> (totalLen) > maxBytes)
        return nullptr;

    juce::MemoryBlock raw;
    raw.ensureSize (static_cast<size_t> (totalLen) + 1u);
    const int bytesRead = stream->read (raw.getData(), static_cast<int> (totalLen));
    if (bytesRead <= 0 || static_cast<size_t> (bytesRead) > maxBytes)
        return nullptr;

    // Also guard against extra bytes if file grew concurrently.
    char extra = 0;
    if (stream->read (&extra, 1) > 0)
        return nullptr;

    const auto text = juce::String::fromUTF8 (static_cast<const char*> (raw.getData()), bytesRead);
    if (text.containsIgnoreCase ("<!DOCTYPE") || text.containsIgnoreCase ("<!ENTITY"))
        return nullptr;

    return juce::parseXML (text);
}

inline std::unique_ptr<juce::XmlElement> parseXmlStringSafely (const juce::String& text,
                                                               size_t maxBytes = 16u * 1024u * 1024u)
{
    if (text.isEmpty() || text.getNumBytesAsUTF8() > maxBytes)
        return nullptr;
    if (text.containsIgnoreCase ("<!DOCTYPE") || text.containsIgnoreCase ("<!ENTITY"))
        return nullptr;
    return juce::parseXML (text);
}

inline std::unique_ptr<juce::XmlElement> parseBinaryXmlSafely (const void* data,
                                                               int sizeInBytes,
                                                               size_t maxBytes = 64u * 1024u * 1024u)
{
    if (data == nullptr || sizeInBytes <= 8 || static_cast<size_t> (sizeInBytes) > maxBytes)
        return nullptr;

    // JUCE binary XML format: 4-byte magic (0x21324356 little-endian) + 4-byte UTF-8 length + UTF-8 XML bytes.
    const auto* bytes = static_cast<const uint8_t*> (data);
    const uint32_t magic = juce::ByteOrder::littleEndianInt (bytes);
    if (magic != 0x21324356u)
        return nullptr;

    const uint32_t xmlLen = juce::ByteOrder::littleEndianInt (bytes + 4);
    if (xmlLen == 0u || static_cast<size_t> (xmlLen) > static_cast<size_t> (sizeInBytes - 8))
        return nullptr;

    const auto text = juce::String::fromUTF8 (reinterpret_cast<const char*> (bytes + 8), static_cast<int> (xmlLen));
    return parseXmlStringSafely (text, maxBytes);
}

inline float readModParam (const std::atomic<float>* raw,
                           const ClapModAudioParameterFloat* modParam,
                           float fallback = 0.0f) noexcept
{
    if (modParam != nullptr)
        return modParam->getEffectivePlain();
    return raw != nullptr ? raw->load (std::memory_order_relaxed) : fallback;
}

inline bool isMorphExcludedParamId (const juce::String& id) noexcept
{
    return id == "abMorph" || id == "metaScan" || id == "numTaps" || id == "killDry" || id == "trails" || id == "freeze"
        || id == "seqMode" || id == "seqRateHz" || id == "seqSmooth" || id == "presetLockCore" || id == "hqMode"
        || id.startsWith ("robot") || id.startsWith ("rigMacro");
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
