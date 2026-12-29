#include "TestHarness.h"

void testZoneBCompleteAndCrashSafety()
{
    constexpr double kSr = 48000.0;
    juce::MidiBuffer midi;

    // 0. Crash safety: MegaDelayEditor startup & extreme/empty bounds resizing never crashes
    {
        MegaDelayProcessor proc;
        proc.prepareToPlay (kSr, 128);
        MegaDelayEditor ed (proc);
        ed.setBounds (0, 0, 0, 0);
        ed.resized();
        ed.setBounds (0, 0, 12, 12);
        ed.resized();
        ed.toggleVoiceDrawer();
        ed.setSize (580, 680);
        ed.setSize (1064, 720);
        ed.toggleRoutingView();
        ed.setSize (980, 560);
        ed.toggleRoutingView();
        EXPECT_TRUE (ed.getWidth() >= 580);
    }

    // 1. Issue #1: Scale-quantized harmony, multi-octave shimmer/anti-shimmer, micro-pitch RevPitch, tap clock rate, transient reverse
    {
        // Scale degree math
        EXPECT_TRUE (Layer3TapStrip::computeScaleDegreeSemitones (1, 0, 2) == 4);   // Major +2 = M3 (+4)
        EXPECT_TRUE (Layer3TapStrip::computeScaleDegreeSemitones (2, 0, 2) == 3);   // Minor +2 = m3 (+3)
        EXPECT_TRUE (Layer3TapStrip::computeScaleDegreeSemitones (1, 0, 4) == 7);   // Major +4 = P5 (+7)
        EXPECT_TRUE (Layer3TapStrip::computeScaleDegreeSemitones (1, 0, 7) == 12);  // Major +7 = +1 oct
        EXPECT_TRUE (Layer3TapStrip::computeScaleDegreeSemitones (1, 0, -7) == -12);// Major -7 = -1 oct
        EXPECT_TRUE (Layer3TapStrip::computeScaleDegreeSemitones (1, 0, -1) == -1); // Major -1 = leading tone
        EXPECT_TRUE (Layer3TapStrip::computeScaleDegreeSemitones (2, 0, -1) == -2); // Minor -1 = subtonic
        EXPECT_TRUE (Layer3TapStrip::computeScaleDegreeSemitones (5, 0, 3) == 6);   // Lydian +3 = #4 (+6)
        EXPECT_TRUE (Layer3TapStrip::computeScaleDegreeSemitones (4, 0, 1) == 1);   // Phrygian +1 = b2 (+1)
        EXPECT_TRUE (Layer3TapStrip::computeScaleDegreeSemitones (7, 0, 5) == 12);  // PentaM +5 = +1 oct

        // Per-tap clock mult/div (/4 = 4x delay, 4x = 0.25x delay)
        MegaDelayProcessor p;
        p.prepareToPlay (kSr, 128);
        p.setActiveTapCount (2);
        setFloatParam (p, "timeMs", 400.0f);
        setChoiceParam (p, "tap0subdiv", 8); // 1/4 = 400 ms
        setChoiceParam (p, "tap0clkRate", 3); // 1x
        EXPECT_NEAR (p.getTapEffectiveDelayMs (0), 400.0f, 1.0);
        setChoiceParam (p, "tap0clkRate", 0); // /4 -> 1600 ms
        EXPECT_NEAR (p.getTapEffectiveDelayMs (0), 1600.0f, 2.0);
        setChoiceParam (p, "tap0clkRate", 7); // 4x -> 100 ms
        EXPECT_NEAR (p.getTapEffectiveDelayMs (0), 100.0f, 1.0);

        // Multi-octave voice blend (-1, +1, +2 octaves) generates real spectral energy at 220/880/1760 Hz for 440 Hz tone
        auto runSineAndMeasure = [&] (float subM, float up1M, float up2M, double probeHz, double halfSpanHz)
        {
            MegaDelayProcessor ps;
            ps.prepareToPlay (kSr, 128);
            ps.setActiveTapCount (2);
            setFloatParam (ps, "timeMs", 10.0f);
            setFloatParam (ps, "feedback", 0.0f);
            setFloatParam (ps, "mix", 1.0f);
            setBoolParam (ps, "killDry", true);
            setBoolParam (ps, "tap1mute", true);
            setFloatParam (ps, "tap0gain", 1.0f);
            setChoiceParam (ps, "tap0subdiv", 8);
            setFloatParam (ps, "octSubMix", subM);
            setFloatParam (ps, "octUp1Mix", up1M);
            setFloatParam (ps, "octUp2Mix", up2M);

            std::vector<float> cap;
            cap.reserve (24000);
            for (int blk = 0; blk < 180; ++blk)
            {
                juce::AudioBuffer<float> buf (2, 128);
                for (int s = 0; s < 128; ++s)
                {
                    const double ph = juce::MathConstants<double>::twoPi * 440.0 * static_cast<double> (blk * 128 + s) / kSr;
                    const float v = 0.45f * static_cast<float> (std::sin (ph));
                    buf.setSample (0, s, v);
                    buf.setSample (1, s, v);
                }
                ps.processBlock (buf, midi);
                for (int s = 0; s < 128; ++s)
                    cap.push_back (buf.getSample (0, s));
            }
            return measurePeakBandMagnitude (cap, kSr, probeHz, halfSpanHz, 1.5, 8192);
        };
        const double base220  = runSineAndMeasure (0.0f, 0.0f, 0.0f, 220.0, 18.0);
        const double sub220   = runSineAndMeasure (0.9f, 0.0f, 0.0f, 220.0, 18.0);
        const double sub610   = runSineAndMeasure (0.9f, 0.0f, 0.0f, 610.0, 15.0);
        const double base880  = runSineAndMeasure (0.0f, 0.0f, 0.0f, 880.0, 25.0);
        const double up1_880  = runSineAndMeasure (0.0f, 0.9f, 0.0f, 880.0, 25.0);
        const double base1760 = runSineAndMeasure (0.0f, 0.0f, 0.0f, 1760.0, 40.0);
        const double up2_1760 = runSineAndMeasure (0.0f, 0.0f, 0.9f, 1760.0, 40.0);
        EXPECT_TRUE (sub220 > base220 * 5.0 + 0.02);
        EXPECT_TRUE (sub220 > sub610 * 3.0);
        EXPECT_TRUE (up1_880 > base880 * 5.0 + 0.02);
        EXPECT_TRUE (up2_1760 > base1760 * 5.0 + 0.015);

        // Stereo micro-pitch detune (+35 ct) with reverse (RevPitch) creates stereo L != R divergence
        setFloatParam (p, "timeMs", 10.0f);
        setFloatParam (p, "feedback", 0.0f);
        setFloatParam (p, "mix", 1.0f);
        setBoolParam (p, "killDry", true);
        setBoolParam (p, "tap1mute", true);
        setChoiceParam (p, "tap0clkRate", 3);
        setBoolParam (p, "tap0reverse", true);
        setFloatParam (p, "tap0detune", 35.0f);
        double lrDiff = 0.0;
        for (int blk = 0; blk < 60; ++blk)
        {
            juce::AudioBuffer<float> buf (2, 128);
            for (int s = 0; s < 128; ++s)
            {
                const float v = 0.4f * static_cast<float> (std::sin (juce::MathConstants<double>::twoPi * 330.0 * static_cast<double> (blk * 128 + s) / kSr));
                buf.setSample (0, s, v);
                buf.setSample (1, s, v);
            }
            p.processBlock (buf, midi);
            if (blk > 20)
                for (int s = 0; s < 128; ++s)
                    lrDiff += std::abs (buf.getSample (0, s) - buf.getSample (1, s));
        }
        EXPECT_TRUE (lrDiff > 2.0);

        // Transient-Reverse activates cleanly on note onset
        setBoolParam (p, "tap0reverse", false);
        setFloatParam (p, "tap0detune", 0.0f);
        setBoolParam (p, "tap0transRev", true);
        float maxTr = 0.0f;
        for (int blk = 0; blk < 50; ++blk)
        {
            juce::AudioBuffer<float> buf (2, 128);
            buf.clear();
            if (blk >= 4 && blk < 14)
                for (int s = 0; s < 128; ++s)
                {
                    const float v = 0.6f * static_cast<float> (std::sin (0.12 * static_cast<double> (blk * 128 + s)));
                    buf.setSample (0, s, v);
                    buf.setSample (1, s, v);
                }
            p.processBlock (buf, midi);
            for (int s = 0; s < 128; ++s)
            {
                EXPECT_TRUE (std::isfinite (buf.getSample (0, s)));
                maxTr = juce::jmax (maxTr, std::abs (buf.getSample (0, s)));
            }
        }
        EXPECT_TRUE (maxTr > 0.05f);
    }

    // 2. Issue #2: Parametric EQ, Tilt EQ, Sweep, Autopan, Diffusion Size/Mod, Slurm, RecPan, Stereo Ratio/Spread, Bipolar Width, Wet Phase
    {
        auto measureWetRmsAtFreq = [&] (double freqHz, std::function<void (MegaDelayProcessor&)> configure)
        {
            MegaDelayProcessor pe;
            pe.prepareToPlay (kSr, 128);
            pe.setActiveTapCount (2);
            setFloatParam (pe, "timeMs", 8.0f);
            setFloatParam (pe, "feedback", 0.0f);
            setFloatParam (pe, "mix", 1.0f);
            setBoolParam (pe, "killDry", true);
            setBoolParam (pe, "tap1mute", true);
            setFloatParam (pe, "tap0gain", 0.5f);
            setChoiceParam (pe, "tap0subdiv", 8);
            configure (pe);

            double sumSq = 0.0;
            int cnt = 0;
            for (int blk = 0; blk < 70; ++blk)
            {
                juce::AudioBuffer<float> buf (2, 128);
                for (int s = 0; s < 128; ++s)
                {
                    const float v = 0.25f * static_cast<float> (std::sin (juce::MathConstants<double>::twoPi * freqHz * static_cast<double> (blk * 128 + s) / kSr));
                    buf.setSample (0, s, v);
                    buf.setSample (1, s, v);
                }
                pe.processBlock (buf, midi);
                if (blk >= 35)
                {
                    for (int s = 0; s < 128; ++s)
                    {
                        const float o = buf.getSample (0, s);
                        sumSq += static_cast<double> (o) * static_cast<double> (o);
                        ++cnt;
                    }
                }
            }
            return std::sqrt (sumSq / static_cast<double> (juce::jmax (1, cnt)));
        };

        const double flat2k  = measureWetRmsAtFreq (2000.0, [] (MegaDelayProcessor&) {});
        const double boost2k = measureWetRmsAtFreq (2000.0, [] (MegaDelayProcessor& pr)
        {
            setFloatParam (pr, "fbEqFreq", 2000.0f);
            setFloatParam (pr, "fbEqQ", 8.0f);
            setFloatParam (pr, "fbEqGainDb", 12.0f);
        });
        const double cut2k = measureWetRmsAtFreq (2000.0, [] (MegaDelayProcessor& pr)
        {
            setFloatParam (pr, "fbEqFreq", 2000.0f);
            setFloatParam (pr, "fbEqQ", 8.0f);
            setFloatParam (pr, "fbEqGainDb", -12.0f);
        });
        EXPECT_TRUE (boost2k > flat2k * 2.2);
        EXPECT_TRUE (cut2k < flat2k * 0.45);

        const double tiltHiBright = measureWetRmsAtFreq (4000.0, [] (MegaDelayProcessor& pr) { setFloatParam (pr, "tiltEqDb", 10.0f); });
        const double tiltLoBright = measureWetRmsAtFreq (200.0,  [] (MegaDelayProcessor& pr) { setFloatParam (pr, "tiltEqDb", 10.0f); });
        EXPECT_TRUE (tiltHiBright > tiltLoBright * 1.8);

        // Stereo Ratio (61.8% Golden Ratio) + Spread offset test using single impulse
        MegaDelayProcessor ps;
        ps.prepareToPlay (kSr, 128);
        ps.setActiveTapCount (2);
        setFloatParam (ps, "timeMs", 100.0f); // 4800 samples L
        setChoiceParam (ps, "tap0subdiv", 8);
        setBoolParam (ps, "tap1mute", true);
        setFloatParam (ps, "feedback", 0.0f);
        setFloatParam (ps, "mix", 1.0f);
        setBoolParam (ps, "killDry", true);
        setFloatParam (ps, "stereoRatio", 0.618f); // ~2966 samples R

        int peakIdxL = -1, peakIdxR = -1;
        float peakL = 0.0f, peakR = 0.0f;
        for (int blk = 0; blk < 60; ++blk)
        {
            juce::AudioBuffer<float> buf (2, 128);
            buf.clear();
            if (blk == 0) { buf.setSample (0, 0, 0.8f); buf.setSample (1, 0, 0.8f); }
            ps.processBlock (buf, midi);
            for (int s = 0; s < 128; ++s)
            {
                const int idx = blk * 128 + s;
                if (std::abs (buf.getSample (0, s)) > peakL) { peakL = std::abs (buf.getSample (0, s)); peakIdxL = idx; }
                if (std::abs (buf.getSample (1, s)) > peakR) { peakR = std::abs (buf.getSample (1, s)); peakIdxR = idx; }
            }
        }
        EXPECT_NEAR (peakIdxL, 4800, 10);
        EXPECT_NEAR (peakIdxR, 2966, 12);

        // Bipolar stereo width (-100% swaps hard-left wet to right) + Dry+-Wet out-of-phase mix
        MegaDelayProcessor pw;
        pw.prepareToPlay (kSr, 128);
        pw.setActiveTapCount (2);
        setFloatParam (pw, "timeMs", 10.0f);
        setChoiceParam (pw, "tap0subdiv", 8);
        setFloatParam (pw, "tap0pan", -1.0f); // hard left
        setBoolParam (pw, "tap1mute", true);
        setFloatParam (pw, "feedback", 0.0f);
        setFloatParam (pw, "mix", 1.0f);
        setBoolParam (pw, "killDry", true);
        setFloatParam (pw, "stereoWidth", -1.0f); // cross-pan swap
        float maxWL = 0.0f, maxWR = 0.0f;
        for (int blk = 0; blk < 20; ++blk)
        {
            juce::AudioBuffer<float> buf (2, 128);
            buf.clear();
            if (blk == 0) { buf.setSample (0, 0, 0.7f); buf.setSample (1, 0, 0.7f); }
            pw.processBlock (buf, midi);
            for (int s = 0; s < 128; ++s)
            {
                maxWL = juce::jmax (maxWL, std::abs (buf.getSample (0, s)));
                maxWR = juce::jmax (maxWR, std::abs (buf.getSample (1, s)));
            }
        }
        EXPECT_TRUE (maxWR > 0.25f && maxWL < 0.01f);

        // Dry+-Wet (wetPhaseMode = 2): L impulse positive, R impulse negative
        MegaDelayProcessor pp;
        pp.prepareToPlay (kSr, 128);
        pp.setActiveTapCount (2);
        setFloatParam (pp, "timeMs", 10.0f);
        setChoiceParam (pp, "tap0subdiv", 8);
        setBoolParam (pp, "tap1mute", true);
        setFloatParam (pp, "feedback", 0.0f);
        setFloatParam (pp, "mix", 1.0f);
        setBoolParam (pp, "killDry", true);
        setChoiceParam (pp, "wetPhaseMode", 2);
        float signedL = 0.0f, signedR = 0.0f;
        for (int blk = 0; blk < 12; ++blk)
        {
            juce::AudioBuffer<float> buf (2, 128);
            buf.clear();
            if (blk == 0) { buf.setSample (0, 0, 0.7f); buf.setSample (1, 0, 0.7f); }
            pp.processBlock (buf, midi);
            for (int s = 0; s < 128; ++s)
            {
                if (std::abs (buf.getSample (0, s)) > std::abs (signedL)) signedL = buf.getSample (0, s);
                if (std::abs (buf.getSample (1, s)) > std::abs (signedR)) signedR = buf.getSample (1, s);
            }
        }
        EXPECT_TRUE (signedL > 0.2f && signedR < -0.2f);
    }

    // 3. Issue #3: DAW BPM Sync + fallback, Tap Tempo Global/Local, Strum capture, Quad Swell, Accents, WARP slew, Rubberneck slew, MASH
    {
        MegaDelayProcessor pt;
        pt.prepareToPlay (kSr, 128);
        pt.setActiveTapCount (4);
        setFloatParam (pt, "timeMs", 500.0f);
        setChoiceParam (pt, "tap0subdiv", 8); // 1/4
        setBoolParam (pt, "tempoSync", true);

        MockTempoPlayHead ph;
        ph.bpm = 150.0; // quarter note = 400.0 ms
        ph.reportBpm = true;
        pt.setPlayHead (&ph);
        juce::AudioBuffer<float> dummy (2, 128);
        dummy.clear();
        pt.processBlock (dummy, midi);
        EXPECT_TRUE (pt.hasValidHostBpm());
        EXPECT_NEAR (pt.getTapEffectiveDelayMs (0), 400.0f, 1.0);

        // Fallback to timeMs when host transport reports no BPM
        ph.reportBpm = false;
        pt.processBlock (dummy, midi);
        EXPECT_TRUE (! pt.hasValidHostBpm());
        EXPECT_NEAR (pt.getTapEffectiveDelayMs (0), 500.0f, 1.0);
        pt.setPlayHead (nullptr);
        setBoolParam (pt, "tempoSync", false);

        // Global Tap Tempo
        pt.resetTapTempoHistory();
        setChoiceParam (pt, "tapTempoMode", 0);
        pt.recordTapTempo (1.00);
        pt.recordTapTempo (1.35);
        pt.recordTapTempo (1.70);
        EXPECT_NEAR (getRawParam (pt, "timeMs"), 350.0f, 1.5);

        // Local Tap Tempo sets Tap 1 without changing global timeMs
        pt.resetTapTempoHistory();
        setChoiceParam (pt, "tapTempoMode", 1);
        pt.recordTapTempo (2.00, 1);
        pt.recordTapTempo (2.60, 1);
        EXPECT_NEAR (getRawParam (pt, "timeMs"), 350.0f, 1.5);
        EXPECT_NEAR (pt.getTapEffectiveDelayMs (1), 600.0f, 3.0);

        // Audio-strummed pattern capture
        MegaDelayProcessor pStrum;
        pStrum.prepareToPlay (kSr, 128);
        pStrum.setActiveTapCount (4);
        setFloatParam (pStrum, "timeMs", 500.0f);
        pStrum.armStrumCapture (true);
        const std::array<int, 4> hitSamples { 256, 256 + 9600, 256 + 21600, 256 + 36000 }; // 0, 200, 450, 750 ms
        for (int blk = 0; blk < 900; ++blk)
        {
            juce::AudioBuffer<float> buf (2, 128);
            buf.clear();
            for (int hs : hitSamples)
            {
                const int local = hs - blk * 128;
                if (local >= 0 && local < 128)
                {
                    buf.setSample (0, local, 0.85f);
                    buf.setSample (1, local, 0.85f);
                }
            }
            pStrum.processBlock (buf, midi);
        }
        EXPECT_TRUE (pStrum.commitPendingStrumCapture());
        EXPECT_NEAR (pStrum.getTapEffectiveDelayMs (0), 200.0f, 8.0);
        EXPECT_NEAR (pStrum.getTapEffectiveDelayMs (1), 450.0f, 8.0);
        EXPECT_NEAR (pStrum.getTapEffectiveDelayMs (2), 750.0f, 8.0);

        // Quad Swell spacing & Accent curves
        EXPECT_NEAR (Layer2Routing::computeSpacingMultiplier (4, 0, 4, 1.0f), 0.25f, 1e-4);
        EXPECT_NEAR (Layer2Routing::computeSpacingMultiplier (4, 1, 4, 1.0f), 0.56f, 1e-4);
        EXPECT_NEAR (Layer2Routing::computeSpacingMultiplier (4, 2, 4, 1.0f), 0.94f, 1e-4);
        EXPECT_NEAR (Layer2Routing::computeSpacingMultiplier (4, 3, 4, 1.0f), 1.42f, 1e-4);
        EXPECT_TRUE (Layer2Routing::computeAccentGain (1, 1.0f, 0, 4) > Layer2Routing::computeAccentGain (1, 1.0f, 1, 4));
        EXPECT_TRUE (Layer2Routing::computeAccentGain (2, 1.0f, 1, 4) > Layer2Routing::computeAccentGain (2, 1.0f, 0, 4));

        // Delay Slew timing (5 ms reaches target much faster than 800 ms)
        auto delayAfterJump = [&] (float slewMs)
        {
            MegaDelayProcessor pd;
            pd.prepareToPlay (kSr, 128);
            pd.setActiveTapCount (2);
            setChoiceParam (pd, "tap0subdiv", 8);
            setFloatParam (pd, "delaySlewMs", slewMs);
            setFloatParam (pd, "timeMs", 100.0f);
            juce::AudioBuffer<float> b (2, 128);
            b.clear();
            pd.processBlock (b, midi);
            setFloatParam (pd, "timeMs", 500.0f);
            for (int k = 0; k < 6; ++k) // ~16 ms
                pd.processBlock (b, midi);
            return pd.getTapCurrentDelaySamples (0);
        };
        EXPECT_TRUE (delayAfterJump (5.0f) > delayAfterJump (800.0f) + 12000.0f);

        // Rubberneck slew timing & MASH feedback swell boost
        auto mashTailEnergy = [&] (float mashVal)
        {
            MegaDelayProcessor pm;
            pm.prepareToPlay (kSr, 128);
            pm.setActiveTapCount (2);
            setFloatParam (pm, "timeMs", 15.0f);
            setChoiceParam (pm, "tap0subdiv", 8);
            setBoolParam (pm, "tap1mute", true);
            setFloatParam (pm, "feedback", 0.45f);
            setFloatParam (pm, "mix", 1.0f);
            setBoolParam (pm, "killDry", true);
            setFloatParam (pm, "mashAmount", mashVal);
            double sum = 0.0;
            for (int blk = 0; blk < 45; ++blk)
            {
                juce::AudioBuffer<float> buf (2, 128);
                buf.clear();
                if (blk == 0) { buf.setSample (0, 0, 0.8f); buf.setSample (1, 0, 0.8f); }
                pm.processBlock (buf, midi);
                if (blk >= 20)
                    for (int s = 0; s < 128; ++s)
                        sum += std::abs (buf.getSample (0, s));
            }
            return sum;
        };
        EXPECT_TRUE (mashTailEnergy (1.0f) > mashTailEnergy (0.0f) * 2.0);
    }

    // 4. Issue #11: Hybrid P/S patterns, Direct vs Repeats loop topology, S&H freeze, Post-FX looper, 18-Bit DAC, Tape Age, Drive Noise, Compander
    {
        MegaDelayProcessor p;
        p.prepareToPlay (kSr, 128);
        p.setActiveTapCount (8);
        p.applyRoutingPattern (2); // Pairs: odd taps serial, even taps parallel
        EXPECT_NEAR (p.getTapSerialBlend (1), 1.0f, 1e-3);
        EXPECT_NEAR (p.getTapSerialBlend (2), 0.0f, 1e-3);
        EXPECT_NEAR (p.getTapSerialBlend (3), 1.0f, 1e-3);
        p.applyRoutingPattern (3); // Quads: tap 4 parallel root, 1..3 serial
        EXPECT_NEAR (p.getTapSerialBlend (3), 1.0f, 1e-3);
        EXPECT_NEAR (p.getTapSerialBlend (4), 0.0f, 1e-3);
        p.randomizeSerialPattern (0x123456u);

        // Direct vs Repeats loop topology with SignFlipTestPlugin on Tap 0:
        // In Repeats (0), repeat 1 is -1, repeat 2 is +1 (plugin compounds in feedback loop).
        // In Direct (1), repeat 1 is -1, repeat 2 is STILL -1 (clean pre-VST signal feeds feedback loop!).
        auto secondRepeatSign = [&] (int topo)
        {
            MegaDelayProcessor pl;
            pl.prepareToPlay (kSr, 128);
            pl.setActiveTapCount (2);
            setFloatParam (pl, "timeMs", 20.0f); // 960 samples
            setChoiceParam (pl, "tap0subdiv", 8);
            setFloatParam (pl, "tap0gain", 1.0f);
            setBoolParam (pl, "tap1mute", true);
            setFloatParam (pl, "feedback", 0.7f);
            setFloatParam (pl, "mix", 1.0f);
            setBoolParam (pl, "killDry", true);
            setChoiceParam (pl, "loopTopology", topo);
            juce::PluginDescription d;
            auto plug = std::make_unique<SignFlipTestPlugin>();
            plug->fillInPluginDescription (d);
            pl.getSlot (0).loadPluginInstance (std::move (plug), d, kSr, 128, &pl.getDeletionPool());

            float peak2 = 0.0f;
            for (int blk = 0; blk < 24; ++blk)
            {
                juce::AudioBuffer<float> buf (2, 128);
                buf.clear();
                if (blk == 0) { buf.setSample (0, 0, 0.8f); buf.setSample (1, 0, 0.8f); }
                pl.processBlock (buf, midi);
                for (int s = 0; s < 128; ++s)
                {
                    const int idx = blk * 128 + s;
                    if (idx >= 1860 && idx <= 2000 && std::abs (buf.getSample (0, s)) > std::abs (peak2))
                        peak2 = buf.getSample (0, s);
                }
            }
            return peak2;
        };
        EXPECT_TRUE (secondRepeatSign (0) > 0.10f);  // Repeats: (-1)*(-1) = +1
        EXPECT_TRUE (secondRepeatSign (1) < -0.10f); // Direct: clean (+1) -> flipped once at output = -1

        // Note-triggered Sample & Hold freeze auto-captures on transient above threshold
        MegaDelayProcessor pSh;
        pSh.prepareToPlay (kSr, 128);
        pSh.setActiveTapCount (2);
        setFloatParam (pSh, "timeMs", 25.0f);
        setChoiceParam (pSh, "tap0subdiv", 8);
        setBoolParam (pSh, "tap1mute", true);
        setChoiceParam (pSh, "freezeMode", 3); // S&H
        setFloatParam (pSh, "shThreshold", 0.2f);
        setBoolParam (pSh, "freeze", true);
        setBoolParam (pSh, "killDry", true);
        setFloatParam (pSh, "mix", 1.0f);
        const int beforeCap = pSh.getShCaptureCount();
        for (int blk = 0; blk < 60; ++blk)
        {
            juce::AudioBuffer<float> buf (2, 128);
            buf.clear();
            if (blk >= 10 && blk < 20)
                for (int s = 0; s < 128; ++s)
                {
                    const float v = 0.7f * static_cast<float> (std::sin (0.15 * static_cast<double> (s)));
                    buf.setSample (0, s, v); buf.setSample (1, s, v);
                }
            pSh.processBlock (buf, midi);
        }
        EXPECT_TRUE (pSh.getShCaptureCount() > beforeCap);

        // Post-FX Looper captures and sustains post-tap wet audio after input goes silent
        MegaDelayProcessor pPost;
        pPost.prepareToPlay (kSr, 128);
        pPost.setActiveTapCount (2);
        setFloatParam (pPost, "timeMs", 15.0f);
        setChoiceParam (pPost, "tap0subdiv", 8);
        setBoolParam (pPost, "tap1mute", true);
        setFloatParam (pPost, "feedback", 0.0f);
        setFloatParam (pPost, "mix", 1.0f);
        setBoolParam (pPost, "killDry", true);
        setBoolParam (pPost, "looperPostFx", true);
        for (int blk = 0; blk < 20; ++blk)
        {
            juce::AudioBuffer<float> buf (2, 128);
            for (int s = 0; s < 128; ++s)
            {
                const float v = 0.55f * static_cast<float> (std::sin (0.14 * static_cast<double> (blk * 128 + s)));
                buf.setSample (0, s, v); buf.setSample (1, s, v);
            }
            pPost.processBlock (buf, midi);
        }
        setBoolParam (pPost, "freeze", true);
        float frozenPostPeak = 0.0f;
        for (int blk = 0; blk < 30; ++blk)
        {
            juce::AudioBuffer<float> buf (2, 128);
            buf.clear();
            pPost.processBlock (buf, midi);
            if (blk >= 20)
                for (int s = 0; s < 128; ++s)
                    frozenPostPeak = juce::jmax (frozenPostPeak, std::abs (buf.getSample (0, s)));
        }
        EXPECT_TRUE (frozenPostPeak > 0.15f);

        // Drive noise, 18-Bit DAC, Tape Age & Compander run cleanly and raise hiss floor when driveNoise > 0
        MegaDelayProcessor pWear;
        pWear.prepareToPlay (kSr, 128);
        pWear.setActiveTapCount (2);
        setFloatParam (pWear, "timeMs", 8.0f);
        setChoiceParam (pWear, "tap0subdiv", 8);
        setBoolParam (pWear, "tap1mute", true);
        setFloatParam (pWear, "mix", 1.0f);
        setBoolParam (pWear, "killDry", true);
        setChoiceParam (pWear, "dacModel", 6); // 18-Bit
        setFloatParam (pWear, "tapeAge", 0.6f);
        setFloatParam (pWear, "driveNoise", 0.8f);
        setBoolParam (pWear, "companderOn", true);
        float hissPeak = 0.0f;
        for (int blk = 0; blk < 20; ++blk)
        {
            juce::AudioBuffer<float> buf (2, 128);
            buf.clear();
            pWear.processBlock (buf, midi);
            for (int s = 0; s < 128; ++s)
                hissPeak = juce::jmax (hissPeak, std::abs (buf.getSample (0, s)));
        }
        EXPECT_TRUE (hissPeak > 1.0e-4f && hissPeak < 0.25f);
    }

    // 5. Issue #26: Tapographic velocity pad & banks, envelope followers, bipolar FB polarity, cross-FB, L/R clock div, Fade time mode, Meta-Scan + XML recall
    {
        MegaDelayProcessor p;
        p.prepareToPlay (kSr, 128);
        p.setActiveTapCount (4);
        setFloatParam (p, "timeMs", 500.0f);
        p.clearTapographicSession();
        p.recordTapographicHit (0.9f, 10.00);
        p.recordTapographicHit (0.25f, 10.16); // soft hit at 160 ms
        p.recordTapographicHit (0.95f, 10.42); // loud hit at 420 ms
        EXPECT_NEAR (p.getTapEffectiveDelayMs (0), 160.0f, 3.0);
        EXPECT_NEAR (p.getTapEffectiveDelayMs (1), 420.0f, 3.0);
        EXPECT_TRUE (getRawParam (p, "tap1gain") > getRawParam (p, "tap0gain") + 0.4f);
        EXPECT_TRUE (getRawParam (p, "tap1hiCut") > getRawParam (p, "tap0hiCut") + 4000.0f);
        p.storeTapographicBank (0);
        EXPECT_TRUE (p.hasTapographicBank (0));

        // Meta-Scan 4 slots + XML state round-trip
        p.populateDefaultMetaSnapshots();
        for (int s = 0; s < MegaDelayProcessor::kNumMetaSlots; ++s)
            EXPECT_TRUE (p.hasMetaSnapshot (s));
        p.applyMetaScanPosition (0.5f);

        juce::MemoryBlock state;
        p.getStateInformation (state);
        MegaDelayProcessor restored;
        restored.setStateInformation (state.getData(), static_cast<int> (state.getSize()));
        EXPECT_TRUE (restored.hasTapographicBank (0));
        EXPECT_TRUE (restored.hasMetaSnapshot (3));
        setFloatParam (restored, "tap0gain", 0.99f);
        EXPECT_TRUE (restored.recallTapographicBank (0));
        EXPECT_NEAR (restored.getTapEffectiveDelayMs (0), 160.0f, 4.0);

        // Bipolar feedback polarity (-1.0 inverts second repeat sign compared to +1.0)
        auto measureFbRepeat2 = [&] (float pol)
        {
            MegaDelayProcessor pf;
            pf.prepareToPlay (kSr, 128);
            pf.setActiveTapCount (2);
            setFloatParam (pf, "timeMs", 20.0f); // 960 samples
            setChoiceParam (pf, "tap0subdiv", 8);
            setFloatParam (pf, "tap0gain", 1.0f);
            setBoolParam (pf, "tap1mute", true);
            setFloatParam (pf, "feedback", 0.75f);
            setFloatParam (pf, "fbPolarity", pol);
            setFloatParam (pf, "mix", 1.0f);
            setBoolParam (pf, "killDry", true);
            float pk = 0.0f;
            for (int blk = 0; blk < 24; ++blk)
            {
                juce::AudioBuffer<float> buf (2, 128);
                buf.clear();
                if (blk == 0) { buf.setSample (0, 0, 0.8f); buf.setSample (1, 0, 0.8f); }
                pf.processBlock (buf, midi);
                for (int s = 0; s < 128; ++s)
                {
                    const int idx = blk * 128 + s;
                    if (idx >= 1860 && idx <= 2000 && std::abs (buf.getSample (0, s)) > std::abs (pk))
                        pk = buf.getSample (0, s);
                }
            }
            return pk;
        };
        EXPECT_TRUE (measureFbRepeat2 (1.0f) > 0.12f);
        EXPECT_TRUE (measureFbRepeat2 (-1.0f) < -0.12f);

        // Cross-feedback = 1.0 sends hard-left impulse feedback repeat into Right channel
        MegaDelayProcessor px;
        px.prepareToPlay (kSr, 128);
        px.setActiveTapCount (2);
        setFloatParam (px, "timeMs", 20.0f);
        setChoiceParam (px, "tap0subdiv", 8);
        setFloatParam (px, "tap0gain", 1.0f);
        setBoolParam (px, "tap1mute", true);
        setFloatParam (px, "feedback", 0.8f);
        setFloatParam (px, "crossFeedback", 1.0f);
        setFloatParam (px, "mix", 1.0f);
        setBoolParam (px, "killDry", true);
        float rightRep2 = 0.0f;
        for (int blk = 0; blk < 24; ++blk)
        {
            juce::AudioBuffer<float> buf (2, 128);
            buf.clear();
            if (blk == 0) buf.setSample (0, 0, 0.85f); // Left only
            px.processBlock (buf, midi);
            for (int s = 0; s < 128; ++s)
            {
                const int idx = blk * 128 + s;
                if (idx >= 1860 && idx <= 2000)
                    rightRep2 = juce::jmax (rightRep2, std::abs (buf.getSample (1, s)));
            }
        }
        EXPECT_TRUE (rightRep2 > 0.12f);

        // Independent L/R clock subdividers (/2 on L vs 2x on R => 4:1 sample offset)
        MegaDelayProcessor plr;
        plr.prepareToPlay (kSr, 128);
        plr.setActiveTapCount (2);
        setFloatParam (plr, "timeMs", 40.0f); // base = 1920 samples
        setChoiceParam (plr, "tap0subdiv", 8);
        setBoolParam (plr, "tap1mute", true);
        setFloatParam (plr, "feedback", 0.0f);
        setFloatParam (plr, "mix", 1.0f);
        setBoolParam (plr, "killDry", true);
        setChoiceParam (plr, "leftClockDiv", 0);  // /2 -> 80 ms = 3840 samples
        setChoiceParam (plr, "rightClockDiv", 6); // 2x -> 20 ms = 960 samples
        int pkL = -1, pkR = -1;
        float vL = 0.0f, vR = 0.0f;
        for (int blk = 0; blk < 45; ++blk)
        {
            juce::AudioBuffer<float> buf (2, 128);
            buf.clear();
            if (blk == 0) { buf.setSample (0, 0, 0.8f); buf.setSample (1, 0, 0.8f); }
            plr.processBlock (buf, midi);
            for (int s = 0; s < 128; ++s)
            {
                const int idx = blk * 128 + s;
                if (std::abs (buf.getSample (0, s)) > vL) { vL = std::abs (buf.getSample (0, s)); pkL = idx; }
                if (std::abs (buf.getSample (1, s)) > vR) { vR = std::abs (buf.getSample (1, s)); pkR = idx; }
            }
        }
        EXPECT_NEAR (pkL, 3840, 10);
        EXPECT_NEAR (pkR, 960, 10);

        // Crossfade ("Fade") time-change mode completes without NaNs or clicks
        setChoiceParam (plr, "leftClockDiv", 3);
        setChoiceParam (plr, "rightClockDiv", 3);
        setChoiceParam (plr, "timeChangeMode", 1); // Fade
        setFloatParam (plr, "timeMs", 15.0f);
        for (int blk = 0; blk < 20; ++blk)
        {
            if (blk == 5) setFloatParam (plr, "timeMs", 65.0f);
            juce::AudioBuffer<float> buf (2, 128);
            for (int s = 0; s < 128; ++s)
            {
                const float v = 0.4f * static_cast<float> (std::sin (0.09 * static_cast<double> (blk * 128 + s)));
                buf.setSample (0, s, v); buf.setSample (1, s, v);
            }
            plr.processBlock (buf, midi);
            for (int s = 0; s < 128; ++s)
                EXPECT_TRUE (std::isfinite (buf.getSample (0, s)) && std::abs (buf.getSample (0, s)) <= 1.0f);
        }

        // Per-tap envelope follower rises on input audio and modulates output pan
        setChoiceParam (plr, "envFollowTarget", 2); // Pan
        setFloatParam (plr, "envFollowDepth", 1.0f);
        for (int blk = 0; blk < 25; ++blk)
        {
            juce::AudioBuffer<float> buf (2, 128);
            for (int s = 0; s < 128; ++s)
            {
                const float v = 0.6f * static_cast<float> (std::sin (0.1 * static_cast<double> (blk * 128 + s)));
                buf.setSample (0, s, v); buf.setSample (1, s, v);
            }
            plr.processBlock (buf, midi);
        }
        EXPECT_TRUE (plr.getTap (0).getEnvelopeLevel() > 0.15f);

        // Tap envelope follower modulating VST Macro parameter (target = 4)
        auto macroPlug = std::make_unique<DummyMacroTestPlugin>();
        auto* rawMacro = macroPlug.get();
        juce::PluginDescription md;
        rawMacro->fillInPluginDescription (md);
        plr.getSlot (0).loadPluginInstance (std::move (macroPlug), md, kSr, 128, &plr.getDeletionPool());
        plr.setTapMacroParamIndex (0, 1); // Depth param (index 0 is Drive)
        setFloatParam (plr, "vstMacro", 0.0f);
        setChoiceParam (plr, "envFollowTarget", 4); // Macro
        setFloatParam (plr, "envFollowDepth", 1.0f);
        plr.pollVstMacroAutomation();
        EXPECT_TRUE (rawMacro->depthParam->get() > 0.15f);

        // Tap polarity matrix presets
        plr.setActiveTapCount (4);
        plr.applyTapPolarityPreset (1); // Alt +-+-
        EXPECT_TRUE (getRawParam (plr, "tap0phase") < 0.5f);
        EXPECT_TRUE (getRawParam (plr, "tap1phase") > 0.5f);
        EXPECT_TRUE (getRawParam (plr, "tap2phase") < 0.5f);
        EXPECT_TRUE (getRawParam (plr, "tap3phase") > 0.5f);
    }

    // 6. UI callout audit: launch all Zone B callouts, check tooltips <= 4 words, positive bounds & clean editor teardown
    {
        MegaDelayProcessor pUi;
        MegaDelayEditor ed (pUi);
        ed.toggleVoiceDrawer();
        ed.setSize (1200, 760);

        auto clickButtonNamed = [] (juce::Component& root, const juce::String& name) -> bool
        {
            std::function<juce::TextButton* (juce::Component&)> findBtn = [&] (juce::Component& c) -> juce::TextButton*
            {
                if (auto* tb = dynamic_cast<juce::TextButton*> (&c))
                    if (tb->isVisible() && tb->getButtonText() == name)
                        return tb;
                for (int i = 0; i < c.getNumChildComponents(); ++i)
                    if (auto* ch = c.getChildComponent (i))
                        if (auto* found = findBtn (*ch))
                            return found;
                return nullptr;
            };
            if (auto* b = findBtn (root))
            {
                if (b->onClick != nullptr) b->onClick();
                return true;
            }
            return false;
        };

        for (int tab = 0; tab < ToneModView::kNumTabs; ++tab)
        {
            ed.setToneModTab (tab);
            juce::StringArray lTxt, bTxt;
            collectLabelsAndCheckControlsRecursive (ed, true, lTxt, bTxt);
            EXPECT_TRUE (lTxt.size() >= 10);
        }

        // Return to Taps & Tape and expand Tap 0 FX -> VOX -> click MOD callout
        ed.setMainView (MegaDelayEditor::MainView::TapsAndTape);
        EXPECT_TRUE (clickButtonNamed (ed, "FX"));
        EXPECT_TRUE (clickButtonNamed (ed, "VOX"));
        EXPECT_TRUE (clickButtonNamed (ed, "MOD"));
        juce::StringArray modL, modB;
        for (int i = 0; i < ed.getNumChildComponents(); ++i)
            if (auto* cb = dynamic_cast<juce::CallOutBox*> (ed.getChildComponent (i)))
                collectLabelsAndCheckControlsRecursive (*cb, true, modL, modB);
        EXPECT_TRUE (modL.contains ("DEGREE"));
        EXPECT_TRUE (modL.contains ("DETUNE"));
    }
}

