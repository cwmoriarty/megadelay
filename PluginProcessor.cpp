#include "PluginProcessor.h"
#include "PluginEditor.h"

namespace
{
juce::String tapParamId (int tapIndex, const char* suffix)
{
    return "tap" + juce::String (tapIndex) + suffix;
}

juce::String tapParamName (int tapIndex, const char* suffix)
{
    return "Tap " + juce::String (tapIndex + 1) + " " + suffix;
}
} // namespace

class MegaDelayProcessor::AutoPluginScanner : private juce::Timer
{
public:
    AutoPluginScanner (MegaDelayProcessor& ownerProc)
        : proc (ownerProc)
    {
        for (int i = 0; i < proc.getFormatManager().getNumFormats(); ++i)
        {
            if (auto* fmt = proc.getFormatManager().getFormat (i))
            {
                if (fmt->canScanForPlugins())
                    formatsToScan.push_back (fmt);
            }
        }

        if (! formatsToScan.empty())
        {
            advanceFormat();
            if (scanner != nullptr)
                startTimer (15);
        }
    }

    ~AutoPluginScanner() override
    {
        stopTimer();
        scanner.reset();
    }

    bool isScanning() const noexcept { return scanner != nullptr; }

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
                    proc.getKnownPlugins(),
                    *fmt,
                    searchPaths,
                    true,
                    proc.getDeadMansPedalFile(),
                    false);
                return;
            }
        }
    }

    void timerCallback() override
    {
        if (scanner == nullptr)
        {
            stopTimer();
            proc.saveKnownPluginsCache();
            return;
        }

        const auto nextFile = scanner->getNextPluginFileThatWillBeScanned();
        if (nextFile.containsIgnoreCase ("MegaDelay"))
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
                stopTimer();
                proc.saveKnownPluginsCache();
            }
        }
    }

    MegaDelayProcessor& proc;
    std::vector<juce::AudioPluginFormat*> formatsToScan;
    size_t formatIndex = 0;
    std::unique_ptr<juce::PluginDirectoryScanner> scanner;
};

juce::AudioProcessorValueTreeState::ParameterLayout MegaDelayProcessor::createParameterLayout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout layout;

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "timeMs", 1 }, "Time (ms)",
        juce::NormalisableRange<float> (1.0f, 4000.0f, 0.1f, 0.4f), 500.0f));

    layout.add (std::make_unique<juce::AudioParameterBool> (
        juce::ParameterID { "sync", 1 }, "Sync", false));

    layout.add (std::make_unique<juce::AudioParameterBool> (
        juce::ParameterID { "parallelSerial", 1 }, "Serial Mode", false));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "feedback", 1 }, "Feedback",
        juce::NormalisableRange<float> (0.0f, 1.2f, 0.01f), 0.35f));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "mix", 1 }, "Mix",
        juce::NormalisableRange<float> (0.0f, 1.0f, 0.01f), 0.5f));

    layout.add (std::make_unique<juce::AudioParameterBool> (
        juce::ParameterID { "killDry", 1 }, "Kill Dry", false));

    layout.add (std::make_unique<juce::AudioParameterBool> (
        juce::ParameterID { "trails", 1 }, "Trails", true));

    layout.add (std::make_unique<juce::AudioParameterInt> (
        juce::ParameterID { "numTaps", 1 }, "Active Taps", kMinTaps, kMaxTaps, kDefaultTaps));

    juce::StringArray subdivChoices;
    for (const auto& entry : kSubdivTable)
        subdivChoices.add (entry.label);

    for (int i = 0; i < kNumTaps; ++i)
    {
        layout.add (std::make_unique<juce::AudioParameterChoice> (
            juce::ParameterID { tapParamId (i, "subdiv"), 1 }, tapParamName (i, "Subdiv"),
            subdivChoices, kDefaultTapSubdivIndices[static_cast<size_t> (i)]));

        layout.add (std::make_unique<juce::AudioParameterBool> (
            juce::ParameterID { tapParamId (i, "bypass"), 1 }, tapParamName (i, "VST Bypass"), false));

        layout.add (std::make_unique<juce::AudioParameterFloat> (
            juce::ParameterID { tapParamId (i, "loCut"), 1 }, tapParamName (i, "Lo Cut"),
            juce::NormalisableRange<float> (20.0f, 20000.0f, 1.0f, 0.3f), 20.0f));

        layout.add (std::make_unique<juce::AudioParameterFloat> (
            juce::ParameterID { tapParamId (i, "hiCut"), 1 }, tapParamName (i, "Hi Cut"),
            juce::NormalisableRange<float> (20.0f, 20000.0f, 1.0f, 0.3f), 20000.0f));

        layout.add (std::make_unique<juce::AudioParameterFloat> (
            juce::ParameterID { tapParamId (i, "pan"), 1 }, tapParamName (i, "Pan"),
            juce::NormalisableRange<float> (-1.0f, 1.0f, 0.01f), 0.0f));

        layout.add (std::make_unique<juce::AudioParameterBool> (
            juce::ParameterID { tapParamId (i, "phase"), 1 }, tapParamName (i, "Phase"), false));

        layout.add (std::make_unique<juce::AudioParameterBool> (
            juce::ParameterID { tapParamId (i, "mute"), 1 }, tapParamName (i, "Mute"), false));

        layout.add (std::make_unique<juce::AudioParameterBool> (
            juce::ParameterID { tapParamId (i, "solo"), 1 }, tapParamName (i, "Solo"), false));

        layout.add (std::make_unique<juce::AudioParameterFloat> (
            juce::ParameterID { tapParamId (i, "gain"), 1 }, tapParamName (i, "Gain"),
            juce::NormalisableRange<float> (0.0f, 2.0f, 0.01f), 0.75f));

        layout.add (std::make_unique<juce::AudioParameterBool> (
            juce::ParameterID { tapParamId (i, "autoSleep"), 1 }, tapParamName (i, "Auto Sleep"), true));
    }

    return layout;
}

