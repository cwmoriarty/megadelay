#include "PluginEditor.h"
#include "EditorUiHelpers.h"
#include <cmath>

//==============================================================================
// RigFaceplateView (Level 3 compact stompbox view for Pedal Rigs)
//==============================================================================
MegaDelayEditor::RigFaceplateView::RigFaceplateView (MegaDelayEditor& ownerEditor, MegaDelayProcessor& processor)
    : editor (ownerEditor), proc (processor)
{
    setOpaque (true);
    auto& apvts = proc.getAPVTS();
    rawPreampModel         = apvts.getRawParameterValue ("preampModel");
    rawDacModel            = apvts.getRawParameterValue ("dacModel");
    rawClockModWave        = apvts.getRawParameterValue ("clockModWave");
    rawClockModStereoPhase = apvts.getRawParameterValue ("clockModStereoPhase");

    configureActionButton (prevRigBtn);
    prevRigBtn.setTooltip ("Previous pedal rig");
    prevRigBtn.onClick = [this]
    {
        const int cur = proc.getActiveRigIndex();
        const int n = proc.getNumPedalRigs();
        const int next = (cur < 0) ? (n - 1) : ((cur + n - 1) % n);
        proc.loadPedalRig (next);
        editor.refreshAfterPresetLoaded();
    };
    addAndMakeVisible (prevRigBtn);

    configureVfdComboBox (rigSelectorBox, {}, "Select pedal rig");
    {
        const auto cats = PedalRigs::getCategoryOrder();
        const int totalRigs = proc.getNumPedalRigs();
        for (const auto& cat : cats)
        {
            bool hasCat = false;
            for (int i = 0; i < totalRigs; ++i)
                if (proc.getPedalRigCategory (i) == cat)
                    hasCat = true;
            if (! hasCat)
                continue;
            rigSelectorBox.addSectionHeading (cat);
            for (int i = 0; i < totalRigs; ++i)
                if (proc.getPedalRigCategory (i) == cat)
                    rigSelectorBox.addItem (proc.getPedalRigName (i), i + 1);
        }
    }
    rigSelectorBox.onChange = [this]
    {
        if (suppressingCombo)
            return;
        const int sel = rigSelectorBox.getSelectedId() - 1;
        if (sel >= 0 && sel < proc.getNumPedalRigs())
        {
            proc.loadPedalRig (sel);
            editor.refreshAfterPresetLoaded();
        }
    };
    addAndMakeVisible (rigSelectorBox);

    configureActionButton (nextRigBtn);
    nextRigBtn.setTooltip ("Next pedal rig");
    nextRigBtn.onClick = [this]
    {
        const int cur = proc.getActiveRigIndex();
        const int n = proc.getNumPedalRigs();
        const int next = (cur < 0) ? 0 : ((cur + 1) % n);
        proc.loadPedalRig (next);
        editor.refreshAfterPresetLoaded();
    };
    addAndMakeVisible (nextRigBtn);

    configureActionButton (browseRigsBtn);
    browseRigsBtn.setTooltip ("Search presets and rigs");
    browseRigsBtn.onClick = [this] { editor.showPresetBrowserCallout(); };
    addAndMakeVisible (browseRigsBtn);

    configureActionButton (editRigBtn);
    editRigBtn.setTooltip ("Edit rig macros");
    editRigBtn.onClick = [this] { editor.showRigMacroEditorCallout(); };
    addAndMakeVisible (editRigBtn);

    configureActionButton (favStarBtn);
    favStarBtn.setTooltip ("Star active rig");
    favStarBtn.onClick = [this]
    {
        const int idx = proc.getActiveRigIndex();
        if (idx >= 0 && idx < proc.getNumPedalRigs())
        {
            const auto key = "rig:" + proc.getPedalRigName (idx);
            proc.togglePresetFavorite (key);
            favStarInitialized = false;
            syncFromProcessor();
            favStarBtn.repaint();
        }
    };
    addAndMakeVisible (favStarBtn);

    configureSmallLabel (subtitleLabel, juce::Justification::centredLeft, 10.5f, juce::Colour (kTextSecond));
    subtitleLabel.setMinimumHorizontalScale (1.0f);
    addAndMakeVisible (subtitleLabel);

    auto setupRouteBtn = [this] (juce::TextButton& b, const char* tip, int mode)
    {
        configureActionButton (b);
        b.getProperties().set ("chickletHasLed", true);
        b.getProperties().set ("chickletLedColour", static_cast<int> (kAccentGreen));
        b.getProperties().set ("chickletLedOn", false);
        b.setTooltip (tip);
        b.onClick = [this, mode]
        {
            proc.setRigQuickRoutingMode (mode);
            syncFromProcessor();
            editor.timeline.refresh();
            editor.routingDiagram.refresh();
            repaint();
        };
        addAndMakeVisible (b);
    };
    setupRouteBtn (routeParBtn,  "Parallel stereo routing", 0);
    setupRouteBtn (routePingBtn, "Ping-pong stereo routing", 1);
    setupRouteBtn (routeSerBtn,  "Series cascade routing", 2);

    configureActionButton (lockCoreBtn);
    lockCoreBtn.setClickingTogglesState (true);
    lockCoreBtn.getProperties().set ("chickletHasLed", true);
    lockCoreBtn.getProperties().set ("chickletLedColour", static_cast<int> (kSoloAmber));
    lockCoreBtn.setTooltip ("Lock time mix taps");
    addAndMakeVisible (lockCoreBtn);
    lockCoreAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (apvts, "presetLockCore", lockCoreBtn);

    configureActionButton (diveInBtn);
    diveInBtn.setColour (juce::TextButton::textColourOffId, juce::Colour (kAccentGreen));
    diveInBtn.setTooltip ("Open full rack editor");
    diveInBtn.onClick = [this] { editor.setRigViewVisible (false); };
    addAndMakeVisible (diveInBtn);

    auto setupKnobLabel = [this] (juce::Label& l, juce::Colour col)
    {
        configureSmallLabel (l, juce::Justification::centred, 10.0f, col);
        l.setFont (juce::FontOptions (juce::Font::getDefaultSansSerifFontName(), 10.0f, juce::Font::bold));
        l.setMinimumHorizontalScale (1.0f);
        addAndMakeVisible (l);
    };

    setupKnobLabel (timeNameLbl, juce::Colour (kTextSecond));
    setupKnobLabel (fbNameLbl,   juce::Colour (kTextSecond));
    setupKnobLabel (mixNameLbl,  juce::Colour (kTextSecond));

    configureRotaryKnob (timeKnob, "Base delay time");
    timeKnob.getProperties().set ("clapParamId", "timeMs");
    timeAtt = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (apvts, "timeMs", timeKnob);
    timeKnob.textFromValueFunction = [] (double v)
    {
        return (v >= 1000.0) ? (juce::String (v, 0) + " ms") : (juce::String (v, 1) + " ms");
    };
    timeKnob.valueFromTextFunction = [] (const juce::String& t)
    {
        auto s = t.trim().toLowerCase();
        const bool isSec = s.endsWith ("s") && ! s.endsWith ("ms");
        const double v = s.trimCharactersAtEnd ("ms ").getDoubleValue();
        return juce::jlimit (1.0, kMaxDelaySec * 1000.0, isSec ? (v * 1000.0) : v);
    };
    if (auto* p = apvts.getParameter ("timeMs"))
        timeKnob.setDoubleClickReturnValue (true, p->convertFrom0to1 (p->getDefaultValue()));
    timeKnob.updateText();

    configureRotaryKnob (fbKnob, "Delay feedback amount");
    fbKnob.getProperties().set ("clapParamId", "feedback");
    fbAtt = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (apvts, "feedback", fbKnob);
    configurePercentSliderFormatting (fbKnob);
    fbKnob.valueFromTextFunction = [] (const juce::String& text)
    {
        return juce::jlimit (0.0, 1.20, text.trim().trimCharactersAtEnd ("%").getDoubleValue() * 0.01);
    };
    if (auto* p = apvts.getParameter ("feedback"))
        fbKnob.setDoubleClickReturnValue (true, p->convertFrom0to1 (p->getDefaultValue()));
    fbKnob.updateText();

    configureRotaryKnob (mixKnob, "Dry wet balance");
    mixKnob.getProperties().set ("clapParamId", "mix");
    mixAtt = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (apvts, "mix", mixKnob);
    configurePercentSliderFormatting (mixKnob);
    if (auto* p = apvts.getParameter ("mix"))
        mixKnob.setDoubleClickReturnValue (true, p->convertFrom0to1 (p->getDefaultValue()));
    mixKnob.updateText();

    static constexpr std::array<const char*, 4> kMacroTips {
        "Rig macro one", "Rig macro two", "Rig macro three", "Rig macro four"
    };
    for (int m = 0; m < MegaDelayProcessor::kNumRigMacros; ++m)
    {
        const auto idx = static_cast<size_t> (m);
        setupKnobLabel (macroNameLbls[idx], juce::Colour (kAccentGreen));
        configureRotaryKnob (macroKnobs[idx], kMacroTips[idx]);
        macroKnobs[idx].getProperties().set ("clapParamId", "rigMacro" + juce::String (m));
        macroAtts[idx] = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (
            apvts, "rigMacro" + juce::String (m), macroKnobs[idx]);
        if (auto* mp = apvts.getParameter ("rigMacro" + juce::String (m)))
            macroKnobs[idx].setDoubleClickReturnValue (true, mp->convertFrom0to1 (mp->getDefaultValue()));
        macroKnobs[idx].onValueChange = [this]
        {
            proc.pollRigMacroAutomation();
            repaint();
        };
    }

    configureActionButton (tapTempoBtn);
    tapTempoBtn.setTooltip ("Tap delay tempo");
    tapTempoBtn.setColour (juce::TextButton::textColourOffId, juce::Colour (kTextPrimary));
    tapTempoBtn.onClick = [this]
    {
        proc.triggerTapTempo (0);
        tapFlashEnv = 1.0f;
        repaint();
    };
    addAndMakeVisible (tapTempoBtn);

    warpFootBtn.setTooltip ("Hold tape warp");
    warpFootBtn.onHoldChanged = [this] (bool held)
    {
        proc.setMomentaryWarp (held);
        repaint();
    };
    addAndMakeVisible (warpFootBtn);

    editor.registerMidiLearnTarget (timeKnob, "timeMs");
    editor.registerMidiLearnTarget (fbKnob, "feedback");
    editor.registerMidiLearnTarget (mixKnob, "mix");
    for (int m = 0; m < MegaDelayProcessor::kNumRigMacros; ++m)
        editor.registerMidiLearnTarget (macroKnobs[static_cast<size_t> (m)], "rigMacro" + juce::String (m));
    editor.registerMidiLearnTarget (tapTempoBtn, "__tapTempo");
    editor.registerMidiLearnTarget (warpFootBtn, "__warp");

    syncFromProcessor();
}