void testZoneCWave1ClockDegradeAndSpectral()
{
    constexpr double kSr = 48000.0;
    juce::MidiBuffer midi;

    // 1. Issue #6: All clock modulation waveforms + 32X OverMod + Self-FM + VCO sweep stay bounded and NaN-free
    for (int wave = 1; wave <= 5; ++wave)
    {
        MegaDelayProcessor p;
        p.prepareToPlay (kSr, 128);
        p.setActiveTapCount (4);
        setFloatParam (p, "timeMs", 80.0f);
        setFloatParam (p, "feedback", 1.15f);
        setFloatParam (p, "mix", 1.0f);
        setBoolParam (p, "killDry", true);
        setChoiceParam (p, "clockModWave", wave);
        setFloatParam (p, "clockModRate", 14.0f);
        setFloatParam (p, "clockModDepth", 1.0f);
        setFloatParam (p, "clockModShape", 0.75f);
        setFloatParam (p, "clockModRand", 0.55f);
        setFloatParam (p, "clockModGlide", 12.0f);
        setChoiceParam (p, "overModScale", 4); // 32X OverMod
        setFloatParam (p, "vcoFactor", wave == 1 ? 0.25f : 1.25f);
        setFloatParam (p, "selfFmAmt", 1.0f);
        EXPECT_TRUE (p.hasActiveClockModSettings());

        float maxAbs = 0.0f;
        bool allFinite = true;
        for (int blk = 0; blk < 90; ++blk)
        {
            juce::AudioBuffer<float> buf (2, 128);
            for (int s = 0; s < 128; ++s)
            {
                const float v = (blk < 20) ? 0.85f * static_cast<float> (std::sin (0.11 * static_cast<double> (blk * 128 + s))) : 0.0f;
                buf.setSample (0, s, v); buf.setSample (1, s, v);
            }
            p.processBlock (buf, midi);
            for (int ch = 0; ch < 2; ++ch)
                for (int s = 0; s < 128; ++s)
                {
                    const float y = buf.getSample (ch, s);
                    if (! std::isfinite (y)) allFinite = false;
                    maxAbs = std::max (maxAbs, std::abs (y));
                }
        }
        EXPECT_TRUE (allFinite);
        EXPECT_TRUE (maxAbs > 0.02f);
        EXPECT_TRUE (maxAbs <= 1.0f);
    }

    // VCO clock factor scales performance time factor smoothly
    {
        MegaDelayProcessor pBase, pMod;
        pBase.prepareToPlay (kSr, 128);
        pMod.prepareToPlay (kSr, 128);
        setFloatParam (pBase, "timeMs", 20.0f); setFloatParam (pBase, "mix", 1.0f); setBoolParam (pBase, "killDry", true); setBoolParam (pBase, "tap1mute", true);
        setFloatParam (pMod,  "timeMs", 20.0f); setFloatParam (pMod,  "mix", 1.0f); setBoolParam (pMod,  "killDry", true); setBoolParam (pMod,  "tap1mute", true);
        pBase.setActiveTapCount (2); pMod.setActiveTapCount (2);
        setChoiceParam (pMod, "clockModWave", 3); // Chaos
        setFloatParam (pMod, "clockModDepth", 0.9f);
        setFloatParam (pMod, "clockModRate", 6.0f);
        setFloatParam (pMod, "vcoFactor", 0.5f);

        double diff = 0.0;
        for (int blk = 0; blk < 120; ++blk)
        {
            juce::AudioBuffer<float> b1 (2, 128), b2 (2, 128);
            for (int s = 0; s < 128; ++s)
            {
                const float v = 0.5f * static_cast<float> (std::sin (juce::MathConstants<double>::twoPi * 600.0 * static_cast<double> (blk * 128 + s) / kSr));
                b1.setSample (0, s, v); b1.setSample (1, s, v);
                b2.setSample (0, s, v); b2.setSample (1, s, v);
            }
            pBase.processBlock (b1, midi);
            pMod.processBlock (b2, midi);
            if (blk > 40)
                for (int s = 0; s < 128; ++s)
                    diff += std::abs (b1.getSample (0, s) - b2.getSample (0, s));
        }
        EXPECT_TRUE (diff > 50.0);
    }

    // 2. Issue #7: Envelope threshold warp, Calm vs Runaway, bit-crush, downsample degrade, VHS/Burn/RevTrem/Splice/FSR & DACs
    {
        MegaDelayProcessor p;
        p.prepareToPlay (kSr, 128);
        p.setActiveTapCount (2);
        setFloatParam (p, "timeMs", 25.0f);
        setFloatParam (p, "feedback", 0.25f);
        setFloatParam (p, "mix", 1.0f);
        setBoolParam (p, "killDry", true);
        setBoolParam (p, "tap1mute", true);
        setFloatParam (p, "envWarpAmt", 0.9f);
        setFloatParam (p, "envWarpThresh", 0.35f);
        EXPECT_TRUE (p.hasActiveWearSettings());

        // Quiet tone below threshold (0.12 < 0.35) does NOT trigger warp
        for (int blk = 0; blk < 30; ++blk)
        {
            juce::AudioBuffer<float> buf (2, 128);
            buf.clear();
            for (int s = 0; s < 128; ++s)
            {
                const float v = 0.12f * static_cast<float> (std::sin (0.08 * static_cast<double> (blk * 128 + s)));
                buf.setSample (0, s, v); buf.setSample (1, s, v);
            }
            p.processBlock (buf, midi);
        }
        EXPECT_TRUE (p.getEnvWarpLevel() < 0.02f);

        // Loud tone above threshold (0.78 > 0.35) triggers deterministic warp
        float peakCalm = 0.0f;
        for (int blk = 0; blk < 40; ++blk)
        {
            juce::AudioBuffer<float> buf (2, 128);
            for (int s = 0; s < 128; ++s)
            {
                const float v = 0.78f * static_cast<float> (std::sin (0.08 * static_cast<double> (blk * 128 + s)));
                buf.setSample (0, s, v); buf.setSample (1, s, v);
            }
            p.processBlock (buf, midi);
            peakCalm = std::max (peakCalm, p.getEnvWarpLevel());
        }
        EXPECT_TRUE (peakCalm > 0.25f);

        // Runaway mode pushes warp harder while staying within brickwall limit
        setBoolParam (p, "envWarpRunaway", true);
        float peakRun = 0.0f, maxOut = 0.0f;
        for (int blk = 0; blk < 45; ++blk)
        {
            juce::AudioBuffer<float> buf (2, 128);
            for (int s = 0; s < 128; ++s)
            {
                const float v = 0.85f * static_cast<float> (std::sin (0.08 * static_cast<double> (blk * 128 + s)));
                buf.setSample (0, s, v); buf.setSample (1, s, v);
            }
            p.processBlock (buf, midi);
            peakRun = std::max (peakRun, p.getEnvWarpLevel());
            for (int s = 0; s < 128; ++s)
                maxOut = std::max (maxOut, std::abs (buf.getSample (0, s)));
        }
        EXPECT_TRUE (peakRun > peakCalm);
        EXPECT_TRUE (maxOut <= 1.0f);
    }

    // Bit crush & downsample degrade determinism + Splice click period + FSR clock drop
    {
        MegaDelayProcessor pClean, pCrush;
        pClean.prepareToPlay (kSr, 128); pCrush.prepareToPlay (kSr, 128);
        pClean.setActiveTapCount (2);    pCrush.setActiveTapCount (2);
        for (auto* pp : { &pClean, &pCrush })
        {
            setFloatParam (*pp, "timeMs", 10.0f);
            setFloatParam (*pp, "feedback", 0.0f);
            setFloatParam (*pp, "mix", 1.0f);
            setBoolParam (*pp, "killDry", true);
            setBoolParam (*pp, "tap1mute", true);
            setFloatParam (*pp, "tap0gain", 1.0f);
            setChoiceParam (*pp, "tap0subdiv", 8);
        }
        setFloatParam (pCrush, "bitCrushBits", 4.0f);
        setFloatParam (pCrush, "degradeAmt", 0.75f);

        double quantDiff = 0.0;
        for (int blk = 0; blk < 40; ++blk)
        {
            juce::AudioBuffer<float> bc (2, 128), bq (2, 128);
            for (int s = 0; s < 128; ++s)
            {
                const float v = 0.55f * static_cast<float> (std::sin (juce::MathConstants<double>::twoPi * 440.0 * static_cast<double> (blk * 128 + s) / kSr));
                bc.setSample (0, s, v); bc.setSample (1, s, v);
                bq.setSample (0, s, v); bq.setSample (1, s, v);
            }
            pClean.processBlock (bc, midi);
            pCrush.processBlock (bq, midi);
            if (blk > 15)
                for (int s = 0; s < 128; ++s)
                    quantDiff += std::abs (bc.getSample (0, s) - bq.getSample (0, s));
        }
        EXPECT_TRUE (quantDiff > 80.0);

        // New DAC voicings (8-Bit=7, PT2399=8, OilCan=9) + VHS/Burn/RevTrem/Splice + FSR drop
        for (int dm : { 7, 8, 9 })
        {
            MegaDelayProcessor pd;
            pd.prepareToPlay (kSr, 128);
            pd.setActiveTapCount (2);
            setFloatParam (pd, "timeMs", 20.0f);
            setFloatParam (pd, "mix", 1.0f);
            setBoolParam (pd, "killDry", true);
            setBoolParam (pd, "tap1mute", true);
            setChoiceParam (pd, "dacModel", dm);
            setFloatParam (pd, "vhsScrape", 0.5f);
            setFloatParam (pd, "burnTape", 0.4f);
            setFloatParam (pd, "revTremAmt", 0.5f);
            setFloatParam (pd, "spliceClick", 0.8f);
            float maxAbs = 0.0f;
            bool finite = true;
            for (int blk = 0; blk < 40; ++blk)
            {
                juce::AudioBuffer<float> buf (2, 128);
                for (int s = 0; s < 128; ++s)
                {
                    const float v = 0.6f * static_cast<float> (std::sin (0.09 * static_cast<double> (blk * 128 + s)));
                    buf.setSample (0, s, v); buf.setSample (1, s, v);
                }
                pd.processBlock (buf, midi);
                for (int s = 0; s < 128; ++s)
                {
                    const float y = buf.getSample (0, s);
                    if (! std::isfinite (y)) finite = false;
                    maxAbs = std::max (maxAbs, std::abs (y));
                }
            }
            EXPECT_TRUE (finite);
            EXPECT_TRUE (maxAbs > 0.02f && maxAbs <= 1.0f);
            EXPECT_TRUE (pd.getSpliceClickCount() >= 3); // 40*128 = 5120 samples / 960 = 5 revolutions
        }

        // Momentary FSR clock drop starves output level down cleanly
        MegaDelayProcessor pFsr;
        pFsr.prepareToPlay (kSr, 128);
        pFsr.setActiveTapCount (2);
        setFloatParam (pFsr, "timeMs", 10.0f);
        setFloatParam (pFsr, "feedback", 0.0f);
        setFloatParam (pFsr, "mix", 1.0f);
        setBoolParam (pFsr, "killDry", true);
        setBoolParam (pFsr, "tap1mute", true);
        auto runTone = [&] (int blocks) -> double
        {
            double rms = 0.0;
            for (int blk = 0; blk < blocks; ++blk)
            {
                juce::AudioBuffer<float> buf (2, 128);
                for (int s = 0; s < 128; ++s)
                {
                    const float v = 0.5f * static_cast<float> (std::sin (0.07 * static_cast<double> (blk * 128 + s)));
                    buf.setSample (0, s, v); buf.setSample (1, s, v);
                }
                pFsr.processBlock (buf, midi);
                if (blk == blocks - 1)
                    for (int s = 0; s < 128; ++s) rms += buf.getSample (0, s) * buf.getSample (0, s);
            }
            return std::sqrt (rms / 128.0);
        };
        const double preRms = runTone (30);
        pFsr.setMomentaryFsrDrop (true);
        const double dropRms = runTone (180);
        pFsr.setMomentaryFsrDrop (false);
        EXPECT_TRUE (preRms > 0.12 && dropRms < preRms * 0.2);
    }

    // 3. Issue #8: Hilbert SSB linear Hz frequency shifter (> 40 dB sideband rejection), Spiral mode, Ghost, Barberpole, TZ flange & Magic
    {
        auto measureShift = [&] (float shiftHz, double wantedHz, double imageHz) -> double
        {
            MegaDelayProcessor ps;
            ps.prepareToPlay (kSr, 128);
            ps.setActiveTapCount (2);
            setFloatParam (ps, "timeMs", 8.0f);
            setFloatParam (ps, "feedback", 0.0f);
            setFloatParam (ps, "mix", 1.0f);
            setBoolParam (ps, "killDry", true);
            setBoolParam (ps, "tap1mute", true);
            setFloatParam (ps, "tap0gain", 1.0f);
            setChoiceParam (ps, "tap0subdiv", 8);
            setFloatParam (ps, "freqShiftHz", shiftHz);
            setChoiceParam (ps, "freqShiftMode", 0); // Once
            setFloatParam (ps, "freqShiftMix", 1.0f);
            EXPECT_TRUE (ps.hasActiveSpectralFxSettings());

            std::vector<float> cap;
            cap.reserve (24576);
            for (int blk = 0; blk < 192; ++blk)
            {
                juce::AudioBuffer<float> buf (2, 128);
                for (int s = 0; s < 128; ++s)
                {
                    const double ph = juce::MathConstants<double>::twoPi * 1000.0 * static_cast<double> (blk * 128 + s) / kSr;
                    const float v = 0.45f * static_cast<float> (std::sin (ph));
                    buf.setSample (0, s, v); buf.setSample (1, s, v);
                }
                ps.processBlock (buf, midi);
                for (int s = 0; s < 128; ++s)
                    cap.push_back (buf.getSample (0, s));
            }
            const double magWant = measureSingleBinMagnitude (cap, kSr, wantedHz, 8192);
            const double magImg  = std::max (1.0e-9, measureSingleBinMagnitude (cap, kSr, imageHz, 8192));
            EXPECT_TRUE (magWant > 0.12);
            return 20.0 * std::log10 (magWant / magImg);
        };

        const double upRejDb = measureShift (+350.0f, 1350.0, 650.0);
        const double dnRejDb = measureShift (-350.0f, 650.0, 1350.0);
        EXPECT_TRUE (upRejDb > 40.0);
        EXPECT_TRUE (dnRejDb > 40.0);

        // Continuous feedback spiral (+250 Hz) accumulates 1000 -> 1250 -> 1500 Hz across repeats
        auto measureSpiral1500 = [&] (int mode) -> double
        {
            MegaDelayProcessor ps;
            ps.prepareToPlay (kSr, 128);
            ps.setActiveTapCount (2);
            setFloatParam (ps, "timeMs", 15.0f);
            setFloatParam (ps, "feedback", 0.70f);
            setFloatParam (ps, "mix", 1.0f);
            setBoolParam (ps, "killDry", true);
            setBoolParam (ps, "fbAllTaps", true);
            setBoolParam (ps, "tap1mute", true);
            setFloatParam (ps, "tap0gain", 1.0f);
            setChoiceParam (ps, "tap0subdiv", 8);
            setFloatParam (ps, "freqShiftHz", 250.0f);
            setChoiceParam (ps, "freqShiftMode", mode);
            setFloatParam (ps, "freqShiftMix", 1.0f);

            std::vector<float> cap;
            cap.reserve (24576);
            for (int blk = 0; blk < 192; ++blk)
            {
                juce::AudioBuffer<float> buf (2, 128);
                for (int s = 0; s < 128; ++s)
                {
                    const double ph = juce::MathConstants<double>::twoPi * 1000.0 * static_cast<double> (blk * 128 + s) / kSr;
                    const float v = 0.25f * static_cast<float> (std::sin (ph));
                    buf.setSample (0, s, v); buf.setSample (1, s, v);
                }
                ps.processBlock (buf, midi);
                for (int s = 0; s < 128; ++s)
                    cap.push_back (buf.getSample (0, s));
            }
            return measureSingleBinMagnitude (cap, kSr, 1500.0, 8192);
        };
        const double once1500   = measureSpiral1500 (0);
        const double spiral1500 = measureSpiral1500 (1);
        EXPECT_TRUE (spiral1500 > once1500 * 10.0 + 0.015);

        // Ghost opposite-sign L/R detuned diffusion creates real stereo divergence from mono input
        MegaDelayProcessor pGh;
        pGh.prepareToPlay (kSr, 128);
        pGh.setActiveTapCount (2);
        setFloatParam (pGh, "timeMs", 12.0f); setFloatParam (pGh, "mix", 1.0f); setBoolParam (pGh, "killDry", true); setBoolParam (pGh, "tap1mute", true);
        setFloatParam (pGh, "ghostAmt", 0.85f);
        setFloatParam (pGh, "ghostDetuneHz", 12.0f);
        double ghLrDiff = 0.0;
        for (int blk = 0; blk < 50; ++blk)
        {
            juce::AudioBuffer<float> buf (2, 128);
            for (int s = 0; s < 128; ++s)
            {
                const float v = 0.4f * static_cast<float> (std::sin (0.08 * static_cast<double> (blk * 128 + s)));
                buf.setSample (0, s, v); buf.setSample (1, s, v);
            }
            pGh.processBlock (buf, midi);
            if (blk > 15)
                for (int s = 0; s < 128; ++s)
                    ghLrDiff += std::abs (buf.getSample (0, s) - buf.getSample (1, s));
        }
        EXPECT_TRUE (ghLrDiff > 40.0);

        // Barberpole (+/-), Dynamic Flanger, Through-Zero Flanger, Vertical BBD Flanger & Magic all stay bounded & finite
        for (int m = 1; m <= 4; ++m)
        {
            MegaDelayProcessor pm;
            pm.prepareToPlay (kSr, 128);
            pm.setActiveTapCount (2);
            setFloatParam (pm, "timeMs", 12.0f); setFloatParam (pm, "mix", 1.0f); setBoolParam (pm, "killDry", true); setBoolParam (pm, "tap1mute", true);
            setChoiceParam (pm, "spectralModMode", m);
            setFloatParam (pm, "spectralModRate", m == 1 ? -1.4f : 1.2f);
            setFloatParam (pm, "spectralModDepth", 1.0f);
            setFloatParam (pm, "spectralModFb", m == 3 ? -0.5f : 0.72f);
            setFloatParam (pm, "magicAmt", m == 4 ? 0.85f : 0.0f);
            float maxAbs = 0.0f;
            float minBlkRms = 999.0f, maxBlkRms = 0.0f;
            bool finite = true;
            for (int blk = 0; blk < 160; ++blk)
            {
                juce::AudioBuffer<float> buf (2, 128);
                for (int s = 0; s < 128; ++s)
                {
                    const float v = 0.45f * static_cast<float> (std::sin (juce::MathConstants<double>::twoPi * 800.0 * static_cast<double> (blk * 128 + s) / kSr));
                    buf.setSample (0, s, v); buf.setSample (1, s, v);
                }
                pm.processBlock (buf, midi);
                double sq = 0.0;
                for (int s = 0; s < 128; ++s)
                {
                    const float y = buf.getSample (0, s);
                    if (! std::isfinite (y)) finite = false;
                    maxAbs = std::max (maxAbs, std::abs (y));
                    sq += y * y;
                }
                if (blk > 20)
                {
                    const float r = static_cast<float> (std::sqrt (sq / 128.0));
                    minBlkRms = std::min (minBlkRms, r);
                    maxBlkRms = std::max (maxBlkRms, r);
                }
            }
            EXPECT_TRUE (finite);
            EXPECT_TRUE (maxAbs > 0.05f && maxAbs <= 1.0f);
            if (m == 3) // Through-zero inverted flanger creates a deep zero-crossing cancellation null
                EXPECT_TRUE (minBlkRms < maxBlkRms * 0.25f);
        }
    }

    // 4. XML state round-trip + UI callout audit for Mod, Shift, and expanded Wear
    {
        MegaDelayProcessor pSrc, pDst;
        setChoiceParam (pSrc, "dacModel", 9); // OilCan
        setChoiceParam (pSrc, "clockModWave", 3); // Chaos
        setChoiceParam (pSrc, "overModScale", 3); // 16X
        setFloatParam (pSrc, "vcoFactor", 0.65f);
        setFloatParam (pSrc, "selfFmAmt", 0.42f);
        setFloatParam (pSrc, "envWarpAmt", 0.71f);
        setBoolParam (pSrc, "envWarpRunaway", true);
        setFloatParam (pSrc, "bitCrushBits", 8.0f);
        setFloatParam (pSrc, "spliceClick", 0.55f);
        setFloatParam (pSrc, "freqShiftHz", -420.0f);
        setChoiceParam (pSrc, "freqShiftMode", 1); // Spiral
        setFloatParam (pSrc, "ghostAmt", 0.6f);
        setChoiceParam (pSrc, "spectralModMode", 3); // TZFlng
        setFloatParam (pSrc, "magicAmt", 0.48f);

        juce::MemoryBlock state;
        pSrc.getStateInformation (state);
        pDst.setStateInformation (state.getData(), static_cast<int> (state.getSize()));
        EXPECT_NEAR (getRawParam (pDst, "dacModel"), 9.0, 0.01);
        EXPECT_NEAR (getRawParam (pDst, "clockModWave"), 3.0, 0.01);
        EXPECT_NEAR (getRawParam (pDst, "overModScale"), 3.0, 0.01);
        EXPECT_NEAR (getRawParam (pDst, "vcoFactor"), 0.65, 0.01);
        EXPECT_NEAR (getRawParam (pDst, "selfFmAmt"), 0.42, 0.01);
        EXPECT_NEAR (getRawParam (pDst, "envWarpAmt"), 0.71, 0.01);
        EXPECT_TRUE (getRawParam (pDst, "envWarpRunaway") > 0.5f);
        EXPECT_NEAR (getRawParam (pDst, "bitCrushBits"), 8.0, 0.1);
        EXPECT_NEAR (getRawParam (pDst, "freqShiftHz"), -420.0, 0.5);
        EXPECT_NEAR (getRawParam (pDst, "freqShiftMode"), 1.0, 0.01);
        EXPECT_NEAR (getRawParam (pDst, "spectralModMode"), 3.0, 0.01);
        EXPECT_NEAR (getRawParam (pDst, "magicAmt"), 0.48, 0.01);

        MegaDelayEditor ed (pDst);
        ed.toggleVoiceDrawer();
        ed.setSize (1200, 760);
        for (int tab : { 1, 2 })
        {
            ed.setToneModTab (tab);
            juce::StringArray lTxt, bTxt;
            collectLabelsAndCheckControlsRecursive (ed, true, lTxt, bTxt);
            EXPECT_TRUE (lTxt.size() >= 15);
        }
    }
}