MegaDelayProcessor::MegaDelayProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput ("Input", juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, juce::Identifier ("Params"), createParameterLayout())
{
    rawGlobal.timeMs = apvts.getRawParameterValue ("timeMs");
    rawGlobal.sync = apvts.getRawParameterValue ("sync");
    rawGlobal.parallelSerial = apvts.getRawParameterValue ("parallelSerial");
    rawGlobal.feedback = apvts.getRawParameterValue ("feedback");
    rawGlobal.mix = apvts.getRawParameterValue ("mix");
    rawGlobal.killDry = apvts.getRawParameterValue ("killDry");
    rawGlobal.trails = apvts.getRawParameterValue ("trails");
    rawGlobal.numTaps = apvts.getRawParameterValue ("numTaps");

    for (int i = 0; i < kNumTaps; ++i)
    {
        auto& rt = rawTaps[static_cast<size_t> (i)];
        rt.subdiv = apvts.getRawParameterValue (tapParamId (i, "subdiv"));
        rt.bypass = apvts.getRawParameterValue (tapParamId (i, "bypass"));
        rt.loCut = apvts.getRawParameterValue (tapParamId (i, "loCut"));
        rt.hiCut = apvts.getRawParameterValue (tapParamId (i, "hiCut"));
        rt.pan = apvts.getRawParameterValue (tapParamId (i, "pan"));
        rt.phase = apvts.getRawParameterValue (tapParamId (i, "phase"));
        rt.mute = apvts.getRawParameterValue (tapParamId (i, "mute"));
        rt.solo = apvts.getRawParameterValue (tapParamId (i, "solo"));
        rt.gain = apvts.getRawParameterValue (tapParamId (i, "gain"));
        rt.autoSleep = apvts.getRawParameterValue (tapParamId (i, "autoSleep"));
    }

    juce::addDefaultFormatsToManager (formatManager);

    juce::PropertiesFile::Options propOpts;
    propOpts.applicationName = "MegaDelay";
    propOpts.filenameSuffix = ".settings";
    propOpts.folderName = "MegaDelay";
    propOpts.osxLibrarySubFolder = "Application Support";
    propOpts.storageFormat = juce::PropertiesFile::storeAsXML;
    scannerProps = std::make_unique<juce::PropertiesFile> (propOpts);

    appDataDir = propOpts.getDefaultFile().getParentDirectory();
    appDataDir.createDirectory();
    knownPluginsXmlFile = appDataDir.getChildFile ("KnownPlugins.xml");

    if (knownPluginsXmlFile.existsAsFile())
    {
        if (auto xml = juce::parseXML (knownPluginsXmlFile))
            knownPlugins.recreateFromXml (*xml);
    }

    knownPlugins.addChangeListener (this);

    prepareToPlay (44100.0, 512);
    startDefaultPluginScanIfEmpty();
}