MegaDelayEditor::RigFaceplateView::~RigFaceplateView()
{
    releaseMomentarySwitches();
}

void MegaDelayEditor::RigFaceplateView::configureRotaryKnob (juce::Slider& s, const juce::String& tooltip)
{
    s.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    s.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 78, 19);
    s.setRotaryParameters (juce::MathConstants<float>::pi * 1.25f,
                           juce::MathConstants<float>::pi * 2.75f, true);
    s.setScrollWheelEnabled (false);
    s.setTooltip (tooltip);
    addAndMakeVisible (s);
}

void MegaDelayEditor::RigFaceplateView::enforceLabelMetrics()
{
    auto fixSlider = [] (juce::Slider& s)
    {
        for (int i = 0; i < s.getNumChildComponents(); ++i)
        {
            if (auto* lbl = dynamic_cast<juce::Label*> (s.getChildComponent (i)))
            {
                lbl->setMinimumHorizontalScale (1.0f);
                lbl->setJustificationType (juce::Justification::centred);
                lbl->setFont (juce::FontOptions (juce::Font::getDefaultSansSerifFontName(), 10.0f, juce::Font::bold));
            }
        }
    };
    fixSlider (timeKnob);
    fixSlider (fbKnob);
    fixSlider (mixKnob);
    for (auto& mk : macroKnobs)
        fixSlider (mk);
    subtitleLabel.setMinimumHorizontalScale (1.0f);
    timeNameLbl.setMinimumHorizontalScale (1.0f);
    fbNameLbl.setMinimumHorizontalScale (1.0f);
    mixNameLbl.setMinimumHorizontalScale (1.0f);
    for (auto& ml : macroNameLbls)
        ml.setMinimumHorizontalScale (1.0f);
}

void MegaDelayEditor::RigFaceplateView::releaseMomentarySwitches()
{
    if (warpFootBtn.isHeld())
        warpFootBtn.setHeld (false);
    proc.setMomentaryWarp (false);
}