void testPedalRigsAndStereoModPhase()
{
    // 1. Stereo L/R clock modulation phase offset (clockModStereoPhase = 180 deg) creates L/R divergence from mono sine
    {
        auto measureLrDiff = [] (float phaseDeg) -> double
        {
            MegaDelayProcessor p;
            p.prepareToPlay (48000.0, 128);
            p.setActiveTapCount (2);
            setFloatParam (p, "timeMs", 80.0f);
            setFloatParam (p, "feedback", 0.0f);
            setFloatParam (p, "mix", 1.0f);
            setBoolParam  (p, "killDry", true);
            setFloatParam (p, "tap0pan", 0.0f);
            setFloatParam (p, "tap1gain", 0.0f);
            setChoiceParam (p, "clockModWave", 1); // Morph
            setFloatParam (p, "clockModRate", 3.5f);
            setFloatParam (p, "clockModDepth", 0.65f);
            setFloatParam (p, "clockModStereoPhase", phaseDeg);

            double diffSq = 0.0;
            juce::MidiBuffer m;
            for (int b = 0; b < 90; ++b)
            {
                juce::AudioBuffer<float> buf (2, 128);
                for (int s = 0; s < 128; ++s)
                {
                    const float v = 0.5f * std::sin (2.0f * juce::MathConstants<float>::pi * 440.0f
                                                     * static_cast<float> (b * 128 + s) / 48000.0f);
                    buf.setSample (0, s, v);
                    buf.setSample (1, s, v);
                }
                p.processBlock (buf, m);
                if (b >= 30)
                {
                    for (int s = 0; s < 128; ++s)
                    {
                        const double d = static_cast<double> (buf.getSample (0, s) - buf.getSample (1, s));
                        diffSq += d * d;
                    }
                }
            }
            return std::sqrt (diffSq / static_cast<double> (60 * 128));
        };

        const double monoDiff   = measureLrDiff (0.0f);
        const double stereoDiff = measureLrDiff (180.0f);
        EXPECT_TRUE (monoDiff < 1.0e-5);
        EXPECT_TRUE (stereoDiff > 0.05);
    }

    // 2. All built-in Pedal Rigs load cleanly, keep getNumPrograms() == 10, have valid param IDs, and process finite audio
    MegaDelayProcessor proc;
    proc.prepareToPlay (48000.0, 128);
    EXPECT_TRUE (proc.getNumPrograms() == 10);
    EXPECT_TRUE (proc.getNumPedalRigs() == 64);
    EXPECT_TRUE (proc.getActiveRigIndex() == -1);

    auto isValidRigParamId = [&] (const juce::String& pid) -> bool
    {
        if (pid.startsWith ("tap*"))
        {
            const auto suf = pid.substring (4);
            if (suf == "revGrad" || suf == "panAlt" || suf == "detuneAlt" || suf == "serial2xN" || suf == "hiCutDarken")
                return true;
            return proc.getAPVTS().getParameter ("tap0" + suf) != nullptr;
        }
        return proc.getAPVTS().getParameter (pid) != nullptr;
    };

    for (int r = 0; r < proc.getNumPedalRigs(); ++r)
    {
        const auto def = proc.getPedalRigDefinition (r);
        EXPECT_TRUE (def.name.isNotEmpty());
        EXPECT_TRUE (def.subtitle.isNotEmpty());
        EXPECT_TRUE (def.category.isNotEmpty());
        for (const auto& pInit : def.params)
            EXPECT_TRUE (isValidRigParamId (pInit.paramId));
        for (int m = 0; m < MegaDelayProcessor::kNumRigMacros; ++m)
        {
            EXPECT_TRUE (def.macros[static_cast<size_t> (m)].name.isNotEmpty());
            EXPECT_TRUE (! def.macros[static_cast<size_t> (m)].targets.empty());
            for (const auto& tgt : def.macros[static_cast<size_t> (m)].targets)
                EXPECT_TRUE (isValidRigParamId (tgt.paramId));
        }

        proc.loadPedalRig (r);
        EXPECT_TRUE (proc.getActiveRigIndex() == r);
        EXPECT_TRUE (proc.hasActiveRig());
        EXPECT_TRUE (proc.getActivePresetDisplayName() == proc.getPedalRigName (r));

        juce::MidiBuffer m;
        bool finiteOk = true;
        double energy = 0.0;
        for (int b = 0; b < 24; ++b)
        {
            juce::AudioBuffer<float> buf (2, 128);
            for (int s = 0; s < 128; ++s)
            {
                const float v = (b < 6) ? 0.45f * std::sin (0.11f * static_cast<float> (b * 128 + s)) : 0.0f;
                buf.setSample (0, s, v);
                buf.setSample (1, s, v);
            }
            proc.processBlock (buf, m);
            for (int ch = 0; ch < 2; ++ch)
            {
                for (int s = 0; s < 128; ++s)
                {
                    const float x = buf.getSample (ch, s);
                    if (! std::isfinite (x))
                        finiteOk = false;
                    energy += static_cast<double> (x) * static_cast<double> (x);
                }
            }
        }
        EXPECT_TRUE (finiteOk);
        EXPECT_TRUE (energy > 0.02);
    }

    // 3. Verify presetLockCore preserves timeMs, mix, killDry, and numTaps when swapping rigs
    const int bbdIdx = findRigIndexByName (proc, "Dual MN3005 BBD");
    const int oilIdx = findRigIndexByName (proc, "Dark Oil Can");
    const int revIdx = findRigIndexByName (proc, "Multi-Tap Reverse");
    const int haloIdx = findRigIndexByName (proc, "Dual Series Halo");
    EXPECT_TRUE (bbdIdx >= 0 && oilIdx >= 0 && revIdx >= 0 && haloIdx >= 0);

    proc.loadPedalRig (bbdIdx); // Dual MN3005 BBD (2 taps, 390 ms)
    setFloatParam (proc, "timeMs", 612.0f);
    setFloatParam (proc, "mix", 0.71f);
    setBoolParam  (proc, "killDry", true);
    proc.setActiveTapCount (5);
    proc.setPresetLockCore (true);

    proc.loadPedalRig (oilIdx); // Dark Oil Can (normally 3 taps, 410 ms, 48% mix)
    EXPECT_TRUE (proc.isPresetLockCoreEnabled());
    EXPECT_NEAR (getRawParam (proc, "timeMs"), 612.0f, 0.5);
    EXPECT_NEAR (getRawParam (proc, "mix"), 0.71f, 0.02);
    EXPECT_TRUE (getRawParam (proc, "killDry") > 0.5f);
    EXPECT_TRUE (proc.getActiveTapCount() == 5);
    EXPECT_TRUE (juce::roundToInt (getRawParam (proc, "dacModel")) == 9); // OilCan circuit still loaded!

    proc.setPresetLockCore (false);

    // 4. Level 2 headless macro automation updates underlying APVTS parameters without an editor open
    proc.loadPedalRig (bbdIdx); // Phase is macro 1 -> clockModStereoPhase (0..180 deg)
    setFloatParam (proc, "rigMacro1", 0.25f);
    setFloatParam (proc, "rigMacro2", 0.90f); // Tone -> tap*hiCut wildcard
    proc.pollRigMacroAutomation();
    EXPECT_NEAR (getRawParam (proc, "clockModStereoPhase"), 45.0f, 1.5);
    EXPECT_TRUE (getRawParam (proc, "tap0hiCut") > 6500.0f);
    EXPECT_TRUE (getRawParam (proc, "tap1hiCut") > 6500.0f);

    // Quick routing toggle Par / Ping / Ser
    proc.setRigQuickRoutingMode (2);
    EXPECT_TRUE (proc.getRigQuickRoutingMode() == 2);
    proc.setRigQuickRoutingMode (0);
    EXPECT_TRUE (proc.getRigQuickRoutingMode() == 0);
    proc.setRigQuickRoutingMode (1);
    EXPECT_TRUE (proc.getRigQuickRoutingMode() == 1);

    // 5. XML getStateInformation / setStateInformation round-trips activeRigIndex, macros, lock, and custom <RigProfile>
    proc.loadPedalRig (revIdx); // Multi-Tap Reverse
    setFloatParam (proc, "rigMacro2", 0.85f); // Reverse gradient
    proc.pollRigMacroAutomation();
    EXPECT_TRUE (getRawParam (proc, "tap5reverse") > 0.5f);
    proc.setPresetLockCore (true);

    juce::MemoryBlock stateBlob;
    proc.getStateInformation (stateBlob);

    MegaDelayProcessor restored;
    restored.setStateInformation (stateBlob.getData(), static_cast<int> (stateBlob.getSize()));
    EXPECT_TRUE (restored.getActiveRigIndex() == revIdx);
    EXPECT_TRUE (restored.isPresetLockCoreEnabled());
    EXPECT_NEAR (getRawParam (restored, "rigMacro2"), 0.85f, 0.01);
    EXPECT_TRUE (restored.getActiveRigDefinition().name == "Multi-Tap Reverse");

    // Switching back to a standard factory preset clears activeRigIndex
    restored.setPresetLockCore (false);
    restored.setCurrentProgram (1);
    EXPECT_TRUE (restored.getActiveRigIndex() == -1);
    EXPECT_TRUE (! restored.hasActiveRig());

    // Custom <RigProfile> round-trip
    RigDefinition custom = proc.getPedalRigDefinition (haloIdx);
    custom.name = "Studio Halo Mod";
    custom.subtitle = "Custom user rig profile";
    custom.macros[0].name = "Wash";
    restored.setCustomRigProfile (custom);
    juce::MemoryBlock customBlob;
    restored.getStateInformation (customBlob);
    MegaDelayProcessor restoredCustom;
    restoredCustom.setStateInformation (customBlob.getData(), static_cast<int> (customBlob.getSize()));
    EXPECT_TRUE (restoredCustom.hasActiveRig());
    EXPECT_TRUE (restoredCustom.getActiveRigDefinition().name == "Studio Halo Mod");
    EXPECT_TRUE (restoredCustom.getActiveRigDefinition().macros[0].name == "Wash");

    // 6. Level 3 RigFaceplateView audit (hidden by default, tooltips <= 4 words, scale == 1.0, unclipped across all 5 rigs)
    MegaDelayProcessor uiProc;
    MegaDelayEditor ed (uiProc);
    EXPECT_TRUE (! ed.isRigViewVisible());
    ed.setRigViewVisible (true);
    EXPECT_TRUE (ed.isRigViewVisible());
    EXPECT_TRUE (uiProc.getActiveRigIndex() == 0); // auto-loads Rig 0 when opening without active rig

    for (int r = 0; r < uiProc.getNumPedalRigs(); ++r)
    {
        uiProc.loadPedalRig (r);
        ed.refreshUiForTest();
        for (int w : { 1080, 940 })
        {
            ed.setSize (w, 446);
            ed.resized();
            juce::StringArray lTxt, bTxt;
            collectLabelsAndCheckControlsRecursive (ed, false, lTxt, bTxt);
        }
    }

    // Verify RigFaceplateView exposes 7 rotary pedal knobs (>= 78 px wide)
    int rotaryCount = 0;
    for (int i = 0; i < ed.getNumChildComponents(); ++i)
    {
        auto* child = ed.getChildComponent (i);
        if (child != nullptr && child->isVisible())
        {
            for (int j = 0; j < child->getNumChildComponents(); ++j)
                if (auto* s = dynamic_cast<juce::Slider*> (child->getChildComponent (j)))
                    if (s->isVisible() && s->isRotary() && s->getWidth() >= 78)
                        ++rotaryCount;
        }
    }
    EXPECT_TRUE (rotaryCount == 7);

    // Dive In returns to full rack editor
    ed.setRigViewVisible (false);
    EXPECT_TRUE (! ed.isRigViewVisible());
}