MegaDelayProcessor::~MegaDelayProcessor()
{
    autoScanner.reset();
    knownPlugins.removeChangeListener (this);
    saveKnownPluginsCache();

    for (auto& tap : taps)
        tap.getSlot().unload (nullptr);

    deletionPool.flushAll();
}

void MegaDelayProcessor::changeListenerCallback (juce::ChangeBroadcaster* source)
{
    if (source == &knownPlugins)
        saveKnownPluginsCache();
}

void MegaDelayProcessor::saveKnownPluginsCache() const
{
    if (! appDataDir.exists())
        appDataDir.createDirectory();

    if (auto xml = knownPlugins.createXml())
        xml->writeTo (knownPluginsXmlFile);
}

bool MegaDelayProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto& in = layouts.getMainInputChannelSet();
    const auto& out = layouts.getMainOutputChannelSet();
    if (in != out)
        return false;

    return in == juce::AudioChannelSet::mono() || in == juce::AudioChannelSet::stereo();
}

double MegaDelayProcessor::getTailLengthSeconds() const
{
    const bool trailsEnabled = rawGlobal.trails != nullptr && rawGlobal.trails->load (std::memory_order_relaxed) > 0.5f;
    return trailsEnabled ? kMaxDelaySec : 0.0;
}

void MegaDelayProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    const double sr = sampleRate > 0.0 ? sampleRate : 44100.0;
    const int safeBlock = juce::jmax (512, samplesPerBlock);

    preparedSampleRate.store (sr, std::memory_order_release);
    preparedBlockSize.store (samplesPerBlock > 0 ? samplesPerBlock : 512, std::memory_order_release);
    allocatedBlockSize = safeBlock;

    dryBuf.setSize (2, allocatedBlockSize, false, true, false);
    tapBuf.setSize (2, allocatedBlockSize, false, true, false);
    wetAccum.setSize (2, allocatedBlockSize, false, true, false);
    feedbackBuf.setSize (2, allocatedBlockSize, false, true, false);
    serialPrevBuf.setSize (2, allocatedBlockSize, false, true, false);
    outScratchBuf.setSize (2, allocatedBlockSize, false, true, false);

    dryBuf.clear();
    tapBuf.clear();
    wetAccum.clear();
    feedbackBuf.clear();
    serialPrevBuf.clear();
    outScratchBuf.clear();

    clock.prepare (sr, allocatedBlockSize);
    routing.prepare (sr);
    safety.prepare (sr, allocatedBlockSize);
    for (auto& tap : taps)
        tap.prepare (sr, allocatedBlockSize);

    inputSendSmoother.reset (sr, 0.015);
    inputSendNeedsSnap = true;
    wasBypassedLastBlock = false;
}

void MegaDelayProcessor::releaseResources()
{
    clock.clear();
    for (auto& tap : taps)
    {
        tap.reset();
        tap.getSlot().releaseResources();
    }
    safety.reset();
}

void MegaDelayProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    processInternal (buffer, midi, false);
}

void MegaDelayProcessor::processBlockBypassed (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    processInternal (buffer, midi, true);
}

void MegaDelayProcessor::processInternal (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&, bool isBypassed)
{
    const int totalSamples = buffer.getNumSamples();
    const int numHostCh = buffer.getNumChannels();
    if (totalSamples <= 0 || numHostCh <= 0 || allocatedBlockSize <= 0)
        return;

    if (auto* ph = getPlayHead())
    {
        if (auto pos = ph->getPosition())
        {
            if (auto bpm = pos->getBpm())
            {
                if (*bpm > 1.0)
                    currentBpm.store (*bpm, std::memory_order_release);
            }
        }
    }

    const bool trailsEnabled = rawGlobal.trails->load (std::memory_order_relaxed) > 0.5f;

    if (isBypassed && ! trailsEnabled)
    {
        if (! wasBypassedLastBlock)
        {
            clock.clear();
            feedbackBuf.clear();
            serialPrevBuf.clear();
            wetAccum.clear();
            routing.reset();
            safety.reset();
            for (auto& tap : taps)
                tap.reset();
        }
        wasBypassedLastBlock = true;
        inputSendNeedsSnap = true;

        const bool killDry = rawGlobal.killDry->load (std::memory_order_relaxed) > 0.5f;
        if (killDry)
            buffer.clear();
        return;
    }

    wasBypassedLastBlock = isBypassed;

    int offset = 0;
    while (offset < totalSamples)
    {
        const int chunk = juce::jmin (allocatedBlockSize, totalSamples - offset);

        const float* inL = buffer.getReadPointer (0, offset);
        const float* inR = numHostCh >= 2 ? buffer.getReadPointer (1, offset) : inL;

        dryBuf.copyFrom (0, 0, inL, chunk);
        dryBuf.copyFrom (1, 0, inR, chunk);

        processChunk (chunk, getPlayHead(), isBypassed);

        buffer.copyFrom (0, offset, outScratchBuf, 0, 0, chunk);
        if (numHostCh >= 2)
            buffer.copyFrom (1, offset, outScratchBuf, 1, 0, chunk);

        for (int ch = 2; ch < numHostCh; ++ch)
            buffer.clear (ch, offset, chunk);

        offset += chunk;
    }
}