void MegaDelayEditor::RigFaceplateView::syncFromProcessor()
{
    const uint64_t rigVer = proc.getRigVersion();
    const bool rigChanged = (rigVer != syncedRigVersion || syncedRigIndex == -99);
    if (rigChanged)
    {
        syncedRigVersion = rigVer;
        const bool isCustom = proc.isCustomRigProfileActive();
        const int rigIdx = isCustom ? -1 : proc.getActiveRigIndex();
        const auto def = proc.getActiveRigDefinition();

        juce::String sig = def.name + "|" + def.subtitle;
        for (int m = 0; m < MegaDelayProcessor::kNumRigMacros; ++m)
            sig += "|" + def.macros[static_cast<size_t> (m)].name + ":" + def.macros[static_cast<size_t> (m)].unit;

        if (rigIdx != syncedRigIndex || sig != syncedRigSignature)
        {
            syncedRigIndex = rigIdx;
            syncedRigSignature = sig;

            suppressingCombo = true;
            auto repopulateSelector = [this] (const juce::String& customName)
            {
                rigSelectorBox.clear (juce::dontSendNotification);
                const auto cats = PedalRigs::getCategoryOrder();
                const int totalRigs = proc.getNumPedalRigs();
                for (const auto& cat : cats)
                {
                    bool hasCat = false;
                    for (int i = 0; i < totalRigs; ++i)
                        if (proc.getPedalRigCategory (i) == cat)
                            hasCat = true;
                    if (! hasCat)
                        continue;
                    rigSelectorBox.addSectionHeading (cat);
                    for (int i = 0; i < totalRigs; ++i)
                        if (proc.getPedalRigCategory (i) == cat)
                            rigSelectorBox.addItem (proc.getPedalRigName (i), i + 1);
                }
                if (customName.isNotEmpty())
                {
                    rigSelectorBox.addSectionHeading ("Custom Rig");
                    rigSelectorBox.addItem (customName, totalRigs + 1);
                }
            };

            if (rigIdx >= 0 && rigIdx < proc.getNumPedalRigs())
            {
                if (rigSelectorBox.indexOfItemId (proc.getNumPedalRigs() + 1) >= 0)
                    repopulateSelector ({});
                rigSelectorBox.setSelectedId (rigIdx + 1, juce::dontSendNotification);
            }
            else
            {
                repopulateSelector (def.name);
                rigSelectorBox.setSelectedId (proc.getNumPedalRigs() + 1, juce::dontSendNotification);
            }
            suppressingCombo = false;

            subtitleLabel.setText (def.subtitle, juce::dontSendNotification);
            if (getWidth() > 0 && getHeight() > 0)
                resized();

            for (int m = 0; m < MegaDelayProcessor::kNumRigMacros; ++m)
            {
                const auto idx = static_cast<size_t> (m);
                const auto& mac = def.macros[idx];
                macroNameLbls[idx].setText (mac.name.toUpperCase(), juce::dontSendNotification);
                macroKnobs[idx].setDoubleClickReturnValue (true, static_cast<double> (mac.defaultNorm));

                const bool isDeg = (mac.unit == "deg");
                const bool isBipolar = (mac.unit == "bipolar") || mac.name.equalsIgnoreCase ("Decay");
                macroKnobs[idx].textFromValueFunction = [isDeg, isBipolar] (double v)
                {
                    if (isDeg)
                        return juce::String (juce::roundToInt (v * 180.0)) + " deg";
                    if (isBipolar)
                    {
                        const int pct = juce::roundToInt ((v * 2.0 - 1.0) * 100.0);
                        return (pct > 0 ? "+" : "") + juce::String (pct) + "%";
                    }
                    return juce::String (juce::roundToInt (v * 100.0)) + "%";
                };
                macroKnobs[idx].valueFromTextFunction = [isDeg, isBipolar] (const juce::String& t)
                {
                    const double raw = t.trimCharactersAtEnd ("degDEG°% ").getDoubleValue();
                    if (isDeg)
                        return juce::jlimit (0.0, 1.0, raw / 180.0);
                    if (isBipolar)
                        return juce::jlimit (0.0, 1.0, (raw / 100.0 + 1.0) * 0.5);
                    return juce::jlimit (0.0, 1.0, raw / 100.0);
                };
                macroKnobs[idx].updateText();
            }
        }
    }

    const uint64_t curStateRev = proc.getStateRevision();
    if (! favStarInitialized || curStateRev != lastSyncedStateRev || rigChanged)
    {
        lastSyncedStateRev = curStateRev;

        const int routeMode = proc.getRigQuickRoutingMode();
        auto setLed = [] (juce::TextButton& b, bool on)
        {
            if (static_cast<bool> (b.getProperties()["chickletLedOn"]) != on)
            {
                b.getProperties().set ("chickletLedOn", on);
                b.repaint();
            }
        };
        setLed (routeParBtn,  routeMode == 0);
        setLed (routePingBtn, routeMode == 1);
        setLed (routeSerBtn,  routeMode == 2);
        setLed (lockCoreBtn,  proc.isPresetLockCoreEnabled());

        const int curRig = proc.getActiveRigIndex();
        const bool isFav = (curRig >= 0 && curRig < proc.getNumPedalRigs())
                               && proc.isPresetFavorite ("rig:" + proc.getPedalRigName (curRig));
        if (! favStarInitialized || isFav != lastFavStarState)
        {
            favStarInitialized = true;
            lastFavStarState = isFav;
            favStarBtn.setButtonText (isFav ? juce::String::fromUTF8 ("\xe2\x98\x85") : juce::String::fromUTF8 ("\xe2\x98\x86"));
            favStarBtn.setColour (juce::TextButton::textColourOffId,
                                  juce::Colour (isFav ? kSoloAmber : kTextMuted));
        }
    }
}

void MegaDelayEditor::RigFaceplateView::tickAnimation()
{
    syncFromProcessor();

    bool ledChanged = false;
    bool vfdChanged = false;
    bool fullChanged = false;

    if (tapFlashEnv > 0.01f)
    {
        tapFlashEnv *= 0.80f;
        if (tapFlashEnv < 0.01f)
            tapFlashEnv = 0.0f;
        ledChanged = true;
    }

    // Gentle hardware tempo pulse on TAP LED (clamped to 140..2000 ms visual period, 30 Hz tick)
    const float beatPeriodSec = juce::jlimit (0.14f, 2.0f, proc.getEffectiveBaseTimeMs() * 0.001f);
    beatPulsePhase += (1.0f / 30.0f) / beatPeriodSec;
    if (beatPulsePhase >= 1.0f)
        beatPulsePhase -= std::floor (beatPulsePhase);
    const float nextBeat = (beatPulsePhase < 0.16f) ? 1.0f : 0.0f;
    if (std::abs (nextBeat - beatPulseLevel) > 0.01f)
    {
        beatPulseLevel = nextBeat;
        ledChanged = true;
    }

    // Keep live VFD tape-flux ribbon animating while signal is present
    {
        float probe[8] {};
        proc.copyTapeSignalHistory (probe, 8);
        for (float v : probe)
        {
            if (v > 0.01f)
            {
                vfdChanged = true;
                break;
            }
        }
    }

    const int taps = proc.getActiveTapCount();
    uint32_t hostedMask = 0;
    for (int t = 0; t < taps; ++t)
        if (proc.getSlot (t).hasInstance())
            hostedMask |= (1u << static_cast<uint32_t> (t));

    uint64_t fp = 14695981039346656037ull;
    auto mix = [&fp] (uint64_t v) noexcept { fp ^= v; fp *= 1099511628211ull; };
    mix (static_cast<uint64_t> (juce::roundToInt (proc.getEffectiveBaseTimeMs() * 10.0f)));
    mix (static_cast<uint64_t> (taps));
    mix (static_cast<uint64_t> (proc.getRigQuickRoutingMode()));
    mix (proc.isTempoSyncEnabled() ? 1u : 0u);
    mix (proc.isPresetLockCoreEnabled() ? 1u : 0u);
    mix (proc.isMomentaryWarp() ? 1u : 0u);
    mix (static_cast<uint64_t> (hostedMask));
    mix (proc.getStateRevision());
    mix (proc.getRigVersion());

    if (fp != lastStatusFingerprint)
    {
        lastStatusFingerprint = fp;
        fullChanged = true;
    }

    if (fullChanged)
    {
        repaint();
    }
    else
    {
        if (vfdChanged && ! vfdRect.isEmpty())
            repaint (vfdRect.expanded (2.0f).toNearestInt());
        if (ledChanged)
            repaint (tapTempoBtn.getBounds().getCentreX() - 12, tapTempoBtn.getY() - 22, 24, 24);
    }
}

juce::Rectangle<float> MegaDelayEditor::RigFaceplateView::getEnclosureBounds() const noexcept
{
    const auto b = getLocalBounds().toFloat().reduced (4.0f, 2.0f);
    const float encW = juce::jmin (b.getWidth(), 1120.0f);
    const float encH = juce::jmin (b.getHeight(), 390.0f);
    return b.withSizeKeepingCentre (encW, encH);
}