void testZoneCPhysicsAndMemoryLab()
{
    constexpr double kSr = 48000.0;
    juce::MidiBuffer emptyMidi;

    // 1. Issue #4: Eltro 4-head rotary drum & Publison/AMS Xing autocorrelation pitch modes
    for (int pMode = 1; pMode <= 2; ++pMode)
    {
        MegaDelayProcessor proc;
        proc.prepareToPlay (kSr, 128);
        proc.setActiveTapCount (2);
        setFloatParam (proc, "timeMs", 10.0f);
        setFloatParam (proc, "feedback", 0.0f);
        setFloatParam (proc, "mix", 1.0f);
        setBoolParam (proc, "killDry", true);
        setBoolParam (proc, "tap1mute", true);
        setFloatParam (proc, "tap0gain", 1.0f);
        setChoiceParam (proc, "tap0subdiv", 8);
        setChoiceParam (proc, "tap0pitch", 6); // +12 st
        setChoiceParam (proc, "playheadPitchMode", pMode);

        std::vector<float> cap;
        cap.reserve (24000);
        for (int blk = 0; blk < 180; ++blk)
        {
            juce::AudioBuffer<float> buf (2, 128);
            for (int s = 0; s < 128; ++s)
            {
                const float v = 0.45f * static_cast<float> (std::sin (juce::MathConstants<double>::twoPi * 440.0 * static_cast<double> (blk * 128 + s) / kSr));
                buf.setSample (0, s, v);
                buf.setSample (1, s, v);
            }
            proc.processBlock (buf, emptyMidi);
            for (int s = 0; s < 128; ++s)
            {
                EXPECT_TRUE (std::isfinite (buf.getSample (0, s)));
                cap.push_back (buf.getSample (0, s));
            }
        }
        const double mag880 = measurePeakBandMagnitude (cap, kSr, 880.0, 28.0, 4.0, 6000);
        EXPECT_TRUE (mag880 > 0.04);
    }

    // 2. Issue #4: Cooper Time Cube waveguide (Dual 14ms L / 16ms R)
    {
        MegaDelayProcessor proc;
        proc.prepareToPlay (kSr, 128);
        proc.setActiveTapCount (2);
        setBoolParam (proc, "delayOff", true);
        setFloatParam (proc, "feedback", 0.0f);
        setFloatParam (proc, "mix", 1.0f);
        setBoolParam (proc, "killDry", true);
        setBoolParam (proc, "tap1mute", true);
        setFloatParam (proc, "tap0gain", 1.0f);
        setChoiceParam (proc, "cooperMode", 4); // Dual 14ms L / 16ms R
        setFloatParam (proc, "cooperMix", 1.0f);

        int peakIdxL = -1, peakIdxR = -1;
        float peakValL = 0.0f, peakValR = 0.0f;
        for (int blk = 0; blk < 16; ++blk)
        {
            juce::AudioBuffer<float> buf (2, 128);
            buf.clear();
            if (blk == 0)
            {
                buf.setSample (0, 0, 0.9f);
                buf.setSample (1, 0, 0.9f);
            }
            proc.processBlock (buf, emptyMidi);
            for (int s = 0; s < 128; ++s)
            {
                const int gIdx = blk * 128 + s;
                if (gIdx > 400) // skip direct dry passthrough at sample 0
                {
                    if (std::abs (buf.getSample (0, s)) > peakValL) { peakValL = std::abs (buf.getSample (0, s)); peakIdxL = gIdx; }
                    if (std::abs (buf.getSample (1, s)) > peakValR) { peakValR = std::abs (buf.getSample (1, s)); peakIdxR = gIdx; }
                }
            }
        }
        // 14ms = 672 samples, 16ms = 768 samples (plus waveguide allpass dispersion)
        EXPECT_TRUE (peakValL > 0.08f && peakValR > 0.08f);
        EXPECT_TRUE (peakIdxL >= 650 && peakIdxL <= 740);
        EXPECT_TRUE (peakIdxR > peakIdxL + 70 && peakIdxR <= 840);
    }

    // 3. Issue #4: Abbey Road Negative-Delay ADT (25ms lookahead PDC) & S.T.E.E.D. RS127 EQ
    {
        MegaDelayProcessor proc;
        proc.prepareToPlay (kSr, 128);
        proc.setActiveTapCount (2);
        setFloatParam (proc, "timeMs", 600.0f);
        setFloatParam (proc, "feedback", 0.0f);
        setFloatParam (proc, "mix", 0.5f);
        setBoolParam (proc, "killDry", false);
        setBoolParam (proc, "tap0mute", true);
        setBoolParam (proc, "tap1mute", true);
        setBoolParam (proc, "adtEnable", true);
        setFloatParam (proc, "adtOffsetMs", -15.0f); // 15ms BEFORE dry!
        setFloatParam (proc, "adtDepth", 0.0f);
        setFloatParam (proc, "steedEqAmt", 0.5f);

        std::vector<float> outL;
        outL.reserve (2048);
        for (int blk = 0; blk < 16; ++blk)
        {
            juce::AudioBuffer<float> buf (2, 128);
            buf.clear();
            if (blk == 0)
            {
                buf.setSample (0, 0, 0.9f);
                buf.setSample (1, 0, 0.9f);
            }
            proc.processBlock (buf, emptyMidi);
            for (int s = 0; s < 128; ++s)
                outL.push_back (buf.getSample (0, s));
        }

        // PDC must report exact 25 ms lookahead (1200 samples at 48 kHz)
        EXPECT_TRUE (proc.getLatencySamples() >= 1200);
        // Find peak around 10 ms (480 samples, ADT negative-delay voice) and 25 ms (1200 samples, PDC-delayed dry)
        float earlyPeak = 0.0f;
        int earlyIdx = -1;
        for (int i = 420; i <= 540; ++i)
            if (std::abs (outL[static_cast<size_t> (i)]) > earlyPeak) { earlyPeak = std::abs (outL[static_cast<size_t> (i)]); earlyIdx = i; }
        float dryPeak = 0.0f;
        int dryIdx = -1;
        for (int i = 1160; i <= 1240; ++i)
            if (std::abs (outL[static_cast<size_t> (i)]) > dryPeak) { dryPeak = std::abs (outL[static_cast<size_t> (i)]); dryIdx = i; }
        EXPECT_TRUE (earlyPeak > 0.10f && dryPeak > 0.25f);
        EXPECT_TRUE (earlyIdx >= 460 && earlyIdx <= 510 && dryIdx == 1200);

        // Turning ADT off clears lookahead latency
        setBoolParam (proc, "adtEnable", false);
        juce::AudioBuffer<float> zb (2, 128);
        zb.clear();
        proc.processBlock (zb, emptyMidi);
        EXPECT_TRUE (proc.getLatencySamples() == 0);
    }

    // 4. Issue #4: u-he Satin Tape Mechanics (IPS HF rolloff, Crosstalk bleed, Dolby A exciter)
    {
        auto measureHfGain = [&] (int ipsMode, bool dolbyA, float crosstalk, float& outRightRms)
        {
            MegaDelayProcessor proc;
            proc.prepareToPlay (kSr, 128);
            proc.setActiveTapCount (2);
            setBoolParam (proc, "delayOff", true);
            setFloatParam (proc, "feedback", 0.0f);
            setFloatParam (proc, "mix", 1.0f);
            setBoolParam (proc, "killDry", true);
            setBoolParam (proc, "tap1mute", true);
            setFloatParam (proc, "tap0gain", 1.0f);
            setChoiceParam (proc, "satinIps", ipsMode);
            setFloatParam (proc, "satinCrosstalk", crosstalk);
            setBoolParam (proc, "satinDolbyA", dolbyA);

            double sumL = 0.0, sumR = 0.0;
            int cnt = 0;
            for (int blk = 0; blk < 24; ++blk)
            {
                juce::AudioBuffer<float> buf (2, 128);
                buf.clear();
                for (int s = 0; s < 128; ++s)
                {
                    const float v = 0.08f * static_cast<float> (std::sin (juce::MathConstants<double>::twoPi * 10000.0 * static_cast<double> (blk * 128 + s) / kSr));
                    buf.setSample (0, s, v);
                    buf.setSample (1, s, 0.0f); // Left-only to verify crosstalk bleed into Right
                }
                proc.processBlock (buf, emptyMidi);
                if (blk >= 8)
                {
                    for (int s = 0; s < 128; ++s)
                    {
                        sumL += static_cast<double> (buf.getSample (0, s)) * buf.getSample (0, s);
                        sumR += static_cast<double> (buf.getSample (1, s)) * buf.getSample (1, s);
                        ++cnt;
                    }
                }
            }
            outRightRms = static_cast<float> (std::sqrt (sumR / std::max (1, cnt)));
            return static_cast<float> (std::sqrt (sumL / std::max (1, cnt)));
        };

        float rightNoXt = 0.0f, rightWithXt = 0.0f, rightDolby = 0.0f, rightSlow = 0.0f;
        const float rms30Ips   = measureHfGain (1, false, 0.0f, rightNoXt);
        const float rms1875Ips = measureHfGain (5, false, 0.0f, rightSlow);
        const float rmsDolby   = measureHfGain (0, true, 0.0f, rightDolby);
        const float rmsBase    = measureHfGain (0, false, 0.25f, rightWithXt);
        EXPECT_TRUE (rms1875Ips < rms30Ips * 0.55f); // slow 1.875 IPS rolls off 10 kHz strongly vs 30 IPS
        EXPECT_TRUE (rmsDolby > rmsBase * 1.15f);    // Dolby A excites quiet 10 kHz air
        EXPECT_TRUE (rightNoXt < 0.0005f && rightWithXt > 0.005f); // Crosstalk bleeds L -> R
    }

    // 5. Issue #5: 3-Min Rolling Memory Scan (off-thread alloc + past audio recall)
    {
        MegaDelayProcessor proc;
        proc.setRollingMemoryMaxSecondsForTest (4.0f); // fast lightweight allocation for unit test
        proc.prepareToPlay (kSr, 128);
        proc.setActiveTapCount (2);
        setBoolParam (proc, "delayOff", true);
        setFloatParam (proc, "feedback", 0.0f);
        setFloatParam (proc, "mix", 1.0f);
        setBoolParam (proc, "killDry", true);
        setBoolParam (proc, "tap1mute", true);
        setFloatParam (proc, "tap0gain", 1.0f);
        setBoolParam (proc, "memScanEnable", true);
        setFloatParam (proc, "memScanPos", 0.75f);
        setFloatParam (proc, "memScanMix", 1.0f);
        proc.ensureMemoryScanReady();
        EXPECT_TRUE (proc.isMemoryScanAllocated());

        // Feed 0.3s burst of 500 Hz tone, then 0.9s silence; verify scanned memory recalls the earlier tone!
        for (int blk = 0; blk < 120; ++blk)
        {
            juce::AudioBuffer<float> buf (2, 128);
            for (int s = 0; s < 128; ++s)
            {
                const float v = 0.5f * static_cast<float> (std::sin (juce::MathConstants<double>::twoPi * 500.0 * static_cast<double> (blk * 128 + s) / kSr));
                buf.setSample (0, s, v);
                buf.setSample (1, s, v);
            }
            proc.processBlock (buf, emptyMidi);
        }
        float recalledPeak = 0.0f;
        for (int blk = 0; blk < 340; ++blk)
        {
            juce::AudioBuffer<float> buf (2, 128);
            buf.clear();
            proc.processBlock (buf, emptyMidi);
            if (blk >= 80)
                recalledPeak = std::max (recalledPeak, buf.getMagnitude (0, 0, 128));
        }
        EXPECT_TRUE (proc.getRollingMemoryValidSamples() > 40000);
        EXPECT_TRUE (recalledPeak > 0.10f);
    }

    // 6. Issue #5: MIDI 1V/Oct pitch tracking on frozen loop + 300ms Loop-Edit Window + Click-Free Buffer Jump
    {
        MegaDelayProcessor proc;
        proc.prepareToPlay (kSr, 128);
        proc.setActiveTapCount (2);
        setFloatParam (proc, "timeMs", 250.0f);
        setFloatParam (proc, "feedback", 0.0f);
        setFloatParam (proc, "mix", 1.0f);
        setBoolParam (proc, "killDry", true);
        setBoolParam (proc, "tap1mute", true);
        setFloatParam (proc, "tap0gain", 1.0f);
        setChoiceParam (proc, "tap0subdiv", 8);

        // Prime delay buffer with 440 Hz sine
        for (int blk = 0; blk < 140; ++blk)
        {
            juce::AudioBuffer<float> buf (2, 128);
            for (int s = 0; s < 128; ++s)
            {
                const float v = 0.5f * static_cast<float> (std::sin (juce::MathConstants<double>::twoPi * 440.0 * static_cast<double> (blk * 128 + s) / kSr));
                buf.setSample (0, s, v);
                buf.setSample (1, s, v);
            }
            proc.processBlock (buf, emptyMidi);
        }

        // Freeze + enable MIDI 1V/Oct and send NoteOn 72 (+12 st above root 60 -> 880 Hz!)
        setBoolParam (proc, "freeze", true);
        setBoolParam (proc, "midiPitchEnable", true);
        setFloatParam (proc, "midiPitchRoot", 60.0f);
        juce::MidiBuffer noteOnMidi;
        noteOnMidi.addEvent (juce::MidiMessage::noteOn (1, 72, static_cast<juce::uint8> (100)), 0);

        std::vector<float> cap;
        cap.reserve (32768);
        for (int blk = 0; blk < 220; ++blk)
        {
            juce::AudioBuffer<float> buf (2, 128);
            buf.clear();
            proc.processBlock (buf, blk == 0 ? noteOnMidi : emptyMidi);
            for (int s = 0; s < 128; ++s)
                cap.push_back (buf.getSample (0, s));
        }
        // Wait past 250 ms tap0 delay (12000 samples) so we measure the newly frozen 1V/Oct 880 Hz audio
        const double mag880 = measurePeakBandMagnitude (cap, kSr, 880.0, 24.0, 4.0, 12800);
        EXPECT_TRUE (mag880 > 0.08);

        // Enable 300ms Loop-Edit Window + trim + Quantized Buffer Jumps; verify click-free jumps fire cleanly
        setBoolParam (proc, "loopEditWindow", true);
        setFloatParam (proc, "loopStartTrimMs", 30.0f);
        setFloatParam (proc, "loopEndTrimMs", 30.0f);
        setChoiceParam (proc, "bufJumpMode", 1); // Quant
        setFloatParam (proc, "bufJumpRate", 12.0f);
        setFloatParam (proc, "bufJumpProb", 1.0f);

        // Flush past the 250ms tap0 delay so loopEditWindow + jump transitions are active in tap0 output
        float prevSample = 0.0f;
        float maxDelta = 0.0f;
        bool hasPrev = false;
        for (int blk = 0; blk < 220; ++blk)
        {
            juce::AudioBuffer<float> buf (2, 128);
            buf.clear();
            proc.processBlock (buf, emptyMidi);
            if (blk >= 110)
            {
                for (int s = 0; s < 128; ++s)
                {
                    const float cur = buf.getSample (0, s);
                    EXPECT_TRUE (std::isfinite (cur));
                    if (hasPrev)
                        maxDelta = std::max (maxDelta, std::abs (cur - prevSample));
                    prevSample = cur;
                    hasPrev = true;
                }
            }
        }
        EXPECT_TRUE (proc.getBufferJumpCount() >= 2);
        EXPECT_TRUE (maxDelta < 0.25f); // 6ms seam + 8ms raised-cosine jump splice keeps transitions click-free
    }
}

