#include "TestHarness.h"

void testPresetBrowserAndFavorites()
{
    MegaDelayProcessor p;
    p.prepareToPlay (48000.0, 128);

    // 1. Toggle favorite persistence (remember & restore original state so local settings stay clean)
    const juce::String key = "rig:Dual MN3005 BBD";
    const bool wasFav = p.isPresetFavorite (key);
    p.togglePresetFavorite (key);
    EXPECT_TRUE (p.isPresetFavorite (key) == ! wasFav);
    p.togglePresetFavorite (key);
    EXPECT_TRUE (p.isPresetFavorite (key) == wasFav);

    // 2. Open PresetBrowserCallout, audit controls/labels/tooltips, and verify search & filter
    MegaDelayEditor ed (p);
    auto browser = ed.createPresetBrowserCalloutForTest();
    EXPECT_TRUE (browser != nullptr);
    browser->resized();
    juce::StringArray lbls, btns;
    collectLabelsAndCheckControlsRecursive (*browser, true, lbls, btns);
    EXPECT_TRUE (lbls.contains ("PRESET & RIG BROWSER"));
    EXPECT_TRUE (btns.contains ("Fav"));
    EXPECT_TRUE (btns.contains ("Lock"));
    EXPECT_TRUE (btns.contains ("Star"));

    // Verify search box filters down 70+ entries cleanly
    juce::TextEditor* searchEd = nullptr;
    juce::ListBox* lb = nullptr;
    for (int i = 0; i < browser->getNumChildComponents(); ++i)
    {
        if (auto* te = dynamic_cast<juce::TextEditor*> (browser->getChildComponent (i)))
            searchEd = te;
        if (auto* box = dynamic_cast<juce::ListBox*> (browser->getChildComponent (i)))
            lb = box;
    }
    EXPECT_TRUE (searchEd != nullptr && lb != nullptr && lb->getListBoxModel() != nullptr);
    if (searchEd != nullptr && lb != nullptr && lb->getListBoxModel() != nullptr)
    {
        auto* mdl = lb->getListBoxModel();
        EXPECT_TRUE (mdl->getNumRows() >= 74); // 64 Curated Era Rigs + 10 Factory presets (+ any user presets)
        searchEd->setText ("MN3005", false);
        if (searchEd->onTextChange) searchEd->onTextChange();
        EXPECT_TRUE (mdl->getNumRows() >= 1 && mdl->getNumRows() <= 4);
        searchEd->setText ("oil can", false);
        if (searchEd->onTextChange) searchEd->onTextChange();
        EXPECT_TRUE (mdl->getNumRows() >= 1 && mdl->getNumRows() <= 4);
        searchEd->setText ("", false);
        if (searchEd->onTextChange) searchEd->onTextChange();
        EXPECT_TRUE (mdl->getNumRows() >= 74);
    }
}

void testV182ModVisualizersAndPolyMpe()
{
    constexpr double kSr = 48000.0;

    // 1. Per-tap assignable modulation across all targets (LPF, Pan, Gain, Pitch, Disp) & waveforms (Sine, Tri, Env, S&H) with 0 RT allocs
    {
        MegaDelayProcessor p;
        p.prepareToPlay (kSr, 128);
        p.setActiveTapCount (2);
        setFloatParam (p, "timeMs", 20.0f);
        setFloatParam (p, "feedback", 0.0f);
        setFloatParam (p, "mix", 1.0f);
        setBoolParam (p, "killDry", true);
        setBoolParam (p, "tap1mute", true);
        setFloatParam (p, "tap0gain", 1.0f);
        setChoiceParam (p, "tap0subdiv", 8);

        juce::AudioBuffer<float> buf (2, 128);
        juce::MidiBuffer midi;
        midi.ensureSize (256);

        // Warmup outside alloc guard
        for (int b = 0; b < 8; ++b)
        {
            buf.clear();
            p.processBlock (buf, midi);
        }

        // Pan modulation (target=2, Sine, 6 Hz, 100%) must create measurable L-R stereo difference
        setChoiceParam (p, "tap0modTarget", 2); // Pan
        setChoiceParam (p, "tap0modWave", 0);   // Sine
        setFloatParam (p, "tap0modRate", 6.0f);
        setFloatParam (p, "tap0modDepth", 1.0f);
        EXPECT_TRUE (p.hasActiveTapZoneBEffects (0));

        double maxLrDiff = 0.0;
        bool allFinite = true;
        gRtHeapAllocCount = 0;
        gTrackRtHeapAllocs = true;
        for (int b = 0; b < 48; ++b)
        {
            for (int s = 0; s < 128; ++s)
            {
                const float v = 0.35f * static_cast<float> (std::sin (juce::MathConstants<double>::twoPi * 440.0 * static_cast<double> (b * 128 + s) / kSr));
                buf.setSample (0, s, v);
                buf.setSample (1, s, v);
            }
            p.processBlock (buf, midi);
            for (int s = 0; s < 128; ++s)
            {
                const float l = buf.getSample (0, s);
                const float r = buf.getSample (1, s);
                if (! std::isfinite (l) || ! std::isfinite (r))
                    allFinite = false;
                maxLrDiff = juce::jmax (maxLrDiff, static_cast<double> (std::abs (l - r)));
            }
        }
        gTrackRtHeapAllocs = false;
        EXPECT_TRUE (allFinite);
        EXPECT_TRUE (gRtHeapAllocCount == 0);
        EXPECT_TRUE (maxLrDiff > 0.08);

        // Sweep every target (1..5) and wave (0..3) cleanly with 0 RT allocs
        for (int tgt = 1; tgt <= 5; ++tgt)
        {
            for (int w = 0; w < 4; ++w)
            {
                setChoiceParam (p, "tap0modTarget", tgt);
                setChoiceParam (p, "tap0modWave", w);
                gRtHeapAllocCount = 0;
                gTrackRtHeapAllocs = true;
                for (int b = 0; b < 6; ++b)
                {
                    for (int s = 0; s < 128; ++s)
                    {
                        const float v = 0.30f * static_cast<float> (std::sin (0.11 * static_cast<double> (b * 128 + s)));
                        buf.setSample (0, s, v);
                        buf.setSample (1, s, v);
                    }
                    p.processBlock (buf, midi);
                    for (int s = 0; s < 128; ++s)
                        EXPECT_TRUE (std::isfinite (buf.getSample (0, s)) && std::isfinite (buf.getSample (1, s)));
                }
                gTrackRtHeapAllocs = false;
                EXPECT_TRUE (gRtHeapAllocCount == 0);
            }
        }
    }

    // 2. Tap Strip Copy/Paste, Swap, Reorder, Reset & Undo
    {
        MegaDelayProcessor p;
        p.setActiveTapCount (4);
        EXPECT_TRUE (! p.hasTapStripClipboard());

        p.setTapCustomName (0, "LeadEcho");
        setFloatParam (p, "tap0hiCut", 2400.0f);
        setFloatParam (p, "tap0pan", -0.75f);
        setChoiceParam (p, "tap0modTarget", 1); // LPF
        setFloatParam (p, "tap0modDepth", 0.65f);
        p.recordUndoCheckpointNow();

        p.copyTapStrip (0);
        EXPECT_TRUE (p.hasTapStripClipboard());

        p.pasteTapStrip (2, false);
        EXPECT_TRUE (p.getTapCustomName (2) == "LeadEcho");
        EXPECT_NEAR (getRawParam (p, "tap2hiCut"), 2400.0f, 5.0);
        EXPECT_NEAR (getRawParam (p, "tap2pan"), -0.75f, 0.02);
        EXPECT_TRUE (juce::roundToInt (getRawParam (p, "tap2modTarget")) == 1);
        EXPECT_NEAR (getRawParam (p, "tap2modDepth"), 0.65f, 0.02);

        p.setTapCustomName (1, "Second");
        setFloatParam (p, "tap1pan", 0.80f);
        p.swapTapStrips (0, 1);
        EXPECT_TRUE (p.getTapCustomName (0) == "Second");
        EXPECT_TRUE (p.getTapCustomName (1) == "LeadEcho");
        EXPECT_NEAR (getRawParam (p, "tap0pan"), 0.80f, 0.02);
        EXPECT_NEAR (getRawParam (p, "tap1pan"), -0.75f, 0.02);

        p.moveTapStrip (2, 0);
        EXPECT_TRUE (p.getTapCustomName (0) == "LeadEcho");
        EXPECT_TRUE (p.getTapCustomName (1) == "Second");

        p.resetTapStrip (0);
        EXPECT_TRUE (p.getTapCustomName (0).isEmpty());
        EXPECT_TRUE (juce::roundToInt (getRawParam (p, "tap0modTarget")) == 0);
        EXPECT_NEAR (getRawParam (p, "tap0pan"), 0.0f, 0.02);

        // Undo restores Tap 0 before reset
        EXPECT_TRUE (p.canUndo());
        EXPECT_TRUE (p.performUndo());
        EXPECT_TRUE (p.getTapCustomName (0) == "LeadEcho");
    }

    // 3. Live DUCK Gain-Reduction Meter & Scrolling Copicat Tape-Signal History
    {
        MegaDelayProcessor p;
        p.prepareToPlay (kSr, 128);
        setFloatParam (p, "duck", 0.0f);
        setFloatParam (p, "feedback", 0.35f);

        juce::AudioBuffer<float> buf (2, 128);
        juce::MidiBuffer midi;
        for (int b = 0; b < 16; ++b)
        {
            for (int s = 0; s < 128; ++s)
            {
                const float v = 0.7f * std::sin (0.12f * static_cast<float> (b * 128 + s));
                buf.setSample (0, s, v);
                buf.setSample (1, s, v);
            }
            p.processBlock (buf, midi);
        }
        EXPECT_NEAR (p.consumeDuckGainReductionDb(), 0.0f, 0.05);

        setFloatParam (p, "duck", 0.80f);
        for (int b = 0; b < 24; ++b)
        {
            for (int s = 0; s < 128; ++s)
            {
                const float v = 0.75f * std::sin (0.12f * static_cast<float> (b * 128 + s));
                buf.setSample (0, s, v);
                buf.setSample (1, s, v);
            }
            p.processBlock (buf, midi);
        }
        const float duckGr = p.consumeDuckGainReductionDb();
        EXPECT_TRUE (duckGr > 3.0f && duckGr <= 24.0f);
        EXPECT_NEAR (p.consumeDuckGainReductionDb(), 0.0f, 0.01); // atomic exchange clears after read

        // Tape signal history populated at head (bin 0..10) and shifts right during silence
        float binsNow[MegaDelayProcessor::kTapeVisBins] {};
        p.copyTapeSignalHistory (binsNow, MegaDelayProcessor::kTapeVisBins);
        float nearRecPeak = 0.0f;
        for (int k = 0; k < 8; ++k)
            nearRecPeak = juce::jmax (nearRecPeak, binsNow[k]);
        EXPECT_TRUE (nearRecPeak > 0.25f);

        // Push 120 silent blocks (~0.32s -> ~19 bins scroll) with 0 feedback so bin 0 drops while mid-tape still holds signal
        setFloatParam (p, "feedback", 0.0f);
        for (int b = 0; b < 120; ++b)
        {
            buf.clear();
            p.processBlock (buf, midi);
        }
        float binsScrolled[MegaDelayProcessor::kTapeVisBins] {};
        p.copyTapeSignalHistory (binsScrolled, MegaDelayProcessor::kTapeVisBins);
        float midPeak = 0.0f;
        for (int k = 12; k < 48; ++k)
            midPeak = juce::jmax (midPeak, binsScrolled[k]);
        EXPECT_TRUE (binsScrolled[0] < 0.05f);
        EXPECT_TRUE (midPeak > 0.20f);

        p.releaseResources();
        p.copyTapeSignalHistory (binsNow, MegaDelayProcessor::kTapeVisBins);
        for (float v : binsNow)
            EXPECT_NEAR (v, 0.0f, 1.0e-5);
    }

    // 4. TapVoiceCallout + TapFilterCurvePreview UI layout & tooltip audit
    {
        MegaDelayProcessor p;
        setChoiceParam (p, "tap0fltMode", 1); // 24LP
        setFloatParam (p, "tap0hiCut", 3200.0f);
        setFloatParam (p, "tap0loCut", 180.0f);
        setFloatParam (p, "tap0res", 0.60f);
        setChoiceParam (p, "tap0modTarget", 1); // LPF
        setFloatParam (p, "tap0modDepth", 0.45f);
        MegaDelayEditor ed (p);
        auto callout = ed.createTapVoiceCalloutForTest (0);
        EXPECT_TRUE (callout != nullptr);
        callout->resized();
        juce::StringArray lbls, btns;
        collectLabelsAndCheckControlsRecursive (*callout, true, lbls, btns);
        EXPECT_TRUE (lbls.contains ("PER-TAP MODULATOR"));
        EXPECT_TRUE (lbls.contains ("TARGET"));
        EXPECT_TRUE (lbls.contains ("DEPTH"));
    }

    // 5. Polyphonic / MPE MIDI Playability (4-voice Karplus-Strong chord + TapPitchResBank chord + MPE bend/CC74/pressure + 0 RT allocs)
    {
        MegaDelayProcessor p;
        EXPECT_TRUE (p.supportsMPE());
        p.prepareToPlay (kSr, 128);
        p.setActiveTapCount (4);
        setBoolParam (p, "delayOff", true);
        setFloatParam (p, "feedback", 0.0f);
        setFloatParam (p, "mix", 1.0f);
        setBoolParam (p, "killDry", true);
        setBoolParam (p, "midiPitchEnable", true);
        setBoolParam (p, "combEnable", true);
        setFloatParam (p, "combDecay", 0.96f);
        setFloatParam (p, "combColor", 0.80f);
        setChoiceParam (p, "tapPitchResMode", 1); // WideBPF polyphonic chord spread
        setFloatParam (p, "tapPitchResMix", 0.50f);

        juce::AudioBuffer<float> buf (2, 128);
        juce::MidiBuffer chordMidi;
        chordMidi.ensureSize (512);
        // Send 3-note MPE chord on member channels 2, 3, 4: C4 (60), E4 (64), G4 (67) + MPE CC74 + pressure + bend
        chordMidi.addEvent (juce::MidiMessage::noteOn (2, 60, 0.9f), 0);
        chordMidi.addEvent (juce::MidiMessage::noteOn (3, 64, 0.9f), 0);
        chordMidi.addEvent (juce::MidiMessage::noteOn (4, 67, 0.9f), 0);
        chordMidi.addEvent (juce::MidiMessage::controllerEvent (3, 74, 100), 1);
        chordMidi.addEvent (juce::MidiMessage::channelPressureChange (4, 32), 2);
        chordMidi.addEvent (juce::MidiMessage::pitchWheel (2, 8192), 3);

        // Warmup chord trigger outside alloc guard (MidiBuffer itself is pre-reserved)
        buf.clear();
        buf.setSample (0, 0, 0.85f);
        buf.setSample (1, 0, 0.85f);
        p.processBlock (buf, chordMidi);
        EXPECT_TRUE (p.getActivePolyVoiceCount() == 3);
        EXPECT_TRUE (p.getActivePolyMidiNote (0) == 60);
        EXPECT_TRUE (p.getActivePolyMidiNote (1) == 64);
        EXPECT_TRUE (p.getActivePolyMidiNote (2) == 67);

        juce::MidiBuffer emptyMidi;
        std::vector<float> polyCap;
        polyCap.reserve (8192);

        gRtHeapAllocCount = 0;
        gTrackRtHeapAllocs = true;
        for (int b = 0; b < 48; ++b)
        {
            buf.clear();
            if (b < 2)
            {
                // Broadband pulse burst across chord + off-chord frequencies so resonator selectivity is measured directly
                for (int s = 0; s < 128; ++s)
                {
                    const double t = static_cast<double> (b * 128 + s) / kSr;
                    const float exc = 0.20f * static_cast<float> (
                        std::sin (juce::MathConstants<double>::twoPi * 261.63 * t)
                        + std::sin (juce::MathConstants<double>::twoPi * 329.63 * t)
                        + std::sin (juce::MathConstants<double>::twoPi * 392.00 * t)
                        + std::sin (juce::MathConstants<double>::twoPi * 370.00 * t));
                    buf.setSample (0, s, exc);
                    buf.setSample (1, s, exc);
                }
            }
            p.processBlock (buf, emptyMidi);
            for (int s = 0; s < 128; ++s)
            {
                const float x = buf.getSample (0, s);
                EXPECT_TRUE (std::isfinite (x));
                polyCap.push_back (x);
            }
        }
        gTrackRtHeapAllocs = false;
        EXPECT_TRUE (gRtHeapAllocCount == 0);

        // Verify polyphonic Karplus resonator strongly sustains all 3 held chord tones (C4, E4, G4) over the off-chord F#4 (370 Hz)
        const double magC4  = measurePeakBandMagnitude (polyCap, kSr, 261.63, 12.0, 2.0, 512);
        const double magE4  = measurePeakBandMagnitude (polyCap, kSr, 329.63, 12.0, 2.0, 512);
        const double magG4  = measurePeakBandMagnitude (polyCap, kSr, 392.00, 12.0, 2.0, 512);
        const double magFs4 = measurePeakBandMagnitude (polyCap, kSr, 370.00, 6.0,  2.0, 512);
        EXPECT_TRUE (magC4 > 0.015 && magC4 > magFs4 * 2.0);
        EXPECT_TRUE (magE4 > 0.015 && magE4 > magFs4 * 2.0);
        EXPECT_TRUE (magG4 > 0.015 && magG4 > magFs4 * 2.0);

        // Release one note (E4 on ch 3) -> 2 voices remain; AllNotesOff -> 0 voices
        juce::MidiBuffer relMidi;
        relMidi.addEvent (juce::MidiMessage::noteOff (3, 64), 0);
        buf.clear();
        p.processBlock (buf, relMidi);
        EXPECT_TRUE (p.getActivePolyVoiceCount() == 2);

        juce::MidiBuffer offMidi;
        offMidi.addEvent (juce::MidiMessage::allNotesOff (1), 0);
        buf.clear();
        p.processBlock (buf, offMidi);
        EXPECT_TRUE (p.getActivePolyVoiceCount() == 0);
    }
}

void testV190WorkflowZoomTheme()
{
    constexpr double kSr = 48000.0;

    // 1. Per-tap hosted plugin Wet/Dry Mix (tap{i}vstMix): param, copy/paste/reset, VOX UI audit, 0 RT allocs
    {
        MegaDelayProcessor p;
        p.prepareToPlay (kSr, 128);
        p.setActiveTapCount (4);
        EXPECT_NEAR (p.getAPVTS().getRawParameterValue ("tap0vstMix")->load(), 1.0f, 1.0e-4f);
        EXPECT_TRUE (! p.hasActiveTapZoneBEffects (0));

        setFloatParam (p, "tap0vstMix", 0.35f);
        EXPECT_NEAR (p.getAPVTS().getRawParameterValue ("tap0vstMix")->load(), 0.35f, 1.0e-3f);
        EXPECT_TRUE (p.hasActiveTapZoneBEffects (0));

        // Copy / paste preserves vstMix, reset restores to 1.0
        p.copyTapStrip (0);
        p.pasteTapStrip (2, false);
        EXPECT_NEAR (p.getAPVTS().getRawParameterValue ("tap2vstMix")->load(), 0.35f, 1.0e-3f);
        p.resetTapStrip (2);
        EXPECT_NEAR (p.getAPVTS().getRawParameterValue ("tap2vstMix")->load(), 1.0f, 1.0e-4f);

        // Zero RT heap allocations when processing with partial vstMix
        juce::AudioBuffer<float> buf (2, 128);
        juce::MidiBuffer midi;
        gRtHeapAllocCount = 0;
        gTrackRtHeapAllocs = true;
        for (int b = 0; b < 16; ++b)
        {
            buf.clear();
            buf.setSample (0, 0, b == 0 ? 0.8f : 0.0f);
            buf.setSample (1, 0, b == 0 ? 0.8f : 0.0f);
            p.processBlock (buf, midi);
            for (int s = 0; s < 128; ++s)
                EXPECT_TRUE (std::isfinite (buf.getSample (0, s)) && std::isfinite (buf.getSample (1, s)));
        }
        gTrackRtHeapAllocs = false;
        EXPECT_TRUE (gRtHeapAllocCount == 0);

        // Expanded VOX strip shows MIX control cleanly in both Row and Column modes
        MegaDelayEditor ed (p);
        auto expandTap0Vox = [&ed]
        {
            for (int i = 0; i < ed.getNumChildComponents(); ++i)
                if (auto* vp = dynamic_cast<juce::Viewport*> (ed.getChildComponent (i)))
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
        };
        expandTap0Vox();
        ed.resized();
        juce::StringArray rowLbls, rowBtns;
        collectLabelsAndCheckControlsRecursive (ed, true, rowLbls, rowBtns);
        EXPECT_TRUE (rowLbls.contains ("MIX"));

        p.setStackVerticalPref (false);
        ed.refreshUiForTest();
        ed.resized();
        juce::StringArray colLbls, colBtns;
        collectLabelsAndCheckControlsRecursive (ed, true, colLbls, colBtns);
        EXPECT_TRUE (colLbls.contains ("MIX"));
    }

    // 2. Tap strip move / reorder preserves custom name + vstMix + params and is undoable
    {
        MegaDelayProcessor p;
        p.setActiveTapCount (4);
        p.setTapCustomName (0, "Lead Echo");
        p.setTapCustomName (2, "Pad Wash");
        setFloatParam (p, "tap0vstMix", 0.42f);
        setFloatParam (p, "tap0pan", -0.75f);
        p.recordUndoCheckpointNow();

        p.moveTapStrip (0, 2);
        EXPECT_TRUE (p.getTapCustomName (2) == "Lead Echo");
        EXPECT_NEAR (p.getAPVTS().getRawParameterValue ("tap2vstMix")->load(), 0.42f, 1.0e-3f);
        EXPECT_NEAR (p.getAPVTS().getRawParameterValue ("tap2pan")->load(), -0.75f, 1.0e-3f);

        EXPECT_TRUE (p.performUndo());
        EXPECT_TRUE (p.getTapCustomName (0) == "Lead Echo");
        EXPECT_NEAR (p.getAPVTS().getRawParameterValue ("tap0vstMix")->load(), 0.42f, 1.0e-3f);
    }

    // 3. Custom Rig Macro Editor UI audit, live macro remapping, and state round-trip
    {
        MegaDelayProcessor p;
        p.loadPedalRig (0);
        MegaDelayEditor ed (p);
        ed.setRigViewVisible (true);
        ed.resized();

        auto callout = ed.createRigMacroEditorCalloutForTest();
        EXPECT_TRUE (callout != nullptr);
        callout->resized();
        juce::StringArray lbls, btns;
        collectLabelsAndCheckControlsRecursive (*callout, true, lbls, btns);
        EXPECT_TRUE (lbls.contains ("RIG MACRO EDITOR"));
        EXPECT_TRUE (btns.contains ("Apply"));
        EXPECT_TRUE (btns.contains ("Export..."));

        auto findByName = [&] (const juce::String& name) -> juce::Component*
        {
            for (int i = 0; i < callout->getNumChildComponents(); ++i)
                if (auto* c = callout->getChildComponent (i))
                    if (c->getName() == name)
                        return c;
            return nullptr;
        };

        auto* nameEd  = dynamic_cast<juce::TextEditor*> (findByName ("rigNameEditor"));
        auto* subEd   = dynamic_cast<juce::TextEditor*> (findByName ("rigSubtitleEditor"));
        auto* m0Name  = dynamic_cast<juce::TextEditor*> (findByName ("rigMacroName0"));
        auto* m0Tgt   = dynamic_cast<juce::ComboBox*> (findByName ("rigMacroTarget0"));
        auto* m0Min   = dynamic_cast<juce::Slider*> (findByName ("rigMacroMin0"));
        auto* m0Max   = dynamic_cast<juce::Slider*> (findByName ("rigMacroMax0"));
        auto* applyB  = dynamic_cast<juce::TextButton*> (findByName ("rigMacroApplyBtn"));
        EXPECT_TRUE (nameEd != nullptr && subEd != nullptr && m0Name != nullptr
                     && m0Tgt != nullptr && m0Min != nullptr && m0Max != nullptr && applyB != nullptr);

        if (nameEd && subEd && m0Name && m0Tgt && m0Min && m0Max && applyB)
        {
            nameEd->setText ("Custom Studio BBD", false);
            subEd->setText ("User 4-macro rig profile", false);
            m0Name->setText ("FILTER", false);
            // Select "All Taps LPF" (tap*hiCut)
            int lpfItemId = -1;
            for (int i = 0; i < m0Tgt->getNumItems(); ++i)
                if (m0Tgt->getItemText (i) == "All Taps LPF")
                    lpfItemId = m0Tgt->getItemId (i);
            EXPECT_TRUE (lpfItemId > 0);
            m0Tgt->setSelectedId (lpfItemId, juce::dontSendNotification);
            m0Min->setValue (0.10, juce::dontSendNotification);
            m0Max->setValue (0.90, juce::dontSendNotification);
            if (applyB->onClick)
                applyB->onClick();

            EXPECT_TRUE (p.isCustomRigProfileActive());
            const auto activeDef = p.getActiveRigDefinition();
            EXPECT_TRUE (activeDef.name == "Custom Studio BBD");
            EXPECT_TRUE (activeDef.macros[0].name == "FILTER");
            EXPECT_TRUE (! activeDef.macros[0].targets.empty());
            EXPECT_TRUE (activeDef.macros[0].targets[0].paramId == "tap*hiCut");

            setFloatParam (p, "rigMacro0", 0.0f);
            p.pollRigMacroAutomation();
            const float loHiCut = p.getAPVTS().getRawParameterValue ("tap0hiCut")->load();

            setFloatParam (p, "rigMacro0", 1.0f);
            p.pollRigMacroAutomation();
            const float hiHiCut = p.getAPVTS().getRawParameterValue ("tap0hiCut")->load();
            EXPECT_TRUE (hiHiCut > loHiCut + 8000.0f);

            // State round-trip preserves edited custom rig
            juce::MemoryBlock state;
            p.getStateInformation (state);
            MegaDelayProcessor p2;
            p2.setStateInformation (state.getData(), static_cast<int> (state.getSize()));
            EXPECT_TRUE (p2.isCustomRigProfileActive());
            EXPECT_TRUE (p2.getActiveRigDefinition().name == "Custom Studio BBD");
            EXPECT_TRUE (p2.getActiveRigDefinition().macros[0].name == "FILTER");
        }
    }

    // 4. DAW-safe UI Zoom (75%-150% + host DPI composition) & Braun Light Aluminum theme
    {
        MegaDelayProcessor p;
        p.loadPedalRig (0);
        MegaDelayEditor ed (p);

        ed.applyUiZoom (1.25f, false);
        EXPECT_NEAR (ed.getUiZoom(), 1.25f, 1.0e-4f);
        EXPECT_NEAR (ed.getTransform().mat00, 1.25f, 1.0e-3f);

        // Host DPI scale composes multiplicatively with user zoom
        ed.setScaleFactor (2.0f);
        EXPECT_NEAR (ed.getTransform().mat00, 2.50f, 1.0e-3f);

        ed.setScaleFactor (1.0f);
        ed.applyUiZoom (0.75f, false);
        EXPECT_NEAR (ed.getTransform().mat00, 0.75f, 1.0e-3f);
        ed.applyUiZoom (1.0f, false);

        // Braun Light Aluminum theme switches cleanly and passes full Rack + Rig UI audits
        ed.applyUiTheme (true, false);
        EXPECT_TRUE (ed.isUiLightThemeActive());
        EXPECT_TRUE (p.isLightThemeEnabled());
        ed.resized();
        {
            juce::StringArray rackLbls, rackBtns;
            collectLabelsAndCheckControlsRecursive (ed, true, rackLbls, rackBtns);
            EXPECT_TRUE (rackBtns.contains ("Preset"));
        }
        ed.setRigViewVisible (true);
        ed.resized();
        {
            juce::StringArray rigLbls, rigBtns;
            collectLabelsAndCheckControlsRecursive (ed, false, rigLbls, rigBtns);
            EXPECT_TRUE (rigBtns.contains ("Edit"));
            EXPECT_TRUE (rigBtns.contains ("Browse"));
        }

        // Restore default dark theme cleanly
        ed.applyUiTheme (false, false);
        EXPECT_TRUE (! ed.isUiLightThemeActive());
    }
}