void MegaDelayEditor::RigFaceplateView::paint (juce::Graphics& g)
{
    const auto enc = getEnclosureBounds();
    if (enc.isEmpty())
        return;

    // Soft drop shadow + Dieter Rams anodized stompbox housing
    const bool lightTheme = isUiLightTheme();
    g.setColour (juce::Colour (lightTheme ? 0x2a000000 : 0x66000000));
    g.fillRoundedRectangle (enc.translated (0.0f, 3.0f), 8.0f);

    juce::ColourGradient bodyGrad (juce::Colour (lightTheme ? 0xfff3f4ef : 0xff202428), enc.getX(), enc.getY(),
                                   juce::Colour (lightTheme ? 0xffe2e5de : 0xff15181b), enc.getX(), enc.getBottom(), false);
    g.setGradientFill (bodyGrad);
    g.fillRoundedRectangle (enc, 8.0f);

    // Top specular highlight + precision outer bevel
    g.setColour (juce::Colour (lightTheme ? 0xb0ffffff : 0x24e6e8eb));
    g.drawLine (enc.getX() + 10.0f, enc.getY() + 1.0f, enc.getRight() - 10.0f, enc.getY() + 1.0f, 1.0f);
    g.setColour (juce::Colour (lightTheme ? 0xffadb2aa : 0xff32383e));
    g.drawRoundedRectangle (enc.reduced (0.5f), 8.0f, 1.2f);

    // Thin milkweed.app green hardware accent bar along upper faceplate margin
    g.setColour (juce::Colour (kAccentGreen).withAlpha (lightTheme ? 0.88f : 0.72f));
    g.fillRoundedRectangle (enc.getX() + 20.0f, enc.getY() + 7.0f, enc.getWidth() - 40.0f, 2.0f, 1.0f);

    // 4 slotted machined chassis corner screws
    for (float sx : { enc.getX() + 11.0f, enc.getRight() - 11.0f })
    {
        for (float sy : { enc.getY() + 14.0f, enc.getBottom() - 12.0f })
        {
            g.setColour (juce::Colour (lightTheme ? 0xffc8ccc4 : 0xff0c0e10));
            g.fillEllipse (sx - 3.2f, sy - 3.2f, 6.4f, 6.4f);
            g.setColour (juce::Colour (lightTheme ? 0xff7b837d : 0xff3c434a));
            g.drawEllipse (sx - 3.2f, sy - 3.2f, 6.4f, 6.4f, 0.9f);
            g.drawLine (sx - 1.9f, sy - 1.3f, sx + 1.9f, sy + 1.3f, 0.8f);
        }
    }

    // Fine silkscreen divider between core trio (TIME / FEEDBACK / MIX) and 4 rig voice macros
    if (coreDividerX > enc.getX() + 20.0f && ! vfdRect.isEmpty())
    {
        const float topY = vfdRect.getBottom() + 18.0f;
        const float botY = juce::jmin (enc.getBottom() - 82.0f, topY + 122.0f);
        g.setColour (juce::Colour (kSilkPinstripe).withAlpha (0.45f));
        g.drawVerticalLine (juce::roundToInt (coreDividerX), topY, botY);
    }

    // Recessed VFD circuit status strip (skip completely on clipped beat-LED repaints)
    if (! vfdRect.isEmpty() && g.getClipBounds().toFloat().intersects (vfdRect.expanded (2.0f)))
    {
        g.setColour (juce::Colour (kChassisSeam));
        g.fillRoundedRectangle (vfdRect.expanded (1.0f), 3.0f);
        juce::ColourGradient vfdGrad (juce::Colour (0xff070b09), vfdRect.getX(), vfdRect.getY(),
                                      juce::Colour (0xff0f1814), vfdRect.getX(), vfdRect.getBottom(), false);
        g.setGradientFill (vfdGrad);
        g.fillRoundedRectangle (vfdRect, 2.5f);
        g.setColour (juce::Colour (0x66000000));
        g.drawHorizontalLine (juce::roundToInt (vfdRect.getY() + 1.0f), vfdRect.getX() + 2.0f, vfdRect.getRight() - 2.0f);
        g.setColour (juce::Colour (kVfdBezel));
        g.drawRoundedRectangle (vfdRect.reduced (0.5f), 2.5f, 1.0f);

        // Live scrolling phosphor tape-flux waveform subtly behind VFD status telemetry
        {
            float vfdBins[MegaDelayProcessor::kTapeVisBins] {};
            proc.copyTapeSignalHistory (vfdBins, MegaDelayProcessor::kTapeVisBins);
            float maxV = 0.0f;
            for (float v : vfdBins)
                maxV = juce::jmax (maxV, v);
            if (maxV > 0.008f)
            {
                const auto scopeRect = vfdRect.reduced (4.0f, 3.0f);
                const float midY = scopeRect.getCentreY();
                const float halfH = scopeRect.getHeight() * 0.45f;
                juce::Path upper, lower;
                for (int b = 0; b < MegaDelayProcessor::kTapeVisBins; ++b)
                {
                    const float fx = scopeRect.getX() + (static_cast<float> (b) / static_cast<float> (MegaDelayProcessor::kTapeVisBins - 1)) * scopeRect.getWidth();
                    const float a = std::sqrt (juce::jlimit (0.0f, 1.0f, vfdBins[b])) * halfH;
                    if (b == 0) { upper.startNewSubPath (fx, midY - a); lower.startNewSubPath (fx, midY + a); }
                    else        { upper.lineTo (fx, midY - a);          lower.lineTo (fx, midY + a); }
                }
                g.setColour (juce::Colour (kVfdAccent).withAlpha (0.24f));
                g.strokePath (upper, juce::PathStrokeType (1.0f));
                g.strokePath (lower, juce::PathStrokeType (1.0f));
            }
        }

        const float baseMs = proc.getEffectiveBaseTimeMs();
        const float bpm = 60000.0f / juce::jmax (1.0f, baseMs);
        const int taps = proc.getActiveTapCount();
        static constexpr std::array<const char*, 5> kPreNames { "CLEAN", "FET", "ANALOG", "TUBE", "TAPE" };
        static constexpr std::array<const char*, 10> kDacNames { "CLEAN", "TAPE", "BBD", "12-BIT", "10-BIT", "ADM", "18-BIT", "8-BIT", "PT2399", "OIL CAN" };
        static constexpr std::array<const char*, 6> kWaveNames { "OFF", "MORPH", "WALK", "CHAOS", "X-LFO", "OIL CAN" };
        static constexpr std::array<const char*, 3> kRouteNames { "PARALLEL", "PING-PONG", "SERIES" };

        const int preIdx = rawPreampModel != nullptr
                               ? juce::jlimit (0, 4, juce::roundToInt (rawPreampModel->load (std::memory_order_relaxed))) : 0;
        const int dacIdx = rawDacModel != nullptr
                               ? juce::jlimit (0, 9, juce::roundToInt (rawDacModel->load (std::memory_order_relaxed))) : 0;
        const int wavIdx = rawClockModWave != nullptr
                               ? juce::jlimit (0, 5, juce::roundToInt (rawClockModWave->load (std::memory_order_relaxed))) : 0;
        const int phaseDeg = rawClockModStereoPhase != nullptr
                                 ? juce::roundToInt (rawClockModStereoPhase->load (std::memory_order_relaxed)) : 0;
        const int rMode = juce::jlimit (0, 2, proc.getRigQuickRoutingMode());

        const juce::String eraTag = proc.getActiveRigCategory().toUpperCase();
        const juce::String status = (eraTag.isNotEmpty() ? (eraTag + "   |   ") : juce::String{})
                                  + juce::String (baseMs, baseMs >= 1000.0f ? 0 : 1) + " MS   |   "
                                  + juce::String (bpm, 1) + " BPM   |   "
                                  + juce::String (taps) + " TAPS   |   "
                                  + "PRE " + kPreNames[static_cast<size_t> (preIdx)] + "   |   "
                                  + "DAC " + kDacNames[static_cast<size_t> (dacIdx)] + "   |   "
                                  + "MOD " + kWaveNames[static_cast<size_t> (wavIdx)] + " " + juce::String (phaseDeg) + " DEG   |   "
                                  + kRouteNames[static_cast<size_t> (rMode)];

        g.setFont (juce::FontOptions (juce::Font::getDefaultSansSerifFontName(), 9.8f, juce::Font::bold));
        g.setColour (juce::Colour (kVfdAccent));
        g.drawFittedText (status, vfdRect.reduced (10.0f, 0.0f).toNearestInt(), juce::Justification::centred, 1, 1.0f);
    }

    // Subtle horizontal seam above the lower footswitch bay
    const float footRuleY = static_cast<float> (tapTempoBtn.getY()) - 20.0f;
    if (footRuleY > enc.getY() + 120.0f)
    {
        g.setColour (juce::Colour (kBorderHair));
        g.drawHorizontalLine (juce::roundToInt (footRuleY), enc.getX() + 24.0f, enc.getRight() - 24.0f);

        // Hardware LED collars centered above TAP and WARP footswitches
        const juce::Point<float> tapLedPt (static_cast<float> (tapTempoBtn.getBounds().getCentreX()),
                                           static_cast<float> (tapTempoBtn.getY()) - 10.0f);
        drawHardwareLed (g, tapLedPt, 4.8f, (tapFlashEnv > 0.15f) || (beatPulseLevel > 0.5f),
                         juce::Colour (kAccentGreen), lightTheme ? juce::Colour (kLedUnlit) : juce::Colour (0xff19261f));

        const juce::Point<float> warpLedPt (static_cast<float> (warpFootBtn.getBounds().getCentreX()),
                                            static_cast<float> (warpFootBtn.getY()) - 10.0f);
        drawHardwareLed (g, warpLedPt, 4.8f, proc.isMomentaryWarp(),
                         juce::Colour (kSoloAmber), lightTheme ? juce::Colour (kLedUnlit) : juce::Colour (0xff2a2216));

        // Center faceplate emblem between footswitches + hosted plugin count indicator
        int hostedCount = 0;
        for (int t = 0; t < proc.getActiveTapCount(); ++t)
            if (proc.getSlot (t).hasInstance())
                ++hostedCount;
        for (int gIdx = 0; gIdx < MegaDelayProcessor::kNumGlobalSlots; ++gIdx)
            if (proc.getGlobalSlot (gIdx).hasInstance())
                ++hostedCount;

        const float midX = enc.getCentreX();
        const float midY = static_cast<float> (tapTempoBtn.getBounds().getCentreY());
        const juce::String subNote = (hostedCount > 0)
                                         ? (juce::String (hostedCount) + (hostedCount == 1 ? " hosted plugin" : " hosted plugins"))
                                         : (proc.isPresetLockCoreEnabled() ? "Core locked" : juce::String{});
        const float titleY = subNote.isNotEmpty() ? (midY - 12.0f) : (midY - 6.5f);
        g.setFont (juce::FontOptions (juce::Font::getDefaultSansSerifFontName(), 10.0f, juce::Font::bold));
        g.setColour (juce::Colour (kTextSecond).withAlpha (0.85f));
        g.drawText ("MD-1  STOMPBOX RIG",
                    juce::Rectangle<float> (midX - 110.0f, titleY, 220.0f, 13.0f),
                    juce::Justification::centred, false);

        if (subNote.isNotEmpty())
        {
            g.setFont (juce::FontOptions (juce::Font::getDefaultSansSerifFontName(), 8.4f, juce::Font::plain));
            g.setColour (juce::Colour (hostedCount > 0 ? kAccentGreen : kTextMuted));
            g.drawText (subNote,
                        juce::Rectangle<float> (midX - 130.0f, midY + 2.0f, 260.0f, 12.0f),
                        juce::Justification::centred, false);
        }
    }
}