void testZoneCMicroLoopSequencerAndRobots()
{
    constexpr double kSr = 48000.0;
    juce::MidiBuffer emptyMidi;

    // 1. Issue #9: Micro-Loop Stutter (15-150ms), Dropper, Trimmer, Stretch Weave, 16-Step Slicer & Tap Scanner
    {
        MegaDelayProcessor proc;
        proc.prepareToPlay (kSr, 128);
        proc.setActiveTapCount (4);
        setFloatParam (proc, "timeMs", 80.0f);
        setFloatParam (proc, "feedback", 0.35f);
        setFloatParam (proc, "mix", 1.0f);
        setBoolParam (proc, "killDry", true);
        setFloatParam (proc, "microLoopMs", 45.0f);
        setFloatParam (proc, "microLoopMix", 0.75f);
        setFloatParam (proc, "stretchWeaveAmt", 0.65f);
        setChoiceParam (proc, "slicerMode", 1); // Pulse 16-step gate
        setFloatParam (proc, "slicerDepth", 0.85f);
        setFloatParam (proc, "slicerRateHz", 16.0f);
        setChoiceParam (proc, "tapScannerMode", 1); // Forward tap scanner
        setFloatParam (proc, "tapScannerRateHz", 10.0f);

        int maxSeenScanTap = 0;
        float peakOut = 0.0f;
        float minBlockRms = 1.0f;
        float maxBlockRms = 0.0f;
        for (int blk = 0; blk < 260; ++blk)
        {
            juce::AudioBuffer<float> buf (2, 128);
            for (int s = 0; s < 128; ++s)
            {
                const float v = 0.45f * static_cast<float> (std::sin (juce::MathConstants<double>::twoPi * 330.0 * static_cast<double> (blk * 128 + s) / kSr));
                buf.setSample (0, s, v);
                buf.setSample (1, s, v);
            }
            proc.processBlock (buf, emptyMidi);
            maxSeenScanTap = std::max (maxSeenScanTap, proc.getTapScannerCurrentTap());
            if (blk >= 60)
            {
                float rms = buf.getRMSLevel (0, 0, 128);
                minBlockRms = std::min (minBlockRms, rms);
                maxBlockRms = std::max (maxBlockRms, rms);
                peakOut = std::max (peakOut, buf.getMagnitude (0, 0, 128));
                for (int s = 0; s < 128; ++s)
                    EXPECT_TRUE (std::isfinite (buf.getSample (0, s)) && std::isfinite (buf.getSample (1, s)));
            }
        }
        // Scanner advanced across taps, slicer carved audible rhythmic contrast, output stayed bounded & finite
        EXPECT_TRUE (maxSeenScanTap >= 2);
        EXPECT_TRUE (peakOut > 0.08f && peakOut <= 1.0f);
        EXPECT_TRUE (maxBlockRms > minBlockRms * 2.5f);
    }

    // 2. Issue #10: Clocked 8-Snapshot Preset Sequencer + XML Persistence
    {
        MegaDelayProcessor proc;
        proc.prepareToPlay (kSr, 128);
        setFloatParam (proc, "timeMs", 200.0f);
        proc.captureSeqSnapshot (0);
        setFloatParam (proc, "timeMs", 700.0f);
        proc.captureSeqSnapshot (1);
        EXPECT_TRUE (proc.hasSeqSnapshot (0) && proc.hasSeqSnapshot (1));

        // Save/load state round-trip preserves SeqSnapshots & Robot custom targets
        proc.setRobotCustomParamId (0, "feedback");
        juce::MemoryBlock state;
        proc.getStateInformation (state);

        MegaDelayProcessor restored;
        restored.prepareToPlay (kSr, 128);
        restored.setStateInformation (state.getData(), static_cast<int> (state.getSize()));
        EXPECT_TRUE (restored.hasSeqSnapshot (0) && restored.hasSeqSnapshot (1));
        EXPECT_TRUE (restored.getRobotCustomParamId (0) == "feedback");

        // Clocked sequencer steps between Slot 0 (200ms) and Slot 1 (700ms)
        setChoiceParam (restored, "seqMode", 1); // Fwd
        setFloatParam (restored, "seqRateHz", 4.0f);
        setFloatParam (restored, "seqSmooth", 0.0f);
        restored.recallSeqSnapshot (0);
        EXPECT_NEAR (getRawParam (restored, "timeMs"), 200.0f, 2.0);
        restored.advanceSequencerSteps (1);
        EXPECT_TRUE (restored.getSeqCurrentStep() == 1);
        EXPECT_NEAR (getRawParam (restored, "timeMs"), 700.0f, 2.0);
    }

    // 3. Issue #10: Per-Knob "Robot" Modulators (LFO, Env, RevEnv, Ramp)
    {
        MegaDelayProcessor proc;
        proc.prepareToPlay (kSr, 128);
        setFloatParam (proc, "feedback", 0.50f);
        setChoiceParam (proc, "robot0Target", 2); // Feedback
        setChoiceParam (proc, "robot0Wave", 0);   // LFO
        setFloatParam (proc, "robot0Rate", 2.0f);
        setFloatParam (proc, "robot0Depth", 0.80f);

        float minFb = 2.0f, maxFb = -1.0f;
        for (int step = 0; step < 30; ++step)
        {
            proc.pollSequencerAndRobots (1.0 / 30.0);
            const float fb = getRawParam (proc, "feedback");
            minFb = std::min (minFb, fb);
            maxFb = std::max (maxFb, fb);
        }
        EXPECT_TRUE (maxFb - minFb > 0.25f);
    }

    // 4. Issue #10: Prime Drift, SST-282 16-tap cluster, Broken Tap aging, Supermassive NetWarp, Echorec Swell Bus & Master Fuzz
    {
        MegaDelayProcessor proc;
        proc.prepareToPlay (kSr, 128);
        proc.setActiveTapCount (8);
        setFloatParam (proc, "timeMs", 400.0f);

        // Prime Drift ratios strictly increasing & non-harmonic
        setChoiceParam (proc, "spacingMode", 5); // Prime
        const float p0 = proc.getTapEffectiveDelayMs (0);
        const float p1 = proc.getTapEffectiveDelayMs (1);
        const float p7 = proc.getTapEffectiveDelayMs (7);
        EXPECT_TRUE (p0 > 40.0f && p1 > p0 + 15.0f && p7 > 450.0f);

        // SST-282 early reflection cluster
        setChoiceParam (proc, "spacingMode", 6); // SST282
        const float s0 = proc.getTapEffectiveDelayMs (0);
        EXPECT_TRUE (s0 >= 15.0f && s0 <= 25.0f);

        // Supermassive Network Warp changes tap times cleanly
        setFloatParam (proc, "netWarpAmt", 0.85f);
        const float w7 = proc.getTapEffectiveDelayMs (7);
        EXPECT_TRUE (w7 > 750.0f);

        // Echorec Swell Bus + Broken Tap + Post-Sum Master Fuzz produce hot bounded harmonic output <= -0.3 dBFS
        setFloatParam (proc, "echorecSwellAmt", 0.75f);
        setFloatParam (proc, "brokenTapAmt", 0.65f);
        setFloatParam (proc, "masterFuzz", 0.90f);
        setFloatParam (proc, "feedback", 0.55f);
        setFloatParam (proc, "mix", 0.60f);

        float maxAbs = 0.0f;
        for (int blk = 0; blk < 120; ++blk)
        {
            juce::AudioBuffer<float> buf (2, 128);
            for (int s = 0; s < 128; ++s)
            {
                const float v = (blk < 40) ? (0.65f * static_cast<float> (std::sin (juce::MathConstants<double>::twoPi * 220.0 * static_cast<double> (blk * 128 + s) / kSr))) : 0.0f;
                buf.setSample (0, s, v);
                buf.setSample (1, s, v);
            }
            proc.processBlock (buf, emptyMidi);
            for (int s = 0; s < 128; ++s)
            {
                const float l = buf.getSample (0, s);
                const float r = buf.getSample (1, s);
                EXPECT_TRUE (std::isfinite (l) && std::isfinite (r));
                maxAbs = std::max (maxAbs, std::max (std::abs (l), std::abs (r)));
            }
        }
        EXPECT_TRUE (maxAbs > 0.35f && maxAbs <= 0.99f);
    }
}