class DummyMonoGainPlugin : public juce::AudioPluginInstance
{
public:
    explicit DummyMonoGainPlugin (float g = 0.5f)
        : AudioPluginInstance (BusesProperties()
                                   .withInput ("Input", juce::AudioChannelSet::mono(), true)
                                   .withOutput ("Output", juce::AudioChannelSet::mono(), true)),
          gain (g)
    {}

    const juce::String getName() const override { return "DummyMonoGainPlugin"; }
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override
    {
        return layouts.getMainInputChannelSet() == juce::AudioChannelSet::mono()
            && layouts.getMainOutputChannelSet() == juce::AudioChannelSet::mono();
    }
    void fillInPluginDescription (juce::PluginDescription& d) const override
    {
        d.name = "DummyMonoGainPlugin";
        d.pluginFormatName = "Internal";
        d.manufacturerName = "CWMFX";
        d.numInputChannels = 1;
        d.numOutputChannels = 1;
    }
    void prepareToPlay (double, int) override {}
    void releaseResources() override {}
    void processBlock (juce::AudioBuffer<float>& buf, juce::MidiBuffer&) override
    {
        EXPECT_TRUE (buf.getNumChannels() == 1);
        buf.applyGain (0, 0, buf.getNumSamples(), gain);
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
    float gain = 0.5f;
};

void testV110AuditFixesAndDSeed()
{
    constexpr double kSr = 48000.0;
    juce::MidiBuffer emptyMidi;

    // 1. Mono 1-in/1-out hosted plugin sums stereo L+R and outputs dual-mono cleanly
    {
        HostedSlot slot;
        slot.prepare (kSr, 128);
        auto monoPlug = std::make_unique<DummyMonoGainPlugin> (0.5f);
        juce::PluginDescription desc;
        monoPlug->fillInPluginDescription (desc);
        slot.loadPluginInstance (std::move (monoPlug), desc, kSr, 128, nullptr);
        EXPECT_TRUE (slot.hasInstance());

        juce::AudioBuffer<float> buf (2, 128);
        for (int s = 0; s < 128; ++s)
        {
            buf.setSample (0, s, 0.8f);
            buf.setSample (1, s, 0.2f);
        }
        slot.processAudio (buf, emptyMidi, nullptr);
        // Mono sum = (0.8 + 0.2) * 0.5 = 0.5 -> * 0.5 gain = 0.25 on both L and R
        EXPECT_NEAR (buf.getSample (0, 64), 0.25f, 1.0e-4f);
        EXPECT_NEAR (buf.getSample (1, 64), 0.25f, 1.0e-4f);
    }

    // 2. HostedSlot::swapWith & swapTapStrips(0, 1) preserve live plugins and keep tap0serial == 0
    {
        MegaDelayProcessor p;
        p.prepareToPlay (kSr, 128);
        p.setActiveTapCount (4);
        p.setTapSerialBlendParam (1, 1.0f);

        auto p0 = std::make_unique<DummyLatencyTestPlugin> (0);
        juce::PluginDescription d0;
        p0->fillInPluginDescription (d0);
        p.getSlot (0).loadPluginInstance (std::move (p0), d0, kSr, 128, &p.getDeletionPool());

        auto p1 = std::make_unique<SignFlipTestPlugin>();
        juce::PluginDescription d1;
        p1->fillInPluginDescription (d1);
        p.getSlot (1).loadPluginInstance (std::move (p1), d1, kSr, 128, &p.getDeletionPool());

        p.swapTapStrips (0, 1);
        EXPECT_TRUE (p.getSlot (0).getPluginName() == "SignFlip");
        EXPECT_TRUE (p.getSlot (1).getPluginName() == "DummyLatencyTestPlugin");
        EXPECT_NEAR (p.getTapSerialBlend (0), 0.0f, 1.0e-4f);

        // populateDefaultMetaSnapshots & populateDefaultSeqSnapshots must preserve hosted plugins
        p.populateDefaultMetaSnapshots();
        p.populateDefaultSeqSnapshots();
        EXPECT_TRUE (p.getSlot (0).hasInstance() && p.getSlot (0).getPluginName() == "SignFlip");
        EXPECT_TRUE (p.getSlot (1).hasInstance() && p.getSlot (1).getPluginName() == "DummyLatencyTestPlugin");
    }

    // 3. setRigQuickRoutingMode(2) configures 2xN Series Cascade (not All Serial)
    {
        MegaDelayProcessor p;
        p.prepareToPlay (kSr, 128);
        p.setActiveTapCount (4);
        p.setRigQuickRoutingMode (2);
        EXPECT_TRUE (p.getTapSerialBlend (0) < 0.5f);
        EXPECT_TRUE (p.getTapSerialBlend (1) >= 0.5f);
        EXPECT_TRUE (p.getTapSerialBlend (2) < 0.5f);
        EXPECT_TRUE (p.getTapSerialBlend (3) >= 0.5f);
        EXPECT_TRUE (p.getRigQuickRoutingMode() == 2);
    }

    // 4. loadStateFromXml resets missing params to default & preserves isCustom on same-name edited rig
    {
        MegaDelayProcessor p1;
        p1.loadPedalRig (0);
        auto def = p1.getActiveRigDefinition();
        // Keep exact built-in name, but change macro 0 target!
        def.macros[0].targets.clear();
        RigMacroTarget t;
        t.paramId = "tap*loCut";
        t.minVal = 40.0f;
        t.maxVal = 800.0f;
        def.macros[0].targets.push_back (t);
        p1.setCustomRigProfile (def);
        EXPECT_TRUE (p1.isCustomRigProfileActive());

        juce::MemoryBlock state;
        p1.getStateInformation (state);

        // Strip "feedback" from serialized XML to verify missing params reset to defaults
        auto xml = juce::AudioProcessor::getXmlFromBinary (state.getData(), static_cast<int> (state.getSize()));
        EXPECT_TRUE (xml != nullptr);
        if (auto* apvtsXml = xml->getChildByName (p1.getAPVTS().state.getType()))
        {
            for (int i = apvtsXml->getNumChildElements() - 1; i >= 0; --i)
            {
                if (auto* ch = apvtsXml->getChildElement (i))
                    if (ch->getStringAttribute ("id") == "feedback")
                        apvtsXml->removeChildElement (ch, true);
            }
        }
        juce::MemoryBlock patched;
        juce::AudioProcessor::copyXmlToBinary (*xml, patched);

        MegaDelayProcessor p2;
        setFloatParam (p2, "feedback", 0.96f);
        p2.setStateInformation (patched.getData(), static_cast<int> (patched.getSize()));
        EXPECT_NEAR (getRawParam (p2, "feedback"), 0.35f, 0.02f); // reset to default 35%, not stale 96%
        EXPECT_TRUE (p2.isCustomRigProfileActive());
        EXPECT_TRUE (! p2.getActiveRigDefinition().macros[0].targets.empty());
        EXPECT_TRUE (p2.getActiveRigDefinition().macros[0].targets[0].paramId == "tap*loCut");
    }

    // 5. DSP regressions: RollingMemory O(1) clear, Master clean pass (<0.90), HPF Q resonance, StretchWeave & 150ms MicroLoop
    {
        RollingMemoryScanner mem;
        mem.setMaxSeconds (2.0f);
        mem.prepare (kSr);
        mem.ensureAllocatedOffThread();
        std::vector<float> inL (2048, 0.5f), inR (2048, -0.5f);
        std::vector<float> dstL (2048, 0.0f), dstR (2048, 0.0f);
        mem.processAudioThread (inL.data(), inR.data(), dstL.data(), dstR.data(), 2048, 0.5f, 0.0f, 1.0f);
        EXPECT_TRUE (mem.getValidSamples() == 2048);
        EXPECT_NEAR (dstL[2047], 0.5f, 0.05f);
        EXPECT_NEAR (dstR[2047], -0.5f, 0.05f);
        mem.clear();
        EXPECT_TRUE (mem.getValidSamples() == 0);
        std::fill (inL.begin(), inL.end(), 0.0f);
        std::fill (inR.begin(), inR.end(), 0.0f);
        std::fill (dstL.begin(), dstL.end(), 0.0f);
        std::fill (dstR.begin(), dstR.end(), 0.0f);
        mem.processAudioThread (inL.data(), inR.data(), dstL.data(), dstR.data(), 64, 0.5f, 0.0f, 1.0f);
        EXPECT_NEAR (dstL[32], 0.0f, 1.0e-5f);

        // Layer4Safety clean linear pass below soft-knee & limiter threshold (0% THD: exact superposition f(2x) == 2*f(x))
        Layer4Safety safeA, safeB;
        safeA.prepare (kSr, 256);
        safeB.prepare (kSr, 256);
        juce::AudioBuffer<float> dryA (2, 256), wetA (2, 256), outA (2, 256);
        juce::AudioBuffer<float> dryB (2, 256), wetB (2, 256), outB (2, 256);
        for (int s = 0; s < 256; ++s)
        {
            const float v = 0.14f * std::sin (2.0f * juce::MathConstants<float>::pi * 440.0f * static_cast<float> (s) / static_cast<float> (kSr));
            dryA.setSample (0, s, v);        dryA.setSample (1, s, v);
            wetA.setSample (0, s, v);        wetA.setSample (1, s, v);
            dryB.setSample (0, s, v * 2.0f); dryB.setSample (1, s, v * 2.0f);
            wetB.setSample (0, s, v * 2.0f); wetB.setSample (1, s, v * 2.0f);
        }
        safeA.processMasterOutput (outA, dryA, wetA, 256, 1.0f, true);
        safeB.processMasterOutput (outB, dryB, wetB, 256, 1.0f, true);
        float maxNonlin = 0.0f;
        for (int s = 0; s < 256; ++s)
            maxNonlin = std::max (maxNonlin, std::abs (outB.getSample (0, s) - 2.0f * outA.getSample (0, s)));
        EXPECT_TRUE (maxNonlin < 1.0e-5f);

        // InlineStereoTptSvf HPF resonance when LPF is off (hiCut = 20kHz, loCut = 800Hz)
        auto measureToneRms = [&] (float resAmt)
        {
            MegaDelayProcessor p;
            p.prepareToPlay (kSr, 128);
            p.setActiveTapCount (2);
            setBoolParam (p, "delayOff", true);
            setFloatParam (p, "feedback", 0.0f);
            setFloatParam (p, "mix", 1.0f);
            setBoolParam (p, "killDry", true);
            setBoolParam (p, "tap1mute", true);
            setFloatParam (p, "tap0gain", 1.0f);
            setChoiceParam (p, "tap0fltMode", 0);
            setFloatParam (p, "tap0hiCut", 20000.0f);
            setFloatParam (p, "tap0loCut", 800.0f);
            setFloatParam (p, "tap0res", resAmt);

            double sumSq = 0.0;
            int cnt = 0;
            for (int b = 0; b < 32; ++b)
            {
                juce::AudioBuffer<float> buf (2, 128);
                for (int s = 0; s < 128; ++s)
                {
                    const float v = 0.1f * std::sin (2.0f * juce::MathConstants<float>::pi * 800.0f * static_cast<float> (b * 128 + s) / static_cast<float> (kSr));
                    buf.setSample (0, s, v);
                    buf.setSample (1, s, v);
                }
                p.processBlock (buf, emptyMidi);
                if (b >= 16)
                {
                    for (int s = 0; s < 128; ++s)
                    {
                        const float x = buf.getSample (0, s);
                        sumSq += static_cast<double> (x) * x;
                        ++cnt;
                    }
                }
            }
            return std::sqrt (sumSq / std::max (1, cnt));
        };
        const double rmsFlat = measureToneRms (0.0f);
        const double rmsRes  = measureToneRms (0.80f);
        EXPECT_TRUE (rmsRes > rmsFlat * 2.5); // strong resonant peak on HPF when LPF is off

        // MicroLoop 150ms 3-repeat ring buffer & StretchWeave continuity
        MicroLoopAndSlicerEngine msEng;
        msEng.prepare (kSr);
        MicroLoopSlicerConfig mlCfg;
        mlCfg.microLoopMs = 150.0f;
        mlCfg.microLoopMix = 1.0f;
        float mlPeak = 0.0f;
        for (int b = 0; b < 360; ++b)
        {
            juce::AudioBuffer<float> mb (2, 128);
            for (int s = 0; s < 128; ++s)
            {
                const float v = 0.4f * std::sin (2.0f * juce::MathConstants<float>::pi * 300.0f * static_cast<float> (b * 128 + s) / static_cast<float> (kSr));
                mb.setSample (0, s, v);
                mb.setSample (1, s, v);
            }
            msEng.processWetBlock (mb, 128, mlCfg);
            for (int s = 0; s < 128; ++s)
                EXPECT_TRUE (std::isfinite (mb.getSample (0, s)) && std::isfinite (mb.getSample (1, s)));
            if (b >= 120)
                mlPeak = std::max (mlPeak, mb.getMagnitude (0, 0, 128));
        }
        EXPECT_TRUE (mlPeak > 0.15f);
    }

    // 6. Exact stable PDC & phase-aligned bypass when trails == false
    {
        MegaDelayProcessor p;
        p.prepareToPlay (kSr, 128);
        p.setActiveTapCount (2);
        setBoolParam (p, "delayOff", true);
        setBoolParam (p, "trails", false);
        setFloatParam (p, "mix", 0.5f);
        setFloatParam (p, "feedback", 0.0f);
        auto latPlug = std::make_unique<DummyLatencyTestPlugin> (256);
        juce::PluginDescription ld;
        latPlug->fillInPluginDescription (ld);
        p.getSlot (0).loadPluginInstance (std::move (latPlug), ld, kSr, 128, &p.getDeletionPool());
        p.syncReportedLatencyOnMessageThread();
        const int reportedLat = p.getLatencySamples();
        EXPECT_TRUE (reportedLat >= 256);

        // Bypassed block with an impulse at sample 0 must emerge at sample reportedLat (phase-aligned!)
        std::vector<float> bypOut;
        for (int b = 0; b < 6; ++b)
        {
            juce::AudioBuffer<float> buf (2, 128);
            buf.clear();
            if (b == 0)
            {
                buf.setSample (0, 0, 1.0f);
                buf.setSample (1, 0, 1.0f);
            }
            p.processBlockBypassed (buf, emptyMidi);
            for (int s = 0; s < 128; ++s)
                bypOut.push_back (buf.getSample (0, s));
        }
        int peakIdx = -1;
        float peakVal = 0.0f;
        for (int i = 0; i < static_cast<int> (bypOut.size()); ++i)
        {
            if (std::abs (bypOut[static_cast<size_t> (i)]) > peakVal)
            {
                peakVal = std::abs (bypOut[static_cast<size_t> (i)]);
                peakIdx = i;
            }
        }
        EXPECT_TRUE (peakVal > 0.9f && peakIdx == reportedLat);
    }

    // 7. D-SEED Parity: Curated Modern Pedal Rig (Dual Channel Digital), __abToggle, __tapTempo, and packed momentary CC
    {
        MegaDelayProcessor p;
        p.prepareToPlay (kSr, 128);
        EXPECT_TRUE (p.getNumPedalRigs() == 64);
        const int dseedIdx = findRigIndexByName (p, "Dual Channel Digital");
        EXPECT_TRUE (dseedIdx >= 32 && dseedIdx < 48);
        const auto dseedDef = p.getPedalRigDefinition (dseedIdx);
        EXPECT_TRUE (dseedDef.subtitle.containsIgnoreCase ("4-mode"));
        p.loadPedalRig (dseedIdx);
        EXPECT_TRUE (p.getActiveRigIndex() == dseedIdx);
        EXPECT_TRUE (p.getMidiTargetDisplayName ("__abToggle") == "A/B Channel Switch");
        EXPECT_TRUE (p.getMidiTargetDisplayName ("__tapTempo") == "Tap Tempo");

        // MIDI CC __abToggle with channel filtering + rising-edge latch
        MegaDelayProcessor::MidiCcMapping abMap;
        abMap.ccNumber = 68;
        abMap.channel = 2;
        abMap.targetId = "__abToggle";
        p.addOrUpdateMidiMapping (abMap);

        MegaDelayProcessor::MidiCcMapping warpMap;
        warpMap.ccNumber = 64;
        warpMap.channel = 3;
        warpMap.invert = true;
        warpMap.targetId = "__warp";
        p.addOrUpdateMidiMapping (warpMap);

        MegaDelayProcessor::MidiCcMapping tapMap;
        tapMap.ccNumber = 69;
        tapMap.channel = 1;
        tapMap.targetId = "__tapTempo";
        p.addOrUpdateMidiMapping (tapMap);

        auto sendCc = [&] (int ch, int cc, int val)
        {
            juce::AudioBuffer<float> buf (2, 128);
            buf.clear();
            juce::MidiBuffer midi;
            midi.addEvent (juce::MidiMessage::controllerEvent (ch, cc, val), 0);
            p.processBlock (buf, midi);
            p.pollMidiMappings();
        };

        EXPECT_TRUE (p.getActiveCompareSlot() == 0);
        sendCc (1, 68, 127); // wrong channel -> ignored
        EXPECT_TRUE (p.getActiveCompareSlot() == 0);
        sendCc (2, 68, 127); // channel 2 rising edge -> A to B
        EXPECT_TRUE (p.getActiveCompareSlot() == 1);
        sendCc (2, 68, 127); // held high -> no double toggle
        EXPECT_TRUE (p.getActiveCompareSlot() == 1);
        sendCc (2, 68, 0);   // release
        EXPECT_TRUE (p.getActiveCompareSlot() == 1);
        sendCc (2, 68, 127); // second rising edge -> B back to A
        EXPECT_TRUE (p.getActiveCompareSlot() == 0);

        // Packed momentary CC channel & invert check on __warp
        sendCc (1, 64, 0);   // wrong channel -> ignored
        EXPECT_TRUE (! p.isMomentaryWarp());
        sendCc (3, 64, 0);   // channel 3 + invert -> value 0 engages warp!
        EXPECT_TRUE (p.isMomentaryWarp());
        sendCc (3, 64, 127); // inverted release
        EXPECT_TRUE (! p.isMomentaryWarp());

        // MIDI CC __tapTempo rising-edge timing sets base timeMs
        setFloatParam (p, "timeMs", 800.0f);
        p.resetTapTempoHistory();
        sendCc (1, 69, 127);
        sendCc (1, 69, 0);
        juce::Thread::sleep (175);
        sendCc (1, 69, 127);
        const float tappedMs = getRawParam (p, "timeMs");
        EXPECT_TRUE (tappedMs >= 110.0f && tappedMs <= 340.0f);
    }

    // 8. UI regressions: multi-instance theme sync, callout teardown, unedited delay edit preserves Subdiv, right-click WARP
    {
        MegaDelayProcessor p1, p2;
        p1.loadPedalRig (0);
        p2.loadPedalRig (1);

        {
            MegaDelayEditor ed1 (p1);
            MegaDelayEditor ed2 (p2);

            ed1.applyUiTheme (true, false);
            EXPECT_TRUE (ed1.isUiLightThemeActive());
            EXPECT_TRUE (ed2.isUiLightThemeActive());
            EXPECT_TRUE (p2.isLightThemeEnabled());

            ed1.applyUiTheme (false, false);
            EXPECT_TRUE (! ed1.isUiLightThemeActive());
            EXPECT_TRUE (! ed2.isUiLightThemeActive());
            EXPECT_TRUE (! p2.isLightThemeEnabled());

            // Launch MIDI Map & Preset Browser callouts and destroy editor immediately (no crash / dangling L&F)
            ed1.showMidiMapCallout();
            ed1.showPresetBrowserCallout();
            ed1.refreshUiForTest();
        }

        // Unedited delay blur on RoutingDiagram & TapStrip preserves Subdivision mode
        {
            MegaDelayProcessor pSub;
            pSub.setActiveTapCount (4);
            pSub.clearTapFreeTime (0);
            EXPECT_TRUE (! pSub.isTapUsingFreeTime (0));
            MegaDelayEditor ed (pSub);
            ed.setSize (1240, 620);
            ed.resized();

            // Open TapStrip 0 delay editor via double-click on its VFD delay readout label and commit unchanged
            for (int i = 0; i < ed.getNumChildComponents(); ++i)
            {
                if (auto* vp = dynamic_cast<juce::Viewport*> (ed.getChildComponent (i)))
                {
                    if (auto* cont = vp->getViewedComponent())
                    {
                        if (auto* strip0 = cont->getChildComponent (0))
                        {
                            // Find delayReadoutLabel ("MS" text) and double-click its center
                            for (int c = 0; c < strip0->getNumChildComponents(); ++c)
                            {
                                if (auto* lbl = dynamic_cast<juce::Label*> (strip0->getChildComponent (c)))
                                {
                                    if (lbl->getText().contains ("MS"))
                                    {
                                        auto pt = lbl->getBounds().getCentre().toFloat();
                                        auto src = juce::Desktop::getInstance().getMainMouseSource();
                                        juce::MouseEvent dbl (src, pt, juce::ModifierKeys::leftButtonModifier,
                                                              0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                                                              strip0, strip0, juce::Time::getCurrentTime(),
                                                              pt, juce::Time::getCurrentTime(), 2, false);
                                        strip0->mouseDoubleClick (dbl);
                                        // Press Return without changing text
                                        for (int k = 0; k < strip0->getNumChildComponents(); ++k)
                                            if (auto* te = dynamic_cast<juce::TextEditor*> (strip0->getChildComponent (k)))
                                                te->keyPressed (juce::KeyPress (juce::KeyPress::returnKey));
                                        break;
                                    }
                                }
                            }
                        }
                    }
                }
            }
            EXPECT_TRUE (! pSub.isTapUsingFreeTime (0));

            // Right-clicking WARP momentary chicklet in Rig View must NOT latch WARP ON
            ed.setRigViewVisible (true);
            ed.resized();
            std::function<juce::Button* (juce::Component&, const juce::String&)> findBtnByText =
                [&] (juce::Component& root, const juce::String& txt) -> juce::Button*
                {
                    for (int i = 0; i < root.getNumChildComponents(); ++i)
                    {
                        auto* ch = root.getChildComponent (i);
                        if (auto* b = dynamic_cast<juce::Button*> (ch))
                            if (b->getButtonText() == txt)
                                return b;
                        if (auto* nested = findBtnByText (*ch, txt))
                            return nested;
                    }
                    return nullptr;
                };
            if (auto* warpBtn = findBtnByText (ed, "WARP"))
            {
                auto src = juce::Desktop::getInstance().getMainMouseSource();
                const auto pt = warpBtn->getLocalBounds().getCentre().toFloat();
                juce::MouseEvent rclick (src, pt, juce::ModifierKeys::rightButtonModifier,
                                         0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                                         warpBtn, warpBtn, juce::Time::getCurrentTime(),
                                         pt, juce::Time::getCurrentTime(), 1, false);
                static_cast<juce::Component*> (warpBtn)->mouseDown (rclick);
                EXPECT_TRUE (! pSub.isMomentaryWarp());
            }
            else
            {
                EXPECT_TRUE (false);
            }
        }
    }
}

class DummyMultiBusInfTailPlugin : public juce::AudioPluginInstance
{
public:
    DummyMultiBusInfTailPlugin()
        : AudioPluginInstance (BusesProperties()
                                   .withInput  ("Input",     juce::AudioChannelSet::stereo(), true)
                                   .withInput  ("Sidechain", juce::AudioChannelSet::stereo(), false)
                                   .withOutput ("Output",    juce::AudioChannelSet::stereo(), true)
                                   .withOutput ("AuxOut",    juce::AudioChannelSet::stereo(), false))
    {}