void MegaDelayEditor::RigFaceplateView::resized()
{
    const auto enc = getEnclosureBounds().toNearestInt();
    if (enc.getWidth() < 120 || enc.getHeight() < 120)
        return;

    auto inner = enc.reduced (26, 20);

    // 1. Top rig selector + lineage + quick routing + Lock + Dive In
    auto header = inner.removeFromTop (28);
    prevRigBtn.setBounds (header.removeFromLeft (28));
    header.removeFromLeft (4);
    rigSelectorBox.setBounds (header.removeFromLeft (210));
    header.removeFromLeft (4);
    nextRigBtn.setBounds (header.removeFromLeft (28));
    header.removeFromLeft (4);
    browseRigsBtn.setBounds (header.removeFromLeft (60));
    header.removeFromLeft (4);
    editRigBtn.setBounds (header.removeFromLeft (44));
    header.removeFromLeft (4);
    favStarBtn.setBounds (header.removeFromLeft (28));

    diveInBtn.setBounds (header.removeFromRight (84));
    header.removeFromRight (8);
    lockCoreBtn.setBounds (header.removeFromRight (64));
    header.removeFromRight (10);
    routeSerBtn.setBounds (header.removeFromRight (52));
    header.removeFromRight (3);
    routePingBtn.setBounds (header.removeFromRight (56));
    header.removeFromRight (3);
    routeParBtn.setBounds (header.removeFromRight (52));

    header.removeFromLeft (12);
    header.removeFromRight (10);
    const int neededSubW = juce::roundToInt (std::ceil (juce::GlyphArrangement::getStringWidth (
        subtitleLabel.getFont(), subtitleLabel.getText()))) + 16;
    if (header.getWidth() >= neededSubW)
    {
        subtitleLabel.setVisible (true);
        subtitleLabel.setBounds (header);
    }
    else
    {
        subtitleLabel.setVisible (false);
    }

    inner.removeFromTop (10);

    // 2. VFD status readout strip
    vfdRect = inner.removeFromTop (24).toFloat();
    inner.removeFromTop (14);

    // 3. Lower footswitch bay reserved first so the 7 rotary knobs stay centered nicely
    auto footBay = inner.removeFromBottom (54);
    const int switchW = 114;
    const int switchH = 34;
    const int switchGap = juce::jlimit (220, 340, inner.getWidth() / 3);
    const int cx = footBay.getCentreX();
    const int swY = footBay.getBottom() - switchH;
    tapTempoBtn.setBounds (cx - switchGap / 2 - switchW, swY, switchW, switchH);
    warpFootBtn.setBounds (cx + switchGap / 2, swY, switchW, switchH);

    inner.removeFromBottom (10);

    // 4. Seven tactile Braun rotary knobs: [TIME, FEEDBACK, MIX] | [M1, M2, M3, M4]
    const int dividerGap = 24;
    const int availW = inner.getWidth() - dividerGap;
    const int slotW = juce::jmax (78, availW / 7);
    const int usedW = slotW * 7 + dividerGap;
    int x = inner.getX() + (inner.getWidth() - usedW) / 2;
    const int knobRowH = juce::jlimit (100, 148, inner.getHeight());
    const int rowY = inner.getCentreY() - knobRowH / 2;

    auto placeKnob = [&] (juce::Label& lbl, juce::Slider& sl, int kx)
    {
        auto cell = juce::Rectangle<int> (kx, rowY, slotW, knobRowH).reduced (3, 0);
        lbl.setBounds (cell.removeFromTop (18));
        cell.removeFromTop (2);
        const int sz = juce::jmin (cell.getWidth(), cell.getHeight());
        sl.setBounds (cell.withSizeKeepingCentre (juce::jmax (78, sz), cell.getHeight()));
    };

    placeKnob (timeNameLbl, timeKnob, x); x += slotW;
    placeKnob (fbNameLbl,   fbKnob,   x); x += slotW;
    placeKnob (mixNameLbl,  mixKnob,  x); x += slotW;
    coreDividerX = static_cast<float> (x) + static_cast<float> (dividerGap) * 0.5f;
    x += dividerGap;

    for (int m = 0; m < MegaDelayProcessor::kNumRigMacros; ++m)
    {
        placeKnob (macroNameLbls[static_cast<size_t> (m)], macroKnobs[static_cast<size_t> (m)], x);
        x += slotW;
    }

    enforceLabelMetrics();
}