void testZoneCCombCircuitAndPortals()
{
    constexpr double kSr = 48000.0;
    juce::MidiBuffer emptyMidi;

    // 1. Issue #27: Calibrated 1V/Oct Karplus-Strong (MIDI 69 -> 440 Hz, MIDI 81 -> 880 Hz) + Glimmer & Modal Comb
    {
        auto measureKarplusFundamental = [&] (int midiNote, double expectedHz)
        {
            MegaDelayProcessor proc;
            proc.prepareToPlay (kSr, 128);
            proc.setActiveTapCount (2);
            setBoolParam (proc, "delayOff", true);
            setFloatParam (proc, "feedback", 0.0f);
            setFloatParam (proc, "mix", 1.0f);
            setBoolParam (proc, "killDry", true);
            setBoolParam (proc, "tap1mute", true);
            setFloatParam (proc, "tap0gain", 1.0f);
            setBoolParam (proc, "combEnable", true);
            setFloatParam (proc, "combMidiNote", static_cast<float> (midiNote));
            setFloatParam (proc, "combDecay", 0.985f);
            setFloatParam (proc, "combColor", 0.92f);

            std::vector<float> cap;
            cap.reserve (8192);
            uint32_t seed = 0x12345678u;
            for (int blk = 0; blk < 44; ++blk)
            {
                juce::AudioBuffer<float> buf (2, 128);
                buf.clear();
                if (blk == 0) // short broadband pluck burst (120 samples)
                {
                    for (int s = 0; s < 120; ++s)
                    {
                        seed ^= seed << 13; seed ^= seed >> 17; seed ^= seed << 5;
                        const float v = (static_cast<float> (seed & 0xffffu) / 32768.0f - 1.0f) * 0.85f;
                        buf.setSample (0, s, v);
                        buf.setSample (1, s, v);
                    }
                }
                proc.processBlock (buf, emptyMidi);
                for (int s = 0; s < 128; ++s)
                    cap.push_back (buf.getSample (0, s));
            }
            const double magAtTarget = measurePeakBandMagnitude (cap, kSr, expectedHz, 5.0, 1.0, 256);
            const double magOffPitch = measurePeakBandMagnitude (cap, kSr, expectedHz * 1.18, 5.0, 2.0, 256);
            EXPECT_TRUE (magAtTarget > 0.015 && magAtTarget > magOffPitch * 4.0);
        };

        measureKarplusFundamental (69, 440.0); // A4
        measureKarplusFundamental (81, 880.0); // A5 (exact 1V/Oct octave tracking!)
    }

    // 2. Issue #27: Raw BBD Stages + AA Bypass + Clock Bleed + Spring Tank (Pre/Post) + Tube Ensemble
    {
        MegaDelayProcessor proc;
        proc.prepareToPlay (kSr, 128);
        proc.setActiveTapCount (2);
        setFloatParam (proc, "timeMs", 80.0f);
        setFloatParam (proc, "feedback", 0.25f);
        setFloatParam (proc, "mix", 1.0f);
        setBoolParam (proc, "killDry", true);
        setChoiceParam (proc, "bbdStages", 3); // 512 stages
        setBoolParam (proc, "bbdAaBypass", true);
        setFloatParam (proc, "bbdClockBleed", 0.85f);
        setChoiceParam (proc, "springMode", 2); // Post spring tank
        setFloatParam (proc, "springAmt", 0.65f);
        setFloatParam (proc, "tubeEnsembleAmt", 0.60f);

        // Even with silent input, clock bleed generates measurable finite high-frequency whine
        float idlePeak = 0.0f;
        for (int blk = 0; blk < 20; ++blk)
        {
            juce::AudioBuffer<float> buf (2, 128);
            buf.clear();
            proc.processBlock (buf, emptyMidi);
            idlePeak = std::max (idlePeak, buf.getMagnitude (0, 0, 128));
        }
        EXPECT_TRUE (idlePeak > 0.004f && idlePeak < 0.25f);

        // Impulse + tone produces finite dispersed spring & ensemble output
        float activePeak = 0.0f;
        for (int blk = 0; blk < 60; ++blk)
        {
            juce::AudioBuffer<float> buf (2, 128);
            for (int s = 0; s < 128; ++s)
            {
                const float v = (blk < 10) ? (0.5f * static_cast<float> (std::sin (juce::MathConstants<double>::twoPi * 260.0 * static_cast<double> (blk * 128 + s) / kSr))) : 0.0f;
                buf.setSample (0, s, v);
                buf.setSample (1, s, v);
            }
            proc.processBlock (buf, emptyMidi);
            for (int s = 0; s < 128; ++s)
                EXPECT_TRUE (std::isfinite (buf.getSample (0, s)) && std::isfinite (buf.getSample (1, s)));
            activePeak = std::max (activePeak, buf.getMagnitude (0, 0, 128));
        }
        EXPECT_TRUE (activePeak > 0.12f && activePeak <= 0.99f);
    }

    // 3. Issue #28: Circuit-Bent CD-Skip/CMOS, Reel Splices/Genes/Spar, A-Law RAM/Blur, Wear/Inertia & Dual-PT2399/Chroma
    {
        MegaDelayProcessor proc;
        proc.prepareToPlay (kSr, 128);
        proc.setActiveTapCount (4);
        setFloatParam (proc, "timeMs", 120.0f);
        setFloatParam (proc, "feedback", 0.55f);
        setFloatParam (proc, "mix", 1.0f);
        setBoolParam (proc, "killDry", true);
        setFloatParam (proc, "cdSkipAmt", 0.65f);
        setFloatParam (proc, "cdSkipRateHz", 14.0f);
        setFloatParam (proc, "cmosBendAmt", 0.45f);
        setFloatParam (proc, "reelSplices", 4.0f);
        setFloatParam (proc, "geneSize", 0.35f);
        setFloatParam (proc, "geneSlide", 0.30f);
        setFloatParam (proc, "sparScatter", 0.45f);
        setChoiceParam (proc, "ramMode", 2); // A-Law G.711
        setFloatParam (proc, "ramScrub", 0.25f);
        setFloatParam (proc, "ramBend", 0.35f);
        setFloatParam (proc, "halfSpeedBlur", 0.40f);
        setFloatParam (proc, "overdubWear", 0.60f);
        setFloatParam (proc, "motorInertia", 0.45f);
        setFloatParam (proc, "dualPtChaos", 0.55f);
        setFloatParam (proc, "chromaAmt", 0.50f);

        float maxAbs = 0.0f;
        for (int blk = 0; blk < 140; ++blk)
        {
            juce::AudioBuffer<float> buf (2, 128);
            for (int s = 0; s < 128; ++s)
            {
                const float v = (blk < 40) ? (0.5f * static_cast<float> (std::sin (juce::MathConstants<double>::twoPi * 310.0 * static_cast<double> (blk * 128 + s) / kSr))) : 0.0f;
                buf.setSample (0, s, v);
                buf.setSample (1, s, v);
            }
            proc.processBlock (buf, emptyMidi);
            for (int s = 0; s < 128; ++s)
            {
                const float l = buf.getSample (0, s);
                const float r = buf.getSample (1, s);
                EXPECT_TRUE (std::isfinite (l) && std::isfinite (r));
                maxAbs = std::max (maxAbs, std::max (std::abs (l), std::abs (r)));
            }
        }
        EXPECT_TRUE (maxAbs > 0.10f && maxAbs <= 0.99f);
    }

    // 4. Issue #29: Unified 5-Mode Note-Tuned Per-Tap Pitch Bank (verify all 5 modes + ToneGen note tuning)
    for (int pMode = 1; pMode <= 5; ++pMode)
    {
        MegaDelayProcessor proc;
        proc.prepareToPlay (kSr, 128);
        proc.setActiveTapCount (2);
        setBoolParam (proc, "delayOff", true);
        setFloatParam (proc, "feedback", 0.0f);
        setFloatParam (proc, "mix", 1.0f);
        setBoolParam (proc, "killDry", true);
        setBoolParam (proc, "tap1mute", true);
        setFloatParam (proc, "tap0gain", 1.0f);
        setChoiceParam (proc, "scaleMode", 1); // Major
        setChoiceParam (proc, "scaleRoot", 0); // C4 = 261.63 Hz
        setChoiceParam (proc, "tapPitchResMode", pMode);
        setFloatParam (proc, "tapPitchResMix", 1.0f);

        std::vector<float> cap;
        cap.reserve (8192);
        for (int blk = 0; blk < 60; ++blk)
        {
            juce::AudioBuffer<float> buf (2, 128);
            for (int s = 0; s < 128; ++s)
            {
                const float v = 0.45f * static_cast<float> (std::sin (juce::MathConstants<double>::twoPi * 261.63 * static_cast<double> (blk * 128 + s) / kSr));
                buf.setSample (0, s, v);
                buf.setSample (1, s, v);
            }
            proc.processBlock (buf, emptyMidi);
            for (int s = 0; s < 128; ++s)
            {
                EXPECT_TRUE (std::isfinite (buf.getSample (0, s)));
                cap.push_back (buf.getSample (0, s));
            }
        }
        const double magC4 = measurePeakBandMagnitude (cap, kSr, 261.63, 14.0, 2.0, 1024);
        EXPECT_TRUE (magC4 > 0.04);
    }

    // 5. Issue #29: Arbitrary / Nested Tap -> Tap Feedback Portals (recirculate even when global feedback == 0) + Panic clear
    {
        MegaDelayProcessor proc;
        proc.prepareToPlay (kSr, 128);
        proc.setActiveTapCount (4);
        setFloatParam (proc, "timeMs", 40.0f);
        setFloatParam (proc, "feedback", 0.0f); // global feedback OFF — only Portals recirculate!
        setFloatParam (proc, "mix", 1.0f);
        setBoolParam (proc, "killDry", true);
        for (int t = 0; t < 4; ++t)
        {
            setChoiceParam (proc, "tap" + juce::String (t) + "subdiv", 8); // 40 ms
            setFloatParam (proc, "tap" + juce::String (t) + "gain", 1.0f);
        }
        // Portal 0: Tap 2 (1) -> Tap 1 (0), Portal 1: Tap 1 (0) -> Tap 2 (1) nested cross-loop!
        setFloatParam (proc, "portal0Src", 1.0f);
        setFloatParam (proc, "portal0Dst", 0.0f);
        setFloatParam (proc, "portal0Lvl", 0.78f);
        setFloatParam (proc, "portal1Src", 0.0f);
        setFloatParam (proc, "portal1Dst", 1.0f);
        setFloatParam (proc, "portal1Lvl", 0.72f);

        float latePortalPeak = 0.0f;
        for (int blk = 0; blk < 70; ++blk)
        {
            juce::AudioBuffer<float> buf (2, 128);
            buf.clear();
            if (blk < 4)
            {
                for (int s = 0; s < 128; ++s)
                {
                    buf.setSample (0, s, 0.7f * std::sin (0.12f * static_cast<float> (s)));
                    buf.setSample (1, s, 0.7f * std::sin (0.12f * static_cast<float> (s)));
                }
            }
            proc.processBlock (buf, emptyMidi);
            if (blk >= 35) // well past 40ms tap delay (~15 blocks) -> must be sustained by nested Portals!
                latePortalPeak = std::max (latePortalPeak, buf.getMagnitude (0, 0, 128));
        }
        EXPECT_TRUE (latePortalPeak > 0.05f);

        proc.panic();
        juce::AudioBuffer<float> silence (2, 128);
        silence.clear();
        proc.processBlock (silence, emptyMidi);
        EXPECT_TRUE (silence.getMagnitude (0, 0, 128) < 1.0e-4f);
    }

    // 6. Issue #29: Feedback-Loop Noise Gate + Independent Return Delay (>= 20ms) + Dropouts/Dust + Global /2 & x2
    {
        auto runFbTail = [&] (float gateDb, float retDelayMs)
        {
            MegaDelayProcessor proc;
            proc.prepareToPlay (kSr, 128);
            proc.setActiveTapCount (2);
            setFloatParam (proc, "timeMs", 30.0f);
            setFloatParam (proc, "feedback", 0.82f);
            setFloatParam (proc, "mix", 1.0f);
            setBoolParam (proc, "killDry", true);
            setBoolParam (proc, "tap1mute", true);
            setChoiceParam (proc, "tap0subdiv", 8);
            setFloatParam (proc, "tap0gain", 1.0f);
            setFloatParam (proc, "fbGateThreshDb", gateDb);
            setFloatParam (proc, "fbGateHoldMs", 8.0f);
            setFloatParam (proc, "fbGateRelMs", 20.0f);
            setFloatParam (proc, "fbReturnDelayMs", retDelayMs);

            float tailRmsSum = 0.0f;
            for (int blk = 0; blk < 160; ++blk)
            {
                juce::AudioBuffer<float> buf (2, 128);
                buf.clear();
                if (blk == 0)
                {
                    for (int s = 0; s < 64; ++s)
                    {
                        const float v = 0.25f * static_cast<float> (std::sin (juce::MathConstants<double>::twoPi * 600.0 * static_cast<double> (s) / kSr));
                        buf.setSample (0, s, v);
                        buf.setSample (1, s, v);
                    }
                }
                proc.processBlock (buf, emptyMidi);
                if (blk >= 80)
                    tailRmsSum += buf.getRMSLevel (0, 0, 128);
            }
            return tailRmsSum;
        };

        const float ungatedTail = runFbTail (-72.0f, 0.0f);
        const float gatedTail   = runFbTail (-14.0f, 0.0f);
        const float retDelTail  = runFbTail (-72.0f, 90.0f);
        EXPECT_TRUE (ungatedTail > 0.15f);
        EXPECT_TRUE (gatedTail < ungatedTail * 0.35f); // noise gate cuts low-level feedback tail cleanly
        EXPECT_TRUE (retDelTail > 0.10f);              // independent return delay sustains finite echoes

        // Separate continuous Dropouts & Dust generate finite crackle/dropout modulation
        {
            MegaDelayProcessor pDust;
            pDust.prepareToPlay (kSr, 128);
            pDust.setActiveTapCount (2);
            setBoolParam (pDust, "delayOff", true);
            setFloatParam (pDust, "feedback", 0.0f);
            setBoolParam (pDust, "tap1mute", true);
            setFloatParam (pDust, "tap0gain", 1.0f);
            setFloatParam (pDust, "mix", 1.0f);
            setBoolParam (pDust, "killDry", true);
            setFloatParam (pDust, "tapeDropouts", 0.75f);
            setFloatParam (pDust, "tapeDust", 0.80f);
            float dustPeak = 0.0f;
            for (int blk = 0; blk < 40; ++blk)
            {
                juce::AudioBuffer<float> buf (2, 128);
                buf.clear();
                pDust.processBlock (buf, emptyMidi);
                dustPeak = std::max (dustPeak, buf.getMagnitude (0, 0, 128));
            }
            EXPECT_TRUE (dustPeak > 0.005f && dustPeak < 0.35f);
        }

        // One-click global /2 & x2 rhythmic density scaling
        MegaDelayProcessor pScale;
        pScale.prepareToPlay (kSr, 128);
        setFloatParam (pScale, "timeMs", 500.0f);
        pScale.scaleBaseTimeByFactor (0.5f);
        EXPECT_NEAR (getRawParam (pScale, "timeMs"), 250.0f, 0.5);
        pScale.scaleBaseTimeByFactor (2.0f);
        EXPECT_NEAR (getRawParam (pScale, "timeMs"), 500.0f, 0.5);
    }

    // 7. Consolidated Tone & Mod View UI Audit: verify all 4 tabs (Core, Tape & Space, Mod & Pitch, Memory & Lab)
    {
        MegaDelayProcessor proc;
        proc.prepareToPlay (kSr, 128);
        MegaDelayEditor ed (proc);
        ed.setMainView (MegaDelayEditor::MainView::ToneAndMod);
        ed.setSize (1240, 680);
        ed.resized();
        for (int tab = 0; tab < ToneModView::kNumTabs; ++tab)
        {
            ed.setToneModTab (tab);
            ed.resized();
            juce::StringArray labels, buttons;
            collectLabelsAndCheckControlsRecursive (ed, true, labels, buttons);
            EXPECT_TRUE (labels.size() >= 16);
        }
    }
}