void MegaDelayProcessor::processChunk (int n, juce::AudioPlayHead* activePlayHead, bool isBypassed)
{
    if (safety.consumePanic())
    {
        clock.clear();
        feedbackBuf.clear();
        serialPrevBuf.clear();
        wetAccum.clear();
        routing.reset();
        safety.reset();
        for (auto& tap : taps)
            tap.reset();
    }

    const float masterTimeMs = rawGlobal.timeMs->load (std::memory_order_relaxed);
    const bool syncEnabled = rawGlobal.sync->load (std::memory_order_relaxed) > 0.5f;
    const bool serialMode = rawGlobal.parallelSerial->load (std::memory_order_relaxed) > 0.5f;
    const float feedbackAmt = rawGlobal.feedback->load (std::memory_order_relaxed);
    const float mixAmt = rawGlobal.mix->load (std::memory_order_relaxed);
    const bool killDry = rawGlobal.killDry->load (std::memory_order_relaxed) > 0.5f;
    const double bpm = currentBpm.load (std::memory_order_acquire);
    const double sr = clock.getSampleRate();

    routing.setGlobalSerialMode (serialMode);

    const float targetInputSend = isBypassed ? 0.0f : 1.0f;
    if (inputSendNeedsSnap)
    {
        inputSendSmoother.setCurrentAndTargetValue (targetInputSend);
        inputSendNeedsSnap = false;
    }
    else
    {
        inputSendSmoother.setTargetValue (targetInputSend);
    }

    // Smooth input send for click-free Trails soft-bypass
    float* dryL = dryBuf.getWritePointer (0);
    float* dryR = dryBuf.getWritePointer (1);
    if (inputSendSmoother.isSmoothing())
    {
        float* sendL = tapBuf.getWritePointer (0);
        float* sendR = tapBuf.getWritePointer (1);
        for (int i = 0; i < n; ++i)
        {
            const float s = inputSendSmoother.getNextValue();
            sendL[i] = dryL[i] * s;
            sendR[i] = dryR[i] * s;
        }
        clock.beginBlock (sendL, sendR, n, 1.0f);
    }
    else
    {
        const float sendGain = inputSendSmoother.getCurrentValue();
        inputSendSmoother.skip (n);
        clock.beginBlock (dryL, dryR, n, sendGain);
    }

    juce::AudioBuffer<float> tapView (tapBuf.getArrayOfWritePointers(), 2, n);
    juce::AudioBuffer<float> serialView (serialPrevBuf.getArrayOfWritePointers(), 2, n);
    juce::AudioBuffer<float> wetView (wetAccum.getArrayOfWritePointers(), 2, n);
    juce::AudioBuffer<float> fbView (feedbackBuf.getArrayOfWritePointers(), 2, n);
    juce::AudioBuffer<float> dryView (dryBuf.getArrayOfWritePointers(), 2, n);
    juce::AudioBuffer<float> outView (outScratchBuf.getArrayOfWritePointers(), 2, n);

    wetView.clear();

    const int activeTaps = getActiveTapCount();

    bool anySolo = false;
    for (int i = 0; i < activeTaps; ++i)
    {
        if (rawTaps[static_cast<size_t> (i)].solo->load (std::memory_order_relaxed) > 0.5f)
        {
            anySolo = true;
            break;
        }
    }

    for (int i = 0; i < activeTaps; ++i)
    {
        const auto& rp = rawTaps[static_cast<size_t> (i)];
        const int subdivIdx = juce::jlimit (0, kNumSubdivs - 1, juce::roundToInt (rp.subdiv->load (std::memory_order_relaxed)));
        const float subdivMult = kSubdivTable[static_cast<size_t> (subdivIdx)].multiplier;

        const bool hostBypass = rp.bypass->load (std::memory_order_relaxed) > 0.5f;
        const float loCutHz = rp.loCut->load (std::memory_order_relaxed);
        const float hiCutHz = rp.hiCut->load (std::memory_order_relaxed);
        const float pan = rp.pan->load (std::memory_order_relaxed);
        const bool phaseFlip = rp.phase->load (std::memory_order_relaxed) > 0.5f;
        const bool muted = rp.mute->load (std::memory_order_relaxed) > 0.5f;
        const bool soloed = rp.solo->load (std::memory_order_relaxed) > 0.5f;
        const float gain = rp.gain->load (std::memory_order_relaxed);
        const bool autoSleep = rp.autoSleep->load (std::memory_order_relaxed) > 0.5f;

        auto& tap = taps[static_cast<size_t> (i)];
        const bool pluginActive = tap.getSlot().hasInstance() && ! hostBypass;
        const int pluginLatency = tap.getSlot().getLatencySamples();

        const float targetDelaySamples = routing.computeTapDelaySamples (
            sr, masterTimeMs, syncEnabled, bpm, subdivMult,
            pluginLatency, pluginActive, clock.getMaxDelaySamples());

        routing.fillTapInput (i, clock, targetDelaySamples, serialView, tapView, n);

        tap.processBlock (tapView, scratchMidi, activePlayHead, hostBypass,
                          loCutHz, hiCutHz, phaseFlip, pan, gain, muted, autoSleep);

        serialView.copyFrom (0, 0, tapView, 0, 0, n);
        serialView.copyFrom (1, 0, tapView, 1, 0, n);

        const bool audible = ! muted && (! anySolo || soloed);
        if (audible)
        {
            wetView.addFrom (0, 0, tapView, 0, 0, n);
            wetView.addFrom (1, 0, tapView, 1, 0, n);
        }
    }

    fbView.copyFrom (0, 0, wetView, 0, 0, n);
    fbView.copyFrom (1, 0, wetView, 1, 0, n);
    safety.processFeedbackReturn (fbView, n, feedbackAmt);
    clock.pushFeedback (fbView.getReadPointer (0), fbView.getReadPointer (1), n);

    safety.processMasterOutput (outView, dryView, wetView, n, mixAmt, killDry);
}