//==============================================================================
// RigMacroEditorCallout (Custom Rig Macro Editor & .mdpreset Export)
//==============================================================================
namespace
{
struct RigMacroTargetOption
{
    juce::String paramId;
    juce::String label;
    float rangeMin = 0.0f;
    float rangeMax = 1.0f;
    juce::String unit { "%" };
};

std::vector<RigMacroTargetOption> buildBaseRigMacroTargets()
{
    return {
        { "clockModDepth",       "Mod Depth",          0.0f,    1.0f,     "%"       },
        { "clockModRate",        "Mod Rate",           0.05f,   12.0f,    "%"       },
        { "clockModStereoPhase", "Stereo Phase",       0.0f,    180.0f,   "deg"     },
        { "clockModShape",       "Mod Shape",          0.0f,    1.0f,     "%"       },
        { "clockModRand",        "Mod Drift",          0.0f,    1.0f,     "%"       },
        { "tap*hiCut",           "All Taps LPF",       400.0f,  20000.0f, "%"       },
        { "tap*hiCutDarken",     "Progressive Darken", 400.0f,  20000.0f, "%"       },
        { "tap*loCut",           "All Taps HPF",       20.0f,   2000.0f,  "%"       },
        { "tap*res",             "Tap Resonance",      0.0f,    0.90f,    "%"       },
        { "tap*disp",            "Tap Dispersion",     0.0f,    1.0f,     "%"       },
        { "tap*attack",          "Tap Swell Attack",   0.0f,    1.0f,     "%"       },
        { "tap*detuneAlt",       "Alt Tap Detune",     0.0f,    35.0f,    "%"       },
        { "tap*panAlt",          "Stereo Pan Spread",  0.0f,    1.0f,     "%"       },
        { "tap*revGrad",         "Reverse Tap Ratio",  0.0f,    1.0f,     "%"       },
        { "tap*vstMix",          "All Plugin Mix",     0.0f,    1.0f,     "%"       },
        { "preampDrive",         "Preamp Drive",       0.0f,    1.0f,     "%"       },
        { "tapeAge",             "Tape Age",           0.0f,    1.0f,     "%"       },
        { "overdubWear",         "Overdub Wear",       0.0f,    1.0f,     "%"       },
        { "tapeDropouts",        "Tape Dropouts",      0.0f,    1.0f,     "%"       },
        { "echoDensity",         "Echo Diffusion",     0.0f,    1.0f,     "%"       },
        { "crossFeedback",       "Cross Feedback",     0.0f,    1.0f,     "%"       },
        { "stereoWidth",         "Stereo Width",       0.0f,    2.0f,     "%"       },
        { "tiltEqDb",            "Tilt Tone EQ",       -12.0f,  12.0f,    "bipolar" },
        { "taper",               "Tap Taper",          -1.0f,   1.0f,     "bipolar" },
        { "duck",                "Ducking Depth",      0.0f,    1.0f,     "%"       },
        { "octUp1Mix",           "Shimmer +1 Oct",     0.0f,    1.0f,     "%"       },
        { "springAmt",           "Spring Tank Mix",    0.0f,    1.0f,     "%"       },
        { "vstMacro",            "Hosted Plugin Macro",0.0f,    1.0f,     "%"       }
    };
}

class RigMacroEditorCallout : public EditorOwnedCallout
{
public:
    RigMacroEditorCallout (MegaDelayProcessor& processor,
                           std::function<void()> onAppliedCb,
                           std::function<void (const juce::String& suggestedName)> onExportCb)
        : proc (&processor),
          onApplied (std::move (onAppliedCb)),
          onExport (std::move (onExportCb)),
          baseDef (processor.getActiveRigDefinition())
    {
        headerLabel.setText ("RIG MACRO EDITOR", juce::dontSendNotification);
        configureSmallLabel (headerLabel, juce::Justification::centredLeft, 10.5f, juce::Colour (kTextSecond));
        headerLabel.setFont (juce::FontOptions (juce::Font::getDefaultSansSerifFontName(), 10.5f, juce::Font::bold));
        addAndMakeVisible (headerLabel);

        configureActionButton (applyBtn);
        applyBtn.setName ("rigMacroApplyBtn");
        applyBtn.setTooltip ("Apply rig edits");
        applyBtn.onClick = [this] { applyEdits (true); };
        addAndMakeVisible (applyBtn);

        configureActionButton (exportBtn);
        exportBtn.setName ("rigMacroExportBtn");
        exportBtn.setTooltip ("Export rig preset");
        exportBtn.onClick = [this]
        {
            const auto name = applyEdits (true);
            if (onExport != nullptr)
                onExport (name);
        };
        addAndMakeVisible (exportBtn);

        auto setupVfdTextEditor = [this] (juce::TextEditor& ed, const juce::String& compName,
                                          const juce::String& initial, const juce::String& tip, int maxChars)
        {
            ed.setName (compName);
            ed.setFont (juce::FontOptions (juce::Font::getDefaultSansSerifFontName(), 11.0f, juce::Font::plain));
            ed.setJustification (juce::Justification::centredLeft);
            ed.setInputRestrictions (maxChars);
            ed.setColour (juce::TextEditor::backgroundColourId, juce::Colour (kBgVfdScreen));
            ed.setColour (juce::TextEditor::textColourId, juce::Colour (kVfdAccent));
            ed.setColour (juce::TextEditor::highlightColourId, juce::Colour (0x4474c69d));
            ed.setColour (juce::TextEditor::highlightedTextColourId, juce::Colour (0xffffffff));
            ed.setColour (juce::TextEditor::outlineColourId, juce::Colour (kVfdBezel));
            ed.setColour (juce::TextEditor::focusedOutlineColourId, juce::Colour (kAccentGreen));
            ed.setText (initial, false);
            ed.setTooltip (tip);
            addAndMakeVisible (ed);
        };

        configureSmallLabel (nameLbl, juce::Justification::centredLeft, 10.0f, juce::Colour (kTextSecond));
        addAndMakeVisible (nameLbl);
        setupVfdTextEditor (nameEditor, "rigNameEditor", baseDef.name, "Custom rig name", 48);

        configureSmallLabel (subtitleLbl, juce::Justification::centredLeft, 10.0f, juce::Colour (kTextSecond));
        addAndMakeVisible (subtitleLbl);
        setupVfdTextEditor (subtitleEditor, "rigSubtitleEditor", baseDef.subtitle, "Custom rig subtitle", 96);

        configureSmallLabel (colIdxLbl,    juce::Justification::centred,     9.5f, juce::Colour (kTextMuted));
        configureSmallLabel (colKnobLbl,   juce::Justification::centredLeft, 9.5f, juce::Colour (kTextMuted));
        configureSmallLabel (colTargetLbl, juce::Justification::centredLeft, 9.5f, juce::Colour (kTextMuted));
        configureSmallLabel (colMinLbl,    juce::Justification::centredLeft, 9.5f, juce::Colour (kTextMuted));
        configureSmallLabel (colMaxLbl,    juce::Justification::centredLeft, 9.5f, juce::Colour (kTextMuted));
        addAndMakeVisible (colIdxLbl);
        addAndMakeVisible (colKnobLbl);
        addAndMakeVisible (colTargetLbl);
        addAndMakeVisible (colMinLbl);
        addAndMakeVisible (colMaxLbl);

        auto& apvts = processor.getAPVTS();
        for (int m = 0; m < MegaDelayProcessor::kNumRigMacros; ++m)
        {
            auto& row = rows[static_cast<size_t> (m)];
            const auto& mac = baseDef.macros[static_cast<size_t> (m)];
            row.options = buildBaseRigMacroTargets();

            juce::String primaryId = mac.targets.empty() ? juce::String ("clockModDepth") : mac.targets.front().paramId;
            int foundIdx = -1;
            for (int i = 0; i < static_cast<int> (row.options.size()); ++i)
            {
                if (row.options[static_cast<size_t> (i)].paramId == primaryId)
                {
                    foundIdx = i;
                    break;
                }
            }
            if (foundIdx < 0)
            {
                RigMacroTargetOption customOpt;
                customOpt.paramId = primaryId;
                customOpt.label = primaryId;
                customOpt.rangeMin = 0.0f;
                customOpt.rangeMax = 1.0f;
                customOpt.unit = mac.unit.isNotEmpty() ? mac.unit : "%";
                if (auto* p = apvts.getParameter (primaryId))
                {
                    const auto r = p->getNormalisableRange();
                    customOpt.rangeMin = r.start;
                    customOpt.rangeMax = r.end;
                    if (p->getName (32).isNotEmpty())
                        customOpt.label = p->getName (32);
                }
                else if (! mac.targets.empty())
                {
                    const float lo = juce::jmin (mac.targets.front().minVal, mac.targets.front().maxVal);
                    const float hi = juce::jmax (mac.targets.front().minVal, mac.targets.front().maxVal);
                    if (hi > lo + 1.0e-4f)
                    {
                        customOpt.rangeMin = lo;
                        customOpt.rangeMax = hi;
                    }
                }
                foundIdx = static_cast<int> (row.options.size());
                row.options.push_back (std::move (customOpt));
            }

            row.idxLabel.setText ("M" + juce::String (m + 1), juce::dontSendNotification);
            configureSmallLabel (row.idxLabel, juce::Justification::centred, 10.5f, juce::Colour (kAccentGreen));
            row.idxLabel.setFont (juce::FontOptions (juce::Font::getDefaultSansSerifFontName(), 10.5f, juce::Font::bold));
            addAndMakeVisible (row.idxLabel);

            setupVfdTextEditor (row.nameEditor, "rigMacroName" + juce::String (m), mac.name, "Macro knob label", 18);

            juce::StringArray itemLabels;
            for (const auto& opt : row.options)
                itemLabels.add (opt.label);
            configureVfdComboBox (row.targetBox, itemLabels, "Macro target parameter");
            row.targetBox.setName ("rigMacroTarget" + juce::String (m));
            row.targetBox.setSelectedId (foundIdx + 1, juce::dontSendNotification);
            addAndMakeVisible (row.targetBox);

            const auto& chosenOpt = row.options[static_cast<size_t> (foundIdx)];
            const float span = juce::jmax (1.0e-5f, chosenOpt.rangeMax - chosenOpt.rangeMin);
            float initMinPct = 0.0f;
            float initMaxPct = 1.0f;
            if (! mac.targets.empty())
            {
                initMinPct = juce::jlimit (0.0f, 1.0f, (mac.targets.front().minVal - chosenOpt.rangeMin) / span);
                initMaxPct = juce::jlimit (0.0f, 1.0f, (mac.targets.front().maxVal - chosenOpt.rangeMin) / span);
            }
            row.origParamId = primaryId;
            row.origMinPct = initMinPct;
            row.origMaxPct = initMaxPct;

            configureLinearSlider (row.minSlider, juce::Slider::LinearHorizontal, 40, 20);
            row.minSlider.setName ("rigMacroMin" + juce::String (m));
            row.minSlider.setRange (0.0, 1.0, 0.01);
            configurePercentSliderFormatting (row.minSlider);
            row.minSlider.setValue (static_cast<double> (initMinPct), juce::dontSendNotification);
            row.minSlider.setTooltip ("Macro minimum value");
            row.minSlider.updateText();
            addAndMakeVisible (row.minSlider);

            configureLinearSlider (row.maxSlider, juce::Slider::LinearHorizontal, 40, 20);
            row.maxSlider.setName ("rigMacroMax" + juce::String (m));
            row.maxSlider.setRange (0.0, 1.0, 0.01);
            configurePercentSliderFormatting (row.maxSlider);
            row.maxSlider.setValue (static_cast<double> (initMaxPct), juce::dontSendNotification);
            row.maxSlider.setTooltip ("Macro maximum value");
            row.maxSlider.updateText();
            addAndMakeVisible (row.maxSlider);
        }

        setSize (520, 282);
    }