void testRealTimeSafetyAndRigLoudnessBounds()
{
    // 1. Prove zero heap allocations inside processBlock() under worst-case 16-tap Zone A+B+C load
    {
        MegaDelayProcessor p;
        p.prepareToPlay (48000.0, 128);
        p.setActiveTapCount (16);
        setFloatParam (p, "feedback", 0.55f);
        setBoolParam  (p, "fbAllTaps", true);
        setChoiceParam (p, "preampModel", 2);
        setFloatParam (p, "preampDrive", 0.50f);
        setChoiceParam (p, "dacModel", 3);
        setFloatParam (p, "clockModDepth", 0.45f);
        setFloatParam (p, "tapeDropouts", 0.30f);
        setFloatParam (p, "tapeDust", 0.20f);
        setFloatParam (p, "echoVerbDensity", 0.55f);
        setFloatParam (p, "shimmerOctUp", 0.30f);
        setFloatParam (p, "specDiffAmt", 0.45f);
        setChoiceParam (p, "pitchAlgo", 1);
        setChoiceParam (p, "cooperCubeMode", 4);
        setFloatParam (p, "cooperCubeMix", 0.40f);
        setFloatParam (p, "adtSteedMix", 0.35f);
        setChoiceParam (p, "satinIps", 3);
        setFloatParam (p, "satinDolbyAmt", 0.35f);
        setFloatParam (p, "microLoopMix", 0.35f);
        setFloatParam (p, "slicerDepth", 0.35f);
        setFloatParam (p, "echorecSwellAmt", 0.35f);
        setFloatParam (p, "masterFuzz", 0.35f);
        setChoiceParam (p, "combMode", 2);
        setFloatParam (p, "combMix", 0.35f);
        setChoiceParam (p, "rawBbdStages", 3);
        setFloatParam (p, "springMix", 0.35f);
        setChoiceParam (p, "circuitBentMode", 2);
        setFloatParam (p, "circuitBentAmt", 0.30f);
        setChoiceParam (p, "tapResMode", 3);
        setFloatParam (p, "tapResMix", 0.35f);
        setFloatParam (p, "portal0Amt", 0.30f);
        setFloatParam (p, "portal1Amt", 0.25f);
        setFloatParam (p, "portal2Amt", 0.20f);
        setFloatParam (p, "fbGateThreshDb", -48.0f);
        setFloatParam (p, "fbReturnDelayMs", 45.0f);
        for (int i = 0; i < 16; ++i)
        {
            setChoiceParam (p, "tap" + juce::String (i) + "fltMode", 1);
            setFloatParam (p, "tap" + juce::String (i) + "res", 0.35f);
            setFloatParam (p, "tap" + juce::String (i) + "disp", 0.45f);
            setFloatParam (p, "tap" + juce::String (i) + "attack", 0.30f);
            setChoiceParam (p, "tap" + juce::String (i) + "pitch", (i % 2 == 0) ? 7 : 3);
            setBoolParam (p, "tap" + juce::String (i) + "reverse", (i % 3 == 0));
        }

        juce::AudioBuffer<float> buf (2, 128);
        juce::MidiBuffer midi;
        midi.ensureSize (1024);

        // Warmup 16 blocks outside guard
        for (int b = 0; b < 16; ++b)
        {
            for (int s = 0; s < 128; ++s)
            {
                const float v = 0.25f * std::sin (0.09f * static_cast<float> (b * 128 + s));
                buf.setSample (0, s, v);
                buf.setSample (1, s, v);
            }
            p.processBlock (buf, midi);
        }

        gRtHeapAllocCount = 0;
        gTrackRtHeapAllocs = true;
        for (int b = 0; b < 160; ++b)
        {
            for (int s = 0; s < 128; ++s)
            {
                const float v = 0.25f * std::sin (0.09f * static_cast<float> (b * 128 + s));
                buf.setSample (0, s, v);
                buf.setSample (1, s, v);
            }
            p.processBlock (buf, midi);
        }
        gTrackRtHeapAllocs = false;
        EXPECT_TRUE (gRtHeapAllocCount == 0);
    }

    // 2. Verify all 70 Pedal Rigs stay within matched loudness bounds with zero runaway limiter slams
    {
        MegaDelayProcessor probe;
        const int nRigs = probe.getNumPedalRigs();
        for (int r = 0; r < nRigs; ++r)
        {
            MegaDelayProcessor p;
            p.loadPedalRig (r);
            p.prepareToPlay (48000.0, 128);
            juce::MidiBuffer midi;
            double sumSq = 0.0;
            float maxGr = 0.0f;
            bool finiteOk = true;
            const int blocks = 240; // ~0.64 s fast regression window
            for (int b = 0; b < blocks; ++b)
            {
                juce::AudioBuffer<float> buf (2, 128);
                for (int s = 0; s < 128; ++s)
                {
                    const int idx = b * 128 + s;
                    float v = 0.0f;
                    const int ph = idx % 14400;
                    if (b < 160 && ph < 2880)
                    {
                        const float env = std::sin (juce::MathConstants<float>::pi * static_cast<float> (ph) / 2880.0f);
                        const float t = static_cast<float> (idx) / 48000.0f;
                        v = 0.36f * env * (0.5f * std::sin (2.0f * juce::MathConstants<float>::pi * 220.0f * t)
                                         + 0.3f * std::sin (2.0f * juce::MathConstants<float>::pi * 554.37f * t));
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
                        if (! std::isfinite (rd[s])) finiteOk = false;
                        sumSq += static_cast<double> (rd[s]) * static_cast<double> (rd[s]);
                    }
                }
            }
            const double rmsDb = 20.0 * std::log10 (std::max (1.0e-7, std::sqrt (sumSq / static_cast<double> (blocks * 128 * 2))));
            EXPECT_TRUE (finiteOk);
            EXPECT_TRUE (maxGr < 1.5f);
            EXPECT_TRUE (rmsDb > -28.0 && rmsDb < -14.0);
        }
    }
}