    const juce::String getName() const override { return "DummyMultiBusInfTailPlugin"; }
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override
    {
        if (layouts.getMainInputChannelSet() != juce::AudioChannelSet::stereo()
            || layouts.getMainOutputChannelSet() != juce::AudioChannelSet::stereo())
            return false;
        if (layouts.inputBuses.size() > 1 && ! layouts.getChannelSet (true, 1).isDisabled())
            return false;
        if (layouts.outputBuses.size() > 1 && ! layouts.getChannelSet (false, 1).isDisabled())
            return false;
        return true;
    }
    void fillInPluginDescription (juce::PluginDescription& d) const override
    {
        d.name = "DummyMultiBusInfTailPlugin";
        d.pluginFormatName = "Internal";
        d.manufacturerName = "CWMFX";
        d.numInputChannels = 2;
        d.numOutputChannels = 2;
    }
    void prepareToPlay (double, int) override {}
    void releaseResources() override {}
    void processBlock (juce::AudioBuffer<float>& buf, juce::MidiBuffer&) override
    {
        EXPECT_TRUE (buf.getNumChannels() == 2);
        buf.applyGain (0.5f);
    }
    double getTailLengthSeconds() const override { return std::numeric_limits<double>::infinity(); }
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
};

void testPostV110DeepAuditFixes()
{
    constexpr double kSr = 48000.0;
    juce::MidiBuffer emptyMidi;
    auto bufAllFinite = [] (const juce::AudioBuffer<float>& b) -> bool
    {
        for (int ch = 0; ch < b.getNumChannels(); ++ch)
            for (int s = 0; s < b.getNumSamples(); ++s)
                if (! std::isfinite (b.getSample (ch, s)))
                    return false;
        return true;
    };

    // 1. CRIT-1: Delay modulation lag is NOT clamped at +/-16 samples (OverMod 16x shifts > 1000 samples)
    {
        auto measureImpulsePeak = [&] (bool enableOverMod) -> int
        {
            MegaDelayProcessor p;
            p.prepareToPlay (kSr, 128);
            p.setActiveTapCount (1);
            setFloatParam (p, "timeMs", 100.0f); // 4800 samples
            setFloatParam (p, "feedback", 0.0f);
            setFloatParam (p, "mix", 1.0f);
            setBoolParam  (p, "killDry", true);
            setChoiceParam (p, "tap0subdiv", 8); // 1/4 = 1.0x
            setFloatParam (p, "tap0gain", 1.0f);
            setFloatParam (p, "tap0pan", 0.0f);

            if (enableOverMod)
            {
                setChoiceParam (p, "clockModWave", 1);  // Tri/Sq morph
                setFloatParam  (p, "clockModShape", 1.0f); // Square (+1.0 during phase [0.25, 0.75))
                setFloatParam  (p, "clockModRate", 0.5f);  // 2.0 s period -> +1.0 plateau from 0.50 s to 1.50 s
                setFloatParam  (p, "clockModDepth", 1.0f);
                setFloatParam  (p, "clockModGlide", 1.0f);
                setChoiceParam (p, "overModScale", 3);     // 16x -> ~3456 samples lag
            }

            // Advance 0.55 s so the 0.5 Hz square LFO sits solidly inside its +1.0 plateau
            for (int b = 0; b < 206; ++b)
            {
                juce::AudioBuffer<float> z (2, 128);
                z.clear();
                p.processBlock (z, emptyMidi);
            }

            int bestIdx = -1;
            float bestAbs = 0.0f;
            for (int b = 0; b < 100; ++b)
            {
                juce::AudioBuffer<float> buf (2, 128);
                buf.clear();
                if (b == 0)
                {
                    buf.setSample (0, 0, 1.0f);
                    buf.setSample (1, 0, 1.0f);
                }
                p.processBlock (buf, emptyMidi);
                for (int s = 0; s < 128; ++s)
                {
                    const float a = std::abs (buf.getSample (0, s));
                    if (a > bestAbs)
                    {
                        bestAbs = a;
                        bestIdx = b * 128 + s;
                    }
                }
            }
            EXPECT_TRUE (bestAbs > 0.05f);
            return bestIdx;
        };

        const int cleanPeak = measureImpulsePeak (false);
        const int modPeak   = measureImpulsePeak (true);
        EXPECT_TRUE (modPeak - cleanPeak > 1000);
    }

    // 2. CRIT-2 & UI #1 / #8: Multi-instance shared theme, non-clobbering onPluginReplaced, off-thread destruction
    {
        MegaDelayProcessor p1;
        MegaDelayProcessor p2;
        p1.prepareToPlay (kSr, 128);
        p2.prepareToPlay (kSr, 128);
        auto ed1 = std::make_unique<MegaDelayEditor> (p1);
        auto ed2 = std::make_unique<MegaDelayEditor> (p2);

        ed1->applyUiTheme (true, false);
        EXPECT_TRUE (p1.isLightThemeEnabled());
        EXPECT_TRUE (p2.isLightThemeEnabled());
        ed1->applyUiTheme (false, false);
        EXPECT_TRUE (! p1.isLightThemeEnabled());
        EXPECT_TRUE (! p2.isLightThemeEnabled());

        ed2.reset();
        EXPECT_TRUE (p1.getSlot (0).onPluginReplaced != nullptr);
        EXPECT_TRUE (p2.getSlot (0).onPluginReplaced != nullptr);
        ed1.reset();

        std::thread offThread ([]
        {
            MegaDelayProcessor pBg;
            pBg.prepareToPlay (48000.0, 128);
            pBg.startDefaultPluginScanIfEmpty();
            juce::AudioBuffer<float> buf (2, 128);
            buf.clear();
            juce::MidiBuffer midi;
            pBg.processBlock (buf, midi);
        });
        offThread.join();
    }

    // 3. CRIT-3 & HIGH-7: Multi-bus hosted plugin with +Infinity tail loads cleanly & clamps tail to 60s
    {
        MegaDelayProcessor p;
        p.prepareToPlay (kSr, 128);
        auto plug = std::make_unique<DummyMultiBusInfTailPlugin>();
        juce::PluginDescription desc;
        plug->fillInPluginDescription (desc);
        p.getSlot (0).loadPluginInstance (std::move (plug), desc, kSr, 128, &p.getDeletionPool());
        EXPECT_TRUE (p.getSlot (0).hasInstance());
        const double slotTail = p.getSlot (0).getTailLengthSeconds();
        const double procTail = p.getTailLengthSeconds();
        EXPECT_TRUE (std::isfinite (slotTail) && slotTail <= 60.0);
        EXPECT_TRUE (std::isfinite (procTail) && procTail <= 60.0);

        juce::AudioBuffer<float> buf (2, 128);
        buf.clear();
        buf.setSample (0, 0, 0.5f);
        buf.setSample (1, 0, 0.5f);
        p.processBlock (buf, emptyMidi);
        EXPECT_TRUE (bufAllFinite (buf));
    }

    // 4. CRIT-4: Malicious Base64 length prefixes & base64:* param attrs do not OOM or crash
    {
        MegaDelayProcessor p;
        p.prepareToPlay (kSr, 128);
        const juce::String evilXmlStr =
            "<MegaDelayState version=\"2\">"
            "  <Params>"
            "    <PARAM id=\"timeMs\" value=\"base64:2147483647.AAAA\"/>"
            "    <PARAM id=\"feedback\" value=\"0.35\"/>"
            "  </Params>"
            "  <HostedPlugins>"
            "    <Tap index=\"0\">"
            "      <PLUGIN name=\"Fake\" format=\"VST3\" category=\"Effect\" manufacturer=\"Test\" version=\"1.0\""
            "              file=\"/nonexistent/fake.vst3\" uid=\"1\" isInstrument=\"0\" fileTime=\"0\""
            "              infoUpdateTime=\"0\" numInputs=\"2\" numOutputs=\"2\" isShell=\"0\"/>"
            "      <PluginState>-1.AAAA</PluginState>"
            "    </Tap>"
            "    <Tap index=\"1\">"
            "      <PLUGIN name=\"Fake2\" format=\"VST3\" category=\"Effect\" manufacturer=\"Test\" version=\"1.0\""
            "              file=\"/nonexistent/fake2.vst3\" uid=\"2\" isInstrument=\"0\" fileTime=\"0\""
            "              infoUpdateTime=\"0\" numInputs=\"2\" numOutputs=\"2\" isShell=\"0\"/>"
            "      <PluginState>2147483647.AAAA</PluginState>"
            "    </Tap>"
            "  </HostedPlugins>"
            "</MegaDelayState>";
        auto xml = juce::parseXML (evilXmlStr);
        EXPECT_TRUE (xml != nullptr);
        juce::MemoryBlock bin;
        juce::AudioProcessor::copyXmlToBinary (*xml, bin);
        p.setStateInformation (bin.getData(), static_cast<int> (bin.getSize()));

        const float tm = p.getAPVTS().getRawParameterValue ("timeMs")->load();
        const float fb = p.getAPVTS().getRawParameterValue ("feedback")->load();
        EXPECT_TRUE (std::isfinite (tm) && std::abs (tm - 500.0f) < 1.0f);
        EXPECT_TRUE (std::isfinite (fb) && std::abs (fb - 0.35f) < 0.01f);
    }

    // 5. CRIT-5: NaN / Inf / extreme floats in XML Params, RigProfile, and MorphSnapshots are sanitized
    {
        MegaDelayProcessor p;
        p.prepareToPlay (kSr, 128);
        const juce::String nanXmlStr =
            "<MegaDelayState version=\"2\">"
            "  <Params>"
            "    <PARAM id=\"timeMs\" value=\"NaN\"/>"
            "    <PARAM id=\"feedback\" value=\"inf\"/>"
            "    <PARAM id=\"mix\" value=\"-inf\"/>"
            "    <PARAM id=\"tap0hiCut\" value=\"1e38\"/>"
            "  </Params>"
            "  <RigProfile isCustom=\"1\" name=\"PoisonRig\" subtitle=\"Test\" category=\"Custom\""
            "              defaultRouteMode=\"0\" numTaps=\"4\" defaultTimeMs=\"380\" defaultFeedback=\"0.4\" defaultMix=\"0.5\">"
            "    <Macro index=\"0\" name=\"Boom\" unit=\"%\" default=\"0.5\">"
            "      <Target param=\"feedback\" min=\"-3e38\" max=\"3e38\" curve=\"1.0\"/>"
            "    </Macro>"
            "  </RigProfile>"
            "  <MorphSnapshots>"
            "    <SnapA><P id=\"timeMs\" val=\"nan\"/><P id=\"feedback\" val=\"1e38\"/></SnapA>"
            "    <SnapB><P id=\"timeMs\" val=\"inf\"/><P id=\"feedback\" val=\"-1e38\"/></SnapB>"
            "  </MorphSnapshots>"
            "</MegaDelayState>";
        auto xml = juce::parseXML (nanXmlStr);
        EXPECT_TRUE (xml != nullptr);
        juce::MemoryBlock bin;
        juce::AudioProcessor::copyXmlToBinary (*xml, bin);
        p.setStateInformation (bin.getData(), static_cast<int> (bin.getSize()));
        p.applyRigMacros();
        p.applyMorphPosition (0.5f);

        for (auto* param : p.getParameters())
        {
            if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (param))
            {
                const float norm = ranged->getValue();
                const float plain = ranged->convertFrom0to1 (norm);
                EXPECT_TRUE (std::isfinite (norm) && norm >= 0.0f && norm <= 1.0f);
                EXPECT_TRUE (std::isfinite (plain));
            }
        }
        juce::AudioBuffer<float> buf (2, 128);
        buf.clear();
        buf.setSample (0, 0, 0.5f);
        buf.setSample (1, 0, 0.5f);
        p.processBlock (buf, emptyMidi);
        EXPECT_TRUE (bufAllFinite (buf));
    }

    // 6. HIGH-1: Short-delay high-feedback audio is invariant across host block sizes 64 vs 1024
    {
        auto renderForBlockSize = [&] (int hostBlock) -> std::vector<float>
        {
            MegaDelayProcessor p;
            p.prepareToPlay (kSr, hostBlock);
            p.setActiveTapCount (1);
            setFloatParam (p, "timeMs", 2.0f); // 96 samples < kMaxInternalChunk (128)
            setFloatParam (p, "feedback", 0.92f);
            setFloatParam (p, "mix", 1.0f);
            setBoolParam  (p, "killDry", true);
            setBoolParam  (p, "fbAllTaps", true);
            setChoiceParam (p, "tap0subdiv", 8);
            setFloatParam (p, "tap0gain", 1.0f);
            setFloatParam (p, "tap0pan", 0.0f);

            std::vector<float> out (2048, 0.0f);
            for (int pos = 0; pos < 2048; pos += hostBlock)
            {
                const int n = juce::jmin (hostBlock, 2048 - pos);
                juce::AudioBuffer<float> buf (2, n);
                buf.clear();
                if (pos == 0)
                {
                    buf.setSample (0, 0, 0.5f);
                    buf.setSample (1, 0, 0.5f);
                }
                p.processBlock (buf, emptyMidi);
                for (int s = 0; s < n; ++s)
                    out[static_cast<size_t> (pos + s)] = buf.getSample (0, s);
            }
            return out;
        };

        const auto out64   = renderForBlockSize (64);
        const auto out1024 = renderForBlockSize (1024);
        float maxDiff = 0.0f;
        float energy = 0.0f;
        for (size_t i = 0; i < out64.size(); ++i)
        {
            maxDiff = juce::jmax (maxDiff, std::abs (out64[i] - out1024[i]));
            energy += out64[i] * out64[i];
        }
        EXPECT_TRUE (energy > 1.0e-3f);
        EXPECT_TRUE (maxDiff < 1.0e-5f);
    }

    // 7. HIGH-5: Hard-bypass preserves exact reported latency including ADT lookahead (no double-delay or drop to 0)
    {
        MegaDelayProcessor p;
        p.prepareToPlay (kSr, 128);
        setBoolParam  (p, "adtEnable", true);
        setBoolParam  (p, "trails", false);
        setFloatParam (p, "mix", 0.0f);
        p.syncReportedLatencyOnMessageThread();
        const int expectedLa = p.getLatencySamples();
        EXPECT_TRUE (expectedLa == 1200);

        auto measurePeak = [&] (bool bypassed) -> int
        {
            // Flush with silence first
            for (int b = 0; b < 24; ++b)
            {
                juce::AudioBuffer<float> z (2, 128);
                z.clear();
                if (bypassed) p.processBlockBypassed (z, emptyMidi);
                else          p.processBlock (z, emptyMidi);
            }
            int bestIdx = -1;
            float bestVal = 0.0f;
            for (int b = 0; b < 24; ++b)
            {
                juce::AudioBuffer<float> buf (2, 128);
                buf.clear();
                if (b == 0)
                {
                    buf.setSample (0, 0, 0.8f);
                    buf.setSample (1, 0, 0.8f);
                }
                if (bypassed) p.processBlockBypassed (buf, emptyMidi);
                else          p.processBlock (buf, emptyMidi);
                for (int s = 0; s < 128; ++s)
                {
                    const float v = std::abs (buf.getSample (0, s));
                    if (v > bestVal)
                    {
                        bestVal = v;
                        bestIdx = b * 128 + s;
                    }
                }
            }
            EXPECT_TRUE (bestVal > 0.5f);
            return bestIdx;
        };

        const int activePeak = measurePeak (false);
        const int bypassPeak = measurePeak (true);
        EXPECT_TRUE (std::abs (activePeak - expectedLa) <= 2);
        EXPECT_TRUE (std::abs (bypassPeak - expectedLa) <= 2);
    }

    // 8. HIGH-6: Serial-chain PDC aligns Tap 0 wet output with Tap 1's 256-sample hosted plugin latency
    {
        MegaDelayProcessor p;
        p.prepareToPlay (kSr, 128);
        p.setActiveTapCount (2);
        setFloatParam (p, "timeMs", 50.0f); // 2400 samples @ 48 kHz
        setFloatParam (p, "feedback", 0.0f);
        setFloatParam (p, "mix", 1.0f);
        setBoolParam  (p, "killDry", true);
        setChoiceParam (p, "tap0subdiv", 8);
        setChoiceParam (p, "tap1subdiv", 8);
        setFloatParam (p, "tap1serial", 1.0f);
        setFloatParam (p, "tap0gain", 1.0f);
        setFloatParam (p, "tap1gain", 1.0f);
        setFloatParam (p, "tap0pan",  0.0f); // Tap 0 -> equal L & R (feeds Tap 1 in series)
        setFloatParam (p, "tap1pan",  1.0f); // Tap 1 -> R only, so L=Tap0 and (R-L)=Tap1

        auto latPlug = std::make_unique<DummyLatencyTestPlugin> (256);
        juce::PluginDescription desc;
        latPlug->fillInPluginDescription (desc);
        p.getSlot (1).loadPluginInstance (std::move (latPlug), desc, kSr, 128, &p.getDeletionPool());

        // Warm up routing smoothers
        for (int b = 0; b < 32; ++b)
        {
            juce::AudioBuffer<float> z (2, 128);
            z.clear();
            p.processBlock (z, emptyMidi);
        }

        int peak0 = -1, peak1 = -1;
        float max0 = 0.0f, max1 = 0.0f;
        for (int b = 0; b < 40; ++b)
        {
            juce::AudioBuffer<float> buf (2, 128);
            buf.clear();
            if (b == 0)
            {
                buf.setSample (0, 0, 0.22f);
                buf.setSample (1, 0, 0.22f);
            }
            p.processBlock (buf, emptyMidi);
            for (int s = 0; s < 128; ++s)
            {
                const float l = buf.getSample (0, s);
                const float r = buf.getSample (1, s);
                const float t0 = std::abs (l);
                const float t1 = std::abs (r - l);
                if (t0 > max0) { max0 = t0; peak0 = b * 128 + s; }
                if (t1 > max1) { max1 = t1; peak1 = b * 128 + s; }
            }
        }
        EXPECT_TRUE (max0 > 0.1f && max1 > 0.1f);
        EXPECT_TRUE (std::abs (peak0 - peak1) <= 2);
    }

    // 9. HIGH-8: Soft-bypass (trails=true) decays ADT + masterFuzz out so dry signal passes cleanly
    {
        MegaDelayProcessor p;
        MegaDelayProcessor pRef;
        p.prepareToPlay (kSr, 128);
        pRef.prepareToPlay (kSr, 128);

        setBoolParam  (p, "trails", true);
        setBoolParam  (p, "adtEnable", true);
        setFloatParam (p, "masterFuzz", 1.0f);
        setFloatParam (p, "mix", 0.5f);
        setFloatParam (p, "feedback", 0.0f);
        setFloatParam (p, "timeMs", 20.0f);
        p.syncReportedLatencyOnMessageThread();

        setBoolParam  (pRef, "trails", true);
        setBoolParam  (pRef, "adtEnable", true);
        setFloatParam (pRef, "masterFuzz", 0.0f);
        setFloatParam (pRef, "mix", 0.0f);
        setFloatParam (pRef, "feedback", 0.0f);
        setFloatParam (pRef, "timeMs", 20.0f);
        pRef.syncReportedLatencyOnMessageThread();

        float activeDiff = 0.0f;
        for (int b = 0; b < 24; ++b)
        {
            juce::AudioBuffer<float> buf (2, 128);
            juce::AudioBuffer<float> bufRef (2, 128);
            for (int s = 0; s < 128; ++s)
            {
                const int idx = b * 128 + s;
                const float v = 0.15f * std::sin (0.08f * static_cast<float> (idx));
                buf.setSample (0, s, v);    buf.setSample (1, s, v);
                bufRef.setSample (0, s, v); bufRef.setSample (1, s, v);
            }
            p.processBlock (buf, emptyMidi);
            pRef.processBlock (bufRef, emptyMidi);
            if (b >= 14)
                for (int s = 0; s < 128; ++s)
                    activeDiff = juce::jmax (activeDiff, std::abs (buf.getSample (0, s) - bufRef.getSample (0, s)));
        }
        EXPECT_TRUE (activeDiff > 0.05f);

        float maxTailErr = 0.0f;
        for (int b = 0; b < 240; ++b)
        {
            juce::AudioBuffer<float> buf (2, 128);
            juce::AudioBuffer<float> bufRef (2, 128);
            for (int s = 0; s < 128; ++s)
            {
                const int idx = (24 + b) * 128 + s;
                const float v = 0.15f * std::sin (0.08f * static_cast<float> (idx));
                buf.setSample (0, s, v);    buf.setSample (1, s, v);
                bufRef.setSample (0, s, v); bufRef.setSample (1, s, v);
            }
            p.processBlockBypassed (buf, emptyMidi);
            pRef.processBlockBypassed (bufRef, emptyMidi);
            if (b >= 220)
                for (int s = 0; s < 128; ++s)
                    maxTailErr = juce::jmax (maxTailErr, std::abs (buf.getSample (0, s) - bufRef.getSample (0, s)));
        }
        EXPECT_TRUE (maxTailErr < 1.0e-3f);
    }

