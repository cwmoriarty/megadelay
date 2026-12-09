#include "PluginEditor.h"
#include "EditorUiHelpers.h"
#include <cmath>

//==============================================================================
// RigFaceplateView (Level 3 compact stompbox view for Pedal Rigs)
//==============================================================================
MegaDelayEditor::RigFaceplateView::RigFaceplateView (MegaDelayEditor& ownerEditor, MegaDelayProcessor& processor)
    : editor (ownerEditor), proc (processor)
{
    auto& apvts = proc.getAPVTS();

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
        l.setFont (juce::FontOptions ("Google Sans", 10.0f, juce::Font::bold));
        l.setMinimumHorizontalScale (1.0f);
        addAndMakeVisible (l);
    };

    setupKnobLabel (timeNameLbl, juce::Colour (kTextSecond));
    setupKnobLabel (fbNameLbl,   juce::Colour (kTextSecond));
    setupKnobLabel (mixNameLbl,  juce::Colour (kTextSecond));

    configureRotaryKnob (timeKnob, "Base delay time");
    timeAtt = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (apvts, "timeMs", timeKnob);
    timeKnob.textFromValueFunction = [] (double v)
    {
        return (v >= 1000.0) ? (juce::String (v, 0) + " ms") : (juce::String (v, 1) + " ms");
    };
    timeKnob.valueFromTextFunction = [] (const juce::String& t)
    {
        return juce::jlimit (1.0, kMaxDelaySec * 1000.0, t.trimCharactersAtEnd ("msMS ").getDoubleValue());
    };
    timeKnob.updateText();

    configureRotaryKnob (fbKnob, "Delay feedback amount");
    fbAtt = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (apvts, "feedback", fbKnob);
    configurePercentSliderFormatting (fbKnob);
    fbKnob.updateText();

    configureRotaryKnob (mixKnob, "Dry wet balance");
    mixAtt = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (apvts, "mix", mixKnob);
    configurePercentSliderFormatting (mixKnob);
    mixKnob.updateText();

    static constexpr std::array<const char*, 4> kMacroTips {
        "Rig macro one", "Rig macro two", "Rig macro three", "Rig macro four"
    };
    for (int m = 0; m < MegaDelayProcessor::kNumRigMacros; ++m)
    {
        const auto idx = static_cast<size_t> (m);
        setupKnobLabel (macroNameLbls[idx], juce::Colour (kAccentGreen));
        configureRotaryKnob (macroKnobs[idx], kMacroTips[idx]);
        macroAtts[idx] = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (
            apvts, "rigMacro" + juce::String (m), macroKnobs[idx]);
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
    s.setDoubleClickReturnValue (true, 0.5);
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
                lbl->setFont (juce::FontOptions ("Google Sans", 10.0f, juce::Font::bold));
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
    const int rigIdx = proc.getActiveRigIndex();
    const auto def = proc.getActiveRigDefinition();

    if (rigIdx != syncedRigIndex || def.name != syncedRigName)
    {
        syncedRigIndex = rigIdx;
        syncedRigName = def.name;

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
}

void MegaDelayEditor::RigFaceplateView::tickAnimation()
{
    syncFromProcessor();
    if (tapFlashEnv > 0.01f)
    {
        tapFlashEnv *= 0.80f;
        if (tapFlashEnv < 0.01f)
            tapFlashEnv = 0.0f;
        repaint();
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
    g.setColour (juce::Colour (0x66000000));
    g.fillRoundedRectangle (enc.translated (0.0f, 3.0f), 8.0f);

    juce::ColourGradient bodyGrad (juce::Colour (0xff202428), enc.getX(), enc.getY(),
                                   juce::Colour (0xff15181b), enc.getX(), enc.getBottom(), false);
    g.setGradientFill (bodyGrad);
    g.fillRoundedRectangle (enc, 8.0f);

    // Top specular highlight + precision outer bevel
    g.setColour (juce::Colour (0x24e6e8eb));
    g.drawLine (enc.getX() + 10.0f, enc.getY() + 1.0f, enc.getRight() - 10.0f, enc.getY() + 1.0f, 1.0f);
    g.setColour (juce::Colour (0xff32383e));
    g.drawRoundedRectangle (enc.reduced (0.5f), 8.0f, 1.2f);

    // Thin milkweed.app green hardware accent bar along upper faceplate margin
    g.setColour (juce::Colour (kAccentGreen).withAlpha (0.72f));
    g.fillRoundedRectangle (enc.getX() + 20.0f, enc.getY() + 7.0f, enc.getWidth() - 40.0f, 2.0f, 1.0f);

    // 4 slotted machined chassis corner screws
    for (float sx : { enc.getX() + 11.0f, enc.getRight() - 11.0f })
    {
        for (float sy : { enc.getY() + 14.0f, enc.getBottom() - 12.0f })
        {
            g.setColour (juce::Colour (0xff0c0e10));
            g.fillEllipse (sx - 3.2f, sy - 3.2f, 6.4f, 6.4f);
            g.setColour (juce::Colour (0xff3c434a));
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

    // Recessed VFD circuit status strip
    if (! vfdRect.isEmpty())
    {
        g.setColour (juce::Colour (kChassisSeam));
        g.fillRoundedRectangle (vfdRect.expanded (1.0f), 3.0f);
        g.setColour (juce::Colour (kBgVfdScreen));
        g.fillRoundedRectangle (vfdRect, 2.5f);
        g.setColour (juce::Colour (kVfdBezel));
        g.drawRoundedRectangle (vfdRect.reduced (0.5f), 2.5f, 1.0f);

        auto& apvts = proc.getAPVTS();
        const float baseMs = proc.getEffectiveBaseTimeMs();
        const float bpm = 60000.0f / juce::jmax (1.0f, baseMs);
        const int taps = proc.getActiveTapCount();
        static constexpr std::array<const char*, 5> kPreNames { "CLEAN", "EP-3", "DMM", "TUBE", "TAPE" };
        static constexpr std::array<const char*, 10> kDacNames { "CLEAN", "TAPE", "BBD", "12-BIT", "10-BIT", "ADM", "18-BIT", "8-BIT", "PT2399", "OIL CAN" };
        static constexpr std::array<const char*, 6> kWaveNames { "OFF", "MORPH", "WALK", "CHAOS", "X-LFO", "OIL CAN" };
        static constexpr std::array<const char*, 3> kRouteNames { "PARALLEL", "PING-PONG", "SERIES" };

        const int preIdx = apvts.getRawParameterValue ("preampModel") != nullptr
                               ? juce::jlimit (0, 4, juce::roundToInt (apvts.getRawParameterValue ("preampModel")->load ())) : 0;
        const int dacIdx = apvts.getRawParameterValue ("dacModel") != nullptr
                               ? juce::jlimit (0, 9, juce::roundToInt (apvts.getRawParameterValue ("dacModel")->load ())) : 0;
        const int wavIdx = apvts.getRawParameterValue ("clockModWave") != nullptr
                               ? juce::jlimit (0, 5, juce::roundToInt (apvts.getRawParameterValue ("clockModWave")->load ())) : 0;
        const int phaseDeg = apvts.getRawParameterValue ("clockModStereoPhase") != nullptr
                                 ? juce::roundToInt (apvts.getRawParameterValue ("clockModStereoPhase")->load ()) : 0;
        const int rMode = proc.getRigQuickRoutingMode();

        const juce::String status = juce::String (baseMs, baseMs >= 1000.0f ? 0 : 1) + " MS   |   "
                                  + juce::String (bpm, 1) + " BPM   |   "
                                  + juce::String (taps) + " TAPS   |   "
                                  + "PRE " + kPreNames[static_cast<size_t> (preIdx)] + "   |   "
                                  + "DAC " + kDacNames[static_cast<size_t> (dacIdx)] + "   |   "
                                  + "MOD " + kWaveNames[static_cast<size_t> (wavIdx)] + " " + juce::String (phaseDeg) + " DEG   |   "
                                  + kRouteNames[static_cast<size_t> (rMode)];

        g.setFont (juce::FontOptions ("Google Sans", 9.8f, juce::Font::bold));
        g.setColour (juce::Colour (kAccentGreen));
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
        drawHardwareLed (g, tapLedPt, 4.8f, tapFlashEnv > 0.15f,
                         juce::Colour (kAccentGreen), juce::Colour (0xff19261f));

        const juce::Point<float> warpLedPt (static_cast<float> (warpFootBtn.getBounds().getCentreX()),
                                            static_cast<float> (warpFootBtn.getY()) - 10.0f);
        drawHardwareLed (g, warpLedPt, 4.8f, proc.isMomentaryWarp(),
                         juce::Colour (kSoloAmber), juce::Colour (0xff2a2216));

        // Center faceplate emblem between footswitches + hosted plugin count indicator
        int hostedCount = 0;
        for (int t = 0; t < proc.getActiveTapCount(); ++t)
            if (proc.getSlot (t).hasInstance())
                ++hostedCount;

        const float midX = enc.getCentreX();
        const float midY = static_cast<float> (tapTempoBtn.getBounds().getCentreY());
        g.setFont (juce::FontOptions ("Google Sans", 10.0f, juce::Font::bold));
        g.setColour (juce::Colour (kTextSecond).withAlpha (0.85f));
        g.drawText ("MD-1  STOMPBOX RIG",
                    juce::Rectangle<float> (midX - 110.0f, midY - 12.0f, 220.0f, 13.0f),
                    juce::Justification::centred, false);

        g.setFont (juce::FontOptions ("Google Sans", 8.4f, juce::Font::plain));
        g.setColour (juce::Colour (hostedCount > 0 ? kAccentGreen : kTextMuted));
        const juce::String subNote = (hostedCount > 0)
                                         ? (juce::String (hostedCount) + (hostedCount == 1 ? " hosted plugin preserved" : " hosted plugins preserved"))
                                         : (proc.isPresetLockCoreEnabled() ? "Time / Mix / Taps locked" : "Swap rigs to re-voice circuit");
        g.drawText (subNote,
                    juce::Rectangle<float> (midX - 130.0f, midY + 2.0f, 260.0f, 12.0f),
                    juce::Justification::centred, false);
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

