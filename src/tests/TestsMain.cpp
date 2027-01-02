#include "TestHarness.h"

thread_local bool gTrackRtHeapAllocs = false;
thread_local int  gRtHeapAllocCount  = 0;
int gFailures = 0;
const char* gCurrentTest = "startup";

void* operator new (std::size_t sz)
{
    if (gTrackRtHeapAllocs)
        ++gRtHeapAllocCount;
    if (void* p = std::malloc (sz > 0 ? sz : 1))
        return p;
    throw std::bad_alloc();
}

void operator delete (void* p) noexcept
{
    std::free (p);
}

void operator delete (void* p, std::size_t) noexcept
{
    std::free (p);
}

#if defined(_WIN32)
LONG WINAPI winCrashFilter (EXCEPTION_POINTERS* ep)
{
    const unsigned long code = (ep != nullptr && ep->ExceptionRecord != nullptr)
                                   ? ep->ExceptionRecord->ExceptionCode
                                   : 0UL;
    const void* addr = (ep != nullptr && ep->ExceptionRecord != nullptr)
                           ? ep->ExceptionRecord->ExceptionAddress
                           : nullptr;
    std::printf ("CRASH in %s: exception 0x%08lX at %p\n", gCurrentTest, code, addr);
    std::fflush (stdout);
    return EXCEPTION_EXECUTE_HANDLER;
}
#endif

void expect (bool cond, const char* expr, const char* file, int line)
{
    if (! cond)
    {
        const char* base = file;
        for (const char* p = file; *p != '\0'; ++p)
            if (*p == '/' || *p == '\\')
                base = p + 1;
        std::cout << "FAIL [" << gCurrentTest << " " << base << ":" << line << "]: " << expr << std::endl;
        std::cerr << "FAIL [" << gCurrentTest << " " << base << ":" << line << "]: " << expr << std::endl;
        ++gFailures;
    }
}