void testExternalSidechainBus()
{
    MegaDelayProcessor p;
    EXPECT_TRUE (p.getBusCount (true) == 2);
    EXPECT_TRUE (p.getBusCount (false) == 1);

    // Verify bus layout compatibility (stereo/mono main + disabled/mono/stereo sidechain)
    auto makeLayout = [] (juce::AudioChannelSet mainCh, juce::AudioChannelSet scCh)
    {
        juce::AudioProcessor::BusesLayout l;
        l.inputBuses.add (mainCh);
        l.inputBuses.add (scCh);
        l.outputBuses.add (mainCh);
        return l;
    };
    EXPECT_TRUE (p.isBusesLayoutSupported (makeLayout (juce::AudioChannelSet::stereo(), juce::AudioChannelSet::disabled())));
    EXPECT_TRUE (p.isBusesLayoutSupported (makeLayout (juce::AudioChannelSet::stereo(), juce::AudioChannelSet::mono())));
    EXPECT_TRUE (p.isBusesLayoutSupported (makeLayout (juce::AudioChannelSet::stereo(), juce::AudioChannelSet::stereo())));
    EXPECT_TRUE (p.isBusesLayoutSupported (makeLayout (juce::AudioChannelSet::mono(), juce::AudioChannelSet::mono())));
    EXPECT_TRUE (! p.isBusesLayoutSupported (makeLayout (juce::AudioChannelSet::stereo(), juce::AudioChannelSet::quadraphonic())));

    // Enable stereo sidechain bus and run 4-channel AudioBuffer
    EXPECT_TRUE (p.setBusesLayout (makeLayout (juce::AudioChannelSet::stereo(), juce::AudioChannelSet::stereo())));
    p.prepareToPlay (48000.0, 128);
    p.setActiveTapCount (2);
    setFloatParam (p, "timeMs", 50.0f);
    setFloatParam (p, "feedback", 0.0f);
    setFloatParam (p, "mix", 1.0f);
    setBoolParam  (p, "killDry", true);
    setFloatParam (p, "duck", 0.90f);
    setFloatParam (p, "tap0gain", 1.0f);
    setFloatParam (p, "tap1gain", 0.0f);

    auto measureWetWithSidechain = [&] (bool extSc, float scAmp) -> double
    {
        setBoolParam (p, "sidechainExt", extSc);
        juce::MidiBuffer midi;
        double sumSq = 0.0;
        int cnt = 0;
        for (int b = 0; b < 80; ++b)
        {
            juce::AudioBuffer<float> buf (4, 128);
            for (int s = 0; s < 128; ++s)
            {
                const float t = static_cast<float> (b * 128 + s) / 48000.0f;
                // Main input: gentle tone for first 25 blocks then silence while wet echo rings (or continuous gentle tone)
                const float mainSig = 0.08f * std::sin (2.0f * juce::MathConstants<float>::pi * 440.0f * t);
                const float scSig   = scAmp * std::sin (2.0f * juce::MathConstants<float>::pi * 110.0f * t);
                buf.setSample (0, s, mainSig);
                buf.setSample (1, s, mainSig);
                buf.setSample (2, s, scSig);
                buf.setSample (3, s, scSig);
            }
            if (b == 40) { gRtHeapAllocCount = 0; gTrackRtHeapAllocs = true; }
            p.processBlock (buf, midi);
            if (b == 60) { gTrackRtHeapAllocs = false; EXPECT_TRUE (gRtHeapAllocCount == 0); }
            if (b >= 35)
            {
                for (int s = 0; s < 128; ++s)
                {
                    const float y = buf.getSample (0, s);
                    sumSq += static_cast<double> (y) * static_cast<double> (y);
                    ++cnt;
                }
            }
        }
        return std::sqrt (sumSq / std::max (1, cnt));
    };

    const double rmsIntLoudSc  = measureWetWithSidechain (false, 0.90f);
    const double rmsExtQuietSc = measureWetWithSidechain (true,  0.00f);
    const double rmsExtLoudSc  = measureWetWithSidechain (true,  0.90f);

    // With Int selected, loud external sidechain does NOT over-duck vs quiet external sidechain;
    // with Ext selected, loud external sidechain heavily ducks the wet signal (> 6 dB reduction).
    EXPECT_TRUE (rmsExtQuietSc > 0.03);
    EXPECT_TRUE (rmsIntLoudSc > rmsExtLoudSc * 2.5);
    EXPECT_TRUE (rmsExtLoudSc < rmsExtQuietSc * 0.35);

    // Verify Robot Env tracks external sidechain peak (loud SC drives liveInputEnvPeak high even on quiet main input)
    setChoiceParam (p, "robot0Target", 3); // Mix
    setChoiceParam (p, "robot0Wave", 1);   // Env
    setFloatParam  (p, "robot0Depth", 0.8f);
    setBoolParam   (p, "sidechainExt", true);
    setFloatParam  (p, "mix", 0.50f);
    {
        juce::MidiBuffer midi;
        for (int b = 0; b < 40; ++b)
        {
            juce::AudioBuffer<float> buf (4, 128);
            buf.clear();
            p.processBlock (buf, midi);
        }
    }
    p.pollSequencerAndRobots (1.0 / 30.0);
    const float baseMix = p.getAPVTS().getRawParameterValue ("mix")->load();
    {
        juce::MidiBuffer midi;
        for (int b = 0; b < 12; ++b)
        {
            juce::AudioBuffer<float> buf (4, 128);
            buf.clear();
            for (int s = 0; s < 128; ++s) { buf.setSample (2, s, 0.85f); buf.setSample (3, s, 0.85f); }
            p.processBlock (buf, midi);
        }
    }
    p.pollSequencerAndRobots (1.0 / 30.0);
    const float pushedMix = p.getAPVTS().getRawParameterValue ("mix")->load();
    EXPECT_TRUE (pushedMix > baseMix + 0.15f);
}

void testAbCompareAndUndoRedo()
{
    MegaDelayProcessor p;
    p.prepareToPlay (48000.0, 128);
    EXPECT_TRUE (p.getActiveCompareSlot() == 0);
    EXPECT_TRUE (! p.canUndo());
    EXPECT_TRUE (! p.canRedo());

    // Edit in Slot A and verify Undo / Redo works cleanly
    setFloatParam (p, "timeMs", 250.0f);
    p.recordUndoCheckpointNow();
    EXPECT_TRUE (p.canUndo());
    setFloatParam (p, "timeMs", 620.0f);
    p.recordUndoCheckpointNow();

    EXPECT_TRUE (p.performUndo());
    EXPECT_TRUE (std::abs (p.getAPVTS().getRawParameterValue ("timeMs")->load() - 250.0f) < 1.0f);
    EXPECT_TRUE (p.canRedo());
    EXPECT_TRUE (p.performRedo());
    EXPECT_TRUE (std::abs (p.getAPVTS().getRawParameterValue ("timeMs")->load() - 620.0f) < 1.0f);

    // Load a Pedal Rig (should be an atomic undoable step)
    p.loadPedalRig (3); // Dark Oil Can
    EXPECT_TRUE (p.getActiveRigIndex() == 3);
    EXPECT_TRUE (p.performUndo());
    EXPECT_TRUE (p.getActiveRigIndex() == -1);
    EXPECT_TRUE (std::abs (p.getAPVTS().getRawParameterValue ("timeMs")->load() - 620.0f) < 1.0f);
    EXPECT_TRUE (p.performRedo());
    EXPECT_TRUE (p.getActiveRigIndex() == 3);

    // Switch to Slot B (first time copies Slot A), diverge B, flip back to A & B cleanly
    p.switchCompareSlot (1);
    EXPECT_TRUE (p.getActiveCompareSlot() == 1);
    EXPECT_TRUE (p.getActiveRigIndex() == 3);
    setFloatParam (p, "timeMs", 140.0f);
    setFloatParam (p, "mix", 0.22f);

    p.switchCompareSlot (0);
    EXPECT_TRUE (p.getActiveCompareSlot() == 0);
    EXPECT_TRUE (std::abs (p.getAPVTS().getRawParameterValue ("timeMs")->load() - 140.0f) > 50.0f);

    p.switchCompareSlot (1);
    EXPECT_TRUE (std::abs (p.getAPVTS().getRawParameterValue ("timeMs")->load() - 140.0f) < 1.0f);
    EXPECT_TRUE (std::abs (p.getAPVTS().getRawParameterValue ("mix")->load() - 0.22f) < 0.02f);

    // Copy B -> A and verify Slot A now matches Slot B
    p.copyCompareSlotToOther();
    p.switchCompareSlot (0);
    EXPECT_TRUE (std::abs (p.getAPVTS().getRawParameterValue ("timeMs")->load() - 140.0f) < 1.0f);
    EXPECT_TRUE (std::abs (p.getAPVTS().getRawParameterValue ("mix")->load() - 0.22f) < 0.02f);

    // Verify top-bar UI renders without overlap in both wide and compact widths
    MegaDelayEditor ed (p);
    verifyTopBarNoOverlap (ed, 96);
    ed.setSize (620, 480);
    ed.resized();
    verifyTopBarNoOverlap (ed, 120);
}

void testMidiLearnAndExpressionMapping()
{
    MegaDelayProcessor p;
    EXPECT_TRUE (p.acceptsMidi());
    p.prepareToPlay (48000.0, 128);
    EXPECT_TRUE (! p.hasMidiMappings());

    // 1. MIDI Learn captures CC 11 (Expression) onto Feedback
    p.startMidiLearn ("feedback");
    EXPECT_TRUE (p.isMidiLearning());
    EXPECT_TRUE (p.getMidiLearnTargetId() == "feedback");
    {
        juce::AudioBuffer<float> buf (2, 128);
        buf.clear();
        juce::MidiBuffer midi;
        midi.addEvent (juce::MidiMessage::controllerEvent (1, 11, 64), 0);
        gRtHeapAllocCount = 0;
        gTrackRtHeapAllocs = true;
        p.processBlock (buf, midi);
        gTrackRtHeapAllocs = false;
        EXPECT_TRUE (gRtHeapAllocCount == 0);
    }
    p.pollMidiMappings();
    EXPECT_TRUE (! p.isMidiLearning());
    EXPECT_TRUE (p.hasMidiMappings());
    const auto maps = p.getMidiMappings();
    EXPECT_TRUE (maps.size() == 1 && maps[0].ccNumber == 11 && maps[0].targetId == "feedback");

    // 2. Expression CC 11 drives Feedback across custom range [0.20, 0.80] and inverted
    auto m = maps[0];
    m.minVal = 0.20f;
    m.maxVal = 0.80f;
    m.invert = true;
    p.addOrUpdateMidiMapping (m);
    {
        juce::AudioBuffer<float> buf (2, 128);
        buf.clear();
        juce::MidiBuffer midi;
        midi.addEvent (juce::MidiMessage::controllerEvent (1, 11, 127), 0); // inverted -> minVal (0.20)
        p.processBlock (buf, midi);
    }
    p.pollMidiMappings();
    const float fbLow = p.getAPVTS().getParameter ("feedback")->getValue();
    EXPECT_TRUE (std::abs (fbLow - 0.20f) < 0.02f);

    {
        juce::AudioBuffer<float> buf (2, 128);
        buf.clear();
        juce::MidiBuffer midi;
        midi.addEvent (juce::MidiMessage::controllerEvent (1, 11, 0), 0); // inverted -> maxVal (0.80)
        p.processBlock (buf, midi);
    }
    p.pollMidiMappings();
    const float fbHigh = p.getAPVTS().getParameter ("feedback")->getValue();
    EXPECT_TRUE (std::abs (fbHigh - 0.80f) < 0.02f);

    // 3. Momentary WARP bound to CC 64 triggers directly on audio thread with zero allocations
    MegaDelayProcessor::MidiCcMapping warpMap;
    warpMap.ccNumber = 64;
    warpMap.targetId = "__warp";
    p.addOrUpdateMidiMapping (warpMap);
    {
        juce::AudioBuffer<float> buf (2, 128);
        buf.clear();
        juce::MidiBuffer midi;
        midi.addEvent (juce::MidiMessage::controllerEvent (1, 64, 127), 0);
        gRtHeapAllocCount = 0;
        gTrackRtHeapAllocs = true;
        p.processBlock (buf, midi);
        gTrackRtHeapAllocs = false;
        EXPECT_TRUE (gRtHeapAllocCount == 0);
    }
    EXPECT_TRUE (p.isMomentaryWarp());

    // 4. State XML round-trip preserves MIDI mappings
    juce::MemoryBlock state;
    p.getStateInformation (state);
    MegaDelayProcessor p2;
    p2.setStateInformation (state.getData(), static_cast<int> (state.getSize()));
    const auto restored = p2.getMidiMappings();
    EXPECT_TRUE (restored.size() == 2);
    EXPECT_TRUE (restored[0].ccNumber == 11 && restored[0].targetId == "feedback" && restored[0].invert);
    EXPECT_TRUE (restored[1].ccNumber == 64 && restored[1].targetId == "__warp");

    // 5. Audit MidiMapCallout UI labels/tooltips & top bar
    MegaDelayEditor ed (p);
    verifyTopBarNoOverlap (ed, 96);
    if (auto callout = ed.createMidiMapCalloutForTest())
    {
        callout->resized();
        juce::StringArray lbls, btns;
        collectLabelsAndCheckControlsRecursive (*callout, true, lbls, btns);
        EXPECT_TRUE (lbls.contains ("TARGET"));
        EXPECT_TRUE (btns.contains ("Learn CC"));
    }
}