    ~RigMacroEditorCallout() override
    {
        detachFromProcessor();
    }

    void detachFromProcessor() override
    {
        onApplied = nullptr;
        onExport = nullptr;
        proc = nullptr;
        setLookAndFeel (nullptr);
    }

    juce::String applyEdits (bool triggerCallback)
    {
        if (proc == nullptr)
            return {};

        RigDefinition edited = baseDef;
        const auto nm = nameEditor.getText().trim();
        edited.name = nm.isNotEmpty() ? nm.substring (0, 48) : juce::String ("Custom Rig");
        edited.subtitle = subtitleEditor.getText().trim().substring (0, 96);

        for (int m = 0; m < MegaDelayProcessor::kNumRigMacros; ++m)
        {
            auto& row = rows[static_cast<size_t> (m)];
            auto& mac = edited.macros[static_cast<size_t> (m)];
            const auto kName = row.nameEditor.getText().trim();
            mac.name = kName.isNotEmpty() ? kName.substring (0, 18) : ("Macro " + juce::String (m + 1));

            const int sel = juce::jlimit (0, static_cast<int> (row.options.size()) - 1, row.targetBox.getSelectedId() - 1);
            const auto& opt = row.options[static_cast<size_t> (sel)];
            const float minPct = static_cast<float> (row.minSlider.getValue());
            const float maxPct = static_cast<float> (row.maxSlider.getValue());
            const float plainMin = opt.rangeMin + (opt.rangeMax - opt.rangeMin) * minPct;
            const float plainMax = opt.rangeMin + (opt.rangeMax - opt.rangeMin) * maxPct;

            if (opt.paramId == row.origParamId && ! mac.targets.empty())
            {
                if (std::abs (minPct - row.origMinPct) > 0.005f || std::abs (maxPct - row.origMaxPct) > 0.005f)
                {
                    mac.targets.front().minVal = plainMin;
                    mac.targets.front().maxVal = plainMax;
                }
            }
            else
            {
                mac.unit = opt.unit;
                mac.targets.clear();
                RigMacroTarget t;
                t.paramId = opt.paramId;
                t.minVal = plainMin;
                t.maxVal = plainMax;
                t.curveExp = 1.0f;
                t.alternateSign = false;
                mac.targets.push_back (std::move (t));
            }
            row.origParamId = opt.paramId;
            row.origMinPct = minPct;
            row.origMaxPct = maxPct;
        }

        proc->recordUndoCheckpointNow();
        proc->setCustomRigProfile (edited);
        proc->applyRigMacros();
        baseDef = edited;

        if (triggerCallback && onApplied != nullptr)
            onApplied();

        return edited.name;
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (juce::Colour (kBgSurface));
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (10);

        auto hdr = r.removeFromTop (24);
        exportBtn.setBounds (hdr.removeFromRight (76));
        hdr.removeFromRight (6);
        applyBtn.setBounds (hdr.removeFromRight (66));
        hdr.removeFromRight (8);
        headerLabel.setBounds (hdr);

        r.removeFromTop (8);
        auto nameRow = r.removeFromTop (24);
        nameLbl.setBounds (nameRow.removeFromLeft (60));
        nameEditor.setBounds (nameRow);

        r.removeFromTop (4);
        auto subRow = r.removeFromTop (24);
        subtitleLbl.setBounds (subRow.removeFromLeft (60));
        subtitleEditor.setBounds (subRow);

        r.removeFromTop (10);
        auto colHdr = r.removeFromTop (16);
        colIdxLbl.setBounds (colHdr.removeFromLeft (24));
        colHdr.removeFromLeft (4);
        colKnobLbl.setBounds (colHdr.removeFromLeft (86));
        colHdr.removeFromLeft (6);
        colTargetLbl.setBounds (colHdr.removeFromLeft (164));
        colHdr.removeFromLeft (6);
        const int halfRem = (colHdr.getWidth() - 6) / 2;
        colMinLbl.setBounds (colHdr.removeFromLeft (halfRem));
        colHdr.removeFromLeft (6);
        colMaxLbl.setBounds (colHdr);

        r.removeFromTop (4);
        for (int m = 0; m < MegaDelayProcessor::kNumRigMacros; ++m)
        {
            auto& row = rows[static_cast<size_t> (m)];
            auto line = r.removeFromTop (28);
            row.idxLabel.setBounds (line.removeFromLeft (24));
            line.removeFromLeft (4);
            row.nameEditor.setBounds (line.removeFromLeft (86));
            line.removeFromLeft (6);
            row.targetBox.setBounds (line.removeFromLeft (164));
            line.removeFromLeft (6);
            const int slW = (line.getWidth() - 6) / 2;
            row.minSlider.setBounds (line.removeFromLeft (slW));
            line.removeFromLeft (6);
            row.maxSlider.setBounds (line);
            r.removeFromTop (6);
        }
    }

private:
    struct MacroRow
    {
        juce::Label idxLabel;
        juce::TextEditor nameEditor;
        juce::ComboBox targetBox;
        juce::Slider minSlider;
        juce::Slider maxSlider;
        std::vector<RigMacroTargetOption> options;
        juce::String origParamId;
        float origMinPct = 0.0f;
        float origMaxPct = 1.0f;
    };