bool MegaDelayProcessor::loadPluginOnTap (int tapIndex, const juce::PluginDescription& desc, juce::String* errorOut)
{
    if (tapIndex < 0 || tapIndex >= kNumTaps)
        return false;

    return taps[static_cast<size_t> (tapIndex)].getSlot().loadPlugin (
        desc, formatManager, getPreparedSampleRate(), getPreparedBlockSize(),
        &deletionPool, nullptr, errorOut);
}

void MegaDelayProcessor::clearPluginOnTap (int tapIndex)
{
    if (tapIndex < 0 || tapIndex >= kNumTaps)
        return;

    taps[static_cast<size_t> (tapIndex)].getSlot().unload (&deletionPool);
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
        param->setValueNotifyingHost (param->convertTo0to1 (static_cast<float> (clamped)));
}

bool MegaDelayProcessor::isAutoScanning() const noexcept
{
    return autoScanner != nullptr && autoScanner->isScanning();
}

void MegaDelayProcessor::startDefaultPluginScanIfEmpty()
{
    if (knownPlugins.getNumTypes() > 0)
        return;

    juce::WeakReference<MegaDelayProcessor> safeThis (this);
    juce::MessageManager::callAsync ([safeThis]
    {
        if (safeThis != nullptr && safeThis->knownPlugins.getNumTypes() == 0 && safeThis->autoScanner == nullptr)
            safeThis->autoScanner = std::make_unique<AutoPluginScanner> (*safeThis);
    });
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
    const float subdivMult = kSubdivTable[static_cast<size_t> (subdivIdx)].multiplier;

    const float masterTimeMs = rawGlobal.timeMs->load (std::memory_order_relaxed);
    const bool syncEnabled = rawGlobal.sync->load (std::memory_order_relaxed) > 0.5f;
    const bool hostBypass = rp.bypass->load (std::memory_order_relaxed) > 0.5f;
    const double bpm = currentBpm.load (std::memory_order_acquire);

    const auto& slot = taps[static_cast<size_t> (index)].getSlot();
    const bool pluginActive = slot.hasInstance() && ! hostBypass;
    const int pluginLatency = slot.getLatencySamples();

    const float delaySamples = routing.computeTapDelaySamples (
        sr, masterTimeMs, syncEnabled, bpm, subdivMult,
        pluginLatency, pluginActive, clock.getMaxDelaySamples());

    return static_cast<float> ((static_cast<double> (delaySamples) / sr) * 1000.0);
}

void MegaDelayProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    juce::XmlElement root ("MegaDelayState");
    root.setAttribute ("version", 1);

    if (auto paramsXml = apvts.copyState().createXml())
        root.addChildElement (paramsXml.release());

    auto* pluginsElem = root.createNewChildElement ("HostedPlugins");
    for (int i = 0; i < kNumTaps; ++i)
    {
        juce::PluginDescription desc;
        juce::MemoryBlock chunk;
        if (taps[static_cast<size_t> (i)].getSlot().getState (desc, chunk))
        {
            auto* tapElem = pluginsElem->createNewChildElement ("Tap");
            tapElem->setAttribute ("index", i);

            if (auto descXml = desc.createXml())
                tapElem->addChildElement (descXml.release());

            if (chunk.getSize() > 0)
            {
                auto* stateElem = tapElem->createNewChildElement ("PluginState");
                stateElem->addTextElement (chunk.toBase64Encoding());
            }
        }
    }

    copyXmlToBinary (root, destData);
}

void MegaDelayProcessor::applyTapRestores (std::array<PendingTapRestore, kNumTaps> restores)
{
    const double sr = getPreparedSampleRate();
    const int bs = getPreparedBlockSize();

    for (int i = 0; i < kNumTaps; ++i)
    {
        auto& item = restores[static_cast<size_t> (i)];
        auto& slot = taps[static_cast<size_t> (i)].getSlot();

        if (item.hasPlugin)
        {
            const juce::MemoryBlock* statePtr = item.stateChunk.getSize() > 0 ? &item.stateChunk : nullptr;
            slot.loadPlugin (item.desc, formatManager, sr, bs, &deletionPool, statePtr, nullptr);
        }
        else
        {
            slot.unload (&deletionPool);
        }
    }
}

void MegaDelayProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    auto root = getXmlFromBinary (data, sizeInBytes);
    if (root == nullptr)
        return;

    if (root->hasTagName (apvts.state.getType()))
    {
        apvts.replaceState (juce::ValueTree::fromXml (*root));
        return;
    }

    if (! root->hasTagName ("MegaDelayState"))
        return;

    if (auto* paramsXml = root->getChildByName (apvts.state.getType()))
        apvts.replaceState (juce::ValueTree::fromXml (*paramsXml));

    std::array<PendingTapRestore, kNumTaps> restores;
    if (auto* pluginsElem = root->getChildByName ("HostedPlugins"))
    {
        for (auto* tapElem : pluginsElem->getChildWithTagNameIterator ("Tap"))
        {
            const int idx = tapElem->getIntAttribute ("index", -1);
            if (idx < 0 || idx >= kNumTaps)
                continue;

            if (auto* descXml = tapElem->getChildByName ("PLUGIN"))
            {
                juce::PluginDescription parsedDesc;
                if (parsedDesc.loadFromXml (*descXml))
                {
                    auto& dst = restores[static_cast<size_t> (idx)];
                    dst.hasPlugin = true;
                    dst.desc = parsedDesc;

                    if (auto* stateElem = tapElem->getChildByName ("PluginState"))
                    {
                        const auto b64 = stateElem->getAllSubText().trim();
                        if (b64.isNotEmpty())
                            dst.stateChunk.fromBase64Encoding (b64);
                    }
                }
            }
        }
    }

    if (juce::MessageManager::getInstance()->isThisTheMessageThread())
    {
        applyTapRestores (std::move (restores));
    }
    else
    {
        juce::WeakReference<MegaDelayProcessor> safeThis (this);
        juce::MessageManager::callAsync ([safeThis, r = std::move (restores)]() mutable
        {
            if (safeThis != nullptr)
                safeThis->applyTapRestores (std::move (r));
        });
    }
}

juce::AudioProcessorEditor* MegaDelayProcessor::createEditor()
{
    return new MegaDelayEditor (*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new MegaDelayProcessor();
}