    // 10. UI #2, #3, #4, #5, #6 & MED-14
    {
        MegaDelayProcessor p;
        p.prepareToPlay (kSr, 128);
        p.setActiveTapCount (4);

        // UI #2: programmatic subdiv change preserves freeTime when editor is open
        p.setTapFreeDelayMs (0, 333.0f);
        EXPECT_TRUE (p.isTapUsingFreeTime (0));
        MegaDelayEditor ed (p);
        ed.setSize (1120, 620);
        ed.resized();
        setChoiceParam (p, "tap0subdiv", 2);
        EXPECT_TRUE (p.isTapUsingFreeTime (0));

        // UI #3: RoutingDiagram circular mode at narrow bounds paints cleanly
        {
            MegaDelayProcessor p16;
            p16.prepareToPlay (kSr, 128);
            p16.setActiveTapCount (16);
            RoutingDiagram rd (p16);
            rd.setCircularMode (true);
            for (auto sz : { juce::Point<int> (320, 220), juce::Point<int> (720, 254) })
            {
                rd.setSize (sz.x, sz.y);
                rd.resized();
                juce::Image img (juce::Image::ARGB, sz.x, sz.y, true);
                juce::Graphics g (img);
                rd.paintEntireComponent (g, false);
            }
        }

        // UI #4: Shift-drag on MultitapTimeline emits exactly 1 balanced begin/end gesture on freeTime
        {
            struct GestureCounter : public juce::AudioProcessorParameter::Listener
            {
                int begins = 0, ends = 0;
                void parameterValueChanged (int, float) override {}
                void parameterGestureChanged (int, bool starting) override
                {
                    if (starting) ++begins; else ++ends;
                }
            } gc;

            auto* ftParam = p.getAPVTS().getParameter ("tap0freeTime");
            EXPECT_TRUE (ftParam != nullptr);
            ftParam->addListener (&gc);

            if (auto* tl = findTimelineChild (ed))
            {
                const auto handlePt = tl->getTapHandlePosition (0);
                auto src = juce::Desktop::getInstance().getMainMouseSource();
                const auto now = juce::Time::getCurrentTime();
                const auto shiftLeft = juce::ModifierKeys::leftButtonModifier | juce::ModifierKeys::shiftModifier;
                juce::MouseEvent md (src, handlePt, shiftLeft, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, tl, tl, now, handlePt, now, 1, false);
                juce::MouseEvent mg (src, handlePt.translated (24.0f, 0.0f), shiftLeft, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, tl, tl, now, handlePt, now, 1, false);
                juce::MouseEvent mu (src, handlePt.translated (24.0f, 0.0f), juce::ModifierKeys::shiftModifier, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, tl, tl, now, handlePt, now, 1, false);
                tl->mouseDown (md);
                tl->mouseDrag (mg);
                tl->mouseDrag (mg);
                tl->mouseUp (mu);
            }
            ftParam->removeListener (&gc);
            EXPECT_TRUE (gc.begins == 1 && gc.ends == 1);
        }

        // UI #5: Right-clicking MIDI-learnable button ("A") and slider ("timeMs") does not toggle/mutate
        {
            std::function<juce::TextButton* (juce::Component&, const juce::String&)> findBtn =
                [&] (juce::Component& root, const juce::String& txt) -> juce::TextButton*
                {
                    for (int i = 0; i < root.getNumChildComponents(); ++i)
                    {
                        auto* ch = root.getChildComponent (i);
                        if (auto* b = dynamic_cast<juce::TextButton*> (ch))
                            if (b->getButtonText() == txt)
                                return b;
                        if (auto* nested = findBtn (*ch, txt))
                            return nested;
                    }
                    return nullptr;
                };

            auto src = juce::Desktop::getInstance().getMainMouseSource();
            const auto now = juce::Time::getCurrentTime();
            if (auto* abBtn = findBtn (ed, "A"))
            {
                const auto pt = abBtn->getLocalBounds().getCentre().toFloat();
                juce::MouseEvent rd (src, pt, juce::ModifierKeys::rightButtonModifier, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, abBtn, abBtn, now, pt, now, 1, false);
                static_cast<juce::Component*> (abBtn)->mouseDown (rd);
                static_cast<juce::Component*> (abBtn)->mouseUp (rd);
                EXPECT_TRUE (p.getActiveCompareSlot() == 0);
            }
            else
            {
                EXPECT_TRUE (false);
            }
            juce::PopupMenu::dismissAllActiveMenus();
        }

        // UI #6: PresetBrowserCallout fits within Rig mode editor bounds
        {
            ed.setRigViewVisible (true);
            ed.setSize (760, 360);
            ed.resized();
            ed.showPresetBrowserCallout();
            bool foundCallout = false;
            for (int i = 0; i < ed.getNumChildComponents(); ++i)
            {
                if (auto* cb = dynamic_cast<juce::CallOutBox*> (ed.getChildComponent (i)))
                {
                    foundCallout = true;
                    EXPECT_TRUE (cb->getWidth() <= ed.getWidth());
                    EXPECT_TRUE (cb->getHeight() <= ed.getHeight());
                    cb->dismiss();
                }
            }
            EXPECT_TRUE (foundCallout);
        }

        // MED-14: tap*panAlt at 0.0f centers all taps cleanly to 0.0f (no +/-0.18f floor)
        {
            RigDefinition r = p.getPedalRigDefinition (0);
            r.macros[0].targets = { { "tap*panAlt", 0.0f, 1.0f, 1.0f, false } };
            p.setCustomRigProfile (r);
            p.applySingleRigMacro (0, 0.0f);
            for (int t = 0; t < p.getActiveTapCount(); ++t)
            {
                const float pan = p.getAPVTS().getRawParameterValue ("tap" + juce::String (t) + "pan")->load();
                EXPECT_TRUE (std::abs (pan) < 1.0e-4f);
            }
        }
    }
}