    juce::WeakReference<MegaDelayProcessor> proc;
    std::function<void()> onApplied;
    std::function<void (const juce::String&)> onExport;
    RigDefinition baseDef;

    juce::Label headerLabel;
    juce::TextButton applyBtn { "Apply" };
    juce::TextButton exportBtn { "Export..." };
    juce::Label nameLbl { {}, "NAME" };
    juce::TextEditor nameEditor;
    juce::Label subtitleLbl { {}, "SUBTITLE" };
    juce::TextEditor subtitleEditor;

    juce::Label colIdxLbl { {}, "#" };
    juce::Label colKnobLbl { {}, "KNOB" };
    juce::Label colTargetLbl { {}, "TARGET" };
    juce::Label colMinLbl { {}, "MIN" };
    juce::Label colMaxLbl { {}, "MAX" };

    std::array<MacroRow, MegaDelayProcessor::kNumRigMacros> rows;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (RigMacroEditorCallout)
};
} // namespace

void MegaDelayEditor::showRigMacroEditorCallout()
{
    if (! proc.hasActiveRig())
        proc.loadPedalRig (0);

    juce::Component::SafePointer<MegaDelayEditor> safeEd (this);
    auto content = std::make_unique<RigMacroEditorCallout> (
        proc,
        [safeEd]
        {
            if (safeEd != nullptr)
                safeEd->refreshAfterPresetLoaded();
        },
        [safeEd] (const juce::String& suggestedName)
        {
            if (safeEd == nullptr)
                return;
            const auto startDir = safeEd->proc.getUserPresetsDirectory();
            const auto cleanName = juce::File::createLegalFileName (suggestedName.isNotEmpty() ? suggestedName : "Custom Rig");
            const auto suggested = startDir.getChildFile (cleanName + ".mdpreset");
            safeEd->activeFileChooser = std::make_unique<juce::FileChooser> (
                "Export Custom Rig Preset", suggested, "*.mdpreset");
            constexpr int flags = juce::FileBrowserComponent::saveMode
                                | juce::FileBrowserComponent::canSelectFiles
                                | juce::FileBrowserComponent::warnAboutOverwriting;
            safeEd->activeFileChooser->launchAsync (flags, [safeEd] (const juce::FileChooser& fc)
            {
                if (safeEd == nullptr)
                    return;
                auto dest = fc.getResult();
                safeEd->activeFileChooser.reset();
                if (dest != juce::File())
                {
                    if (! dest.hasFileExtension (".mdpreset"))
                        dest = dest.withFileExtension (".mdpreset");
                    if (safeEd->proc.saveUserPresetToFile (dest))
                        safeEd->refreshAfterPresetLoaded();
                }
            });
        });

    auto anchor = isRigViewVisible() ? getLocalArea (&rigFaceplate, rigFaceplate.getLocalBounds().withHeight (44))
                              : presetBtn.getBounds();
    launchStyledCallout (*this, lookAndFeel, std::move (content), anchor);
}

std::unique_ptr<juce::Component> MegaDelayEditor::createRigMacroEditorCalloutForTest()
{
    if (! proc.hasActiveRig())
        proc.loadPedalRig (0);

    auto content = std::make_unique<RigMacroEditorCallout> (proc, nullptr, nullptr);
    content->setLookAndFeel (&lookAndFeel);
    applyCalloutLabelMetrics (*content);
    return content;
}