void testOddEvenGlobalVstChannels()
{
    constexpr double kSr = 48000.0;
    constexpr int kBlock = 128;

    class DelayGainPlugin final : public juce::AudioPluginInstance
    {
    public:
        DelayGainPlugin (juce::String nameIn, float gainIn, int latencyIn)
            : AudioPluginInstance (BusesProperties()
                                       .withInput ("Input", juce::AudioChannelSet::stereo(), true)
                                       .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
              plugName (std::move (nameIn)),
              gainVal (gainIn),
              latSamples (latencyIn)
        {
            setLatencySamples (latSamples);
        }

        const juce::String getName() const override { return plugName; }
        void fillInPluginDescription (juce::PluginDescription& d) const override
        {
            d.name = plugName;
            d.pluginFormatName = "VST3";
            d.fileOrIdentifier = "/fake/" + plugName + ".vst3";
            d.uniqueId = plugName.hashCode();
            d.numInputChannels = 2;
            d.numOutputChannels = 2;
        }
        void prepareToPlay (double, int) override
        {
            ring.setSize (2, juce::jmax (1, latSamples + 4));
            ring.clear();
            wp = 0;
            setLatencySamples (latSamples);
        }
        void releaseResources() override {}
        void processBlock (juce::AudioBuffer<float>& buf, juce::MidiBuffer&) override
        {
            const int n = buf.getNumSamples();
            if (latSamples <= 0)
            {
                buf.applyGain (gainVal);
                return;
            }
            const int rLen = ring.getNumSamples();
            for (int ch = 0; ch < juce::jmin (2, buf.getNumChannels()); ++ch)
            {
                float* d = buf.getWritePointer (ch);
                float* r = ring.getWritePointer (ch);
                int pos = wp;
                for (int s = 0; s < n; ++s)
                {
                    const float inS = d[s];
                    int rd = pos - latSamples;
                    if (rd < 0) rd += rLen;
                    d[s] = r[rd] * gainVal;
                    r[pos] = inS;
                    if (++pos >= rLen) pos = 0;
                }
            }
            wp = (wp + n) % rLen;
        }
        double getTailLengthSeconds() const override { return 0.0; }
        bool acceptsMidi() const override { return false; }
        bool producesMidi() const override { return false; }
        juce::AudioProcessorEditor* createEditor() override { return nullptr; }
        bool hasEditor() const override { return false; }
        int getNumPrograms() override { return 1; }
        int getCurrentProgram() override { return 0; }
        void setCurrentProgram (int) override {}
        const juce::String getProgramName (int) override { return {}; }
        void changeProgramName (int, const juce::String&) override {}
        void getStateInformation (juce::MemoryBlock&) override {}
        void setStateInformation (const void*, int) override {}

    private:
        juce::String plugName;
        float gainVal = 1.0f;
        int latSamples = 0;
        juce::AudioBuffer<float> ring;
        int wp = 0;
    };

    auto makeDesc = [] (const juce::String& name)
    {
        juce::PluginDescription pd;
        pd.name = name;
        pd.pluginFormatName = "VST3";
        pd.fileOrIdentifier = "/fake/" + name + ".vst3";
        pd.uniqueId = name.hashCode();
        pd.numInputChannels = 2;
        pd.numOutputChannels = 2;
        return pd;
    };

    // 1. Strict Odd (T1, T3 -> indices 0, 2) vs Even (T2, T4 -> indices 1, 3) routing
    {
        MegaDelayProcessor p;
        p.prepareToPlay (kSr, kBlock);
        p.setActiveTapCount (4);
        setBoolParam (p, "delayOff", true);
        setFloatParam (p, "feedback", 0.0f);
        setFloatParam (p, "mix", 1.0f);
        setBoolParam (p, "killDry", true);
        for (int t = 0; t < 4; ++t)
        {
            setBoolParam (p, "tap" + juce::String (t) + "mute", true);
            setFloatParam (p, "tap" + juce::String (t) + "gain", 1.0f);
        }

        // Load Odd = -1.0x (invert), Even = +0.5x
        EXPECT_TRUE (p.getGlobalSlot (MegaDelayProcessor::kGlobalSlotOdd).loadPluginInstance (
            std::make_unique<DelayGainPlugin> ("OddInv", -1.0f, 0), makeDesc ("OddInv"), kSr, kBlock, &p.getDeletionPool()));
        EXPECT_TRUE (p.getGlobalSlot (MegaDelayProcessor::kGlobalSlotEven).loadPluginInstance (
            std::make_unique<DelayGainPlugin> ("EvenHalf", 0.5f, 0), makeDesc ("EvenHalf"), kSr, kBlock, &p.getDeletionPool()));

        // Use a 1 kHz sine (passes the 20 Hz DC blocker cleanly) and measure signed correlation ratio vs baseline (no Odd/Even plugins bypassed)
        auto measureTapSignedRatio = [&] (int tapIdx) -> double
        {
            for (int t = 0; t < 4; ++t)
                setBoolParam (p, "tap" + juce::String (t) + "mute", t != tapIdx);
            juce::MidiBuffer midi;
            double dot = 0.0, refSq = 0.0;
            for (int b = 0; b < 12; ++b)
            {
                juce::AudioBuffer<float> buf (2, kBlock);
                std::array<float, kBlock> ref {};
                for (int s = 0; s < kBlock; ++s)
                {
                    const int idx = b * kBlock + s;
                    const float v = 0.35f * std::sin (static_cast<float> (juce::MathConstants<double>::twoPi * 1000.0 * idx / kSr));
                    ref[static_cast<size_t> (s)] = v;
                    buf.setSample (0, s, v);
                    buf.setSample (1, s, v);
                }
                p.processBlock (buf, midi);
                if (b >= 8)
                {
                    for (int s = 0; s < kBlock; ++s)
                    {
                        const double r = static_cast<double> (ref[static_cast<size_t> (s)]);
                        dot += r * static_cast<double> (buf.getSample (0, s));
                        refSq += r * r;
                    }
                }
            }
            return dot / std::max (1.0e-9, refSq);
        };

        // Measure unity baseline for tap 0 with both Odd and Even bypassed
        setBoolParam (p, "oddInsertBypass", true);
        setBoolParam (p, "evenInsertBypass", true);
        const double baseGain = measureTapSignedRatio (0);
        EXPECT_TRUE (baseGain > 0.5);
        setBoolParam (p, "oddInsertBypass", false);
        setBoolParam (p, "evenInsertBypass", false);

        // T1 (0) and T3 (2) must go through Odd (-1.0x); T2 (1) and T4 (3) through Even (+0.5x)
        EXPECT_NEAR (measureTapSignedRatio (0) / baseGain, -1.0, 0.08);
        EXPECT_NEAR (measureTapSignedRatio (1) / baseGain,  0.5, 0.06);
        EXPECT_NEAR (measureTapSignedRatio (2) / baseGain, -1.0, 0.08);
        EXPECT_NEAR (measureTapSignedRatio (3) / baseGain,  0.5, 0.06);

        // Odd + Even mix CLAP-modulatable
        EXPECT_TRUE (dynamic_cast<ClapModAudioParameterFloat*> (p.getAPVTS().getParameter ("oddInsertMix")) != nullptr);
        EXPECT_TRUE (dynamic_cast<ClapModAudioParameterFloat*> (p.getAPVTS().getParameter ("evenInsertMix")) != nullptr);

        // Odd bypass leaves Even active and restores T1 to +1.0x
        setBoolParam (p, "oddInsertBypass", true);
        EXPECT_NEAR (measureTapSignedRatio (0) / baseGain, 1.0, 0.08);
        EXPECT_NEAR (measureTapSignedRatio (1) / baseGain, 0.5, 0.06);
        setBoolParam (p, "oddInsertBypass", false);

        // XML state persists all 4 <GlobalSlot> entries
        EXPECT_TRUE (p.getGlobalSlot (MegaDelayProcessor::kGlobalSlotFeedback).loadPluginInstance (
            std::make_unique<DelayGainPlugin> ("FbUnity", 1.0f, 0), makeDesc ("FbUnity"), kSr, kBlock, &p.getDeletionPool()));
        EXPECT_TRUE (p.getGlobalSlot (MegaDelayProcessor::kGlobalSlotMasterWet).loadPluginInstance (
            std::make_unique<DelayGainPlugin> ("MstrUnity", 1.0f, 0), makeDesc ("MstrUnity"), kSr, kBlock, &p.getDeletionPool()));
        juce::MemoryBlock stateBin;
        p.getStateInformation (stateBin);
        auto xml = juce::AudioProcessor::getXmlFromBinary (stateBin.getData(), static_cast<int> (stateBin.getSize()));
        EXPECT_TRUE (xml != nullptr);
        if (xml != nullptr)
        {
            auto* hp = xml->getChildByName ("HostedPlugins");
            int globalCount = 0;
            if (hp != nullptr)
                for (auto* ge : hp->getChildWithTagNameIterator ("GlobalSlot"))
                    if (ge != nullptr) ++globalCount;
            EXPECT_TRUE (globalCount == 4);
        }

        // GlobalInsertsCallout renders 4 rows cleanly with zero leaks
        {
            MegaDelayEditor ed (p);
            auto callout = ed.createGlobalInsertsCalloutForTest();
            EXPECT_TRUE (callout != nullptr);
            if (callout != nullptr)
            {
                callout->resized();
                auto snap = callout->createComponentSnapshot (callout->getLocalBounds(), true, 1.0f);
                EXPECT_TRUE (snap.isValid());
            }
        }

        for (int g = 0; g < MegaDelayProcessor::kNumGlobalSlots; ++g)
            p.clearPluginOnGlobalSlot (g);
        EXPECT_TRUE (! p.hasActiveGlobalInserts());
    }

    // 2. Asymmetric Odd/Even plugin latency alignment + Master Wet PDC + zero RT heap allocs
    {
        constexpr int kOddLat = 64;
        constexpr int kEvenLat = 16;
        constexpr int kMasterLat = 8;
        MegaDelayProcessor p;
        p.prepareToPlay (kSr, kBlock);
        p.setActiveTapCount (2);
        setBoolParam (p, "delayOff", true);
        setFloatParam (p, "feedback", 0.0f);
        setFloatParam (p, "mix", 1.0f);
        setBoolParam (p, "killDry", true);
        setFloatParam (p, "tap0gain", 1.0f);
        setFloatParam (p, "tap1gain", 1.0f);

        EXPECT_TRUE (p.getGlobalSlot (MegaDelayProcessor::kGlobalSlotOdd).loadPluginInstance (
            std::make_unique<DelayGainPlugin> ("OddLat", 0.5f, kOddLat), makeDesc ("OddLat"), kSr, kBlock, &p.getDeletionPool()));
        EXPECT_TRUE (p.getGlobalSlot (MegaDelayProcessor::kGlobalSlotEven).loadPluginInstance (
            std::make_unique<DelayGainPlugin> ("EvenLat", 0.5f, kEvenLat), makeDesc ("EvenLat"), kSr, kBlock, &p.getDeletionPool()));
        EXPECT_TRUE (p.getGlobalSlot (MegaDelayProcessor::kGlobalSlotMasterWet).loadPluginInstance (
            std::make_unique<DelayGainPlugin> ("MstrLat", 1.0f, kMasterLat), makeDesc ("MstrLat"), kSr, kBlock, &p.getDeletionPool()));

        p.syncReportedLatencyOnMessageThread();
        EXPECT_TRUE (p.getLatencySamples() == juce::jmax (kOddLat, kEvenLat) + kMasterLat);

        juce::MidiBuffer midi;
        int peakIdx = -1;
        float peakVal = 0.0f;
        for (int b = 0; b < 4; ++b)
        {
            juce::AudioBuffer<float> buf (2, kBlock);
            buf.clear();
            if (b == 1)
            {
                buf.setSample (0, 0, 0.8f);
                buf.setSample (1, 0, 0.8f);
            }
            if (b >= 2)
            {
                gRtHeapAllocCount = 0;
                gTrackRtHeapAllocs = true;
            }
            p.processBlock (buf, midi);
            if (b >= 2)
            {
                gTrackRtHeapAllocs = false;
                EXPECT_TRUE (gRtHeapAllocCount == 0);
            }
            for (int s = 0; s < kBlock; ++s)
            {
                const float v = std::abs (buf.getSample (0, s));
                if (v > peakVal)
                {
                    peakVal = v;
                    peakIdx = b * kBlock + s;
                }
            }
        }
        // Both T1 (64+8) and T2 (16+48+8) must arrive coherently at sample 128 + 72 = 200 with combined amp ~0.8!
        EXPECT_TRUE (peakIdx == 128 + kOddLat + kMasterLat);
        EXPECT_TRUE (peakVal > 0.65f);

        // Bypassing Odd removes kOddLat -> PDC drops to kEvenLat + kMasterLat
        setBoolParam (p, "oddInsertBypass", true);
        p.syncReportedLatencyOnMessageThread();
        EXPECT_TRUE (p.getLatencySamples() == kEvenLat + kMasterLat);

        for (int g = 0; g < MegaDelayProcessor::kNumGlobalSlots; ++g)
            p.clearPluginOnGlobalSlot (g);
    }
}

void testV114ProductionReadinessAndDspPolish()
{
    constexpr double kSr = 48000.0;
    constexpr int kBlock = 128;

    // 1. Missing-plugin state preservation across 2 full save/reload cycles + tap swap + clear
    {
        MegaDelayProcessor p1;
        p1.prepareToPlay (kSr, kBlock);

        juce::PluginDescription fakeTapDesc;
        fakeTapDesc.name = "GhostDelayFX";
        fakeTapDesc.pluginFormatName = "VST3";
        fakeTapDesc.manufacturerName = "UnavailableAudio";
        fakeTapDesc.fileOrIdentifier = "/nonexistent/GhostDelayFX.vst3";
        fakeTapDesc.uniqueId = 0x12345678;
        const char kPayload[] = "PRESERVED_TAP_STATE_BYTES_12345";
        juce::MemoryBlock tapPayload (kPayload, sizeof (kPayload));
        p1.getSlot (0).setMissingPlugin (fakeTapDesc, &tapPayload, &p1.getDeletionPool());
        EXPECT_TRUE (p1.getSlot (0).isMissing());
        EXPECT_TRUE (! p1.getSlot (0).hasInstance());
        EXPECT_TRUE (p1.getSlot (0).getMissingPluginName() == "GhostDelayFX");

        juce::PluginDescription fakeOddDesc;
        fakeOddDesc.name = "GhostOddBus";
        fakeOddDesc.pluginFormatName = "VST3";
        fakeOddDesc.fileOrIdentifier = "/nonexistent/GhostOddBus.vst3";
        const char kOddPayload[] = "PRESERVED_ODD_STATE_67890";
        juce::MemoryBlock oddPayload (kOddPayload, sizeof (kOddPayload));
        p1.getGlobalSlot (MegaDelayProcessor::kGlobalSlotOdd).setMissingPlugin (fakeOddDesc, &oddPayload, &p1.getDeletionPool());
        EXPECT_TRUE (p1.getGlobalSlot (MegaDelayProcessor::kGlobalSlotOdd).isMissing());
        EXPECT_TRUE (p1.hasActiveGlobalInserts());

        // Cycle 1: serialize -> load into p2 (plugin missing on machine!) -> must preserve state
        juce::MemoryBlock saved1;
        p1.getStateInformation (saved1);

        MegaDelayProcessor p2;
        p2.prepareToPlay (kSr, kBlock);
        p2.setStateInformation (saved1.getData(), static_cast<int> (saved1.getSize()));
        EXPECT_TRUE (p2.getSlot (0).isMissing());
        EXPECT_TRUE (p2.getSlot (0).getMissingPluginName() == "GhostDelayFX");
        EXPECT_TRUE (p2.getGlobalSlot (MegaDelayProcessor::kGlobalSlotOdd).isMissing());
        EXPECT_TRUE (p2.getGlobalSlot (MegaDelayProcessor::kGlobalSlotOdd).getMissingPluginName() == "GhostOddBus");

        // Cycle 2: re-save from p2 -> verify exact bytes preserved!
        juce::MemoryBlock saved2;
        p2.getStateInformation (saved2);
        juce::PluginDescription outDesc;
        juce::MemoryBlock outChunk;
        EXPECT_TRUE (p2.getSlot (0).getState (outDesc, outChunk));
        EXPECT_TRUE (outDesc.name == "GhostDelayFX");
        EXPECT_TRUE (outChunk == tapPayload);

        // Swap tap 0 <-> tap 1 moves missing state cleanly; clear removes it
        p2.swapTapStrips (0, 1);
        EXPECT_TRUE (! p2.getSlot (0).isMissing());
        EXPECT_TRUE (p2.getSlot (1).isMissing());
        p2.clearPluginOnTap (1);
        EXPECT_TRUE (! p2.getSlot (1).isMissing());
    }

    // 2. Output Trim (outGainDb), stereo I/O peak meters, and CLAP modulatable count
    {
        MegaDelayProcessor p;
        p.prepareToPlay (kSr, kBlock);
        setFloatParam (p, "mix", 0.0f);
        setFloatParam (p, "outGainDb", -6.0f);
        EXPECT_TRUE (p.hasActiveToneSettings());

        juce::MidiBuffer midi;
        float outRms = 0.0f;
        for (int b = 0; b < 24; ++b)
        {
            juce::AudioBuffer<float> buf (2, kBlock);
            for (int s = 0; s < kBlock; ++s)
            {
                const float ph = static_cast<float> (b * kBlock + s) * 0.08f;
                buf.setSample (0, s, 0.5f * std::sin (ph));
                buf.setSample (1, s, 0.25f * std::sin (ph));
            }
            p.processBlock (buf, midi);
            if (b >= 16)
            {
                for (int s = 0; s < kBlock; ++s)
                    outRms += buf.getSample (0, s) * buf.getSample (0, s);
            }
        }
        outRms = std::sqrt (outRms / static_cast<float> (8 * kBlock));
        const float expectedRms = 0.5f * 0.7071f * juce::Decibels::decibelsToGain (-6.0f);
        EXPECT_TRUE (std::abs (outRms - expectedRms) < 0.025f);

        const auto inPk = p.consumeInputPeaksLinear();
        const auto outPk = p.consumeOutputPeaksLinear();
        EXPECT_TRUE (inPk.first > 0.45f && inPk.second > 0.20f && inPk.first > inPk.second * 1.5f);
        EXPECT_TRUE (outPk.first > 0.20f && outPk.first < 0.30f);

        // Verify outGainDb is CLAP-modulatable
        auto* outMod = dynamic_cast<ClapModAudioParameterFloat*> (p.getAPVTS().getParameter ("outGainDb"));
        EXPECT_TRUE (outMod != nullptr);
    }

    // 3. HQ 2x Fuzz parallel dry alignment (no comb drop at 4 kHz with 50% fuzz blend)
    {
        auto measureRms4k = [] (bool hq) -> float
        {
            MegaDelayProcessor p;
            p.prepareToPlay (kSr, kBlock);
            setFloatParam (p, "mix", 0.0f);
            setFloatParam (p, "masterFuzz", 0.50f);
            setBoolParam (p, "hqMode", hq);
            juce::MidiBuffer midi;
            double sumSq = 0.0;
            const double w = juce::MathConstants<double>::twoPi * 4000.0 / kSr;
            for (int b = 0; b < 16; ++b)
            {
                juce::AudioBuffer<float> buf (2, kBlock);
                for (int s = 0; s < kBlock; ++s)
                {
                    const float x = 0.35f * static_cast<float> (std::sin (w * static_cast<double> (b * kBlock + s)));
                    buf.setSample (0, s, x);
                    buf.setSample (1, s, x);
                }
                p.processBlock (buf, midi);
                if (b >= 6)
                    for (int s = 0; s < kBlock; ++s)
                        sumSq += static_cast<double> (buf.getSample (0, s)) * static_cast<double> (buf.getSample (0, s));
            }
            return static_cast<float> (std::sqrt (sumSq / static_cast<double> (10 * kBlock)));
        };
        const float rms1x = measureRms4k (false);
        const float rms2x = measureRms4k (true);
        EXPECT_TRUE (std::isfinite (rms2x) && rms2x > rms1x * 0.85f && rms2x < rms1x * 1.15f);
    }

    // 4. Zipper-free resonant 24 dB SVF sweep (continuous cutoff ramp with res = 0.85)
    {
        InlineStereoTptSvf s1, s2;
        s1.prepare (kSr);
        s2.prepare (kSr);
        s1.setParams (300.0f, 5.5f);
        s2.setParams (300.0f, 7.2f);
        float maxBoundaryJump = 0.0f;
        float prevSample = 0.0f;
        const double w = juce::MathConstants<double>::twoPi * 440.0 / kSr;
        for (int b = 0; b < 32; ++b)
        {
            const float fc = 300.0f * std::pow (12.0f, static_cast<float> (b) / 31.0f);
            s1.setParams (fc, 5.5f);
            s2.setParams (fc, 7.2f);
            float bufL[kBlock], bufR[kBlock];
            for (int s = 0; s < kBlock; ++s)
            {
                const float x = 0.25f * static_cast<float> (std::sin (w * static_cast<double> (b * kBlock + s)));
                bufL[s] = x;
                bufR[s] = x;
            }
            s1.processCascadedSaturatedMode (s2, bufL, bufR, kBlock, 0, 1.55f, true);
            if (b > 2)
                maxBoundaryJump = juce::jmax (maxBoundaryJump, std::abs (bufL[0] - prevSample));
            for (int s = 0; s < kBlock; ++s)
                EXPECT_TRUE (std::isfinite (bufL[s]) && std::abs (bufL[s]) < 4.0f);
            prevSample = bufL[kBlock - 1];
        }
        EXPECT_TRUE (maxBoundaryJump < 0.35f);
    }

    // 5. C1-smooth cosine tap pan law (exact center unity, exact hard-pan isolation, -3 dB at +0.5)
    {
        Layer3TapStrip tap;
        tap.prepare (kSr, kBlock);
        auto measurePan = [&] (float panVal) -> std::pair<float, float>
        {
            tap.reset();
            juce::AudioBuffer<float> buf (2, kBlock);
            juce::MidiBuffer m;
            for (int b = 0; b < 6; ++b)
            {
                for (int s = 0; s < kBlock; ++s)
                {
                    buf.setSample (0, s, 0.5f);
                    buf.setSample (1, s, 0.5f);
                }
                tap.processBlock (buf, m, nullptr, false, 20.0f, 20000.0f, false, panVal, 1.0f, false, false);
            }
            return { std::abs (buf.getSample (0, kBlock - 1)), std::abs (buf.getSample (1, kBlock - 1)) };
        };
        const auto p0 = measurePan (0.0f);
        const auto pHalf = measurePan (0.5f);
        const auto pR = measurePan (1.0f);
        const auto pL = measurePan (-1.0f);
        EXPECT_TRUE (std::abs (p0.first - 0.5f) < 1.0e-3f && std::abs (p0.second - 0.5f) < 1.0e-3f);
        EXPECT_TRUE (std::abs (pHalf.first - 0.5f * 0.70710678f) < 0.005f && std::abs (pHalf.second - 0.5f) < 1.0e-3f);
        EXPECT_TRUE (pR.first < 1.0e-5f && std::abs (pR.second - 0.5f) < 1.0e-3f);
        EXPECT_TRUE (std::abs (pL.first - 0.5f) < 1.0e-3f && pL.second < 1.0e-5f);
    }

    // 6. Init (Default) Patch, About & Licenses Callout audit, and zero-trademark guard across shipping strings
    {
        MegaDelayProcessor p;
        p.prepareToPlay (kSr, kBlock);
        p.loadPedalRig (3);
        p.setTapCustomName (0, "CustomTap");
        setFloatParam (p, "outGainDb", -9.0f);
        p.resetToInitPatch();
        EXPECT_TRUE (! p.hasActiveRig());
        EXPECT_TRUE (p.getTapCustomName (0).isEmpty());
        EXPECT_TRUE (! p.hasActiveToneSettings());

        MegaDelayEditor ed (p);
        auto about = ed.createAboutCalloutForTest();
        EXPECT_TRUE (about != nullptr);
        if (about != nullptr)
        {
            about->resized();
            juce::StringArray aboutLabels, aboutBtns;
            collectLabelsAndCheckControlsRecursive (*about, false, aboutLabels, aboutBtns);
            EXPECT_TRUE (aboutBtns.contains ("Presets Folder") && aboutBtns.contains ("Close"));
        }

        const juce::StringArray bannedBrands {
            "Strymon", "Chase Bliss", "Electro-Harmonix", "Walrus Audio", "Flower Pedals",
            "Keeley", "Old Blood Noise", "Eventide", "Meris", "Roland", "Binson",
            "Watkins", "Copicat", "Hologram", "Red Panda", "Empress", "Line 6",
            "TC Electronic", "Moogerfooger", "Korg", "Lexicon", "Dolby", "Abbey Road",
            "Echorec", "Memory Man", "Hazarai", "Meraki", "Rubberneck", "Satin"
        };
        auto checkClean = [&] (const juce::String& text)
        {
            for (const auto& brand : bannedBrands)
                EXPECT_TRUE (! text.containsIgnoreCase (brand));
        };
        for (int r = 0; r < PedalRigs::getBuiltInRigCount(); ++r)
        {
            const auto def = PedalRigs::getBuiltInRig (r);
            checkClean (def.name);
            checkClean (def.subtitle);
            for (int m = 0; m < MegaDelayProcessor::kNumRigMacros; ++m)
                checkClean (def.macros[static_cast<size_t> (m)].name);
        }
        for (int f = 0; f < p.getNumPrograms(); ++f)
            checkClean (p.getProgramName (f));
        for (auto* param : p.getParameters())
            if (param != nullptr)
                checkClean (param->getName (64));
    }

    // 7. Mono -> Stereo (1 in -> 2 out) bus layout + bypass passthrough
    {
        auto p = std::make_unique<MegaDelayProcessor>();
        juce::AudioProcessor::BusesLayout monoToStereo;
        monoToStereo.inputBuses.add (juce::AudioChannelSet::mono());
        monoToStereo.inputBuses.add (juce::AudioChannelSet::disabled());
        monoToStereo.outputBuses.add (juce::AudioChannelSet::stereo());
        EXPECT_TRUE (p->isBusesLayoutSupported (monoToStereo));
        EXPECT_TRUE (p->setBusesLayout (monoToStereo));

        juce::AudioProcessor::BusesLayout stereoToMono;
        stereoToMono.inputBuses.add (juce::AudioChannelSet::stereo());
        stereoToMono.inputBuses.add (juce::AudioChannelSet::disabled());
        stereoToMono.outputBuses.add (juce::AudioChannelSet::mono());
        EXPECT_TRUE (! p->isBusesLayoutSupported (stereoToMono));

        p->prepareToPlay (kSr, 128);
        setFloatParam (*p, "timeMs", 20.0f);
        setFloatParam (*p, "mix", 0.8f);
        p->setActiveTapCount (2);
        setFloatParam (*p, "tap0pan", -1.0f);
        setFloatParam (*p, "tap1pan", +1.0f);
        setChoiceParam (*p, "tap0subdiv", 2); // 1/16
        setChoiceParam (*p, "tap1subdiv", 5); // 1/8

        // Active 1->2 processing produces distinct stereo L/R channels from mono input
        juce::MidiBuffer midi;
        double diffEnergy = 0.0;
        for (int b = 0; b < 40; ++b)
        {
            juce::AudioBuffer<float> buf (2, 128);
            buf.clear();
            for (int s = 0; s < 128; ++s)
            {
                const float v = (b < 4) ? (0.4f * std::sin (0.14f * static_cast<float> (b * 128 + s))) : 0.0f;
                buf.setSample (0, s, v);
                buf.setSample (1, s, 0.0f); // host mono-in buffer leaves ch1 unused on input
            }
            p->processBlock (buf, midi);
            for (int s = 0; s < 128; ++s)
            {
                const float d = buf.getSample (0, s) - buf.getSample (1, s);
                diffEnergy += static_cast<double> (d * d);
            }
        }
        EXPECT_TRUE (diffEnergy > 1.0e-3);

        // Bypassed (trails off, PDC == 0) duplicates mono input cleanly to BOTH L and R
        setBoolParam (*p, "trails", false);
        juce::AudioBuffer<float> byp (2, 128);
        byp.clear();
        for (int s = 0; s < 128; ++s)
            byp.setSample (0, s, 0.35f * std::sin (0.1f * static_cast<float> (s)));
        p->processBlockBypassed (byp, midi);
        double maxErr = 0.0;
        for (int s = 0; s < 128; ++s)
            maxErr = juce::jmax (maxErr, static_cast<double> (std::abs (byp.getSample (0, s) - byp.getSample (1, s))));
        EXPECT_TRUE (maxErr < 1.0e-6 && byp.getMagnitude (1, 0, 128) > 0.3f);
    }

    // 8. Smooth WSOLA wraparound safety (forces grainWritePos wrap so wp < cand in findMatchFast)
    {
        auto p = std::make_unique<MegaDelayProcessor>();
        p->prepareToPlay (kSr, 128);
        p->setActiveTapCount (2);
        setFloatParam (*p, "timeMs", 25.0f);
        setFloatParam (*p, "mix", 1.0f);
        setChoiceParam (*p, "playheadPitchMode", 3); // Smooth WSOLA
        setChoiceParam (*p, "tap0pitch", 5);         // +7 semitones
        setChoiceParam (*p, "tap1pitch", 1);         // -7 semitones
        juce::MidiBuffer midi;
        // grainBufLen is >= 8192 samples (~64 blocks of 128); run 220 blocks (> 28000 samples) to guarantee >= 3 full wraps
        bool allFinite = true;
        double energy = 0.0;
        for (int b = 0; b < 220; ++b)
        {
            juce::AudioBuffer<float> buf (2, 128);
            for (int s = 0; s < 128; ++s)
            {
                const float v = 0.25f * std::sin (0.08f * static_cast<float> (b * 128 + s));
                buf.setSample (0, s, v);
                buf.setSample (1, s, v);
            }
            p->processBlock (buf, midi);
            for (int ch = 0; ch < 2; ++ch)
            {
                const float* rp = buf.getReadPointer (ch);
                for (int s = 0; s < 128; ++s)
                {
                    if (! std::isfinite (rp[s])) allFinite = false;
                    energy += static_cast<double> (rp[s] * rp[s]);
                }
            }
        }
        EXPECT_TRUE (allFinite && energy > 1.0);
    }

    // 9. Safe-Load Crash Guard (LoadCrashPedal.txt recovery + Shift safe-load preserving chunks)
    {
        auto pSrc = std::make_unique<MegaDelayProcessor>();
        pSrc->prepareToPlay (kSr, 128);

        juce::PluginDescription crashDesc;
        crashDesc.name = "CrashingVerb";
        crashDesc.pluginFormatName = "VST3";
        crashDesc.fileOrIdentifier = "/nonexistent/CrashingVerb.vst3";
        crashDesc.uniqueId = 424242;
        juce::MemoryBlock savedChunk;
        savedChunk.append ("CRASH_PRESERVED_STATE", 21);
        pSrc->getSlot (0).setMissingPlugin (crashDesc, &savedChunk, nullptr);

        juce::MemoryBlock stateBlob;
        pSrc->getStateInformation (stateBlob);

        const auto tmpPedal = juce::File::getSpecialLocation (juce::File::tempDirectory)
                                  .getChildFile ("md_test_crash_pedal_" + juce::Uuid().toString() + ".txt");
        tmpPedal.deleteFile();

        // Simulate leftover LoadCrashPedal.txt from a crashed previous DAW session
        auto p = std::make_unique<MegaDelayProcessor>();
        p->prepareToPlay (kSr, 128);
        p->setLoadCrashPedalOverrideForTest (tmpPedal);
        tmpPedal.replaceWithText (crashDesc.fileOrIdentifier);
        EXPECT_TRUE (tmpPedal.existsAsFile());

        p->setStateInformation (stateBlob.getData(), static_cast<int> (stateBlob.getSize()));
        EXPECT_TRUE (! tmpPedal.existsAsFile()); // stale pedal consumed and deleted
        EXPECT_TRUE (p->wasSafeLoadTriggered());
        EXPECT_TRUE (p->getSlot (0).isMissing());
        EXPECT_TRUE (p->getSlot (0).getMissingPluginName() == "CrashingVerb");

        // Verify full state chunk survived safe-load recovery
        juce::PluginDescription rtDesc;
        juce::MemoryBlock rtChunk;
        EXPECT_TRUE (p->getSlot (0).getState (rtDesc, rtChunk));
        EXPECT_TRUE (rtChunk == savedChunk);

        // Verify Shift Safe-Load mode also preserves chunk without instantiating
        auto p2 = std::make_unique<MegaDelayProcessor>();
        p2->prepareToPlay (kSr, 128);
        p2->setLoadCrashPedalOverrideForTest (tmpPedal);
        p2->setSafeLoadModeForTest (true);
        p2->setStateInformation (stateBlob.getData(), static_cast<int> (stateBlob.getSize()));
        EXPECT_TRUE (p2->wasSafeLoadTriggered());
        EXPECT_TRUE (p2->getSlot (0).isMissing());
        p2->setSafeLoadModeForTest (false);
        tmpPedal.deleteFile();
    }

    // 10. Analog L/R component tolerance (vintage Tape/FET adds subtle stereo width on mono input; Clean stays bit-identical)
    {
        auto measureLrDiff = [] (int preampModel, int dacModel) -> double
        {
            auto p = std::make_unique<MegaDelayProcessor>();
            p->prepareToPlay (kSr, 128);
            p->setActiveTapCount (2);
            setFloatParam (*p, "timeMs", 12.0f);
            setFloatParam (*p, "feedback", 0.0f);
            setFloatParam (*p, "mix", 1.0f);
            setChoiceParam (*p, "preampModel", preampModel);
            setFloatParam (*p, "preampDrive", preampModel > 0 ? 0.55f : 0.0f);
            setChoiceParam (*p, "dacModel", dacModel);
            setFloatParam (*p, "tap0pan", 0.0f);
            setFloatParam (*p, "tap1pan", 0.0f);
            juce::MidiBuffer midi;
            double diffSq = 0.0;
            for (int b = 0; b < 24; ++b)
            {
                juce::AudioBuffer<float> buf (2, 128);
                for (int s = 0; s < 128; ++s)
                {
                    const float v = 0.4f * std::sin (0.17f * static_cast<float> (b * 128 + s));
                    buf.setSample (0, s, v);
                    buf.setSample (1, s, v);
                }
                p->processBlock (buf, midi);
                for (int s = 0; s < 128; ++s)
                {
                    const float d = buf.getSample (0, s) - buf.getSample (1, s);
                    diffSq += static_cast<double> (d * d);
                }
            }
            return diffSq;
        };
        const double cleanDiff = measureLrDiff (0, 0);
        const double tapeDiff  = measureLrDiff (1, 1); // FET + Tape
        EXPECT_TRUE (cleanDiff < 1.0e-7);
        EXPECT_TRUE (tapeDiff > 1.0e-3 && tapeDiff < 2.0);
    }
}

MD_TEST_NOINLINE static void runAuditRigsCommand()
{
        auto runSignal = [] (MegaDelayProcessor& p, bool wetOnly, double& outRmsDb, double& outPeakDb, double& outTailEndDb, float& outMaxGrDb, bool& outFinite)
        {
            p.prepareToPlay (48000.0, 128);
            if (wetOnly)
            {
                setFloatParam (p, "mix", 1.0f);
                setBoolParam (p, "killDry", true);
            }
            juce::MidiBuffer midi;
            const int activeBlocks = 900; // ~2.4 s
            const int tailBlocks   = 450; // ~1.2 s
            double sumSq = 0.0;
            double tailSq = 0.0;
            int tailCount = 0;
            float peak = 0.0f;
            float maxGr = 0.0f;
            outFinite = true;
            for (int b = 0; b < activeBlocks + tailBlocks; ++b)
            {
                juce::AudioBuffer<float> buf (2, 128);
                for (int s = 0; s < 128; ++s)
                {
                    const int idx = b * 128 + s;
                    float v = 0.0f;
                    if (b < activeBlocks)
                    {
                        const int phaseInCycle = idx % 14400; // 300 ms burst interval
                        if (phaseInCycle < 2880)              // 60 ms burst
                        {
                            const float env = std::sin (juce::MathConstants<float>::pi * static_cast<float> (phaseInCycle) / 2880.0f);
                            const float t = static_cast<float> (idx) / 48000.0f;
                            const float chord = 0.35f * std::sin (2.0f * juce::MathConstants<float>::pi * 220.0f * t)
                                              + 0.28f * std::sin (2.0f * juce::MathConstants<float>::pi * 329.63f * t)
                                              + 0.22f * std::sin (2.0f * juce::MathConstants<float>::pi * 554.37f * t)
                                              + 0.15f * std::sin (2.0f * juce::MathConstants<float>::pi * 880.0f * t);
                            v = 0.36f * env * chord;
                        }
                    }
                    buf.setSample (0, s, v);
                    buf.setSample (1, s, v);
                }
                p.processBlock (buf, midi);
                maxGr = juce::jmax (maxGr, p.consumeGainReductionDb());
                for (int ch = 0; ch < 2; ++ch)
                {
                    const auto* rd = buf.getReadPointer (ch);
                    for (int s = 0; s < 128; ++s)
                    {
                        const float x = rd[s];
                        if (! std::isfinite (x)) outFinite = false;
                        const float ax = std::abs (x);
                        if (ax > peak) peak = ax;
                        sumSq += static_cast<double> (x) * static_cast<double> (x);
                        if (b >= activeBlocks + tailBlocks - 94)
                        {
                            tailSq += static_cast<double> (x) * static_cast<double> (x);
                            ++tailCount;
                        }
                    }
                }
            }
            const double totalSamples = static_cast<double> ((activeBlocks + tailBlocks) * 128 * 2);
            outRmsDb = 20.0 * std::log10 (std::max (1.0e-7, std::sqrt (sumSq / totalSamples)));
            outPeakDb = 20.0 * std::log10 (std::max (1.0e-7, static_cast<double> (peak)));
            outTailEndDb = 20.0 * std::log10 (std::max (1.0e-7, std::sqrt (tailSq / std::max (1, tailCount))));
            outMaxGrDb = maxGr;
        };

        MegaDelayProcessor probe;
        const int nRigs = probe.getNumPedalRigs();
        std::cout << "Idx | Name | MixRMS | WetRMS | Peak | TailEnd | LimGR | MacroOK\n";
        for (int r = 0; r < nRigs; ++r)
        {
            double mixRms = 0.0, mixPeak = 0.0, mixTail = 0.0;
            float mixGr = 0.0f;
            bool finMix = true;
            {
                MegaDelayProcessor p;
                p.loadPedalRig (r);
                runSignal (p, false, mixRms, mixPeak, mixTail, mixGr, finMix);
            }
            double wetRms = 0.0, wetPeak = 0.0, wetTail = 0.0;
            float wetGr = 0.0f;
            bool finWet = true;
            {
                MegaDelayProcessor p;
                p.loadPedalRig (r);
                runSignal (p, true, wetRms, wetPeak, wetTail, wetGr, finWet);
            }
            bool macroOk = true;
            {
                MegaDelayProcessor p;
                p.prepareToPlay (48000.0, 128);
                p.loadPedalRig (r);
                const auto def = p.getPedalRigDefinition (r);
                juce::MidiBuffer midi;
                for (int m = 0; m < MegaDelayProcessor::kNumRigMacros; ++m)
                {
                    const auto mid = "rigMacro" + juce::String (m);
                    setFloatParam (p, mid, 0.0f);
                    p.pollRigMacroAutomation();
                    std::vector<float> vals0;
                    for (const auto& t : def.macros[static_cast<size_t> (m)].targets)
                    {
                        const auto pid = t.paramId.startsWith ("tap*") ? ("tap0" + t.paramId.substring (4)) : t.paramId;
                        if (auto* rp = p.getAPVTS().getRawParameterValue (pid))
                            vals0.push_back (rp->load());
                    }
                    setFloatParam (p, mid, 1.0f);
                    p.pollRigMacroAutomation();
                    bool moved = false;
                    size_t vi = 0;
                    for (const auto& t : def.macros[static_cast<size_t> (m)].targets)
                    {
                        const auto pid = t.paramId.startsWith ("tap*") ? ("tap0" + t.paramId.substring (4)) : t.paramId;
                        if (auto* rp = p.getAPVTS().getRawParameterValue (pid))
                        {
                            if (vi < vals0.size() && std::abs (rp->load() - vals0[vi]) > 1.0e-4f)
                                moved = true;
                            ++vi;
                        }
                        else
                            moved = true; // wildcard like tap*hiCutDarken / tap*panAlt / tap*revGrad
                    }
                    if (! moved && ! vals0.empty())
                        macroOk = false;
                    juce::AudioBuffer<float> buf (2, 128);
                    buf.clear();
                    for (int s = 0; s < 128; ++s) { buf.setSample (0, s, 0.25f); buf.setSample (1, s, 0.25f); }
                    p.processBlock (buf, midi);
                    for (int s = 0; s < 128; ++s)
                        if (! std::isfinite (buf.getSample (0, s)) || ! std::isfinite (buf.getSample (1, s)))
                            macroOk = false;
                }
            }
            std::printf ("%2d | %-26s | %6.1f | %6.1f | %5.1f | %7.1f | %5.1f | %s%s\n",
                         r, probe.getPedalRigName (r).toRawUTF8(),
                         mixRms, wetRms, mixPeak, mixTail, mixGr,
                         (finMix && finWet && macroOk) ? "OK" : "FAIL",
                         (! finMix || ! finWet) ? " NAN" : (! macroOk ? " MACRO" : ""));
        }
}

MD_TEST_NOINLINE static void runBenchCpuCommand()
{
        auto benchScenario = [] (const char* label, int blkSize, std::function<void (MegaDelayProcessor&)> setup)
        {
            MegaDelayProcessor p;
            p.prepareToPlay (48000.0, blkSize);
            setup (p);
            juce::MidiBuffer midi;
            juce::AudioBuffer<float> buf (2, blkSize);
            // Warmup 100 blocks
            for (int b = 0; b < 100; ++b)
            {
                for (int s = 0; s < blkSize; ++s)
                {
                    const float v = 0.25f * std::sin (0.09f * static_cast<float> (b * blkSize + s));
                    buf.setSample (0, s, v);
                    buf.setSample (1, s, v);
                }
                p.processBlock (buf, midi);
            }
            const int blocks = 480000 / blkSize; // 10.0 seconds @ 48kHz
            const double budgetUs = (static_cast<double> (blkSize) / 48000.0) * 1.0e6;
            double maxBlockUs = 0.0;
            int maxBlockIdx = -1;
            std::vector<double> blockUs;
            blockUs.reserve (static_cast<size_t> (blocks));
            const auto t0 = std::chrono::steady_clock::now();
            for (int b = 0; b < blocks; ++b)
            {
                for (int s = 0; s < blkSize; ++s)
                {
                    const float v = 0.25f * std::sin (0.09f * static_cast<float> (b * blkSize + s));
                    buf.setSample (0, s, v);
                    buf.setSample (1, s, v);
                }
                const auto b0 = std::chrono::steady_clock::now();
                p.processBlock (buf, midi);
                const double us = std::chrono::duration<double, std::micro> (std::chrono::steady_clock::now() - b0).count();
                blockUs.push_back (us);
                if (us > maxBlockUs) { maxBlockUs = us; maxBlockIdx = b; }
            }
            const double totalMs = std::chrono::duration<double, std::milli> (std::chrono::steady_clock::now() - t0).count();
            const double cpuPct = (totalMs / 10000.0) * 100.0;
            std::sort (blockUs.begin(), blockUs.end());
            const double p99 = blockUs.empty() ? 0.0 : blockUs[static_cast<size_t> (0.99 * static_cast<double> (blockUs.size() - 1))];
            std::printf ("%-36s [%3d] | total=%7.1f ms / 10000 ms | CPU=%5.2f%% | p99=%6.1f us | maxBlock=%6.1f us @%d (budget %4.0f us)\n",
                         label, blkSize, totalMs, cpuPct, p99, maxBlockUs, maxBlockIdx, budgetUs);
        };

        auto setupClean = [] (MegaDelayProcessor& p) {
            p.setActiveTapCount (4);
            setFloatParam (p, "feedback", 0.45f);
        };
        auto setupZoneAB = [] (MegaDelayProcessor& p) {
            p.setActiveTapCount (16);
            setFloatParam (p, "feedback", 0.55f);
            setBoolParam (p, "fbAllTaps", true);
            setChoiceParam (p, "preampModel", 1);
            setFloatParam (p, "preampDrive", 0.5f);
            setChoiceParam (p, "dacModel", 2);
            setFloatParam (p, "clockModDepth", 0.45f);
            setFloatParam (p, "echoDensity", 0.6f);
            setFloatParam (p, "octUp1Mix", 0.35f);
            setFloatParam (p, "slurmAmt", 0.45f);
            for (int i = 0; i < 16; ++i)
            {
                setChoiceParam (p, "tap" + juce::String (i) + "fltMode", 1);
                setFloatParam (p, "tap" + juce::String (i) + "res", 0.4f);
                setFloatParam (p, "tap" + juce::String (i) + "disp", 0.5f);
                setFloatParam (p, "tap" + juce::String (i) + "attack", 0.35f);
                setChoiceParam (p, "tap" + juce::String (i) + "pitch", (i % 2 == 0) ? 6 : 3);
                setBoolParam (p, "tap" + juce::String (i) + "reverse", (i % 3 == 0));
            }
        };
        auto setupWorstCase = [] (MegaDelayProcessor& p) {
            p.setActiveTapCount (16);
            setFloatParam (p, "feedback", 0.55f);
            setBoolParam (p, "fbAllTaps", true);
            setChoiceParam (p, "preampModel", 2);
            setFloatParam (p, "preampDrive", 0.55f);
            setChoiceParam (p, "dacModel", 3);
            setFloatParam (p, "clockModDepth", 0.5f);
            setFloatParam (p, "tapeDropouts", 0.35f);
            setFloatParam (p, "tapeDust", 0.25f);
            setFloatParam (p, "echoDensity", 0.6f);
            setFloatParam (p, "octUp1Mix", 0.35f);
            setFloatParam (p, "slurmAmt", 0.45f);
            setChoiceParam (p, "playheadPitchMode", 1); // Eltro
            setChoiceParam (p, "cooperMode", 4);
            setFloatParam (p, "cooperMix", 0.45f);
            setBoolParam (p, "adtEnable", true);
            setChoiceParam (p, "satinIps", 3);
            setBoolParam (p, "satinDolbyA", true);
            setFloatParam (p, "microLoopMix", 0.35f);
            setChoiceParam (p, "slicerMode", 2);
            setFloatParam (p, "slicerDepth", 0.4f);
            setFloatParam (p, "echorecSwellAmt", 0.4f);
            setFloatParam (p, "masterFuzz", 0.35f);
            setChoiceParam (p, "combMode", 2); // Modal
            setFloatParam (p, "combMix", 0.4f);
            setChoiceParam (p, "bbdStages", 3);
            setChoiceParam (p, "springMode", 2);
            setFloatParam (p, "springAmt", 0.4f);
            setFloatParam (p, "overdubWear", 0.35f);
            setFloatParam (p, "chromaAmt", 0.35f);
            setChoiceParam (p, "tapPitchResMode", 3); // Comb
            setFloatParam (p, "tapPitchResMix", 0.4f);
            setFloatParam (p, "portal0Lvl", 0.35f);
            setFloatParam (p, "portal1Lvl", 0.3f);
            setFloatParam (p, "portal2Lvl", 0.25f);
            setFloatParam (p, "fbGateThreshDb", -48.0f);
            setFloatParam (p, "fbReturnDelayMs", 45.0f);
            for (int i = 0; i < 16; ++i)
            {
                setChoiceParam (p, "tap" + juce::String (i) + "fltMode", 1);
                setFloatParam (p, "tap" + juce::String (i) + "res", 0.4f);
                setFloatParam (p, "tap" + juce::String (i) + "disp", 0.5f);
                setFloatParam (p, "tap" + juce::String (i) + "attack", 0.35f);
                setChoiceParam (p, "tap" + juce::String (i) + "pitch", (i % 2 == 0) ? 6 : 3);
                setBoolParam (p, "tap" + juce::String (i) + "reverse", (i % 3 == 0));
            }
        };

        auto setupHqFidelity = [] (MegaDelayProcessor& p)
        {
            p.setActiveTapCount (8);
            setFloatParam (p, "timeMs", 380.0f);
            setFloatParam (p, "feedback", 0.55f);
            setBoolParam (p, "fbAllTaps", true);
            setBoolParam (p, "hqMode", true);
            setChoiceParam (p, "preampModel", 3);
            setFloatParam (p, "preampDrive", 0.70f);
            setChoiceParam (p, "dacModel", 1); // Dynamic Tape
            setFloatParam (p, "echoDensity", 0.70f);
            setFloatParam (p, "octUp1Mix", 0.35f);
            setChoiceParam (p, "playheadPitchMode", 3); // Smooth 4-grain
            setFloatParam (p, "bassMonoHz", 160.0f);
            setFloatParam (p, "duck", 0.45f);
            setBoolParam (p, "duckMidFocus", true);
            setChoiceParam (p, "springMode", 2);
            setFloatParam (p, "springAmt", 0.40f);
            setFloatParam (p, "masterFuzz", 0.30f);
            for (int i = 0; i < 8; ++i)
            {
                setChoiceParam (p, "tap" + juce::String (i) + "fltMode", 1);
                setFloatParam (p, "tap" + juce::String (i) + "res", 0.45f);
                setChoiceParam (p, "tap" + juce::String (i) + "pitch", (i % 2 == 0) ? 6 : 3);
            }
        };

        for (int bs : { 128, 64, 32 })
        {
            benchScenario ("Baseline 4-tap clean", bs, setupClean);
            benchScenario ("16-tap full Zone A+B", bs, setupZoneAB);
            benchScenario ("8-tap v1.13 HQ 2x + FDN + Smooth", bs, setupHqFidelity);
            benchScenario ("16-tap worst-case Zone A+B+C ALL ON", bs, setupWorstCase);
        }
}

MD_TEST_NOINLINE static void runSnapshotsCommand (const juce::File& outDir)
{
        outDir.createDirectory();

        MegaDelayProcessor pRow;
        pRow.prepareToPlay (48000.0, 256);
        pRow.setTapCustomName (0, "Tape Echo");
        pRow.setTapSerialBlendParam (1, 1.0f);
        pRow.setTapSerialBlendParam (2, 1.0f);
        setBoolParam (pRow, "trails", true);
        setBoolParam (pRow, "tap3mute", true);
        {
            juce::MidiBuffer m;
            for (int b = 0; b < 80; ++b)
            {
                juce::AudioBuffer<float> sig (2, 256);
                for (int s = 0; s < 256; ++s)
                {
                    const float v = (b < 24) ? (0.75f * std::sin (0.16f * static_cast<float> (b * 256 + s))) : 0.0f;
                    sig.setSample (0, s, v);
                    sig.setSample (1, s, v);
                }
                pRow.processBlock (sig, m);
            }
        }
        MegaDelayEditor edRow (pRow);
        // Toggle FX ON for Tap 1 so screenshot shows both FX bay (Tap 1) and Delay/Ø/M/S bay (Taps 2..8)
        for (int i = 0; i < edRow.getNumChildComponents(); ++i)
            if (auto* vp = dynamic_cast<juce::Viewport*> (edRow.getChildComponent (i)))
                if (auto* cont = vp->getViewedComponent())
                    if (cont->getNumChildComponents() > 0)
                        for (int c = 0; c < cont->getChildComponent (0)->getNumChildComponents(); ++c)
                            if (auto* b = dynamic_cast<juce::TextButton*> (cont->getChildComponent (0)->getChildComponent (c)))
                                if (b->getButtonText() == "FX" && b->onClick)
                                    b->onClick();
        if (auto* tl = findTimelineChild (edRow))
            tl->advanceMeters (1.0f / 30.0f);
        auto imgRow = edRow.createComponentSnapshot (edRow.getLocalBounds(), true, 2.0f);
        juce::PNGImageFormat png;
        const auto rowFile = outDir.getChildFile ("editor_rows.png");
        rowFile.deleteFile();
        if (auto s = rowFile.createOutputStream())
            png.writeImageToStream (imgRow, *s);

        pRow.setStackVerticalPref (false);
        pRow.setActiveTapCount (4);
        MegaDelayEditor edCol (pRow);
        // Toggle FX ON for Col 2 so screenshot shows both Delay bay (Col 1) and FX bay (Col 2), rotary knobs + primary DB fader
        for (int i = 0; i < edCol.getNumChildComponents(); ++i)
            if (auto* vp = dynamic_cast<juce::Viewport*> (edCol.getChildComponent (i)))
                if (auto* cont = vp->getViewedComponent())
                    if (cont->getNumChildComponents() > 1)
                        for (int c = 0; c < cont->getChildComponent (1)->getNumChildComponents(); ++c)
                            if (auto* b = dynamic_cast<juce::TextButton*> (cont->getChildComponent (1)->getChildComponent (c)))
                                if (b->getButtonText() == "FX" && b->onClick)
                                    b->onClick();
        auto imgCol = edCol.createComponentSnapshot (edCol.getLocalBounds(), true, 2.0f);
        const auto colFile = outDir.getChildFile ("editor_cols.png");
        colFile.deleteFile();
        if (auto s = colFile.createOutputStream())
            png.writeImageToStream (imgCol, *s);

        // 8-tap all-parallel schematic snapshot (with live audio pulse on Tap 1)
        MegaDelayProcessor pPar8;
        pPar8.prepareToPlay (48000.0, 256);
        {
            juce::MidiBuffer m;
            for (int b = 0; b < 32; ++b)
            {
                juce::AudioBuffer<float> sig (2, 256);
                if (b == 0)
                {
                    for (int s = 0; s < 256; ++s)
                    {
                        const float v = 0.8f * std::sin (0.15f * static_cast<float> (s));
                        sig.setSample (0, s, v);
                        sig.setSample (1, s, v);
                    }
                }
                else
                {
                    sig.clear();
                }
                pPar8.processBlock (sig, m);
            }
        }
        MegaDelayEditor edPar8 (pPar8);
        edPar8.toggleRoutingView();
        for (int i = 0; i < edPar8.getNumChildComponents(); ++i)
            if (auto* rd = dynamic_cast<RoutingDiagram*> (edPar8.getChildComponent (i)))
                rd->advancePlayhead (1.0f / 30.0f);
        auto imgPar8 = edPar8.createComponentSnapshot (edPar8.getLocalBounds(), true, 2.0f);
        const auto par8File = outDir.getChildFile ("routing_parallel_8.png");
        par8File.deleteFile();
        if (auto s = par8File.createOutputStream())
            png.writeImageToStream (imgPar8, *s);

        setBoolParam (pRow, "tap3mute", false);
        setBoolParam (pRow, "tap4solo", false);
        pRow.setStackVerticalPref (true);
        pRow.setActiveTapCount (6);
        pRow.setTapCustomName (1, "Chorus");
        pRow.setTapCustomName (4, "Shimmer");
        pRow.setTapSerialBlendParam (4, 0.0f);
        pRow.setTapSerialBlendParam (5, 1.0f);
        MegaDelayEditor edRoute (pRow);
        edRoute.toggleRoutingView();
        auto imgSchem = edRoute.createComponentSnapshot (edRoute.getLocalBounds(), true, 2.0f);
        const auto schemFile = outDir.getChildFile ("routing_schematic.png");
        schemFile.deleteFile();
        if (auto s = schemFile.createOutputStream())
            png.writeImageToStream (imgSchem, *s);

        for (int i = 0; i < edRoute.getNumChildComponents(); ++i)
            if (auto* b = dynamic_cast<juce::Button*> (edRoute.getChildComponent (i)))
                if (dynamic_cast<juce::TextButton*> (b) == nullptr && b->onClick)
                    b->onClick();

        for (int i = 0; i < edPar8.getNumChildComponents(); ++i)
            if (auto* b = dynamic_cast<juce::Button*> (edPar8.getChildComponent (i)))
                if (dynamic_cast<juce::TextButton*> (b) == nullptr && b->onClick)
                    b->onClick();
        auto imgCirc8 = edPar8.createComponentSnapshot (edPar8.getLocalBounds(), true, 2.0f);
        const auto circ8File = outDir.getChildFile ("routing_circular_8.png");
        circ8File.deleteFile();
        if (auto s = circ8File.createOutputStream())
            png.writeImageToStream (imgCirc8, *s);

        auto imgCirc = edRoute.createComponentSnapshot (edRoute.getLocalBounds(), true, 2.0f);
        const auto circFile = outDir.getChildFile ("routing_circular.png");
        circFile.deleteFile();
        if (auto s = circFile.createOutputStream())
            png.writeImageToStream (imgCirc, *s);

        // 7-tap serial snake schematic snapshot (verifying generous vertical spacing between wrapped rows)
        MegaDelayProcessor pSnake7;
        pSnake7.setActiveTapCount (7);
        pSnake7.setAllTapsSerialBlend (1.0f);
        pSnake7.setTapCustomName (0, "Tape Echo");
        pSnake7.setTapCustomName (5, "Chorus");
        MegaDelayEditor edSnake7 (pSnake7);
        edSnake7.toggleRoutingView();
        auto imgSnake7 = edSnake7.createComponentSnapshot (edSnake7.getLocalBounds(), true, 2.0f);
        const auto snake7File = outDir.getChildFile ("routing_snake_7.png");
        snake7File.deleteFile();
        if (auto s = snake7File.createOutputStream())
            png.writeImageToStream (imgSnake7, *s);

        // Snapshot with Voice drawer open + Tap 1 FX & DSP expanded + FB All & Preset lit
        MegaDelayProcessor pVoice;
        pVoice.setCurrentProgram (6); // Reverse Shimmer
        pVoice.setActiveTapCount (6);
        pVoice.setTapCustomName (0, "Shimmer");
        pVoice.setTapCustomName (1, "Reverse 5th");
        pVoice.setFeedbackAllTaps (true);
        setChoiceParam (pVoice, "spacingMode", 1); // Golden
        setFloatParam (pVoice, "taper", -0.35f);
        setChoiceParam (pVoice, "preampModel", 1); // EP-3
        setFloatParam (pVoice, "preampDrive", 0.45f);
        setChoiceParam (pVoice, "dacModel", 1);    // Tape
        setFloatParam (pVoice, "duck", 0.30f);
        setBoolParam (pVoice, "fbComp", true);
        setBoolParam (pVoice, "tap0reverse", true);
        setChoiceParam (pVoice, "tap0pitch", 5);   // +7
        setChoiceParam (pVoice, "tap0fltMode", 1); // 24LP
        setFloatParam (pVoice, "tap0res", 0.42f);
        setFloatParam (pVoice, "tap0disp", 0.65f);
        setFloatParam (pVoice, "tap0attack", 0.55f);
        setFloatParam (pVoice, "tap1attack", 0.72f);
        setFloatParam (pVoice, "tap2disp", 0.80f);
        MegaDelayEditor edVoice (pVoice);
        pVoice.prepareToPlay (48000.0, 256);
        {
            juce::MidiBuffer m;
            for (int b = 0; b < 60; ++b)
            {
                juce::AudioBuffer<float> sig (2, 256);
                for (int s = 0; s < 256; ++s)
                {
                    const float v = (b < 20) ? (0.8f * std::sin (0.14f * static_cast<float> (b * 256 + s))) : 0.0f;
                    sig.setSample (0, s, v);
                    sig.setSample (1, s, v);
                }
                pVoice.processBlock (sig, m);
            }
        }
        if (auto* tl = findTimelineChild (edVoice))
            tl->advanceMeters (1.0f / 30.0f);
        edVoice.toggleVoiceDrawer();
        edVoice.refreshUiForTest();
        for (int i = 0; i < edVoice.getNumChildComponents(); ++i)
            if (auto* vp = dynamic_cast<juce::Viewport*> (edVoice.getChildComponent (i)))
                if (auto* cont = vp->getViewedComponent())
                    if (cont->getNumChildComponents() > 0)
                    {
                        auto* s0 = cont->getChildComponent (0);
                        for (int c = 0; c < s0->getNumChildComponents(); ++c)
                            if (auto* b = dynamic_cast<juce::TextButton*> (s0->getChildComponent (c)))
                                if (b->getButtonText() == "FX" && b->onClick)
                                    b->onClick();
                        for (int c = 0; c < s0->getNumChildComponents(); ++c)
                            if (auto* b = dynamic_cast<juce::TextButton*> (s0->getChildComponent (c)))
                                if (b->getButtonText() == "VOX" && b->onClick)
                                    b->onClick();
                    }
        auto imgVoice = edVoice.createComponentSnapshot (edVoice.getLocalBounds(), true, 2.0f);
        const auto voiceFile = outDir.getChildFile ("editor_voice_fx.png");
        voiceFile.deleteFile();
        if (auto s = voiceFile.createOutputStream())
            png.writeImageToStream (imgVoice, *s);

        // Stompbox Pedal Rig faceplate snapshot (Dual MN3005 BBD)
        MegaDelayProcessor pRig;
        const int bbdSnapIdx = findRigIndexByName (pRig, "Dual MN3005 BBD");
        const int oilSnapIdx = findRigIndexByName (pRig, "Dark Oil Can");
        pRig.loadPedalRig (bbdSnapIdx >= 0 ? bbdSnapIdx : 0);
        MegaDelayEditor edRig (pRig);
        edRig.setRigViewVisible (true);
        edRig.setSize (1120, 480);
        edRig.resized();
        auto imgRig = edRig.createComponentSnapshot (edRig.getLocalBounds(), true, 2.0f);
        const auto rigFile = outDir.getChildFile ("rig_faceplate.png");
        rigFile.deleteFile();
        if (auto s = rigFile.createOutputStream())
            png.writeImageToStream (imgRig, *s);

        // Second Pedal Rig faceplate snapshot (Dark Oil Can - Ancient Era)
        pRig.loadPedalRig (oilSnapIdx >= 0 ? oilSnapIdx : 0);
        edRig.refreshUiForTest();
        auto imgRigOil = edRig.createComponentSnapshot (edRig.getLocalBounds(), true, 2.0f);
        const auto rigOilFile = outDir.getChildFile ("rig_faceplate_oilcan.png");
        rigOilFile.deleteFile();
        if (auto s = rigOilFile.createOutputStream())
            png.writeImageToStream (imgRigOil, *s);

        // Consolidated Tone & Mod View snapshots (all 4 tabs: Core, Tape & Space, Mod & Pitch, Memory & Lab)
        {
            edVoice.setMainView (MegaDelayEditor::MainView::ToneAndMod);
            edVoice.setSize (1240, 680);
            static constexpr std::array<const char*, 4> kToneSnaps {
                "tone_mod_core.png", "tone_mod_tape_space.png", "tone_mod_mod_pitch.png", "tone_mod_memory_lab.png"
            };
            for (int t = 0; t < ToneModView::kNumTabs; ++t)
            {
                edVoice.setToneModTab (t);
                edVoice.resized();
                edVoice.refreshUiForTest();
                auto imgTab = edVoice.createComponentSnapshot (edVoice.getLocalBounds(), true, 2.0f);
                const auto f = outDir.getChildFile (kToneSnaps[static_cast<size_t> (t)]);
                f.deleteFile();
                if (auto s = f.createOutputStream())
                    png.writeImageToStream (imgTab, *s);
            }
            // Light Aluminum Tone & Mod Core snapshot
            edVoice.setToneModTab (0);
            edVoice.applyUiTheme (true, false);
            edVoice.resized();
            auto imgToneLight = edVoice.createComponentSnapshot (edVoice.getLocalBounds(), true, 2.0f);
            const auto tlFile = outDir.getChildFile ("tone_mod_core_light.png");
            tlFile.deleteFile();
            if (auto s = tlFile.createOutputStream())
                png.writeImageToStream (imgToneLight, *s);
            edVoice.applyUiTheme (false, false);
            edVoice.setMainView (MegaDelayEditor::MainView::TapsAndTape);
        }

        // Preset & Rig Browser snapshot
        if (auto browserSnap = edVoice.createPresetBrowserCalloutForTest())
        {
            browserSnap->resized();
            auto imgBrowser = browserSnap->createComponentSnapshot (browserSnap->getLocalBounds(), true, 2.0f);
            const auto browserFile = outDir.getChildFile ("preset_browser.png");
            browserFile.deleteFile();
            if (auto s = browserFile.createOutputStream())
                png.writeImageToStream (imgBrowser, *s);
        }

        // MIDI Map Callout snapshot
        {
            MegaDelayProcessor::MidiCcMapping ex;
            ex.ccNumber = 11; ex.targetId = "rigMacro0"; ex.minVal = 0.0f; ex.maxVal = 1.0f;
            pVoice.addOrUpdateMidiMapping (ex);
            MegaDelayProcessor::MidiCcMapping wp;
            wp.ccNumber = 64; wp.targetId = "__warp";
            pVoice.addOrUpdateMidiMapping (wp);
            if (auto midiSnap = edVoice.createMidiMapCalloutForTest())
            {
                midiSnap->resized();
                auto imgMidi = midiSnap->createComponentSnapshot (midiSnap->getLocalBounds(), true, 2.0f);
                const auto midiFile = outDir.getChildFile ("midi_map.png");
                midiFile.deleteFile();
                if (auto s = midiFile.createOutputStream())
                    png.writeImageToStream (imgMidi, *s);
            }
        }

        // Tap Voice & Per-Tap Modulator + Filter Curve snapshot
        {
            setChoiceParam (pVoice, "tap0modTarget", 1); // LPF
            setChoiceParam (pVoice, "tap0modWave", 0);   // Sine
            setFloatParam (pVoice, "tap0modRate", 1.8f);
            setFloatParam (pVoice, "tap0modDepth", 0.55f);
            setFloatParam (pVoice, "tap0hiCut", 3600.0f);
            setFloatParam (pVoice, "tap0loCut", 180.0f);
            setFloatParam (pVoice, "tap0res", 0.58f);
            if (auto tapVoiceSnap = edVoice.createTapVoiceCalloutForTest (0))
            {
                tapVoiceSnap->resized();
                auto imgTv = tapVoiceSnap->createComponentSnapshot (tapVoiceSnap->getLocalBounds(), true, 2.0f);
                const auto tvFile = outDir.getChildFile ("tap_voice_mod_filter.png");
                tvFile.deleteFile();
                if (auto s = tvFile.createOutputStream())
                    png.writeImageToStream (imgTv, *s);
            }
        }

        // Custom Rig Macro Editor snapshot
        {
            if (auto macroSnap = edRig.createRigMacroEditorCalloutForTest())
            {
                macroSnap->resized();
                auto imgMacro = macroSnap->createComponentSnapshot (macroSnap->getLocalBounds(), true, 2.0f);
                const auto macroFile = outDir.getChildFile ("rig_macro_editor.png");
                macroFile.deleteFile();
                if (auto s = macroFile.createOutputStream())
                    png.writeImageToStream (imgMacro, *s);
            }
        }

        // Braun Light Aluminum theme snapshots (Rack + Voice + VOX expanded, and Stompbox Rig)
        {
            edVoice.applyUiTheme (true, false);
            edVoice.resized();
            auto imgLightRack = edVoice.createComponentSnapshot (edVoice.getLocalBounds(), true, 2.0f);
            const auto lightRackFile = outDir.getChildFile ("editor_light_theme.png");
            lightRackFile.deleteFile();
            if (auto s = lightRackFile.createOutputStream())
                png.writeImageToStream (imgLightRack, *s);

            edRig.applyUiTheme (true, false);
            edRig.resized();
            auto imgLightRig = edRig.createComponentSnapshot (edRig.getLocalBounds(), true, 2.0f);
            const auto lightRigFile = outDir.getChildFile ("rig_light_theme.png");
            lightRigFile.deleteFile();
            if (auto s = lightRigFile.createOutputStream())
                png.writeImageToStream (imgLightRig, *s);

            edPar8.applyUiTheme (true, false);
            edPar8.resized();
            auto imgLightCirc = edPar8.createComponentSnapshot (edPar8.getLocalBounds(), true, 2.0f);
            const auto lightCircFile = outDir.getChildFile ("routing_circular_light.png");
            lightCircFile.deleteFile();
            if (auto s = lightCircFile.createOutputStream())
                png.writeImageToStream (imgLightCirc, *s);

            edPar8.applyUiTheme (false, false);
            edVoice.applyUiTheme (false, false);
            edRig.applyUiTheme (false, false);
        }
}

void testCurated64EraRigsAndLazyBuffersAndThreeViews()
{
    // 1. Verify exactly 64 curated rigs distributed 16 x 4 across Ancient, Vintage 80s, Modern, Avant-Garde
    {
        MegaDelayProcessor p;
        const auto eras = PedalRigs::getCategoryOrder();
        EXPECT_TRUE (eras.size() == 4);
        EXPECT_TRUE (eras[0] == "Ancient");
        EXPECT_TRUE (eras[1] == "Vintage 80s");
        EXPECT_TRUE (eras[2] == "Modern");
        EXPECT_TRUE (eras[3] == "Avant-Garde");
        EXPECT_TRUE (p.getNumPedalRigs() == 64);

        std::array<int, 4> counts { 0, 0, 0, 0 };
        for (int r = 0; r < 64; ++r)
        {
            const auto def = p.getPedalRigDefinition (r);
            EXPECT_TRUE (def.name.isNotEmpty());
            const int eraIdx = eras.indexOf (def.category);
            EXPECT_TRUE (eraIdx >= 0 && eraIdx < 4);
            if (eraIdx >= 0 && eraIdx < 4)
                counts[static_cast<size_t> (eraIdx)]++;
        }
        for (int e = 0; e < 4; ++e)
            EXPECT_TRUE (counts[static_cast<size_t> (e)] == 16);
    }

    // 2. Verify LazyAudioBuffer idle RAM == 0 bytes at 48 kHz & 96 kHz, and allocates cleanly off-thread when activated
    {
        MegaDelayProcessor p;
        p.prepareToPlay (96000.0, 128);
        EXPECT_TRUE (p.getLazyBufferBytes() == 0u);

        // Run silent + impulse blocks with default clean state: lazy buffers must stay 0 bytes and RT allocs == 0
        juce::MidiBuffer midi;
        juce::AudioBuffer<float> buf (2, 128);
        gRtHeapAllocCount = 0;
        gTrackRtHeapAllocs = true;
        for (int b = 0; b < 8; ++b)
        {
            buf.clear();
            if (b == 0) { buf.setSample (0, 0, 0.5f); buf.setSample (1, 0, 0.5f); }
            p.processBlock (buf, midi);
        }
        gTrackRtHeapAllocs = false;
        EXPECT_TRUE (gRtHeapAllocCount == 0);
        EXPECT_TRUE (p.getLazyBufferBytes() == 0u);

        // Activating Freeze + Karplus Comb + Spring Tank allocates ONLY those buffers off-thread
        setBoolParam (p, "freeze", true);
        setBoolParam (p, "combEnable", true);
        setChoiceParam (p, "springMode", 2);
        setFloatParam (p, "springAmt", 0.5f);
        const size_t afterActivate = p.getLazyBufferBytes();
        EXPECT_TRUE (afterActivate > 8u * 1024u * 1024u); // Freeze 8MB @ 96k + Comb + Spring

        // Processing with activated lazy buffers performs zero audio-thread heap allocations
        gRtHeapAllocCount = 0;
        gTrackRtHeapAllocs = true;
        for (int b = 0; b < 8; ++b)
        {
            buf.clear();
            buf.setSample (0, 0, 0.4f);
            buf.setSample (1, 0, 0.4f);
            p.processBlock (buf, midi);
        }
        gTrackRtHeapAllocs = false;
        EXPECT_TRUE (gRtHeapAllocCount == 0);
    }

    // 3. Verify 3-View Navigation (Faceplate | Taps & Tape | Tone & Mod) + live active-stage LEDs
    {
        MegaDelayProcessor p;
        p.prepareToPlay (48000.0, 128);
        MegaDelayEditor ed (p);
        EXPECT_TRUE (ed.getMainView() == MegaDelayEditor::MainView::TapsAndTape);

        ed.setMainView (MegaDelayEditor::MainView::Faceplate);
        EXPECT_TRUE (ed.isRigViewVisible());
        EXPECT_TRUE (! ed.isVoiceDrawerVisible());

        ed.setMainView (MegaDelayEditor::MainView::ToneAndMod);
        EXPECT_TRUE (ed.isVoiceDrawerVisible());
        EXPECT_TRUE (! ed.isRigViewVisible());

        for (int t = 0; t < ToneModView::kNumTabs; ++t)
        {
            ed.setToneModTab (t);
            EXPECT_TRUE (ed.getToneModTab() == t);
            ed.refreshUiForTest();
        }

        ed.setMainView (MegaDelayEditor::MainView::TapsAndTape);
        EXPECT_TRUE (ed.getMainView() == MegaDelayEditor::MainView::TapsAndTape);
    }
}

MD_TEST_NOINLINE static void invokeRegisteredTest (const char* name, void (*fn)())
{
    gCurrentTest = name;
    fn();
}

int main (int argc, char** argv)
{
#if defined(_WIN32)
    SetUnhandledExceptionFilter (winCrashFilter);
#endif
    juce::ScopedJuceInitialiser_GUI juceInit;

    if (argc >= 3 && juce::String (argv[1]) == "--export-rigs-json")
    {
        const juce::File outFile (argv[2]);
        juce::Array<juce::var> arr;
        const int count = PedalRigs::getBuiltInRigCount();
        for (int i = 0; i < count; ++i)
        {
            const auto def = PedalRigs::getBuiltInRig (i);
            auto* obj = new juce::DynamicObject();
            obj->setProperty ("id", i + 1);
            obj->setProperty ("name", def.name);
            obj->setProperty ("subtitle", def.subtitle);
            obj->setProperty ("category", def.category);
            obj->setProperty ("taps", def.numTaps);
            obj->setProperty ("timeMs", juce::roundToInt (def.defaultTimeMs));
            juce::Array<juce::var> macros;
            for (int m = 0; m < MegaDelayProcessor::kNumRigMacros; ++m)
                macros.add (def.macros[static_cast<size_t> (m)].name);
            obj->setProperty ("macros", macros);
            arr.add (juce::var (obj));
        }
        outFile.getParentDirectory().createDirectory();
        const bool ok = outFile.replaceWithText (juce::JSON::toString (juce::var (arr), true));
        std::cout << "Exported " << count << " rigs to " << outFile.getFullPathName() << std::endl;
        return ok ? 0 : 1;
    }

    if (argc >= 2 && juce::String (argv[1]) == "--audit-rigs")
    {
        runAuditRigsCommand();
        return 0;
    }

    if (argc >= 2 && juce::String (argv[1]) == "--bench-cpu")
    {
        runBenchCpuCommand();
        return 0;
    }

    struct TestEntry { const char* name; void (*fn)(); };
    static const TestEntry kTests[] = {
        { "testPerTapSerialRouting", testPerTapSerialRouting },
        { "testRemovedSyncAndInertParams", testRemovedSyncAndInertParams },
        { "testSafetyMeterHotAndNaN", testSafetyMeterHotAndNaN },
        { "testStateV2AndV1Migration", testStateV2AndV1Migration },
        { "testMultitapTimeline", testMultitapTimeline },
        { "testIdleViewsSkipRepaint", testIdleViewsSkipRepaint },
        { "testAuditFixes", testAuditFixes },
        { "testRemainingAuditFixes17To25", testRemainingAuditFixes17To25 },
        { "testCopicatBottomHeadsAndHeadTimeDrag", testCopicatBottomHeadsAndHeadTimeDrag },
        { "testEditorDynamicShrinkLinearSlidersAndLabels", testEditorDynamicShrinkLinearSlidersAndLabels },
        { "testNaNAndInfDoNotPoisonTapFilters", testNaNAndInfDoNotPoisonTapFilters },
        { "testTimelineDragThresholdAndGestures", testTimelineDragThresholdAndGestures },
        { "testRoutingViewToggleSchematicCircularAndInteraction", testRoutingViewToggleSchematicCircularAndInteraction },
        { "testFeedbackSourceAndZoneB", testFeedbackSourceAndZoneB },
        { "testVoiceDrawerAndPerTapFxUi", testVoiceDrawerAndPerTapFxUi },
        { "testFactoryPresetsAndUiMenu", testFactoryPresetsAndUiMenu },
        { "testMacroParameterPickerAndUserPresets", testMacroParameterPickerAndUserPresets },
        { "testFrequencyCrossoverAndStereoMatrix", testFrequencyCrossoverAndStereoMatrix },
        { "testGrooveSkewAndTapShaping", testGrooveSkewAndTapShaping },
        { "testLooperOverdubHalfReverseAndMorph", testLooperOverdubHalfReverseAndMorph },
        { "testEchoVerbDensityAndEraVoicing", testEchoVerbDensityAndEraVoicing },
        { "testUiPolishAndPresetSizeGuard", testUiPolishAndPresetSizeGuard },
        { "testZoneBCompleteAndCrashSafety", testZoneBCompleteAndCrashSafety },
        { "testZoneCWave1ClockDegradeAndSpectral", testZoneCWave1ClockDegradeAndSpectral },
        { "testPedalRigsAndStereoModPhase", testPedalRigsAndStereoModPhase },
        { "testZoneCPhysicsAndMemoryLab", testZoneCPhysicsAndMemoryLab },
        { "testZoneCMicroLoopSequencerAndRobots", testZoneCMicroLoopSequencerAndRobots },
        { "testZoneCCombCircuitAndPortals", testZoneCCombCircuitAndPortals },
        { "testRealTimeSafetyAndRigLoudnessBounds", testRealTimeSafetyAndRigLoudnessBounds },
        { "testExternalSidechainBus", testExternalSidechainBus },
        { "testAbCompareAndUndoRedo", testAbCompareAndUndoRedo },
        { "testMidiLearnAndExpressionMapping", testMidiLearnAndExpressionMapping },
        { "testPresetBrowserAndFavorites", testPresetBrowserAndFavorites },
        { "testV182ModVisualizersAndPolyMpe", testV182ModVisualizersAndPolyMpe },
        { "testV190WorkflowZoomTheme", testV190WorkflowZoomTheme },
        { "testV110AuditFixesAndDSeed", testV110AuditFixesAndDSeed },
        { "testPostV110DeepAuditFixes", testPostV110DeepAuditFixes },
        { "testV111ClapHostingDiscoveryAndRigs", testV111ClapHostingDiscoveryAndRigs },
        { "testV112ScannerGlobalSlotsClapModAndWorkflow", testV112ScannerGlobalSlotsClapModAndWorkflow },
        { "testV113SonicFidelityUpgrades", testV113SonicFidelityUpgrades },
        { "testOddEvenGlobalVstChannels", testOddEvenGlobalVstChannels },
        { "testV114ProductionReadinessAndDspPolish", testV114ProductionReadinessAndDspPolish },
        { "testCurated64EraRigsAndLazyBuffersAndThreeViews", testCurated64EraRigsAndLazyBuffersAndThreeViews },
        { "testV201AuditHardening", testV201AuditHardening },
        { "testV202PerfAndParityFixes", testV202PerfAndParityFixes },
        { "testProduction10kReadiness", testProduction10kReadiness }
    };
    for (const auto& t : kTests)
        invokeRegisteredTest (t.name, t.fn);
    gCurrentTest = "shutdown";

    if (argc >= 3 && juce::String (argv[1]) == "--snapshots")
        runSnapshotsCommand (juce::File (argv[2]));

    if (gFailures > 0)
    {
        std::cout << gFailures << " test assertion(s) failed." << std::endl;
        std::cerr << gFailures << " test assertion(s) failed." << std::endl;
        return 1;
    }

    std::cout << "All MegaDelayTests passed." << std::endl;
    return 0;
}