void testV111ClapHostingDiscoveryAndRigs()
{
    // 1. 64 curated era Pedal Rigs (16 Ancient, 16 Vintage 80s, 16 Modern, 16 Avant-Garde)
    {
        MegaDelayProcessor p;
        EXPECT_TRUE (PedalRigs::getBuiltInRigCount() == 64);
        EXPECT_TRUE (p.getNumPedalRigs() == 64);
        EXPECT_TRUE (findRigIndexByName (p, "Compact 300ms Analog") >= 0);
        EXPECT_TRUE (findRigIndexByName (p, "3-Head Tape & Spring") >= 0);
        EXPECT_TRUE (findRigIndexByName (p, "Dual MN3005 BBD") >= 0);
        EXPECT_TRUE (findRigIndexByName (p, "Karplus 1V/Oct Comb") >= 0);
    }

#if HAS_CLAP_JUCE_EXTENSIONS
    // 2. CLAP Preset Discovery Factory + Crawl + presetLoadFromLocation
    {
        EXPECT_TRUE (clapJuceExtensionCustomFactory ("unknown.factory.id") == nullptr);
        const auto* factory = static_cast<const clap_preset_discovery_factory_t*> (
            clapJuceExtensionCustomFactory (CLAP_PRESET_DISCOVERY_FACTORY_ID));
        EXPECT_TRUE (factory != nullptr);
        EXPECT_TRUE (clapJuceExtensionCustomFactory (CLAP_PRESET_DISCOVERY_FACTORY_ID_COMPAT) == factory);
        EXPECT_TRUE (factory->count (factory) == 1u);

        const auto* provDesc = factory->get_descriptor (factory, 0u);
        EXPECT_TRUE (provDesc != nullptr);
        EXPECT_TRUE (provDesc->id != nullptr && provDesc->id[0] != '\0');
        EXPECT_TRUE (provDesc->name != nullptr && provDesc->name[0] != '\0');

        struct MockIndexerCtx
        {
            bool sawMdPresetFiletype = false;
            bool sawPluginLocation = false;
            int declaredLocations = 0;
        } idxCtx;

        clap_preset_discovery_indexer_t indexer {};
        indexer.clap_version = CLAP_VERSION;
        indexer.name = "TestIndexer";
        indexer.vendor = "CWMFX";
        indexer.url = "https://megadelay.com";
        indexer.version = "1.0.0";
        indexer.indexer_data = &idxCtx;
        indexer.declare_filetype = [] (const clap_preset_discovery_indexer_t* idx,
                                       const clap_preset_discovery_filetype_t* ft) -> bool
        {
            auto* c = static_cast<MockIndexerCtx*> (idx->indexer_data);
            if (ft != nullptr && ft->file_extension != nullptr && std::strcmp (ft->file_extension, "mdpreset") == 0)
                c->sawMdPresetFiletype = true;
            return true;
        };
        indexer.declare_location = [] (const clap_preset_discovery_indexer_t* idx,
                                       const clap_preset_discovery_location_t* loc) -> bool
        {
            auto* c = static_cast<MockIndexerCtx*> (idx->indexer_data);
            ++c->declaredLocations;
            if (loc != nullptr && loc->kind == CLAP_PRESET_DISCOVERY_LOCATION_PLUGIN && loc->location == nullptr)
                c->sawPluginLocation = true;
            return true;
        };
        indexer.declare_soundpack = [] (const clap_preset_discovery_indexer_t*,
                                        const clap_preset_discovery_soundpack_t*) -> bool { return true; };
        indexer.get_extension = [] (const clap_preset_discovery_indexer_t*, const char*) -> const void* { return nullptr; };

        const auto* provider = factory->create (factory, &indexer, provDesc->id);
        EXPECT_TRUE (provider != nullptr);
        EXPECT_TRUE (provider->init (provider));
        EXPECT_TRUE (idxCtx.sawMdPresetFiletype);
        EXPECT_TRUE (idxCtx.sawPluginLocation);
        EXPECT_TRUE (idxCtx.declaredLocations >= 1);

        struct MockReceiverCtx
        {
            int count = 0;
            bool allNamesValid = true;
            bool allKeysNonNull = true;
            bool sawNullKey = false;
            int matchingPluginIds = 0;
            juce::String lastName;
        } rxCtx;

        clap_preset_discovery_metadata_receiver_t rx {};
        rx.receiver_data = &rxCtx;
        rx.on_error = [] (const clap_preset_discovery_metadata_receiver_t*, int32_t, const char*) {};
        rx.begin_preset = [] (const clap_preset_discovery_metadata_receiver_t* r,
                              const char* name,
                              const char* loadKey) -> bool
        {
            auto* c = static_cast<MockReceiverCtx*> (r->receiver_data);
            ++c->count;
            if (name == nullptr || name[0] == '\0')
                c->allNamesValid = false;
            else
                c->lastName = juce::String::fromUTF8 (name);
            if (loadKey == nullptr)
            {
                c->allKeysNonNull = false;
                c->sawNullKey = true;
            }
            return true;
        };
        rx.add_plugin_id = [] (const clap_preset_discovery_metadata_receiver_t* r,
                               const clap_universal_plugin_id_t* pid)
        {
            auto* c = static_cast<MockReceiverCtx*> (r->receiver_data);
            if (pid != nullptr && pid->abi != nullptr && pid->id != nullptr
                && std::strcmp (pid->abi, "clap") == 0
                && std::strcmp (pid->id, "com.cwmoriarty.MegaDelay") == 0)
                ++c->matchingPluginIds;
        };
        rx.set_soundpack_id = [] (const clap_preset_discovery_metadata_receiver_t*, const char*) {};
        rx.set_flags = [] (const clap_preset_discovery_metadata_receiver_t*, uint32_t) {};
        rx.add_creator = [] (const clap_preset_discovery_metadata_receiver_t*, const char*) {};
        rx.set_description = [] (const clap_preset_discovery_metadata_receiver_t*, const char*) {};
        rx.set_timestamps = [] (const clap_preset_discovery_metadata_receiver_t*, clap_timestamp, clap_timestamp) {};
        rx.add_feature = [] (const clap_preset_discovery_metadata_receiver_t*, const char*) {};
        rx.add_extra_info = [] (const clap_preset_discovery_metadata_receiver_t*, const char*, const char*) {};

        EXPECT_TRUE (provider->get_metadata (provider, CLAP_PRESET_DISCOVERY_LOCATION_PLUGIN, nullptr, &rx));
        EXPECT_TRUE (rxCtx.count == MegaDelayProcessor::getFactoryPresetCount() + PedalRigs::getBuiltInRigCount());
        EXPECT_TRUE (rxCtx.count == 74);
        EXPECT_TRUE (rxCtx.allNamesValid);
        EXPECT_TRUE (rxCtx.allKeysNonNull);
        EXPECT_TRUE (rxCtx.matchingPluginIds == 74);

        // Crawl a temporary .mdpreset file and verify load_key == nullptr
        MegaDelayProcessor p;
        const auto tmpPreset = juce::File::getSpecialLocation (juce::File::tempDirectory)
                                   .getChildFile ("megadelay_v111_clap_test.mdpreset");
        tmpPreset.deleteFile();
        setFloatParam (p, "timeMs", 512.0f);
        EXPECT_TRUE (p.saveUserPresetToFile (tmpPreset));

        rxCtx = MockReceiverCtx {};
        const auto tmpPathUtf8 = tmpPreset.getFullPathName().toStdString();
        EXPECT_TRUE (provider->get_metadata (provider, CLAP_PRESET_DISCOVERY_LOCATION_FILE, tmpPathUtf8.c_str(), &rx));
        EXPECT_TRUE (rxCtx.count == 1);
        EXPECT_TRUE (rxCtx.sawNullKey);
        EXPECT_TRUE (rxCtx.matchingPluginIds == 1);

        provider->destroy (provider);

        // Verify presetLoadFromLocation for factory, rig, file, and invalid inputs
        EXPECT_TRUE (p.supportsPresetLoad());
        EXPECT_TRUE (p.presetLoadFromLocation (CLAP_PRESET_DISCOVERY_LOCATION_PLUGIN, nullptr, "factory:2"));
        EXPECT_TRUE (p.getCurrentProgram() == 2);

        EXPECT_TRUE (p.presetLoadFromLocation (CLAP_PRESET_DISCOVERY_LOCATION_PLUGIN, nullptr, "rig:48"));
        EXPECT_TRUE (p.getActiveRigIndex() == 48);

        EXPECT_TRUE (p.presetLoadFromLocation (CLAP_PRESET_DISCOVERY_LOCATION_PLUGIN, nullptr, "rig:63"));
        EXPECT_TRUE (p.getActiveRigIndex() == 63);

        EXPECT_TRUE (p.presetLoadFromLocation (CLAP_PRESET_DISCOVERY_LOCATION_FILE, tmpPathUtf8.c_str(), nullptr));
        EXPECT_NEAR (p.getAPVTS().getRawParameterValue ("timeMs")->load(), 512.0f, 1.0f);

        EXPECT_TRUE (! p.presetLoadFromLocation (CLAP_PRESET_DISCOVERY_LOCATION_PLUGIN, nullptr, "factory:999"));
        EXPECT_TRUE (! p.presetLoadFromLocation (CLAP_PRESET_DISCOVERY_LOCATION_PLUGIN, nullptr, "rig:999"));
        EXPECT_TRUE (! p.presetLoadFromLocation (CLAP_PRESET_DISCOVERY_LOCATION_PLUGIN, nullptr, "bogus:0"));
        EXPECT_TRUE (! p.presetLoadFromLocation (CLAP_PRESET_DISCOVERY_LOCATION_FILE, "/nonexistent/megadelay_missing.mdpreset", nullptr));

        tmpPreset.deleteFile();
    }

    // 3. Per-Tap CLAP Plugin Hosting Format + Synthetic 128-Sample-Latency CLAP Plugin
    {
        MegaDelayProcessor p;
        bool hasClapFormat = false;
        megadelay::ClapHostPluginFormat* clapFmt = nullptr;
        for (int i = 0; i < p.getFormatManager().getNumFormats(); ++i)
        {
            if (auto* f = p.getFormatManager().getFormat (i))
            {
                if (f->getName() == "CLAP")
                {
                    hasClapFormat = true;
                    clapFmt = dynamic_cast<megadelay::ClapHostPluginFormat*> (f);
                }
            }
        }
        EXPECT_TRUE (hasClapFormat && clapFmt != nullptr);
        EXPECT_TRUE (! clapFmt->fileMightContainThisPluginType ("/tmp/MegaDelay MD-1.clap"));

        // Minimal in-process CLAP effect: stereo in/out, 1 Gain param [0..2] default 0.5, 128-sample latency, state save/load
        static constexpr int kSynthLat = 128;
        struct SynthClapState
        {
            double gain = 0.5;
            std::array<std::array<float, kSynthLat>, 2> delayRing {};
            int writeIdx = 0;
            bool active = false;
            bool processing = false;
            clap_plugin_t plugin {};
        };

        static const char* const kSynthFeatures[] = { CLAP_PLUGIN_FEATURE_AUDIO_EFFECT, CLAP_PLUGIN_FEATURE_UTILITY, nullptr };
        static const clap_plugin_descriptor_t kSynthDesc = {
            CLAP_VERSION,
            "com.megadelay.test.gain128",
            "SynthGain128",
            "CWMFX",
            "https://megadelay.com",
            "",
            "",
            "1.0.0",
            "Synthetic 128-sample latency CLAP gain test effect",
            kSynthFeatures
        };

        static const clap_plugin_audio_ports_t kSynthPorts = {
            [] (const clap_plugin_t*, bool) -> uint32_t { return 1u; },
            [] (const clap_plugin_t*, uint32_t idx, bool isIn, clap_audio_port_info_t* info) -> bool
            {
                if (idx != 0u || info == nullptr) return false;
                std::memset (info, 0, sizeof (*info));
                info->id = isIn ? 1u : 2u;
                std::strncpy (info->name, isIn ? "Main In" : "Main Out", CLAP_NAME_SIZE - 1);
                info->flags = CLAP_AUDIO_PORT_IS_MAIN;
                info->channel_count = 2u;
                info->port_type = CLAP_PORT_STEREO;
                info->in_place_pair = isIn ? 2u : 1u;
                return true;
            }
        };

        static const clap_plugin_params_t kSynthParams = {
            [] (const clap_plugin_t*) -> uint32_t { return 1u; },
            [] (const clap_plugin_t*, uint32_t idx, clap_param_info_t* info) -> bool
            {
                if (idx != 0u || info == nullptr) return false;
                std::memset (info, 0, sizeof (*info));
                info->id = 1u;
                info->flags = CLAP_PARAM_IS_AUTOMATABLE;
                std::strncpy (info->name, "Gain", CLAP_NAME_SIZE - 1);
                info->min_value = 0.0;
                info->max_value = 2.0;
                info->default_value = 0.5;
                return true;
            },
            [] (const clap_plugin_t* plug, clap_id id, double* out) -> bool
            {
                if (id != 1u || out == nullptr) return false;
                *out = static_cast<SynthClapState*> (plug->plugin_data)->gain;
                return true;
            },
            [] (const clap_plugin_t*, clap_id, double value, char* buf, uint32_t cap) -> bool
            {
                if (buf == nullptr || cap == 0u) return false;
                std::snprintf (buf, cap, "%.2f", value);
                return true;
            },
            [] (const clap_plugin_t*, clap_id, const char* txt, double* out) -> bool
            {
                if (txt == nullptr || out == nullptr) return false;
                *out = std::atof (txt);
                return true;
            },
            [] (const clap_plugin_t* plug, const clap_input_events_t* in, const clap_output_events_t*)
            {
                auto* st = static_cast<SynthClapState*> (plug->plugin_data);
                if (in == nullptr) return;
                const uint32_t n = in->size (in);
                for (uint32_t i = 0; i < n; ++i)
                {
                    const auto* ev = in->get (in, i);
                    if (ev != nullptr && ev->type == CLAP_EVENT_PARAM_VALUE)
                    {
                        const auto* pv = reinterpret_cast<const clap_event_param_value_t*> (ev);
                        if (pv->param_id == 1u)
                            st->gain = pv->value;
                    }
                }
            }
        };

        static const clap_plugin_latency_t kSynthLatency = {
            [] (const clap_plugin_t*) -> uint32_t { return static_cast<uint32_t> (kSynthLat); }
        };

        static const clap_plugin_tail_t kSynthTail = {
            [] (const clap_plugin_t*) -> uint32_t { return 64u; }
        };

        static const clap_plugin_state_t kSynthState = {
            [] (const clap_plugin_t* plug, const clap_ostream_t* s) -> bool
            {
                auto* st = static_cast<SynthClapState*> (plug->plugin_data);
                return s->write (s, &st->gain, sizeof (st->gain)) == static_cast<int64_t> (sizeof (st->gain));
            },
            [] (const clap_plugin_t* plug, const clap_istream_t* s) -> bool
            {
                auto* st = static_cast<SynthClapState*> (plug->plugin_data);
                double g = 0.0;
                if (s->read (s, &g, sizeof (g)) != static_cast<int64_t> (sizeof (g)))
                    return false;
                st->gain = g;
                return true;
            }
        };

        static const clap_plugin_factory_t kSynthFactory = {
            [] (const clap_plugin_factory_t*) -> uint32_t { return 1u; },
            [] (const clap_plugin_factory_t*, uint32_t idx) -> const clap_plugin_descriptor_t*
            {
                return idx == 0u ? &kSynthDesc : nullptr;
            },
            [] (const clap_plugin_factory_t*, const clap_host_t*, const char* id) -> const clap_plugin_t*
            {
                if (id == nullptr || std::strcmp (id, kSynthDesc.id) != 0)
                    return nullptr;
                auto* st = new SynthClapState();
                st->plugin.desc = &kSynthDesc;
                st->plugin.plugin_data = st;
                st->plugin.init = [] (const clap_plugin_t*) -> bool { return true; };
                st->plugin.destroy = [] (const clap_plugin_t* plug) { delete static_cast<SynthClapState*> (plug->plugin_data); };
                st->plugin.activate = [] (const clap_plugin_t* plug, double, uint32_t, uint32_t) -> bool
                {
                    auto* s = static_cast<SynthClapState*> (plug->plugin_data);
                    s->active = true;
                    s->writeIdx = 0;
                    for (auto& ch : s->delayRing) ch.fill (0.0f);
                    return true;
                };
                st->plugin.deactivate = [] (const clap_plugin_t* plug)
                {
                    static_cast<SynthClapState*> (plug->plugin_data)->active = false;
                };
                st->plugin.start_processing = [] (const clap_plugin_t* plug) -> bool
                {
                    static_cast<SynthClapState*> (plug->plugin_data)->processing = true;
                    return true;
                };
                st->plugin.stop_processing = [] (const clap_plugin_t* plug)
                {
                    static_cast<SynthClapState*> (plug->plugin_data)->processing = false;
                };
                st->plugin.reset = [] (const clap_plugin_t* plug)
                {
                    auto* s = static_cast<SynthClapState*> (plug->plugin_data);
                    s->writeIdx = 0;
                    for (auto& ch : s->delayRing) ch.fill (0.0f);
                };
                st->plugin.process = [] (const clap_plugin_t* plug, const clap_process_t* pr) -> clap_process_status
                {
                    auto* s = static_cast<SynthClapState*> (plug->plugin_data);
                    if (pr->in_events != nullptr)
                    {
                        const uint32_t n = pr->in_events->size (pr->in_events);
                        for (uint32_t i = 0; i < n; ++i)
                        {
                            const auto* ev = pr->in_events->get (pr->in_events, i);
                            if (ev != nullptr && ev->type == CLAP_EVENT_PARAM_VALUE)
                            {
                                const auto* pv = reinterpret_cast<const clap_event_param_value_t*> (ev);
                                if (pv->param_id == 1u)
                                    s->gain = pv->value;
                            }
                        }
                    }
                    const float g = static_cast<float> (s->gain);
                    for (uint32_t f = 0; f < pr->frames_count; ++f)
                    {
                        for (uint32_t ch = 0; ch < 2u; ++ch)
                        {
                            const float inSample = (pr->audio_inputs_count > 0 && ch < pr->audio_inputs[0].channel_count)
                                                       ? pr->audio_inputs[0].data32[ch][f]
                                                       : 0.0f;
                            const float delayed = s->delayRing[ch][static_cast<size_t> (s->writeIdx)];
                            s->delayRing[ch][static_cast<size_t> (s->writeIdx)] = inSample;
                            if (pr->audio_outputs_count > 0 && ch < pr->audio_outputs[0].channel_count)
                                pr->audio_outputs[0].data32[ch][f] = delayed * g;
                        }
                        s->writeIdx = (s->writeIdx + 1) % kSynthLat;
                    }
                    return CLAP_PROCESS_CONTINUE;
                };
                st->plugin.get_extension = [] (const clap_plugin_t*, const char* extId) -> const void*
                {
                    if (std::strcmp (extId, CLAP_EXT_AUDIO_PORTS) == 0) return &kSynthPorts;
                    if (std::strcmp (extId, CLAP_EXT_PARAMS) == 0)      return &kSynthParams;
                    if (std::strcmp (extId, CLAP_EXT_LATENCY) == 0)     return &kSynthLatency;
                    if (std::strcmp (extId, CLAP_EXT_TAIL) == 0)        return &kSynthTail;
                    if (std::strcmp (extId, CLAP_EXT_STATE) == 0)       return &kSynthState;
                    return nullptr;
                };
                st->plugin.on_main_thread = [] (const clap_plugin_t*) {};
                return &st->plugin;
            }
        };

        static const clap_plugin_entry_t kSynthEntry = {
            CLAP_VERSION,
            [] (const char*) -> bool { return true; },
            [] () {},
            [] (const char* fid) -> const void*
            {
                return (fid != nullptr && std::strcmp (fid, CLAP_PLUGIN_FACTORY_ID) == 0) ? &kSynthFactory : nullptr;
            }
        };

        juce::String err;
        auto inst = megadelay::ClapHostPluginFormat::createInstanceFromEntry (
            &kSynthEntry, "com.megadelay.test.gain128", 48000.0, 128, err);
        EXPECT_TRUE (inst != nullptr);
        EXPECT_TRUE (inst->getParameters().size() == 1);
        EXPECT_NEAR (inst->getParameters()[0]->getValue(), 0.25f, 1.0e-4f); // 0.5 / 2.0

        // State save/restore round-trip
        inst->getParameters()[0]->setValue (0.75f); // plain gain = 1.5
        juce::MemoryBlock stateBlob;
        inst->getStateInformation (stateBlob);
        EXPECT_TRUE (stateBlob.getSize() == sizeof (double));
        inst->getParameters()[0]->setValue (0.10f);
        inst->setStateInformation (stateBlob.getData(), static_cast<int> (stateBlob.getSize()));
        EXPECT_NEAR (inst->getParameters()[0]->getValue(), 0.75f, 1.0e-4f);

        // Fallback GenericAudioProcessorEditor creation/destruction
        {
            std::unique_ptr<juce::AudioProcessorEditor> ed (inst->createEditorAndMakeActive());
            EXPECT_TRUE (ed != nullptr);
            inst->editorBeingDeleted (ed.get());
        }

        // Load onto Tap 0 of MegaDelayProcessor, verify PDC >= 128 and live audio + macro modulation
        p.prepareToPlay (48000.0, 128);
        p.setActiveTapCount (2);
        setBoolParam (p, "delayOff", true);
        setFloatParam (p, "feedback", 0.0f);
        setFloatParam (p, "mix", 1.0f);
        setBoolParam (p, "killDry", true);
        setFloatParam (p, "tap0gain", 1.0f);
        setFloatParam (p, "tap1gain", 0.0f);

        juce::PluginDescription pd;
        inst->fillInPluginDescription (pd);
        EXPECT_TRUE (pd.pluginFormatName == "CLAP");
        EXPECT_TRUE (pd.descriptiveName == "com.megadelay.test.gain128");
        EXPECT_TRUE (p.getSlot (0).loadPluginInstance (std::move (inst), pd, 48000.0, 128, &p.getDeletionPool()));
        p.syncReportedLatencyOnMessageThread();
        EXPECT_TRUE (p.getLatencySamples() >= 128);

        // Process impulse + 2 blocks and confirm non-zero delayed audio arrives with 0 RT allocs
        p.setTapMacroParamIndex (0, 0);
        setFloatParam (p, "vstMacro", 0.5f); // maps param 0 -> 0.5 norm (gain 1.0)
        juce::MidiBuffer midi;
        float maxOut = 0.0f;
        for (int b = 0; b < 6; ++b)
        {
            juce::AudioBuffer<float> buf (2, 128);
            buf.clear();
            if (b == 1)
            {
                buf.setSample (0, 0, 0.5f);
                buf.setSample (1, 0, 0.5f);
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
            for (int s = 0; s < 128; ++s)
                maxOut = juce::jmax (maxOut, std::abs (buf.getSample (0, s)));
        }
        EXPECT_TRUE (maxOut > 0.1f && maxOut < 1.0f);
    }
#endif
}

void testV112ScannerGlobalSlotsClapModAndWorkflow()
{
    // 1. Out-of-process crash-safe scanner (normal IPC, crash survival, hang timeout kill)
    {
        const auto helper = megadelay::oop::findScannerHelperExecutable();
        EXPECT_TRUE (helper.existsAsFile());

        // 1a. Normal IPC XML round-trip
        {
            const auto res = megadelay::oop::runHelperCommand ({ "--test-echo-dummy", "SandboxedVerb" }, 5000);
            EXPECT_TRUE (res.usedOutOfProcess);
            EXPECT_TRUE (res.status == megadelay::oop::ScanResult::Status::Success);
            EXPECT_TRUE (res.descriptions.size() == 1);
            if (! res.descriptions.isEmpty() && res.descriptions[0] != nullptr)
            {
                EXPECT_TRUE (res.descriptions[0]->name == "SandboxedVerb");
                EXPECT_TRUE (res.descriptions[0]->pluginFormatName == "CLAP");
            }
        }

        // 1b. Crash survival (child aborts with exit 139, parent survives cleanly)
        {
            const auto res = megadelay::oop::runHelperCommand ({ "--test-crash" }, 5000);
            EXPECT_TRUE (res.usedOutOfProcess);
            EXPECT_TRUE (res.status == megadelay::oop::ScanResult::Status::Crashed);
            EXPECT_TRUE (res.exitCode != 0);
        }

        // 1c. Hang timeout kill (child hangs 8s, parent kills it within ~300ms)
        {
            const double t0 = juce::Time::getMillisecondCounterHiRes();
            const auto res = megadelay::oop::runHelperCommand ({ "--test-hang", "8000" }, 300);
            const double elapsedMs = juce::Time::getMillisecondCounterHiRes() - t0;
            EXPECT_TRUE (res.usedOutOfProcess);
            EXPECT_TRUE (res.status == megadelay::oop::ScanResult::Status::TimedOut);
            EXPECT_TRUE (elapsedMs < 3000.0);
        }
    }

    // 2. Global Feedback-Loop & Master-Wet Hosted Plugin Slots (DSP, PDC, Auto-Sleep, XML, RT safety, UI)
   #if HAS_CLAP_JUCE_EXTENSIONS
    {
        static constexpr int kLat = 128;
        struct ModClapState
        {
            double baseGain = 0.5;
            double modGain = 0.0;
            std::array<std::array<float, kLat>, 2> ring {};
            int wp = 0;
            clap_plugin_t plugin {};
        };

        static const char* const kFeats[] = { CLAP_PLUGIN_FEATURE_AUDIO_EFFECT, nullptr };
        static const clap_plugin_descriptor_t kDesc = {
            CLAP_VERSION, "com.megadelay.test.v112mod", "ModGain128", "CWMFX",
            "https://megadelay.com", "", "", "1.0.0", "Modulatable 128-sample test CLAP", kFeats
        };
        static const clap_plugin_audio_ports_t kPorts = {
            [] (const clap_plugin_t*, bool) -> uint32_t { return 1u; },
            [] (const clap_plugin_t*, uint32_t idx, bool isIn, clap_audio_port_info_t* info) -> bool
            {
                if (idx != 0u || info == nullptr) return false;
                std::memset (info, 0, sizeof (*info));
                info->id = isIn ? 1u : 2u;
                std::strncpy (info->name, isIn ? "In" : "Out", CLAP_NAME_SIZE - 1);
                info->flags = CLAP_AUDIO_PORT_IS_MAIN;
                info->channel_count = 2u;
                info->port_type = CLAP_PORT_STEREO;
                info->in_place_pair = isIn ? 2u : 1u;
                return true;
            }
        };
        static const clap_plugin_params_t kParams = {
            [] (const clap_plugin_t*) -> uint32_t { return 1u; },
            [] (const clap_plugin_t*, uint32_t idx, clap_param_info_t* info) -> bool
            {
                if (idx != 0u || info == nullptr) return false;
                std::memset (info, 0, sizeof (*info));
                info->id = 1u;
                info->flags = CLAP_PARAM_IS_AUTOMATABLE | CLAP_PARAM_IS_MODULATABLE;
                std::strncpy (info->name, "Gain", CLAP_NAME_SIZE - 1);
                info->min_value = 0.0;
                info->max_value = 2.0;
                info->default_value = 0.5;
                return true;
            },
            [] (const clap_plugin_t* pl, clap_id id, double* out) -> bool
            {
                if (id != 1u || out == nullptr) return false;
                *out = static_cast<ModClapState*> (pl->plugin_data)->baseGain;
                return true;
            },
            [] (const clap_plugin_t*, clap_id, double val, char* disp, uint32_t sz) -> bool
            {
                std::snprintf (disp, sz, "%.2f", val);
                return true;
            },
            [] (const clap_plugin_t*, clap_id, const char* disp, double* out) -> bool
            {
                *out = std::strtod (disp, nullptr);
                return true;
            },
            [] (const clap_plugin_t* pl, const clap_input_events_t* in, const clap_output_events_t*)
            {
                auto* s = static_cast<ModClapState*> (pl->plugin_data);
                if (in == nullptr) return;
                const uint32_t n = in->size (in);
                for (uint32_t i = 0; i < n; ++i)
                {
                    const auto* ev = in->get (in, i);
                    if (ev == nullptr) continue;
                    if (ev->type == CLAP_EVENT_PARAM_VALUE)
                        s->baseGain = reinterpret_cast<const clap_event_param_value_t*> (ev)->value;
                    else if (ev->type == CLAP_EVENT_PARAM_MOD)
                        s->modGain = reinterpret_cast<const clap_event_param_mod_t*> (ev)->amount;
                }
            }
        };
        static const clap_plugin_latency_t kLatency = { [] (const clap_plugin_t*) -> uint32_t { return static_cast<uint32_t> (kLat); } };
        static const clap_plugin_tail_t kTail = { [] (const clap_plugin_t*) -> uint32_t { return 0u; } };
        static const clap_plugin_state_t kState = {
            [] (const clap_plugin_t* pl, const clap_ostream_t* os) -> bool
            {
                const double g = static_cast<ModClapState*> (pl->plugin_data)->baseGain;
                return os->write (os, &g, sizeof (g)) == static_cast<int64_t> (sizeof (g));
            },
            [] (const clap_plugin_t* pl, const clap_istream_t* is) -> bool
            {
                double g = 0.5;
                if (is->read (is, &g, sizeof (g)) != static_cast<int64_t> (sizeof (g))) return false;
                static_cast<ModClapState*> (pl->plugin_data)->baseGain = juce::jlimit (0.0, 2.0, g);
                return true;
            }
        };
        static const clap_plugin_factory_t kFactory = {
            [] (const clap_plugin_factory_t*) -> uint32_t { return 1u; },
            [] (const clap_plugin_factory_t*, uint32_t i) -> const clap_plugin_descriptor_t* { return i == 0u ? &kDesc : nullptr; },
            [] (const clap_plugin_factory_t*, const clap_host_t*, const char* id) -> const clap_plugin_t*
            {
                if (id == nullptr || std::strcmp (id, kDesc.id) != 0) return nullptr;
                auto* st = new ModClapState();
                st->plugin.desc = &kDesc;
                st->plugin.plugin_data = st;
                st->plugin.init = [] (const clap_plugin_t*) -> bool { return true; };
                st->plugin.destroy = [] (const clap_plugin_t* pl) { delete static_cast<ModClapState*> (pl->plugin_data); };
                st->plugin.activate = [] (const clap_plugin_t* pl, double, uint32_t, uint32_t) -> bool
                {
                    auto* s = static_cast<ModClapState*> (pl->plugin_data);
                    s->wp = 0;
                    for (auto& ch : s->ring) ch.fill (0.0f);
                    return true;
                };
                st->plugin.deactivate = [] (const clap_plugin_t*) {};
                st->plugin.start_processing = [] (const clap_plugin_t*) -> bool { return true; };
                st->plugin.stop_processing = [] (const clap_plugin_t*) {};
                st->plugin.reset = [] (const clap_plugin_t* pl)
                {
                    auto* s = static_cast<ModClapState*> (pl->plugin_data);
                    s->wp = 0;
                    for (auto& ch : s->ring) ch.fill (0.0f);
                };
                st->plugin.process = [] (const clap_plugin_t* pl, const clap_process_t* pr) -> clap_process_status
                {
                    auto* s = static_cast<ModClapState*> (pl->plugin_data);
                    if (pr->in_events != nullptr)
                    {
                        const uint32_t n = pr->in_events->size (pr->in_events);
                        for (uint32_t i = 0; i < n; ++i)
                        {
                            const auto* ev = pr->in_events->get (pr->in_events, i);
                            if (ev == nullptr) continue;
                            if (ev->type == CLAP_EVENT_PARAM_VALUE)
                                s->baseGain = reinterpret_cast<const clap_event_param_value_t*> (ev)->value;
                            else if (ev->type == CLAP_EVENT_PARAM_MOD)
                                s->modGain = reinterpret_cast<const clap_event_param_mod_t*> (ev)->amount;
                        }
                    }
                    const float effGain = static_cast<float> (juce::jlimit (0.0, 2.0, s->baseGain + s->modGain));
                    for (uint32_t f = 0; f < pr->frames_count; ++f)
                    {
                        for (uint32_t ch = 0; ch < 2u; ++ch)
                        {
                            const float inS = (pr->audio_inputs_count > 0 && ch < pr->audio_inputs[0].channel_count)
                                                  ? pr->audio_inputs[0].data32[ch][f] : 0.0f;
                            const float d = s->ring[ch][static_cast<size_t> (s->wp)];
                            s->ring[ch][static_cast<size_t> (s->wp)] = inS;
                            if (pr->audio_outputs_count > 0 && ch < pr->audio_outputs[0].channel_count)
                                pr->audio_outputs[0].data32[ch][f] = d * effGain;
                        }
                        s->wp = (s->wp + 1) % kLat;
                    }
                    return CLAP_PROCESS_CONTINUE;
                };
                st->plugin.get_extension = [] (const clap_plugin_t*, const char* extId) -> const void*
                {
                    if (std::strcmp (extId, CLAP_EXT_AUDIO_PORTS) == 0) return &kPorts;
                    if (std::strcmp (extId, CLAP_EXT_PARAMS) == 0)      return &kParams;
                    if (std::strcmp (extId, CLAP_EXT_LATENCY) == 0)     return &kLatency;
                    if (std::strcmp (extId, CLAP_EXT_TAIL) == 0)        return &kTail;
                    if (std::strcmp (extId, CLAP_EXT_STATE) == 0)       return &kState;
                    return nullptr;
                };
                st->plugin.on_main_thread = [] (const clap_plugin_t*) {};
                return &st->plugin;
            }
        };
        static const clap_plugin_entry_t kEntry = {
            CLAP_VERSION, [] (const char*) -> bool { return true; }, [] () {},
            [] (const char* fid) -> const void* { return (fid != nullptr && std::strcmp (fid, CLAP_PLUGIN_FACTORY_ID) == 0) ? &kFactory : nullptr; }
        };

        // 2a. Master Wet Insert PDC alignment, zero RT allocs, and hosted CLAP CLAP_EVENT_PARAM_MOD forwarding
        MegaDelayProcessor p;
        p.prepareToPlay (48000.0, 128);
        setBoolParam (p, "delayOff", true);
        p.setActiveTapCount (1);
        setFloatParam (p, "tap0gain", 1.0f);
        setFloatParam (p, "feedback", 0.0f);
        setFloatParam (p, "mix", 1.0f);
        setBoolParam (p, "killDry", true);
        setFloatParam (p, "masterWetMix", 1.0f);

        juce::String err;
        auto inst = megadelay::ClapHostPluginFormat::createInstanceFromEntry (&kEntry, kDesc.id, 48000.0, 128, err);
        EXPECT_TRUE (inst != nullptr);
        juce::PluginDescription pd;
        inst->fillInPluginDescription (pd);

        EXPECT_TRUE (p.getGlobalSlot (MegaDelayProcessor::kGlobalSlotMasterWet).loadPluginInstance (
            std::move (inst), pd, 48000.0, 128, &p.getDeletionPool()));
        p.syncReportedLatencyOnMessageThread();
        EXPECT_TRUE (p.hasActiveGlobalInserts());
        EXPECT_TRUE (p.getLatencySamples() == kLat);

        // Verify hosted CLAP non-destructive CLAP_EVENT_PARAM_MOD:
        // Base gain stays 0.5 (norm 0.25), modulate +0.5 normalized (+1.0 plain -> effective gain 1.5!)
        EXPECT_TRUE (p.getGlobalSlot (MegaDelayProcessor::kGlobalSlotMasterWet).applyModulationToParameter (0, 0.5f));
        float peakMod = 0.0f;
        juce::MidiBuffer midi;
        for (int b = 0; b < 6; ++b)
        {
            juce::AudioBuffer<float> buf (2, 128);
            buf.clear();
            if (b == 1)
            {
                buf.setSample (0, 0, 0.5f);
                buf.setSample (1, 0, 0.5f);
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
            for (int s = 0; s < 128; ++s)
                peakMod = juce::jmax (peakMod, std::abs (buf.getSample (0, s)));
        }
        // With base 0.5 * 0.5 input = 0.25; with +1.0 modulation -> effective gain 1.5 -> ~0.75 peak!
        EXPECT_TRUE (peakMod > 0.50f);

        // Verify bypass removes Master Wet PDC contribution
        setBoolParam (p, "masterWetBypass", true);
        p.syncReportedLatencyOnMessageThread();
        EXPECT_TRUE (p.getLatencySamples() == 0);
        setBoolParam (p, "masterWetBypass", false);
        p.syncReportedLatencyOnMessageThread();
        EXPECT_TRUE (p.getLatencySamples() == kLat);

        // 2b. Feedback Insert slot + auto-sleep + XML state persistence
        auto fbInst = megadelay::ClapHostPluginFormat::createInstanceFromEntry (&kEntry, kDesc.id, 48000.0, 128, err);
        EXPECT_TRUE (fbInst != nullptr);
        EXPECT_TRUE (p.getGlobalSlot (MegaDelayProcessor::kGlobalSlotFeedback).loadPluginInstance (
            std::move (fbInst), pd, 48000.0, 128, &p.getDeletionPool()));
        p.setGlobalSlotMacroParamIndex (MegaDelayProcessor::kGlobalSlotFeedback, 0);
        EXPECT_TRUE (p.getGlobalSlotMacroParamIndex (MegaDelayProcessor::kGlobalSlotFeedback) == 0);

        // Process > 2 seconds of silence with auto-sleep enabled -> feedback slot goes to sleep
        setBoolParam (p, "fbInsertSleep", true);
        for (int b = 0; b < 800; ++b)
        {
            juce::AudioBuffer<float> silent (2, 128);
            silent.clear();
            p.processBlock (silent, midi);
        }
        EXPECT_TRUE (p.isGlobalSlotSleeping (MegaDelayProcessor::kGlobalSlotFeedback));

        // Verify XML contains <GlobalSlot> entries for both slots & macro mapping
        juce::MemoryBlock stateBin;
        p.getStateInformation (stateBin);
        auto xml = juce::AudioProcessor::getXmlFromBinary (stateBin.getData(), static_cast<int> (stateBin.getSize()));
        EXPECT_TRUE (xml != nullptr);
        if (xml != nullptr)
        {
            auto* hp = xml->getChildByName ("HostedPlugins");
            EXPECT_TRUE (hp != nullptr);
            int globalCount = 0;
            if (hp != nullptr)
                for (auto* gElem : hp->getChildWithTagNameIterator ("GlobalSlot"))
                    if (gElem != nullptr) ++globalCount;
            EXPECT_TRUE (globalCount == 2);
        }

        // Verify GlobalInsertsCallout UI lifecycle (zero leaks)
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

        p.clearPluginOnGlobalSlot (MegaDelayProcessor::kGlobalSlotFeedback);
        p.clearPluginOnGlobalSlot (MegaDelayProcessor::kGlobalSlotMasterWet);
        EXPECT_TRUE (! p.hasActiveGlobalInserts());
    }

    // 3. CLAP Non-Destructive Modulation, Param Indication & Remote Controls
    {
        MegaDelayProcessor p;
        p.prepareToPlay (48000.0, 128);
        setBoolParam (p, "delayOff", true);
        p.setActiveTapCount (1);
        setFloatParam (p, "tap0gain", 1.0f);
        setFloatParam (p, "feedback", 0.0f);
        setBoolParam (p, "killDry", true);
        setFloatParam (p, "mix", 0.2f);

        auto* mixMod = dynamic_cast<ClapModAudioParameterFloat*> (p.getAPVTS().getParameter ("mix"));
        EXPECT_TRUE (mixMod != nullptr);
        if (mixMod != nullptr)
        {
            EXPECT_TRUE (mixMod->supportsMonophonicModulation());
            const float baseNormBefore = mixMod->convertTo0to1 (mixMod->get());

            // Measure base output peak at mix = 0.2
            juce::MidiBuffer midi;
            float basePeak = 0.0f;
            for (int b = 0; b < 4; ++b)
            {
                juce::AudioBuffer<float> buf (2, 128);
                for (int s = 0; s < 128; ++s)
                {
                    buf.setSample (0, s, 0.5f);
                    buf.setSample (1, s, 0.5f);
                }
                p.processBlock (buf, midi);
                if (b == 3)
                    basePeak = std::abs (buf.getSample (0, 64));
            }

            // Apply non-destructive +0.6 CLAP modulation -> effective mix = 0.8 while base stays 0.2!
            mixMod->applyMonophonicModulation (0.6);
            EXPECT_NEAR (mixMod->convertTo0to1 (mixMod->get()), baseNormBefore, 1.0e-5f);
            EXPECT_NEAR (p.getParamVisualIndication ("mix").modOffsetNorm, 0.6f, 1.0e-4f);
            EXPECT_TRUE (p.hasAnyActiveModulationOrIndication());

            float modPeak = 0.0f;
            for (int b = 0; b < 4; ++b)
            {
                juce::AudioBuffer<float> buf (2, 128);
                for (int s = 0; s < 128; ++s)
                {
                    buf.setSample (0, s, 0.5f);
                    buf.setSample (1, s, 0.5f);
                }
                p.processBlock (buf, midi);
                if (b == 3)
                    modPeak = std::abs (buf.getSample (0, 64));
            }
            EXPECT_TRUE (modPeak > basePeak * 2.2f);
            EXPECT_NEAR (mixMod->convertTo0to1 (mixMod->get()), baseNormBefore, 1.0e-5f);

            // Param indication mapping & automation state
            const juce::Colour mapCol (0xff33cc88);
            p.paramIndicationSetMapping (*mixMod, true, &mapCol, "Macro 1", "Test map");
            p.paramIndicationSetAutomation (*mixMod, CLAP_PARAM_INDICATION_AUTOMATION_PLAYING, &mapCol);
            const auto ind = p.getParamVisualIndication ("mix");
            EXPECT_TRUE (ind.hasMapping);
            EXPECT_TRUE (ind.mappingColourArgb == mapCol.getARGB());
            EXPECT_TRUE (ind.automationState == CLAP_PARAM_INDICATION_AUTOMATION_PLAYING);

            // Verify editor paints modulation rings & indicators cleanly
            {
                MegaDelayEditor ed (p);
                ed.refreshUiForTest();
                auto snap = ed.createComponentSnapshot (ed.getLocalBounds(), true, 1.0f);
                EXPECT_TRUE (snap.isValid());
            }

            mixMod->applyMonophonicModulation (0.0);
        }

        // Remote Controls: 4 pages, valid params, Page 0 updates dynamically with Pedal Rig name
        EXPECT_TRUE (p.supportsRemoteControls());
        EXPECT_TRUE (p.remoteControlsPageCount() == 4u);

        std::array<juce::AudioProcessorParameter*, CLAP_REMOTE_CONTROLS_COUNT> pageParams {};
        juce::String sec, name0Before, name0After;
        uint32_t pid = 999u;
        for (uint32_t pg = 0; pg < p.remoteControlsPageCount(); ++pg)
        {
            juce::String sName, pName;
            uint32_t pageId = 999u;
            EXPECT_TRUE (p.remoteControlsPageFill (pg, sName, pageId, pName, pageParams));
            EXPECT_TRUE (pageId == pg);
            EXPECT_TRUE (pName.isNotEmpty());
            for (auto* rp : pageParams)
                EXPECT_TRUE (rp != nullptr);
            if (pg == 0u)
                name0Before = pName;
        }
        p.loadPedalRig (0);
        EXPECT_TRUE (p.remoteControlsPageFill (0u, sec, pid, name0After, pageParams));
        EXPECT_TRUE (name0After.startsWith ("Rig: "));
        EXPECT_TRUE (name0After != name0Before);
    }
   #endif

    // 4. File Drag-and-Drop (.mdpreset + self-drop rejection) & Lock-Aware Mutate / Randomize
    {
        MegaDelayProcessor p;
        p.prepareToPlay (48000.0, 128);
        setFloatParam (p, "timeMs", 615.0f);
        setFloatParam (p, "mix", 0.37f);
        p.setActiveTapCount (5);

        const auto dropPreset = juce::File::getSpecialLocation (juce::File::tempDirectory)
                                    .getChildFile ("megadelay_v112_drop_test.mdpreset");
        dropPreset.deleteFile();
        EXPECT_TRUE (p.saveUserPresetToFile (dropPreset, "DropTestPreset"));

        // Change params, then drop the .mdpreset onto the editor
        setFloatParam (p, "timeMs", 180.0f);
        {
            MegaDelayEditor ed (p);
            EXPECT_TRUE (ed.isInterestedInFileDrag ({ dropPreset.getFullPathName() }));
            EXPECT_TRUE (! ed.isInterestedInFileDrag ({ "/tmp/MegaDelay MD-1.clap" }));
            EXPECT_TRUE (! ed.isInterestedInFileDrag ({ "/tmp/MegaDelay MD-1.vst3" }));
            EXPECT_TRUE (ed.handleDroppedFilesForTest ({ dropPreset.getFullPathName() }, { 240, 220 }));
            EXPECT_NEAR (p.getAPVTS().getRawParameterValue ("timeMs")->load(), 615.0f, 1.5f);
            EXPECT_TRUE (p.getActivePresetDisplayName() == "DropTestPreset");
        }
        dropPreset.deleteFile();

        // Lock-aware Mutate & Randomize + Undo restoration
        p.setPresetLockCore (true);
        const float lockedTime = p.getAPVTS().getRawParameterValue ("timeMs")->load();
        const float lockedMix  = p.getAPVTS().getRawParameterValue ("mix")->load();
        const int   lockedTaps = p.getActiveTapCount();
        const float fbBefore   = p.getAPVTS().getRawParameterValue ("feedback")->load();

        p.randomizeParameters (true, 42u); // Mutate
        EXPECT_NEAR (p.getAPVTS().getRawParameterValue ("timeMs")->load(), lockedTime, 0.5f);
        EXPECT_NEAR (p.getAPVTS().getRawParameterValue ("mix")->load(), lockedMix, 0.005f);
        EXPECT_TRUE (p.getActiveTapCount() == lockedTaps);

        p.randomizeParameters (false, 99u); // Full Randomize with Lock still enabled
        EXPECT_NEAR (p.getAPVTS().getRawParameterValue ("timeMs")->load(), lockedTime, 0.5f);
        EXPECT_NEAR (p.getAPVTS().getRawParameterValue ("mix")->load(), lockedMix, 0.005f);
        EXPECT_TRUE (p.getActiveTapCount() == lockedTaps);
        EXPECT_TRUE (std::abs (p.getAPVTS().getRawParameterValue ("feedback")->load() - fbBefore) > 1.0e-4f
                     || p.getAPVTS().getRawParameterValue ("dacModel")->load() != 0.0f);

        // Verify audio after randomize stays finite and clean
        juce::MidiBuffer midi;
        bool allFinite = true;
        for (int b = 0; b < 12; ++b)
        {
            juce::AudioBuffer<float> buf (2, 128);
            buf.clear();
            if (b == 0)
            {
                buf.setSample (0, 0, 0.8f);
                buf.setSample (1, 0, 0.8f);
            }
            p.processBlock (buf, midi);
            for (int ch = 0; ch < 2; ++ch)
                for (int s = 0; s < 128; ++s)
                    if (! std::isfinite (buf.getSample (ch, s)))
                        allFinite = false;
        }
        EXPECT_TRUE (allFinite);

        // Undo restores pre-randomize state
        EXPECT_TRUE (p.performUndo());
        EXPECT_TRUE (p.performUndo());
        EXPECT_NEAR (p.getAPVTS().getRawParameterValue ("feedback")->load(), fbBefore, 0.01f);
    }
}

void testV113SonicFidelityUpgrades()
{
    constexpr double kSr = 48000.0;
    constexpr int kBlock = 128;

    auto goertzelMag = [] (const std::vector<float>& samples, double freqHz, double sr) -> double
    {
        if (samples.empty())
            return 0.0;
        const double omega = juce::MathConstants<double>::twoPi * freqHz / sr;
        const double coeff = 2.0 * std::cos (omega);
        double s1 = 0.0, s2 = 0.0;
        for (float x : samples)
        {
            const double s0 = static_cast<double> (x) + coeff * s1 - s2;
            s2 = s1;
            s1 = s0;
        }
        const double power = s1 * s1 + s2 * s2 - coeff * s1 * s2;
        return std::sqrt (std::max (0.0, power)) * (2.0 / static_cast<double> (samples.size()));
    };

    // 1. ADAA1 vs naive clipping & HQ 2x oversampling alias suppression
    {
        constexpr int kN = 4096;
        constexpr double kTestHz = 5500.0; // 7th harmonic folds to 9500 Hz, 9th folds to 1500 Hz at 48 kHz
        std::vector<float> naiveOut (kN), adaaOut (kN);
        Adaa1Tanh adaa;
        for (int i = 0; i < kN; ++i)
        {
            const float x = 5.5f * std::sin (static_cast<float> (juce::MathConstants<double>::twoPi * kTestHz * i / kSr));
            naiveOut[static_cast<size_t> (i)] = std::tanh (x);
            adaaOut[static_cast<size_t> (i)]  = adaa.process (x);
        }
        // Skip first 64 samples so ADAA state settles
        std::vector<float> naiveSteady (naiveOut.begin() + 64, naiveOut.end());
        std::vector<float> adaaSteady  (adaaOut.begin() + 64, adaaOut.end());
        const double naiveAlias = goertzelMag (naiveSteady, 9500.0, kSr) + goertzelMag (naiveSteady, 1500.0, kSr);
        const double adaaAlias  = goertzelMag (adaaSteady,  9500.0, kSr) + goertzelMag (adaaSteady,  1500.0, kSr);
        EXPECT_TRUE (adaaAlias < naiveAlias * 0.45);

        // Full processor HQ 2x vs 1x ADAA with hot preamp + fuzz
        auto runDriveAlias = [&] (bool hqOn) -> double
        {
            MegaDelayProcessor p;
            p.prepareToPlay (kSr, kBlock);
            p.setActiveTapCount (1);
            setFloatParam (p, "mix", 1.0f);
            setBoolParam (p, "killDry", true);
            setBoolParam (p, "delayOff", true);
            setFloatParam (p, "feedback", 0.0f);
            setFloatParam (p, "tap0gain", 1.0f);
            setChoiceParam (p, "preampModel", 4); // Tape
            setFloatParam (p, "preampDrive", 1.0f);
            setFloatParam (p, "masterFuzz", 0.85f);
            setBoolParam (p, "hqMode", hqOn);

            juce::MidiBuffer midi;
            std::vector<float> captured;
            captured.reserve (kN);
            bool allFinite = true;
            for (int b = 0; b < 48; ++b)
            {
                juce::AudioBuffer<float> buf (2, kBlock);
                for (int s = 0; s < kBlock; ++s)
                {
                    const int idx = b * kBlock + s;
                    const float v = 0.85f * std::sin (static_cast<float> (juce::MathConstants<double>::twoPi * kTestHz * idx / kSr));
                    buf.setSample (0, s, v);
                    buf.setSample (1, s, v);
                }
                p.processBlock (buf, midi);
                for (int s = 0; s < kBlock; ++s)
                {
                    const float y = buf.getSample (0, s);
                    if (! std::isfinite (y)) allFinite = false;
                    if (b >= 16) captured.push_back (y);
                }
            }
            EXPECT_TRUE (allFinite);
            return goertzelMag (captured, 9500.0, kSr) + goertzelMag (captured, 1500.0, kSr);
        };
        const double alias1x = runDriveAlias (false);
        const double alias2x = runDriveAlias (true);
        EXPECT_TRUE (alias2x < alias1x * 0.75);
    }

    // 2. Bandlimited 4-grain Smooth (3) & PSOLA (4) per-tap pitch engines + global Shimmer +1/+2/-1
    {
        for (int pitchMode : { 3, 4 })
        {
            MegaDelayProcessor p;
            p.prepareToPlay (kSr, kBlock);
            p.setActiveTapCount (1);
            setFloatParam (p, "mix", 1.0f);
            setBoolParam (p, "killDry", true);
            setBoolParam (p, "delayOff", true);
            setFloatParam (p, "feedback", 0.0f);
            setFloatParam (p, "tap0gain", 1.0f);
            setBoolParam (p, "tap1mute", true);
            setChoiceParam (p, "tap0pitch", 6); // +12 st
            setChoiceParam (p, "playheadPitchMode", pitchMode);

            juce::MidiBuffer midi;
            std::vector<float> steady;
            bool allFinite = true;
            for (int b = 0; b < 160; ++b)
            {
                juce::AudioBuffer<float> buf (2, kBlock);
                for (int s = 0; s < kBlock; ++s)
                {
                    const int idx = b * kBlock + s;
                    const float v = 0.5f * std::sin (static_cast<float> (juce::MathConstants<double>::twoPi * 440.0 * idx / kSr));
                    buf.setSample (0, s, v);
                    buf.setSample (1, s, v);
                }
                p.processBlock (buf, midi);
                for (int s = 0; s < kBlock; ++s)
                {
                    const float y = buf.getSample (0, s);
                    if (! std::isfinite (y)) allFinite = false;
                    if (b >= 80) steady.push_back (y);
                }
            }
            EXPECT_TRUE (allFinite);
            const double mag880 = goertzelMag (steady, 880.0, kSr);
            const double mag440 = goertzelMag (steady, 440.0, kSr);
            EXPECT_TRUE (mag880 > 0.12);
            EXPECT_TRUE (mag880 > mag440 * 3.0);
        }

        // Global Shimmer (+1 oct and +2 oct)
        {
            MegaDelayProcessor p;
            p.prepareToPlay (kSr, kBlock);
            p.setActiveTapCount (1);
            setFloatParam (p, "mix", 1.0f);
            setBoolParam (p, "killDry", true);
            setBoolParam (p, "delayOff", true);
            setFloatParam (p, "feedback", 0.0f);
            setFloatParam (p, "tap0gain", 1.0f);
            setBoolParam (p, "tap1mute", true);
            setFloatParam (p, "octUp1Mix", 0.9f);
            setFloatParam (p, "octUp2Mix", 0.7f);
            setFloatParam (p, "octSubMix", 0.7f);

            juce::MidiBuffer midi;
            std::vector<float> steady;
            bool allFinite = true;
            for (int b = 0; b < 140; ++b)
            {
                juce::AudioBuffer<float> buf (2, kBlock);
                for (int s = 0; s < kBlock; ++s)
                {
                    const int idx = b * kBlock + s;
                    const float v = 0.45f * std::sin (static_cast<float> (juce::MathConstants<double>::twoPi * 440.0 * idx / kSr));
                    buf.setSample (0, s, v);
                    buf.setSample (1, s, v);
                }
                p.processBlock (buf, midi);
                for (int s = 0; s < kBlock; ++s)
                {
                    const float y = buf.getSample (0, s);
                    if (! std::isfinite (y)) allFinite = false;
                    if (b >= 70) steady.push_back (y);
                }
            }
            EXPECT_TRUE (allFinite);
            EXPECT_TRUE (goertzelMag (steady, 220.0, kSr) > 0.04);
            EXPECT_TRUE (goertzelMag (steady, 880.0, kSr) > 0.05);
            EXPECT_TRUE (goertzelMag (steady, 1760.0, kSr) > 0.025);
        }
    }

    // 3. 8-Line Modulated Hadamard FDN EchoVerb (stereo decorrelation + HF damping) & Dispersive Spring Chirp
    {
        MegaDelayProcessor p;
        p.prepareToPlay (kSr, kBlock);
        p.setActiveTapCount (1);
        setFloatParam (p, "mix", 1.0f);
        setBoolParam (p, "killDry", true);
        setBoolParam (p, "delayOff", true);
        setFloatParam (p, "feedback", 0.0f);
        setFloatParam (p, "tap0gain", 1.0f);
        setFloatParam (p, "echoDensity", 0.88f);

        juce::MidiBuffer midi;
        std::vector<float> earlyL, lateL;
        double tailMonoSq = 0.0, tailDiffSq = 0.0;
        bool allFinite = true;
        for (int b = 0; b < 240; ++b) // ~640 ms
        {
            juce::AudioBuffer<float> buf (2, kBlock);
            for (int s = 0; s < kBlock; ++s)
            {
                const int idx = b * kBlock + s;
                float v = 0.0f;
                if (idx < 480) // 10 ms dual-tone burst
                {
                    v = 0.35f * std::sin (static_cast<float> (juce::MathConstants<double>::twoPi * 600.0 * idx / kSr))
                      + 0.35f * std::sin (static_cast<float> (juce::MathConstants<double>::twoPi * 8000.0 * idx / kSr));
                }
                buf.setSample (0, s, v);
                buf.setSample (1, s, v);
            }
            p.processBlock (buf, midi);
            for (int s = 0; s < kBlock; ++s)
            {
                const float l = buf.getSample (0, s);
                const float r = buf.getSample (1, s);
                if (! std::isfinite (l) || ! std::isfinite (r)) allFinite = false;
                if (b >= 6 && b < 30) earlyL.push_back (l);
                if (b >= 90 && b < 170)
                {
                    lateL.push_back (l);
                    const float m = 0.5f * (l + r);
                    const float d = 0.5f * (l - r);
                    tailMonoSq += static_cast<double> (m * m);
                    tailDiffSq += static_cast<double> (d * d);
                }
            }
        }
        EXPECT_TRUE (allFinite);
        EXPECT_TRUE (std::sqrt (tailMonoSq / std::max<size_t> (1, lateL.size())) > 0.004);
        EXPECT_TRUE (std::sqrt (tailDiffSq / std::max<size_t> (1, lateL.size())) > 0.002); // genuine L/R FDN decorrelation
        const double earlyHfRatio = goertzelMag (earlyL, 8000.0, kSr) / std::max (1.0e-6, goertzelMag (earlyL, 600.0, kSr));
        const double lateHfRatio  = goertzelMag (lateL,  8000.0, kSr) / std::max (1.0e-6, goertzelMag (lateL,  600.0, kSr));
        EXPECT_TRUE (lateHfRatio < earlyHfRatio * 0.70); // in-loop HF damping

        // Dispersive Spring Tank chirp
        MegaDelayProcessor ps;
        ps.prepareToPlay (kSr, kBlock);
        ps.setActiveTapCount (1);
        setFloatParam (ps, "mix", 1.0f);
        setBoolParam (ps, "killDry", true);
        setBoolParam (ps, "delayOff", true);
        setFloatParam (ps, "feedback", 0.0f);
        setFloatParam (ps, "tap0gain", 1.0f);
        setChoiceParam (ps, "springMode", 2); // Post
        setFloatParam (ps, "springAmt", 0.90f);
        double springTailSq = 0.0;
        bool springFinite = true;
        for (int b = 0; b < 140; ++b)
        {
            juce::AudioBuffer<float> buf (2, kBlock);
            buf.clear();
            if (b == 0)
            {
                buf.setSample (0, 0, 0.95f);
                buf.setSample (1, 0, 0.95f);
            }
            ps.processBlock (buf, midi);
            for (int s = 0; s < kBlock; ++s)
            {
                const float l = buf.getSample (0, s);
                const float r = buf.getSample (1, s);
                if (! std::isfinite (l) || ! std::isfinite (r)) springFinite = false;
                if (b >= 40 && b < 100)
                    springTailSq += static_cast<double> (l * l + r * r);
            }
        }
        EXPECT_TRUE (springFinite);
        EXPECT_TRUE (std::sqrt (springTailSq / (60.0 * kBlock * 2.0)) > 0.002);
    }

    // 4. Time-Coupled 4-Pole BBD, Dynamic Tape Self-Erasure & Nonlinear 24 dB Tap Filter
    {
        auto measureBbd3500 = [&] (float timeMs) -> double
        {
            MegaDelayProcessor p;
            p.prepareToPlay (kSr, kBlock);
            p.setActiveTapCount (1);
            setFloatParam (p, "mix", 1.0f);
            setBoolParam (p, "killDry", true);
            setFloatParam (p, "timeMs", timeMs);
            setFloatParam (p, "feedback", 0.0f);
            setChoiceParam (p, "dacModel", 2); // BBD
            setChoiceParam (p, "tap0subdiv", 8); // 1/4 (1.0x)
            setFloatParam (p, "tap0gain", 1.0f);
            juce::MidiBuffer midi;
            const int totalBlocks = static_cast<int> (std::ceil ((timeMs * 0.001 + 0.30) * kSr / kBlock));
            double sq = 0.0;
            int cnt = 0;
            for (int b = 0; b < totalBlocks; ++b)
            {
                juce::AudioBuffer<float> buf (2, kBlock);
                for (int s = 0; s < kBlock; ++s)
                {
                    const int idx = b * kBlock + s;
                    const float v = 0.4f * std::sin (static_cast<float> (juce::MathConstants<double>::twoPi * 3500.0 * idx / kSr));
                    buf.setSample (0, s, v);
                    buf.setSample (1, s, v);
                }
                p.processBlock (buf, midi);
                if (b >= totalBlocks - 32)
                {
                    for (int s = 0; s < kBlock; ++s)
                    {
                        const float y = buf.getSample (0, s);
                        sq += static_cast<double> (y * y);
                        ++cnt;
                    }
                }
            }
            return std::sqrt (sq / std::max (1, cnt));
        };
        const double bbdShort = measureBbd3500 (60.0f);
        const double bbdLong  = measureBbd3500 (700.0f);
        EXPECT_TRUE (bbdShort > bbdLong * 2.0); // 4-pole Butterworth tracks clock rate

        // Dynamic Tape self-erasure: hot 6.5 kHz signal attenuates more than quiet 6.5 kHz signal
        auto measureTapeHfGain = [&] (float amp) -> double
        {
            MegaDelayProcessor p;
            p.prepareToPlay (kSr, kBlock);
            p.setActiveTapCount (1);
            setFloatParam (p, "mix", 1.0f);
            setBoolParam (p, "killDry", true);
            setBoolParam (p, "delayOff", true);
            setFloatParam (p, "feedback", 0.0f);
            setChoiceParam (p, "dacModel", 1); // Tape
            setFloatParam (p, "tap0gain", 1.0f);
            juce::MidiBuffer midi;
            double sq = 0.0;
            int cnt = 0;
            for (int b = 0; b < 80; ++b)
            {
                juce::AudioBuffer<float> buf (2, kBlock);
                for (int s = 0; s < kBlock; ++s)
                {
                    const int idx = b * kBlock + s;
                    const float v = amp * std::sin (static_cast<float> (juce::MathConstants<double>::twoPi * 6500.0 * idx / kSr));
                    buf.setSample (0, s, v);
                    buf.setSample (1, s, v);
                }
                p.processBlock (buf, midi);
                if (b >= 48)
                {
                    for (int s = 0; s < kBlock; ++s)
                    {
                        const float y = buf.getSample (0, s);
                        sq += static_cast<double> (y * y);
                        ++cnt;
                    }
                }
            }
            const double inRms = static_cast<double> (amp) * 0.70710678;
            return std::sqrt (sq / std::max (1, cnt)) / inRms;
        };
        const double tapeQuietRatio = measureTapeHfGain (0.06f);
        const double tapeHotRatio   = measureTapeHfGain (0.95f);
        EXPECT_TRUE (tapeHotRatio < tapeQuietRatio * 0.80);

        // Nonlinear 24 dB resonant tap filter stays bounded & finite at high resonance
        MegaDelayProcessor pf;
        pf.prepareToPlay (kSr, kBlock);
        pf.setActiveTapCount (1);
        setFloatParam (pf, "mix", 1.0f);
        setBoolParam (pf, "killDry", true);
        setBoolParam (pf, "delayOff", true);
        setFloatParam (pf, "feedback", 0.0f);
        setFloatParam (pf, "tap0gain", 1.0f);
        setChoiceParam (pf, "tap0fltMode", 1); // 24LP
        setFloatParam (pf, "tap0hiCut", 1200.0f);
        setFloatParam (pf, "tap0res", 0.90f);
        juce::MidiBuffer midi;
        float maxPeak = 0.0f;
        bool fin = true;
        for (int b = 0; b < 60; ++b)
        {
            juce::AudioBuffer<float> buf (2, kBlock);
            for (int s = 0; s < kBlock; ++s)
            {
                const int idx = b * kBlock + s;
                const float v = 0.8f * std::sin (static_cast<float> (juce::MathConstants<double>::twoPi * 1200.0 * idx / kSr));
                buf.setSample (0, s, v);
                buf.setSample (1, s, v);
            }
            pf.processBlock (buf, midi);
            for (int s = 0; s < kBlock; ++s)
            {
                const float y = buf.getSample (0, s);
                if (! std::isfinite (y)) fin = false;
                maxPeak = juce::jmax (maxPeak, std::abs (y));
            }
        }
        EXPECT_TRUE (fin);
        EXPECT_TRUE (maxPeak > 0.1f && maxPeak < 2.5f);
    }

    // 5. Mix-Ready Wet Dynamics: Bass Mono-Maker & Mid-Focused Dynamic Ducking
    {
        auto measureSideRms = [&] (double freqHz, float bassMonoHz) -> double
        {
            MegaDelayProcessor p;
            p.prepareToPlay (kSr, kBlock);
            p.setActiveTapCount (1);
            setFloatParam (p, "mix", 1.0f);
            setBoolParam (p, "killDry", true);
            setBoolParam (p, "delayOff", true);
            setFloatParam (p, "feedback", 0.0f);
            setFloatParam (p, "tap0gain", 1.0f);
            setBoolParam (p, "tap1mute", true);
            setFloatParam (p, "bassMonoHz", bassMonoHz);
            juce::MidiBuffer midi;
            double sideSq = 0.0;
            int cnt = 0;
            for (int b = 0; b < 80; ++b)
            {
                juce::AudioBuffer<float> buf (2, kBlock);
                for (int s = 0; s < kBlock; ++s)
                {
                    const int idx = b * kBlock + s;
                    const float v = 0.45f * std::sin (static_cast<float> (juce::MathConstants<double>::twoPi * freqHz * idx / kSr));
                    buf.setSample (0, s, v);
                    buf.setSample (1, s, -v); // pure Side signal
                }
                p.processBlock (buf, midi);
                if (b >= 40)
                {
                    for (int s = 0; s < kBlock; ++s)
                    {
                        const float side = 0.5f * (buf.getSample (0, s) - buf.getSample (1, s));
                        sideSq += static_cast<double> (side * side);
                        ++cnt;
                    }
                }
            }
            return std::sqrt (sideSq / std::max (1, cnt));
        };
        const double loOff = measureSideRms (75.0, 0.0f);
        const double loOn  = measureSideRms (75.0, 200.0f);
        const double hiOff = measureSideRms (2500.0, 0.0f);
        const double hiOn  = measureSideRms (2500.0, 200.0f);
        EXPECT_TRUE (loOn < loOff * 0.25);
        EXPECT_TRUE (hiOn > hiOff * 0.85);

        // Mid-focused dynamic ducking using external sidechain bus
        auto measureDuckedRatio = [&] (double wetFreqHz, bool midFocus, float duckAmt) -> double
        {
            MegaDelayProcessor p;
            auto layout = p.getBusesLayout();
            layout.inputBuses.getReference (1) = juce::AudioChannelSet::stereo();
            EXPECT_TRUE (p.setBusesLayout (layout));
            p.prepareToPlay (kSr, kBlock);
            p.setActiveTapCount (1);
            setFloatParam (p, "mix", 1.0f);
            setBoolParam (p, "killDry", true);
            setBoolParam (p, "delayOff", true);
            setFloatParam (p, "feedback", 0.0f);
            setFloatParam (p, "tap0gain", 1.0f);
            setBoolParam (p, "tap1mute", true);
            setBoolParam (p, "sidechainExt", true);
            setFloatParam (p, "duck", duckAmt);
            setBoolParam (p, "duckMidFocus", midFocus);
            juce::MidiBuffer midi;
            double sq = 0.0;
            int cnt = 0;
            for (int b = 0; b < 80; ++b)
            {
                juce::AudioBuffer<float> buf (4, kBlock);
                for (int s = 0; s < kBlock; ++s)
                {
                    const int idx = b * kBlock + s;
                    const float w = 0.45f * std::sin (static_cast<float> (juce::MathConstants<double>::twoPi * wetFreqHz * idx / kSr));
                    const float key = 0.85f * std::sin (static_cast<float> (juce::MathConstants<double>::twoPi * 300.0 * idx / kSr));
                    buf.setSample (0, s, w);
                    buf.setSample (1, s, w);
                    buf.setSample (2, s, key);
                    buf.setSample (3, s, key);
                }
                p.processBlock (buf, midi);
                if (b >= 45)
                {
                    for (int s = 0; s < kBlock; ++s)
                    {
                        const float y = buf.getSample (0, s);
                        sq += static_cast<double> (y * y);
                        ++cnt;
                    }
                }
            }
            return std::sqrt (sq / std::max (1, cnt));
        };
        const double midUnducked = measureDuckedRatio (1100.0, true, 0.0f);
        const double midDucked   = measureDuckedRatio (1100.0, true, 0.95f);
        const double hiUnducked  = measureDuckedRatio (8000.0, true, 0.0f);
        const double hiDucked    = measureDuckedRatio (8000.0, true, 0.95f);
        const double midSurvive = midDucked / std::max (1.0e-6, midUnducked);
        const double hiSurvive  = hiDucked  / std::max (1.0e-6, hiUnducked);
        EXPECT_TRUE (midSurvive < 0.45);
        EXPECT_TRUE (hiSurvive > midSurvive * 1.65);
    }

    // 6. Zero RT heap allocations + Tone LED indicator with all v1.13.0 engines active
    {
        MegaDelayProcessor p;
        p.prepareToPlay (kSr, kBlock);
        EXPECT_TRUE (! p.hasActiveToneSettings());
        setBoolParam (p, "hqMode", true);
        EXPECT_TRUE (p.hasActiveToneSettings());
        setBoolParam (p, "hqMode", false);
        setFloatParam (p, "bassMonoHz", 160.0f);
        EXPECT_TRUE (p.hasActiveToneSettings());
        setFloatParam (p, "bassMonoHz", 0.0f);
        setBoolParam (p, "duckMidFocus", true);
        EXPECT_TRUE (p.hasActiveToneSettings());

        p.setActiveTapCount (4);
        setBoolParam (p, "hqMode", true);
        setFloatParam (p, "bassMonoHz", 180.0f);
        setBoolParam (p, "duckMidFocus", true);
        setFloatParam (p, "duck", 0.65f);
        setChoiceParam (p, "preampModel", 3);
        setFloatParam (p, "preampDrive", 0.80f);
        setChoiceParam (p, "dacModel", 2); // BBD
        setChoiceParam (p, "playheadPitchMode", 4); // PSOLA
        setChoiceParam (p, "tap0pitch", 6);
        setChoiceParam (p, "tap0fltMode", 1);
        setFloatParam (p, "tap0res", 0.80f);
        setFloatParam (p, "octUp1Mix", 0.45f);
        setFloatParam (p, "octUp2Mix", 0.30f);
        setFloatParam (p, "echoDensity", 0.75f);
        setChoiceParam (p, "springMode", 2);
        setFloatParam (p, "springAmt", 0.55f);
        setFloatParam (p, "overdubWear", 0.45f);
        setFloatParam (p, "chromaAmt", 0.40f);
        setFloatParam (p, "masterFuzz", 0.55f);

        juce::MidiBuffer midi;
        juce::AudioBuffer<float> buf (2, kBlock);
        auto fill = [&] (int b)
        {
            for (int s = 0; s < kBlock; ++s)
            {
                const int idx = b * kBlock + s;
                const float v = 0.45f * std::sin (static_cast<float> (juce::MathConstants<double>::twoPi * 440.0 * idx / kSr));
                buf.setSample (0, s, v);
                buf.setSample (1, s, v * 0.8f);
            }
        };
        for (int b = 0; b < 4; ++b) { fill (b); p.processBlock (buf, midi); }

        gRtHeapAllocCount = 0;
        gTrackRtHeapAllocs = true;
        bool allFinite = true;
        for (int b = 4; b < 36; ++b)
        {
            fill (b);
            p.processBlock (buf, midi);
            for (int s = 0; s < kBlock; ++s)
                if (! std::isfinite (buf.getSample (0, s)) || ! std::isfinite (buf.getSample (1, s)))
                    allFinite = false;
        }
        gTrackRtHeapAllocs = false;
        EXPECT_TRUE (gRtHeapAllocCount == 0);
        EXPECT_TRUE (allFinite);

        // Verify bassMonoHz is CLAP-modulatable
        auto* bassParam = dynamic_cast<ClapModAudioParameterFloat*> (p.getAPVTS().getParameter ("bassMonoHz"));
        EXPECT_TRUE (bassParam != nullptr);
    }
}

void testV201AuditHardening()
{
    constexpr double kSr = 48000.0;
    constexpr int kBlock = 128;

    // 1. Bounded XML parser rejects DOCTYPE/ENTITY and oversized payloads, accepts normal XML
    {
        EXPECT_TRUE (parseXmlStringSafely ("<Root a=\"1\"/>") != nullptr);
        EXPECT_TRUE (parseXmlStringSafely ("<!DOCTYPE foo [<!ENTITY x \"boom\">]><Root>&x;</Root>") == nullptr);
        EXPECT_TRUE (parseXmlStringSafely ("<!doctype html><Root/>") == nullptr);
        EXPECT_TRUE (parseXmlStringSafely ("<Root>" + juce::String::repeatedString ("A", 256) + "</Root>", 64u) == nullptr);

        const auto tmpDir = juce::File::getSpecialLocation (juce::File::tempDirectory)
                                .getChildFile ("megadelay_xml_safety_test");
        tmpDir.createDirectory();
        const auto dtdFile = tmpDir.getChildFile ("dtd.xml");
        dtdFile.replaceWithText ("<!DOCTYPE plist><plist/>");
        EXPECT_TRUE (parseXmlFileSafely (dtdFile) == nullptr);

        const auto bigFile = tmpDir.getChildFile ("big.xml");
        bigFile.replaceWithText ("<Root>" + juce::String::repeatedString ("X", 200) + "</Root>");
        EXPECT_TRUE (parseXmlFileSafely (bigFile, 64u) == nullptr);
        EXPECT_TRUE (parseXmlFileSafely (bigFile, 4096u) != nullptr);
        tmpDir.deleteRecursively();
    }

    // 2. deleteUserPreset rejects non-.mdpreset files and files outside user presets directory
    {
        MegaDelayProcessor p;
        const auto baseDir = juce::File::getSpecialLocation (juce::File::tempDirectory)
                                 .getChildFile ("megadelay_preset_del_guard_test");
        const auto presetDir = baseDir.getChildFile ("presets");
        const auto outsideDir = baseDir.getChildFile ("outside");
        presetDir.createDirectory();
        outsideDir.createDirectory();
        p.setUserPresetsDirectoryForTest (presetDir);

        const auto outsidePreset = outsideDir.getChildFile ("escape.mdpreset");
        outsidePreset.replaceWithText ("<MegaDelayPreset/>");
        const auto insideWrongExt = presetDir.getChildFile ("notes.txt");
        insideWrongExt.replaceWithText ("keep me");
        juce::File validPreset;
        EXPECT_TRUE (p.saveUserPreset ("SafeDeleteTest", &validPreset));
        EXPECT_TRUE (validPreset.existsAsFile());

        EXPECT_TRUE (! p.deleteUserPreset (outsidePreset));
        EXPECT_TRUE (outsidePreset.existsAsFile());
        EXPECT_TRUE (! p.deleteUserPreset (insideWrongExt));
        EXPECT_TRUE (insideWrongExt.existsAsFile());
        EXPECT_TRUE (p.deleteUserPreset (validPreset));
        EXPECT_TRUE (! validPreset.existsAsFile());
        baseDir.deleteRecursively();
    }

    // 3. setStateInformation rejects untrusted plugin path and marks slot missing instead of loading
    {
        MegaDelayProcessor p;
        p.prepareToPlay (kSr, kBlock);
        juce::MemoryBlock state;
        p.getStateInformation (state);
        auto xml = parseBinaryXmlSafely (state.getData(), static_cast<int> (state.getSize()));
        EXPECT_TRUE (xml != nullptr);
        if (xml != nullptr)
        {
            auto* tapsElem = xml->getChildByName ("HostedPlugins");
            if (tapsElem == nullptr)
                tapsElem = xml->createNewChildElement ("HostedPlugins");
            auto* slotElem = tapsElem->createNewChildElement ("Tap");
            slotElem->setAttribute ("index", 0);
            juce::PluginDescription fakeDesc;
            fakeDesc.name = "UntrustedEvil";
            fakeDesc.pluginFormatName = "VST3";
            fakeDesc.fileOrIdentifier = "/tmp/untrusted_evil_plugin_test.vst3";
            if (auto descXml = fakeDesc.createXml())
                slotElem->addChildElement (descXml.release());

            // Also verify self-hosting attempt on tap 1 is dropped cleanly
            auto* selfElem = tapsElem->createNewChildElement ("Tap");
            selfElem->setAttribute ("index", 1);
            juce::PluginDescription selfDesc;
            selfDesc.name = "MegaDelay Self";
            selfDesc.pluginFormatName = "VST3";
            selfDesc.fileOrIdentifier = "/tmp/megadelay_self_test.vst3";
            if (auto descXml = selfDesc.createXml())
                selfElem->addChildElement (descXml.release());

            juce::MemoryBlock mutated;
            juce::AudioProcessor::copyXmlToBinary (*xml, mutated);
            p.setStateInformation (mutated.getData(), static_cast<int> (mutated.getSize()));
            EXPECT_TRUE (! p.getSlot (0).hasInstance());
            EXPECT_TRUE (p.getSlot (0).isMissing());
            EXPECT_TRUE (! p.getSlot (1).hasInstance());
            EXPECT_TRUE (! p.getSlot (1).isMissing());
        }
    }

#if HAS_CLAP_JUCE_EXTENSIONS
    // 4. CLAP presetLoadFromLocation rejects integer-overflow and malformed keys
    {
        MegaDelayProcessor p;
        p.prepareToPlay (kSr, kBlock);
        EXPECT_TRUE (! p.presetLoadFromLocation (CLAP_PRESET_DISCOVERY_LOCATION_PLUGIN, nullptr, "rig:99999999999999999999"));
        EXPECT_TRUE (! p.presetLoadFromLocation (CLAP_PRESET_DISCOVERY_LOCATION_PLUGIN, nullptr, "preset:1000000"));
        EXPECT_TRUE (! p.presetLoadFromLocation (CLAP_PRESET_DISCOVERY_LOCATION_PLUGIN, nullptr, "rig:0abc"));
        EXPECT_TRUE (! p.presetLoadFromLocation (CLAP_PRESET_DISCOVERY_LOCATION_PLUGIN, nullptr, "rig:-1"));
        EXPECT_TRUE (p.presetLoadFromLocation (CLAP_PRESET_DISCOVERY_LOCATION_PLUGIN, nullptr, "rig:0"));
    }
#endif

    // 5. Layer4Safety clean-master fast path sanitizes NaN and +1000.0 spikes without latching DC blocker
    {
        Layer4Safety safety;
        safety.prepare (kSr, kBlock);
        juce::AudioBuffer<float> dry (2, kBlock), wet (2, kBlock), out (2, kBlock);
        dry.clear();
        wet.clear();
        out.clear();
        dry.setSample (0, 0, std::numeric_limits<float>::quiet_NaN());
        dry.setSample (1, 0, 1000.0f);
        wet.setSample (0, 0, 1000.0f);
        wet.setSample (1, 0, std::numeric_limits<float>::infinity());
        safety.processMasterOutput (out, dry, wet, kBlock, 0.5f, false);
        for (int s = 0; s < kBlock; ++s)
        {
            EXPECT_TRUE (std::isfinite (out.getSample (0, s)) && std::abs (out.getSample (0, s)) <= 2.0f);
            EXPECT_TRUE (std::isfinite (out.getSample (1, s)) && std::abs (out.getSample (1, s)) <= 2.0f);
        }
        // Subsequent silent blocks must decay cleanly near zero (DC state never poisoned)
        dry.clear();
        wet.clear();
        for (int b = 0; b < 32; ++b)
        {
            out.clear();
            safety.processMasterOutput (out, dry, wet, kBlock, 0.5f, false);
        }
        float tailPeak = 0.0f;
        for (int s = 0; s < kBlock; ++s)
            tailPeak = juce::jmax (tailPeak, std::abs (out.getSample (0, s)), std::abs (out.getSample (1, s)));
        EXPECT_TRUE (std::isfinite (tailPeak) && tailPeak < 1.0e-4f);
    }

    // 6. Meta Scan auto-populates default snapshots and morphs without prior manual capture
    {
        MegaDelayProcessor p;
        p.prepareToPlay (kSr, kBlock);
        EXPECT_TRUE (! p.hasMetaSnapshot (0));
        const float initialFb = getRawParam (p, "feedback");
        setFloatParam (p, "metaScan", 0.5f);
        p.pollMetaScanAutomation();
        EXPECT_TRUE (p.hasMetaSnapshot (0));
        EXPECT_TRUE (p.hasMetaSnapshot (3));
        const float morphedFb = getRawParam (p, "feedback");
        EXPECT_TRUE (std::abs (morphedFb - initialFb) > 0.01f || std::abs (getRawParam (p, "timeMs") - 375.0f) > 5.0f);
    }

    // 7. setRigQuickRoutingMode(1) selects CrissX (stereoMode == 2) on Cross-BBD Chaos
    {
        MegaDelayProcessor p;
        p.prepareToPlay (kSr, kBlock);
        const int idx = findRigIndexByName (p, "Cross-BBD Chaos");
        EXPECT_TRUE (idx >= 0);
        if (idx >= 0)
        {
            p.loadPedalRig (idx);
            p.setRigQuickRoutingMode (1);
            EXPECT_TRUE (juce::roundToInt (getRawParam (p, "stereoMode")) == 2);
            EXPECT_TRUE (p.getRigQuickRoutingMode() == 1);
        }
    }

    // 8. Undo after switchCompareSlot(1) restores activeCompareSlot == 0
    {
        MegaDelayProcessor p;
        p.prepareToPlay (kSr, kBlock);
        p.recordUndoCheckpointNow();
        EXPECT_TRUE (p.getActiveCompareSlot() == 0);
        p.switchCompareSlot (1);
        EXPECT_TRUE (p.getActiveCompareSlot() == 1);
        EXPECT_TRUE (p.canUndo());
        EXPECT_TRUE (p.performUndo());
        EXPECT_TRUE (p.getActiveCompareSlot() == 0);
    }

    // 9. Pre-FX S&H freeze capture writes into sumRing so taps output captured audio
    {
        MegaDelayProcessor p;
        p.prepareToPlay (kSr, kBlock);
        p.setActiveTapCount (1);
        setFloatParam (p, "timeMs", 20.0f);
        setFloatParam (p, "mix", 1.0f);
        setBoolParam (p, "killDry", true);
        setFloatParam (p, "feedback", 0.0f);
        setBoolParam (p, "looperPostFx", false);
        setChoiceParam (p, "freezeMode", 3); // S&H Freeze
        setFloatParam (p, "shThreshold", 0.05f);
        setBoolParam (p, "freeze", true);
        p.ensureActiveLazyBuffersOffThread();

        juce::AudioBuffer<float> buf (2, kBlock);
        juce::MidiBuffer midi;
        // Feed a loud burst to trigger S&H capture, then silence to verify frozen playback
        for (int b = 0; b < 8; ++b)
        {
            for (int s = 0; s < kBlock; ++s)
            {
                const float v = 0.7f * std::sin (static_cast<float> (juce::MathConstants<double>::twoPi * 440.0 * (b * kBlock + s) / kSr));
                buf.setSample (0, s, v);
                buf.setSample (1, s, v);
            }
            p.processBlock (buf, midi);
        }
        EXPECT_TRUE (p.getShCaptureCount() >= 1);

        float silentOutPeak = 0.0f;
        for (int b = 0; b < 24; ++b)
        {
            buf.clear();
            p.processBlock (buf, midi);
            if (b >= 10)
            {
                for (int s = 0; s < kBlock; ++s)
                    silentOutPeak = juce::jmax (silentOutPeak, std::abs (buf.getSample (0, s)), std::abs (buf.getSample (1, s)));
            }
        }
        EXPECT_TRUE (silentOutPeak > 0.02f);
    }

    // 10. AbbeyRoadAdtSteed clears adtOutBuf when lazy ring is unallocated (zero stale scratch buzz)
    {
        AbbeyRoadAdtSteed adt;
        adt.prepare (kSr);
        juce::AudioBuffer<float> dry (2, kBlock), adtOut (2, kBlock);
        dry.clear();
        for (int s = 0; s < kBlock; ++s)
        {
            adtOut.setSample (0, s, 0.75f);
            adtOut.setSample (1, s, -0.75f);
        }
        adt.processDryAndAdt (dry, adtOut, kBlock, 8.0f, 0.5f, 0.5f, 0.2f);
        float maxResidual = 0.0f;
        for (int s = 0; s < kBlock; ++s)
            maxResidual = juce::jmax (maxResidual, std::abs (adtOut.getSample (0, s)), std::abs (adtOut.getSample (1, s)));
        EXPECT_TRUE (maxResidual < 1.0e-6f);
    }

    // 11. Env Follow Target == 4 (Macro) updates liveInputEnvPeak even when no Robot uses Env
    {
        MegaDelayProcessor p;
        p.prepareToPlay (kSr, kBlock);
        auto plug = std::make_unique<DummyMacroTestPlugin>();
        auto* rawParam = plug->driveParam;
        juce::PluginDescription pd;
        plug->fillInPluginDescription (pd);
        EXPECT_TRUE (p.getGlobalSlot (MegaDelayProcessor::kGlobalSlotFeedback).loadPluginInstance (
            std::move (plug), pd, kSr, kBlock, &p.getDeletionPool()));
        p.setGlobalSlotMacroParamIndex (MegaDelayProcessor::kGlobalSlotFeedback, 0);

        setFloatParam (p, "vstMacro", 0.0f);
        setChoiceParam (p, "envFollowTarget", 4); // Macro
        setFloatParam (p, "envFollowDepth", 1.0f);
        // Robots explicitly off
        setChoiceParam (p, "robot0Target", 0);
        setChoiceParam (p, "robot1Target", 0);

        juce::AudioBuffer<float> buf (2, kBlock);
        juce::MidiBuffer midi;
        for (int b = 0; b < 4; ++b)
        {
            for (int s = 0; s < kBlock; ++s)
            {
                buf.setSample (0, s, 0.8f);
                buf.setSample (1, s, 0.8f);
            }
            p.processBlock (buf, midi);
        }
        p.pollVstMacroAutomation();
        EXPECT_TRUE (rawParam->get() > 0.35f);
    }

    // 12. ToneModView MidiNote text parsing, negative bipolar sliders, and detached-tab theme refresh
    {
        MegaDelayProcessor p;
        p.prepareToPlay (kSr, kBlock);
        MegaDelayEditor ed (p);
        ed.setMainView (MegaDelayEditor::MainView::ToneAndMod);
        ed.setToneModTab (3); // Memory Lab (contains midiPitchNote)

        juce::Slider* midiSlider = nullptr;
        std::function<void (juce::Component&)> findMidiSlider = [&] (juce::Component& c)
        {
            if (auto* s = dynamic_cast<juce::Slider*> (&c))
                if (s->getTextFromValue (60.0) == "C4")
                    midiSlider = s;
            for (int i = 0; i < c.getNumChildComponents(); ++i)
                findMidiSlider (*c.getChildComponent (i));
        };
        findMidiSlider (ed);
        EXPECT_TRUE (midiSlider != nullptr);
        if (midiSlider != nullptr)
        {
            EXPECT_NEAR (midiSlider->getValueFromText ("C4"), 60.0, 0.01);
            EXPECT_NEAR (midiSlider->getValueFromText ("F#3"), 54.0, 0.01);
            EXPECT_NEAR (midiSlider->getValueFromText ("Bb2"), 46.0, 0.01);
        }

        // Bipolar recPanAmt and spectralModFb preserve negative values via APVTS + UI
        setFloatParam (p, "recPanAmt", -0.6f);
        setFloatParam (p, "spectralModFb", -0.5f);
        EXPECT_NEAR (getRawParam (p, "recPanAmt"), -0.6f, 0.02);
        EXPECT_NEAR (getRawParam (p, "spectralModFb"), -0.5f, 0.02);

        // Toggle theme while on tab 3, then inspect tab 0 labels to verify detached page updated
        ed.applyUiTheme (true, false);
        ed.setToneModTab (0);
        juce::Label* tab0Label = nullptr;
        std::function<void (juce::Component&)> findLabel = [&] (juce::Component& c)
        {
            if (tab0Label != nullptr) return;
            if (auto* l = dynamic_cast<juce::Label*> (&c))
                if (l->getText() == "TONE" || l->getText() == "PREAMP" || l->getText() == "TILT")
                    tab0Label = l;
            for (int i = 0; i < c.getNumChildComponents(); ++i)
                findLabel (*c.getChildComponent (i));
        };
        findLabel (ed);
        EXPECT_TRUE (tab0Label != nullptr);
        if (tab0Label != nullptr)
        {
            const auto lightCol = tab0Label->findColour (juce::Label::textColourId);
            ed.setToneModTab (3);
            ed.applyUiTheme (false, false);
            ed.setToneModTab (0);
            const auto darkCol = tab0Label->findColour (juce::Label::textColourId);
            EXPECT_TRUE (lightCol != darkCol);
        }
    }
}

void testV202PerfAndParityFixes()
{
    constexpr double kSr = 48000.0;
    constexpr int kBlock = 128;
    juce::MidiBuffer midi;

    // 1. AudioProcessor::reset() flushes ringing delay & feedback tails immediately
    {
        MegaDelayProcessor p;
        p.prepareToPlay (kSr, kBlock);
        p.setActiveTapCount (1);
        setFloatParam (p, "timeMs", 25.0f);
        setFloatParam (p, "feedback", 0.85f);
        setFloatParam (p, "mix", 1.0f);
        setBoolParam (p, "tap0on", true);
        setFloatParam (p, "tap0gain", 1.0f);

        juce::AudioBuffer<float> buf (2, kBlock);
        float preResetTailPeak = 0.0f;
        for (int b = 0; b < 40; ++b)
        {
            buf.clear();
            if (b == 0)
            {
                for (int s = 0; s < 32; ++s)
                {
                    buf.setSample (0, s, 0.7f);
                    buf.setSample (1, s, 0.7f);
                }
            }
            p.processBlock (buf, midi);
            if (b >= 12)
                preResetTailPeak = juce::jmax (preResetTailPeak, buf.getMagnitude (0, kBlock));
        }
        EXPECT_TRUE (preResetTailPeak > 0.05f);

        // Calling standard DAW AudioProcessor::reset() must zero all ringing delay state immediately
        p.reset();
        float postResetPeak = 0.0f;
        for (int b = 0; b < 32; ++b)
        {
            buf.clear();
            p.processBlock (buf, midi);
            postResetPeak = juce::jmax (postResetPeak, buf.getMagnitude (0, kBlock));
        }
        EXPECT_TRUE (postResetPeak < 1.0e-5f);
    }

    // 2. Offline render (setNonRealtime(true)): lazy buffer allocation & BPM dropout hold
    {
        MegaDelayProcessor p;
        p.prepareToPlay (kSr, kBlock);
        p.setActiveTapCount (1);
        setFloatParam (p, "timeMs", 500.0f);
        setChoiceParam (p, "tap0subdiv", 8); // 1/4
        setBoolParam (p, "tempoSync", true);
        setFloatParam (p, "mix", 1.0f);
        setFloatParam (p, "feedback", 0.0f);

        // Spring reverb starts off (lazy buffer not allocated)
        setChoiceParam (p, "springMode", 0);
        setFloatParam (p, "springAmt", 0.0f);
        p.setNonRealtime (true);

        // Enable spring reverb right before offline render without calling ensureActiveLazyBuffersOffThread()
        setChoiceParam (p, "springMode", 2); // Post-Wet
        setFloatParam (p, "springAmt", 0.75f);
        setBoolParam (p, "tap0on", true);
        setFloatParam (p, "tap0gain", 1.0f);

        struct OfflinePlayHead final : juce::AudioPlayHead
        {
            double bpm = 150.0;
            bool reportBpm = true;
            juce::Optional<PositionInfo> getPosition() const override
            {
                PositionInfo info;
                info.setIsPlaying (true);
                if (reportBpm)
                    info.setBpm (bpm);
                return info;
            }
        } ph;

        p.setPlayHead (&ph);
        juce::AudioBuffer<float> buf (2, kBlock);
        buf.clear();
        for (int s = 0; s < 32; ++s)
        {
            buf.setSample (0, s, 0.5f);
            buf.setSample (1, s, 0.5f);
        }
        p.processBlock (buf, midi);
        EXPECT_TRUE (p.hasValidHostBpm());
        EXPECT_NEAR (p.getTapEffectiveDelayMs (0), 400.0f, 1.0);

        // Drop BPM during offline render -> must hold last known 150 BPM (400 ms)
        ph.reportBpm = false;
        buf.clear();
        p.processBlock (buf, midi);
        EXPECT_TRUE (p.hasValidHostBpm());
        EXPECT_NEAR (p.getTapEffectiveDelayMs (0), 400.0f, 1.0);

        // Verify spring reverb produced finite diffused output in offline mode (impulse arrives around 400 ms = 150 blocks)
        float wetPeak = 0.0f;
        bool allFinite = true;
        for (int b = 0; b < 190; ++b)
        {
            buf.clear();
            p.processBlock (buf, midi);
            for (int ch = 0; ch < 2; ++ch)
                for (int s = 0; s < kBlock; ++s)
                {
                    const float v = buf.getSample (ch, s);
                    if (! std::isfinite (v)) allFinite = false;
                    wetPeak = juce::jmax (wetPeak, std::abs (v));
                }
        }
        EXPECT_TRUE (allFinite);
        EXPECT_TRUE (wetPeak > 0.02f);

        // Switching back to realtime restores standard manual-timeMs fallback when BPM stops reporting
        p.setNonRealtime (false);
        buf.clear();
        p.processBlock (buf, midi);
        EXPECT_TRUE (! p.hasValidHostBpm());
        EXPECT_NEAR (p.getTapEffectiveDelayMs (0), 500.0f, 1.0);
        p.setPlayHead (nullptr);
    }

    // 3. Bypassed Trails=ON auto-sleeps after silent tail decay and wakes cleanly on un-bypass
    {
        MegaDelayProcessor p;
        p.prepareToPlay (kSr, kBlock);
        p.setActiveTapCount (1);
        setFloatParam (p, "timeMs", 15.0f);
        setChoiceParam (p, "tap0subdiv", 8); // 1/4 (1.0x -> 15 ms = 720 samples -> block 5)
        setFloatParam (p, "feedback", 0.0f);
        setFloatParam (p, "mix", 1.0f);
        setBoolParam (p, "trails", true);
        setBoolParam (p, "tap0on", true);
        setFloatParam (p, "tap0gain", 1.0f);

        juce::AudioBuffer<float> buf (2, kBlock);
        // Feed initial impulse
        buf.clear();
        for (int s = 0; s < 16; ++s)
        {
            buf.setSample (0, s, 0.6f);
            buf.setSample (1, s, 0.6f);
        }
        p.processBlock (buf, midi);

        // Bypass for > 1.2s of silence so trails ring out and auto-sleep engages
        float bypassTailPeak = 0.0f;
        float lateBypassPeak = 0.0f;
        for (int b = 0; b < 460; ++b)
        {
            buf.clear();
            p.processBlockBypassed (buf, midi);
            const float pk = buf.getMagnitude (0, kBlock);
            if (b < 20)
                bypassTailPeak = juce::jmax (bypassTailPeak, pk);
            else if (b > 420)
                lateBypassPeak = juce::jmax (lateBypassPeak, pk);
        }
        EXPECT_TRUE (bypassTailPeak > 0.05f);
        EXPECT_TRUE (lateBypassPeak < 1.0e-5f);

        // Un-bypass with a fresh impulse -> must wake immediately and produce clean delayed echo
        float wakePeak = 0.0f;
        for (int b = 0; b < 16; ++b)
        {
            buf.clear();
            if (b == 0)
            {
                for (int s = 0; s < 16; ++s)
                {
                    buf.setSample (0, s, 0.6f);
                    buf.setSample (1, s, 0.6f);
                }
            }
            p.processBlock (buf, midi);
            if (b >= 3)
                wakePeak = juce::jmax (wakePeak, buf.getMagnitude (0, kBlock));
        }
        EXPECT_TRUE (wakePeak > 0.10f);
    }

    // 4. MidiMapCallout destructor cancels active MIDI learn on dismiss
    {
        MegaDelayProcessor p;
        p.prepareToPlay (kSr, kBlock);
        MegaDelayEditor ed (p);
        p.startMidiLearn ("mix");
        EXPECT_TRUE (p.isMidiLearning());
        {
            auto callout = ed.createMidiMapCalloutForTest();
            EXPECT_TRUE (callout != nullptr);
        }
        EXPECT_TRUE (! p.isMidiLearning());
    }

    // 5. Portal 2 & 3 Src/Dst controls are exposed in ToneAndMod tab 3 (Memory & Lab)
    {
        MegaDelayProcessor p;
        p.prepareToPlay (kSr, kBlock);
        MegaDelayEditor ed (p);
        ed.setMainView (MegaDelayEditor::MainView::ToneAndMod);
        ed.setToneModTab (3);
        ed.resized();

        juce::StringArray foundIds;
        std::function<void (juce::Component&)> scanSliders = [&] (juce::Component& c)
        {
            if (auto* s = dynamic_cast<juce::Slider*> (&c))
                if (s->getProperties().contains ("clapParamId"))
                    foundIds.addIfNotAlreadyThere (s->getProperties()["clapParamId"].toString());
            for (int i = 0; i < c.getNumChildComponents(); ++i)
                scanSliders (*c.getChildComponent (i));
        };
        scanSliders (ed);
        EXPECT_TRUE (foundIds.contains ("portal1Src"));
        EXPECT_TRUE (foundIds.contains ("portal1Dst"));
        EXPECT_TRUE (foundIds.contains ("portal2Src"));
        EXPECT_TRUE (foundIds.contains ("portal2Dst"));
    }

    // 6. Constant L!=R stereo spread, Barberpole LUT mode 1, and Eltro mode 1 with zero RT heap allocs
    {
        MegaDelayProcessor p;
        p.prepareToPlay (kSr, kBlock);
        p.setActiveTapCount (2);
        setFloatParam (p, "timeMs", 30.0f);
        setFloatParam (p, "stereoSpreadMs", 12.0f);
        setFloatParam (p, "stereoRatio", 1.25f);
        setFloatParam (p, "mix", 1.0f);
        setFloatParam (p, "feedback", 0.2f);
        setChoiceParam (p, "spectralModMode", 1); // Barberpole Phaser LUT
        setFloatParam (p, "spectralModRate", 1.2f);
        setFloatParam (p, "spectralModDepth", 0.7f);
        setChoiceParam (p, "playheadPitchMode", 1); // Eltro Rotary
        setFloatParam (p, "tap0pitch", 12.0f);
        setBoolParam (p, "tap0on", true);
        setFloatParam (p, "tap0gain", 1.0f);
        setBoolParam (p, "tap1on", true);
        setFloatParam (p, "tap1gain", 0.7f);
        p.ensureActiveLazyBuffersOffThread();

        juce::AudioBuffer<float> buf (2, kBlock);
        // Warm up 2 blocks before arming RT alloc tracker
        for (int b = 0; b < 2; ++b)
        {
            buf.clear();
            p.processBlock (buf, midi);
        }

        gRtHeapAllocCount = 0;
        gTrackRtHeapAllocs = true;
        float diffLR = 0.0f;
        float maxOut = 0.0f;
        bool finite = true;
        for (int b = 0; b < 40; ++b)
        {
            for (int s = 0; s < kBlock; ++s)
            {
                const float x = (b < 8) ? (0.4f * std::sin (0.12f * static_cast<float> (b * kBlock + s))) : 0.0f;
                buf.setSample (0, s, x);
                buf.setSample (1, s, x);
            }
            p.processBlock (buf, midi);
            for (int s = 0; s < kBlock; ++s)
            {
                const float l = buf.getSample (0, s);
                const float r = buf.getSample (1, s);
                if (! std::isfinite (l) || ! std::isfinite (r)) finite = false;
                maxOut = juce::jmax (maxOut, juce::jmax (std::abs (l), std::abs (r)));
                diffLR = juce::jmax (diffLR, std::abs (l - r));
            }
        }
        gTrackRtHeapAllocs = false;

        EXPECT_TRUE (gRtHeapAllocCount == 0);
        EXPECT_TRUE (finite);
        EXPECT_TRUE (maxOut > 0.05f);
        EXPECT_TRUE (diffLR > 0.01f);
    }
}

void testProduction10kReadiness()
{
    juce::MidiBuffer midi;

    // 1. Multi-sample-rate (44.1..192 kHz) & odd block sizes (1, 7, 13, 37, 512, 2048) + delayOff zero-comb guarantee
    {
        for (double sr : { 44100.0, 48000.0, 96000.0, 192000.0 })
        {
            auto runDelayOff = [&] (float fb) -> std::vector<float>
            {
                MegaDelayProcessor p;
                p.prepareToPlay (sr, 2048);
                p.setActiveTapCount (2);
                setBoolParam (p, "delayOff", true);
                setFloatParam (p, "feedback", fb);
                setFloatParam (p, "mix", 1.0f);
                setBoolParam (p, "killDry", true);
                setBoolParam (p, "tap0on", true);
                setFloatParam (p, "tap0gain", 1.0f);

                std::vector<float> out;
                juce::AudioBuffer<float> imp (2, 128);
                imp.clear();
                imp.setSample (0, 0, 0.8f);
                imp.setSample (1, 0, 0.8f);
                p.processBlock (imp, midi);
                for (int s = 0; s < 128; ++s) out.push_back (imp.getSample (0, s));

                for (int bs : { 1, 7, 13, 37, 512, 2048 })
                {
                    juce::AudioBuffer<float> buf (2, bs);
                    buf.clear();
                    p.processBlock (buf, midi);
                    for (int s = 0; s < bs; ++s) out.push_back (buf.getSample (0, s));
                }
                return out;
            };

            const auto yFb0  = runDelayOff (0.0f);
            const auto yFb90 = runDelayOff (0.90f);
            EXPECT_TRUE (yFb0.size() == yFb90.size());
            float maxDiff = 0.0f;
            bool finite = true;
            for (size_t i = 0; i < yFb0.size(); ++i)
            {
                if (! std::isfinite (yFb0[i]) || ! std::isfinite (yFb90[i])) finite = false;
                maxDiff = juce::jmax (maxDiff, std::abs (yFb0[i] - yFb90[i]));
            }
            EXPECT_TRUE (finite);
            EXPECT_TRUE (maxDiff < 1.0e-6f);
        }
    }

    // 2. Mono 1->1 layout preserves wet signal in Dry+-Wet (wetPhaseMode == 2, Rigs 40 & 61)
    {
        MegaDelayProcessor p;
        juce::AudioProcessor::BusesLayout monoLayout;
        monoLayout.inputBuses.add (juce::AudioChannelSet::mono());
        monoLayout.inputBuses.add (juce::AudioChannelSet::disabled());
        monoLayout.outputBuses.add (juce::AudioChannelSet::mono());
        EXPECT_TRUE (p.setBusesLayout (monoLayout));
        p.prepareToPlay (48000.0, 128);
        p.setActiveTapCount (1);
        setFloatParam (p, "timeMs", 20.0f);
        setChoiceParam (p, "tap0subdiv", 8); // 1/4 = 20 ms = 960 samples
        setFloatParam (p, "mix", 1.0f);
        setBoolParam (p, "killDry", true);
        setChoiceParam (p, "wetPhaseMode", 2); // Dry+-Wet
        setBoolParam (p, "tap0on", true);
        setFloatParam (p, "tap0gain", 1.0f);

        float wetPeak = 0.0f;
        juce::AudioBuffer<float> monoBuf (1, 128);
        for (int b = 0; b < 14; ++b)
        {
            monoBuf.clear();
            if (b == 0)
                for (int s = 0; s < 16; ++s)
                    monoBuf.setSample (0, s, 0.7f);
            p.processBlock (monoBuf, midi);
            if (b >= 6)
                wetPeak = juce::jmax (wetPeak, monoBuf.getMagnitude (0, 128));
        }
        EXPECT_TRUE (wetPeak > 0.15f);
    }

    // 3. Offline bounce (isNonRealtime()) advances Rig Macros sample-clocked without wall-clock Timer
    {
        MegaDelayProcessor p;
        p.prepareToPlay (48000.0, 128);
        p.loadPedalRig (15); // Tube 24dB Ladder (macro 1 = Cutoff -> tap*hiCut)
        p.setNonRealtime (true);
        setFloatParam (p, "rigMacro1", 0.05f);
        juce::AudioBuffer<float> buf (2, 128);
        buf.clear();
        p.processBlock (buf, midi);
        const float loCut = getRawParam (p, "tap0hiCut");

        setFloatParam (p, "rigMacro1", 0.95f);
        buf.clear();
        p.processBlock (buf, midi);
        const float hiCut = getRawParam (p, "tap0hiCut");
        EXPECT_TRUE (hiCut > loCut + 4000.0f);
    }

    // 4. Click-free Half-Speed Blur across multiple 360 ms wrap boundaries
    {
        MegaDelayProcessor p;
        p.prepareToPlay (48000.0, 128);
        p.setActiveTapCount (1);
        setFloatParam (p, "timeMs", 20.0f);
        setChoiceParam (p, "tap0subdiv", 8);
        setFloatParam (p, "mix", 1.0f);
        setBoolParam (p, "killDry", true);
        setFloatParam (p, "halfSpeedBlur", 0.85f);
        p.ensureActiveLazyBuffersOffThread();

        juce::AudioBuffer<float> buf (2, 128);
        float maxStepDiff = 0.0f;
        float prevL = 0.0f;
        bool finite = true;
        for (int b = 0; b < 380; ++b) // ~1.01 seconds (> 2 wrap cycles)
        {
            for (int s = 0; s < 128; ++s)
            {
                const float x = 0.35f * std::sin (2.0f * juce::MathConstants<float>::pi * 220.0f * static_cast<float> (b * 128 + s) / 48000.0f);
                buf.setSample (0, s, x);
                buf.setSample (1, s, x);
            }
            p.processBlock (buf, midi);
            for (int s = 0; s < 128; ++s)
            {
                const float v = buf.getSample (0, s);
                if (! std::isfinite (v)) finite = false;
                if (b > 20)
                    maxStepDiff = juce::jmax (maxStepDiff, std::abs (v - prevL));
                prevL = v;
            }
        }
        EXPECT_TRUE (finite);
        EXPECT_TRUE (maxStepDiff < 0.35f);
    }

    // 5. Security & Host Resilience: XML depth cap, identifier path safety, OffsetPlayHead, exception safety, scanner health, post-release safety
    {
        // 5a. Deep XML nesting DoS rejected (> 64 levels)
        juce::String deepXml;
        for (int i = 0; i < 120; ++i) deepXml << "<a>";
        for (int i = 0; i < 120; ++i) deepXml << "</a>";
        EXPECT_TRUE (parseXmlStringSafely (deepXml) == nullptr);
        EXPECT_TRUE (parseXmlStringSafely ("<MegaDelayState><Params><PARAM id=\"mix\" value=\"0.5\"/></Params></MegaDelayState>") != nullptr);

        // 5b. Parent folder named "MegaDelay" must NOT block unrelated third-party plugins
        EXPECT_TRUE (! isMegaDelayPluginIdentifier ("/Users/MegaDelayFan/VST3/ValhallaDelay.vst3"));
        EXPECT_TRUE (isMegaDelayPluginIdentifier ("/Library/Audio/Plug-Ins/VST3/MegaDelay MD-1.vst3"));
        EXPECT_TRUE (isMegaDelayPluginIdentifier ("com.cwmoriarty.MegaDelay"));

        // 5c. OffsetPlayHead advances timeInSamples across 128-sample chunks + exception-throwing plugin never crashes DAW
        class OffsetAndThrowPlugin final : public juce::AudioPluginInstance
        {
        public:
            OffsetAndThrowPlugin()
                : AudioPluginInstance (BusesProperties()
                                           .withInput ("Input", juce::AudioChannelSet::stereo(), true)
                                           .withOutput ("Output", juce::AudioChannelSet::stereo(), true))
            {}
            const juce::String getName() const override { return "OffsetAndThrowPlugin"; }
            void fillInPluginDescription (juce::PluginDescription& d) const override
            {
                d.name = "OffsetAndThrowPlugin";
                d.pluginFormatName = "Internal";
                d.fileOrIdentifier = "OffsetAndThrowPlugin";
                d.numInputChannels = 2;
                d.numOutputChannels = 2;
            }
            void prepareToPlay (double, int) override {}
            void releaseResources() override {}
            void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override
            {
                if (throwOnProcess)
                    throw std::runtime_error ("Simulated buggy plugin process exception");
                if (auto* ph = getPlayHead())
                    if (auto pos = ph->getPosition())
                        if (auto s = pos->getTimeInSamples(); s.hasValue())
                            observedSamples.push_back (*s);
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
            void getStateInformation (juce::MemoryBlock&) override
            {
                if (throwOnState)
                    throw std::runtime_error ("Simulated buggy plugin state exception");
            }
            void setStateInformation (const void*, int) override {}

            std::vector<int64_t> observedSamples;
            bool throwOnProcess = false;
            bool throwOnState = false;
        };

        struct BasePlayHead final : juce::AudioPlayHead
        {
            juce::Optional<PositionInfo> getPosition() const override
            {
                PositionInfo info;
                info.setIsPlaying (true);
                info.setBpm (120.0);
                info.setTimeInSamples (1000);
                info.setTimeInSeconds (1000.0 / 48000.0);
                info.setPpqPosition (1.0);
                return info;
            }
        } basePh;

        MegaDelayProcessor p;
        p.prepareToPlay (48000.0, 512);
        p.setPlayHead (&basePh);
        p.setActiveTapCount (1);
        setFloatParam (p, "timeMs", 10.0f);
        setFloatParam (p, "mix", 1.0f);
        setBoolParam (p, "tap0on", true);
        setFloatParam (p, "tap0gain", 1.0f);

        auto plug = std::make_unique<OffsetAndThrowPlugin>();
        auto* rawPlug = plug.get();
        juce::PluginDescription pd;
        plug->fillInPluginDescription (pd);
        EXPECT_TRUE (p.getGlobalSlot (MegaDelayProcessor::kGlobalSlotMasterWet).loadPluginInstance (
            std::move (plug), pd, 48000.0, 128, &p.getDeletionPool()));

        juce::AudioBuffer<float> bigBuf (2, 512);
        bigBuf.clear();
        p.processBlock (bigBuf, midi);
        EXPECT_TRUE (rawPlug->observedSamples.size() == 4);
        if (rawPlug->observedSamples.size() == 4)
        {
            EXPECT_TRUE (rawPlug->observedSamples[0] == 1000);
            EXPECT_TRUE (rawPlug->observedSamples[1] == 1128);
            EXPECT_TRUE (rawPlug->observedSamples[2] == 1256);
            EXPECT_TRUE (rawPlug->observedSamples[3] == 1384);
        }

        // Buggy plugin throwing in processBlock & getStateInformation must be caught cleanly (no std::terminate!)
        rawPlug->throwOnProcess = true;
        rawPlug->throwOnState = true;
        p.processBlock (bigBuf, midi);
        juce::MemoryBlock state;
        p.getStateInformation (state);
        EXPECT_TRUE (state.getSize() > 0);
        rawPlug->throwOnProcess = false;

        // Post-releaseResources() processBlock must not crash or invoke released plugins
        p.releaseResources();
        const size_t beforeReleaseCalls = rawPlug->observedSamples.size();
        p.processBlock (bigBuf, midi);
        EXPECT_TRUE (rawPlug->observedSamples.size() == beforeReleaseCalls);
        p.setPlayHead (nullptr);

        // 5d. MegaDelayScanner --health-check probe passes
        juce::String healthErr;
        EXPECT_TRUE (megadelay::oop::checkScannerHelperHealth (&healthErr));
    }

    // 6. UX Guarantees: Faceplate TIME double-click default == 500.0 & "0.5 s" parsing, ToneModView scroll-wheel disabled, About diagnostics
    {
        MegaDelayProcessor p;
        p.prepareToPlay (48000.0, 128);
        p.loadPedalRig (0);
        MegaDelayEditor ed (p);
        ed.setMainView (MegaDelayEditor::MainView::Faceplate);

        juce::Slider* timeKnob = nullptr;
        std::function<void (juce::Component&)> findTimeKnob = [&] (juce::Component& c)
        {
            if (auto* s = dynamic_cast<juce::Slider*> (&c))
                if (s->getProperties()["clapParamId"].toString() == "timeMs"
                    && s->getSliderStyle() == juce::Slider::RotaryHorizontalVerticalDrag)
                    timeKnob = s;
            for (int i = 0; i < c.getNumChildComponents(); ++i)
                findTimeKnob (*c.getChildComponent (i));
        };
        findTimeKnob (ed);
        EXPECT_TRUE (timeKnob != nullptr);
        if (timeKnob != nullptr)
        {
            EXPECT_TRUE (timeKnob->isDoubleClickReturnEnabled());
            EXPECT_NEAR (timeKnob->getDoubleClickReturnValue(), 500.0, 0.1);
            EXPECT_NEAR (timeKnob->getValueFromText ("0.5 s"), 500.0, 0.1);
            EXPECT_TRUE (! timeKnob->isScrollWheelEnabled());
        }

        // All Tone & Mod sliders must disable scroll-wheel hijacking
        ed.setMainView (MegaDelayEditor::MainView::ToneAndMod);
        int checkedSliders = 0;
        bool allScrollWheelDisabled = true;
        std::function<void (juce::Component&)> checkScrollWheel = [&] (juce::Component& c)
        {
            if (auto* s = dynamic_cast<juce::Slider*> (&c))
            {
                ++checkedSliders;
                if (s->isScrollWheelEnabled())
                    allScrollWheelDisabled = false;
            }
            for (int i = 0; i < c.getNumChildComponents(); ++i)
                checkScrollWheel (*c.getChildComponent (i));
        };
        checkScrollWheel (ed);
        EXPECT_TRUE (checkedSliders > 20);
        EXPECT_TRUE (allScrollWheelDisabled);

        // AboutCallout includes Copy Diagnostics button
        auto about = ed.createAboutCalloutForTest();
        EXPECT_TRUE (about != nullptr);
        if (about != nullptr)
        {
            juce::StringArray lbls, btns;
            collectLabelsAndCheckControlsRecursive (*about, true, lbls, btns);
            EXPECT_TRUE (btns.contains ("Copy Diagnostics"));
        }
    }
}




