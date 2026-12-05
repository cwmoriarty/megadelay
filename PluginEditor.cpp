#include "PluginEditor.h"

namespace
{
constexpr juce::uint32 kBgWindow    = 0xff141517;
constexpr juce::uint32 kBgSurface   = 0xff1c1e21;
constexpr juce::uint32 kBgControl   = 0xff25282c;
constexpr juce::uint32 kBorderHair  = 0x18ffffff;
constexpr juce::uint32 kTextPrimary = 0xffe6e8eb;
constexpr juce::uint32 kTextSecond  = 0xff9aa0a6;
constexpr juce::uint32 kTextMuted   = 0xff686e75;
constexpr juce::uint32 kAccentGreen = 0xff74c69d;
constexpr juce::uint32 kAccentInk   = 0xff0c1f17;
constexpr juce::uint32 kDangerRed   = 0xffc94a4a;
constexpr juce::uint32 kSoloAmber   = 0xffd9a441;

class HostPluginWindow : public juce::DocumentWindow
{
public:
    HostPluginWindow (const juce::String& title,
                      juce::Colour bgColour,
                      std::function<void()> onCloseCallback)
        : juce::DocumentWindow (title, bgColour, juce::DocumentWindow::closeButton),
          onClose (std::move (onCloseCallback))
    {
        setUsingNativeTitleBar (true);
    }

    ~HostPluginWindow() override
    {
        if (auto* ed = dynamic_cast<juce::AudioProcessorEditor*> (getContentComponent()))
            if (auto* ownerProc = ed->getAudioProcessor())
                ownerProc->editorBeingDeleted (ed);
        clearContentComponent();
    }

    void closeButtonPressed() override
    {
        if (onClose)
            juce::MessageManager::callAsync (onClose);
    }

private:
    std::function<void()> onClose;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (HostPluginWindow)
};

void configureToggleTextButton (juce::TextButton& btn,
                                juce::Colour onBg = juce::Colour (kAccentGreen),
                                juce::Colour onText = juce::Colour (kAccentInk))
{
    btn.setClickingTogglesState (true);
    btn.setColour (juce::TextButton::buttonColourId, juce::Colour (kBgControl));
    btn.setColour (juce::TextButton::textColourOffId, juce::Colour (kTextSecond));
    btn.setColour (juce::TextButton::buttonOnColourId, onBg);
    btn.setColour (juce::TextButton::textColourOnId, onText);
}

void configureActionButton (juce::TextButton& btn)
{
    btn.setColour (juce::TextButton::buttonColourId, juce::Colour (kBgControl));
    btn.setColour (juce::TextButton::textColourOffId, juce::Colour (kTextPrimary));
}

void configureRotarySlider (juce::Slider& s)
{
    s.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    s.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 46, 14);
    s.setColour (juce::Slider::rotarySliderFillColourId, juce::Colour (kAccentGreen));
    s.setColour (juce::Slider::rotarySliderOutlineColourId, juce::Colour (kBgControl));
    s.setColour (juce::Slider::thumbColourId, juce::Colour (kAccentGreen));
    s.setColour (juce::Slider::textBoxTextColourId, juce::Colour (kTextSecond));
    s.setColour (juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
    s.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
}

void configureLinearSlider (juce::Slider& s, juce::Slider::SliderStyle style, int tbWidth, int tbHeight)
{
    s.setSliderStyle (style);
    s.setTextBoxStyle (style == juce::Slider::LinearVertical ? juce::Slider::TextBoxBelow : juce::Slider::TextBoxRight,
                       false, tbWidth, tbHeight);
    s.setColour (juce::Slider::trackColourId, juce::Colour (kAccentGreen));
    s.setColour (juce::Slider::backgroundColourId, juce::Colour (kBgControl));
    s.setColour (juce::Slider::thumbColourId, juce::Colour (kTextPrimary));
    s.setColour (juce::Slider::textBoxTextColourId, juce::Colour (kTextPrimary));
    s.setColour (juce::Slider::textBoxBackgroundColourId, juce::Colour (kBgControl));
    s.setColour (juce::Slider::textBoxOutlineColourId, juce::Colour (kBorderHair));
}

void configureSmallLabel (juce::Label& l, juce::Justification just, float height, juce::Colour col)
{
    l.setJustificationType (just);
    l.setFont (juce::FontOptions ("Google Sans", height, juce::Font::plain));
    l.setColour (juce::Label::textColourId, col);
}
} // namespace

//==============================================================================
// MegaDelayEditor::TapStrip
//==============================================================================
MegaDelayEditor::TapStrip::TapStrip (MegaDelayEditor& ownerEditor, MegaDelayProcessor& processor, int tapIndex)
    : editor (ownerEditor), proc (processor), index (tapIndex)
{
    auto& apvts = proc.getAPVTS();
    auto paramId = [this] (const char* suffix) { return "tap" + juce::String (index) + suffix; };

    titleLabel.setText ("Tap " + juce::String (index + 1), juce::dontSendNotification);
    configureSmallLabel (titleLabel, juce::Justification::centredLeft, 12.5f, juce::Colour (kTextPrimary));
    titleLabel.setMinimumHorizontalScale (0.75f);
    addAndMakeVisible (titleLabel);

    configureToggleTextButton (sleepBtn);
    sleepBtn.setTooltip ("Auto-sleep below -80 dB (500 ms)");
    addAndMakeVisible (sleepBtn);
    sleepAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (apvts, paramId ("autoSleep"), sleepBtn);

    for (int i = 0; i < kNumSubdivs; ++i)
        subdivBox.addItem (kSubdivTable[static_cast<size_t> (i)].label, i + 1);
    subdivBox.setColour (juce::ComboBox::backgroundColourId, juce::Colour (kBgControl));
    subdivBox.setColour (juce::ComboBox::textColourId, juce::Colour (kTextPrimary));
    subdivBox.setColour (juce::ComboBox::outlineColourId, juce::Colour (kBorderHair));
    addAndMakeVisible (subdivBox);
    subdivAtt = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (apvts, paramId ("subdiv"), subdivBox);

    configureSmallLabel (delayReadoutLabel, juce::Justification::centred, 11.0f, juce::Colour (kTextSecond));
    addAndMakeVisible (delayReadoutLabel);

    configureSmallLabel (pluginNameLabel, juce::Justification::centred, 11.5f, juce::Colour (kTextMuted));
    pluginNameLabel.setMinimumHorizontalScale (0.75f);
    addAndMakeVisible (pluginNameLabel);

    configureActionButton (loadBtn);
    loadBtn.onClick = [this] { showLoadMenu(); };
    addAndMakeVisible (loadBtn);

    configureActionButton (clearBtn);
    clearBtn.onClick = [this]
    {
        editor.closeHostWindow (index);
        proc.clearPluginOnTap (index);
        refreshDynamicState (false);
    };
    addAndMakeVisible (clearBtn);

    configureToggleTextButton (guiBtn);
    guiBtn.onClick = [this]
    {
        if (editor.hostWindows[static_cast<size_t> (index)] != nullptr)
            editor.closeHostWindow (index);
        else
            editor.openHostWindow (index);
    };
    addAndMakeVisible (guiBtn);

    configureToggleTextButton (bypassBtn, juce::Colour (kSoloAmber), juce::Colour (kAccentInk));
    addAndMakeVisible (bypassBtn);
    bypassAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (apvts, paramId ("bypass"), bypassBtn);

    configureSmallLabel (loLabel, juce::Justification::centred, 11.0f, juce::Colour (kTextSecond));
    configureSmallLabel (hiLabel, juce::Justification::centred, 11.0f, juce::Colour (kTextSecond));
    addAndMakeVisible (loLabel);
    addAndMakeVisible (hiLabel);

    configureRotarySlider (loCutSlider);
    loCutSlider.setTextValueSuffix (" Hz");
    addAndMakeVisible (loCutSlider);
    loCutAtt = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (apvts, paramId ("loCut"), loCutSlider);

    configureRotarySlider (hiCutSlider);
    hiCutSlider.setTextValueSuffix (" Hz");
    addAndMakeVisible (hiCutSlider);
    hiCutAtt = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (apvts, paramId ("hiCut"), hiCutSlider);

    configureSmallLabel (panLabel, juce::Justification::centred, 11.0f, juce::Colour (kTextSecond));
    addAndMakeVisible (panLabel);
    configureRotarySlider (panSlider);
    addAndMakeVisible (panSlider);
    panAtt = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (apvts, paramId ("pan"), panSlider);

    configureToggleTextButton (phaseBtn);
    addAndMakeVisible (phaseBtn);
    phaseAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (apvts, paramId ("phase"), phaseBtn);

    configureToggleTextButton (muteBtn, juce::Colour (kDangerRed), juce::Colour (kTextPrimary));
    addAndMakeVisible (muteBtn);
    muteAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (apvts, paramId ("mute"), muteBtn);

    configureToggleTextButton (soloBtn, juce::Colour (kSoloAmber), juce::Colour (kAccentInk));
    addAndMakeVisible (soloBtn);
    soloAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (apvts, paramId ("solo"), soloBtn);

    configureSmallLabel (gainLabel, juce::Justification::centred, 11.0f, juce::Colour (kTextSecond));
    addAndMakeVisible (gainLabel);
    configureLinearSlider (gainSlider, juce::Slider::LinearHorizontal, 48, 20);
    addAndMakeVisible (gainSlider);
    gainAtt = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (apvts, paramId ("gain"), gainSlider);

    setRowMode (true);
}

void MegaDelayEditor::TapStrip::setRowMode (bool isRowMode)
{
    rowMode = isRowMode;
    if (rowMode)
    {
        loCutSlider.setTextBoxStyle (juce::Slider::TextBoxRight, false, 52, 18);
        hiCutSlider.setTextBoxStyle (juce::Slider::TextBoxRight, false, 52, 18);
        panSlider.setTextBoxStyle (juce::Slider::TextBoxRight, false, 42, 18);
        gainSlider.setSliderStyle (juce::Slider::LinearHorizontal);
        gainSlider.setTextBoxStyle (juce::Slider::TextBoxRight, false, 46, 20);
        pluginNameLabel.setJustificationType (juce::Justification::centredLeft);
        delayReadoutLabel.setJustificationType (juce::Justification::centredRight);
    }
    else
    {
        loCutSlider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 46, 14);
        hiCutSlider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 46, 14);
        panSlider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 46, 14);
        gainSlider.setSliderStyle (juce::Slider::LinearVertical);
        gainSlider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 56, 18);
        pluginNameLabel.setJustificationType (juce::Justification::centred);
        delayReadoutLabel.setJustificationType (juce::Justification::centred);
    }

    resized();
    repaint();
}

void MegaDelayEditor::TapStrip::paint (juce::Graphics& g)
{
    auto bounds = getLocalBounds().toFloat();
    g.setColour (juce::Colour (kBgSurface));
    g.fillRoundedRectangle (bounds, 6.0f);
    g.setColour (juce::Colour (kBorderHair));
    g.drawRoundedRectangle (bounds.reduced (0.5f), 6.0f, 1.0f);

    // Live sleep indicator dot
    const auto dotArea = rowMode
        ? juce::Rectangle<float> (10.0f, static_cast<float> (getHeight()) * 0.5f - 4.0f, 8.0f, 8.0f)
        : juce::Rectangle<float> (static_cast<float> (getWidth() - 80), 14.0f, 8.0f, 8.0f);
    g.setColour (sleepingState ? juce::Colour (kTextMuted) : juce::Colour (kAccentGreen));
    g.fillEllipse (dotArea);
}

void MegaDelayEditor::TapStrip::resized()
{
    if (rowMode)
    {
        auto r = getLocalBounds().reduced (8, 6);
        r.removeFromLeft (14); // live indicator dot

        const int btnH = juce::jmin (26, r.getHeight());
        auto placeV = [btnH] (juce::Rectangle<int> slot) { return slot.withSizeKeepingCentre (slot.getWidth(), btnH); };

        titleLabel.setBounds (r.removeFromLeft (46));
        sleepBtn.setBounds (placeV (r.removeFromLeft (68)));
        r.removeFromLeft (6);

        subdivBox.setBounds (placeV (r.removeFromLeft (68)));
        r.removeFromLeft (4);
        delayReadoutLabel.setBounds (r.removeFromLeft (62));
        r.removeFromLeft (8);

        pluginNameLabel.setBounds (r.removeFromLeft (120));
        r.removeFromLeft (4);
        loadBtn.setBounds (placeV (r.removeFromLeft (42)));
        r.removeFromLeft (3);
        clearBtn.setBounds (placeV (r.removeFromLeft (30)));
        r.removeFromLeft (3);
        guiBtn.setBounds (placeV (r.removeFromLeft (34)));
        r.removeFromLeft (3);
        bypassBtn.setBounds (placeV (r.removeFromLeft (34)));
        r.removeFromLeft (8);

        loLabel.setBounds (r.removeFromLeft (18));
        loCutSlider.setBounds (r.removeFromLeft (90));
        r.removeFromLeft (6);

        hiLabel.setBounds (r.removeFromLeft (18));
        hiCutSlider.setBounds (r.removeFromLeft (90));
        r.removeFromLeft (6);

        panLabel.setBounds (r.removeFromLeft (24));
        panSlider.setBounds (r.removeFromLeft (80));
        r.removeFromLeft (6);

        phaseBtn.setBounds (placeV (r.removeFromLeft (26)));
        r.removeFromLeft (3);
        muteBtn.setBounds (placeV (r.removeFromLeft (24)));
        r.removeFromLeft (3);
        soloBtn.setBounds (placeV (r.removeFromLeft (24)));
        r.removeFromLeft (8);

        gainLabel.setBounds (r.removeFromLeft (30));
        gainSlider.setBounds (r);
        return;
    }

    auto r = getLocalBounds().reduced (8);

    auto header = r.removeFromTop (20);
    sleepBtn.setBounds (header.removeFromRight (60));
    header.removeFromRight (14); // space for live indicator dot
    titleLabel.setBounds (header);

    r.removeFromTop (4);
    subdivBox.setBounds (r.removeFromTop (24));

    r.removeFromTop (4);
    delayReadoutLabel.setBounds (r.removeFromTop (14));
    r.removeFromTop (2);
    pluginNameLabel.setBounds (r.removeFromTop (16));

    r.removeFromTop (4);
    auto vstRow1 = r.removeFromTop (22);
    const int halfW = (vstRow1.getWidth() - 4) / 2;
    loadBtn.setBounds (vstRow1.removeFromLeft (halfW));
    vstRow1.removeFromLeft (4);
    clearBtn.setBounds (vstRow1);

    r.removeFromTop (4);
    auto vstRow2 = r.removeFromTop (22);
    guiBtn.setBounds (vstRow2.removeFromLeft (halfW));
    vstRow2.removeFromLeft (4);
    bypassBtn.setBounds (vstRow2);

    r.removeFromTop (8);
    auto filterLabels = r.removeFromTop (14);
    loLabel.setBounds (filterLabels.removeFromLeft (halfW));
    filterLabels.removeFromLeft (4);
    hiLabel.setBounds (filterLabels);

    auto filterKnobs = r.removeFromTop (56);
    loCutSlider.setBounds (filterKnobs.removeFromLeft (halfW));
    filterKnobs.removeFromLeft (4);
    hiCutSlider.setBounds (filterKnobs);

    r.removeFromTop (4);
    auto panRow = r.removeFromTop (68);
    auto panLeft = panRow.removeFromLeft (56);
    panLabel.setBounds (panLeft.removeFromTop (14));
    panSlider.setBounds (panLeft);

    panRow.removeFromLeft (4);
    phaseBtn.setBounds (panRow.withSizeKeepingCentre (panRow.getWidth(), 24));

    r.removeFromTop (8);
    auto msRow = r.removeFromTop (24);
    muteBtn.setBounds (msRow.removeFromLeft (halfW));
    msRow.removeFromLeft (4);
    soloBtn.setBounds (msRow);

    r.removeFromTop (8);
    gainLabel.setBounds (r.removeFromTop (14));
    r.removeFromTop (2);
    gainSlider.setBounds (r);
}

void MegaDelayEditor::TapStrip::refreshDynamicState (bool guiWindowOpen)
{
    const auto& slot = proc.getSlot (index);
    const bool hasPlugin = slot.hasInstance();
    const bool nowSleeping = proc.getTap (index).isSleeping();

    if (nowSleeping != sleepingState)
    {
        sleepingState = nowSleeping;
        repaint();
    }

    const float ms = proc.getTapEffectiveDelayMs (index);
    delayReadoutLabel.setText (juce::String (ms, 1) + " ms", juce::dontSendNotification);

    const auto name = slot.getPluginName();
    if (hasPlugin && name.isNotEmpty())
    {
        pluginNameLabel.setText (name, juce::dontSendNotification);
        pluginNameLabel.setColour (juce::Label::textColourId, juce::Colour (kAccentGreen));
        pluginNameLabel.setTooltip (name);
    }
    else
    {
        pluginNameLabel.setText ("Empty", juce::dontSendNotification);
        pluginNameLabel.setColour (juce::Label::textColourId, juce::Colour (kTextMuted));
        pluginNameLabel.setTooltip ({});
    }

    guiBtn.setEnabled (hasPlugin);
    guiBtn.setToggleState (guiWindowOpen, juce::dontSendNotification);
    clearBtn.setEnabled (hasPlugin);
    bypassBtn.setEnabled (hasPlugin);
}

void MegaDelayEditor::TapStrip::showLoadMenu()
{
    juce::PopupMenu menu;
    menu.addItem (1, "Scan Plugins...");
    menu.addItem (2, "Load VST3 / AU File...");
    menu.addSeparator();

    const auto types = proc.getKnownPlugins().getTypes();
    if (types.isEmpty())
    {
        menu.addItem (-1, "No scanned plugins", false, false);
    }
    else
    {
        juce::String currentId;
        if (auto currentDesc = proc.getSlot (index).getDescription())
            currentId = currentDesc->createIdentifierString();

        juce::KnownPluginList::addToMenu (menu, types, juce::KnownPluginList::sortByManufacturer, currentId);
    }

    const int tapIdx = index;
    juce::Component::SafePointer<MegaDelayEditor> safeEd (&editor);

    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&loadBtn),
                        [safeEd, tapIdx, types] (int result)
    {
        if (safeEd == nullptr || result == 0)
            return;

        if (result == 1)
        {
            safeEd->openScannerDialog();
            return;
        }

        if (result == 2)
        {
            safeEd->launchFileChooserForTap (tapIdx);
            return;
        }

        const int pluginIdx = juce::KnownPluginList::getIndexChosenByMenu (types, result);
        if (juce::isPositiveAndBelow (pluginIdx, types.size()))
        {
            safeEd->closeHostWindow (tapIdx);
            safeEd->proc.loadPluginOnTap (tapIdx, types[pluginIdx]);
        }
    });
}

//==============================================================================
// MegaDelayEditor
//==============================================================================
MegaDelayEditor::MegaDelayEditor (MegaDelayProcessor& ownerProcessor)
    : AudioProcessorEditor (ownerProcessor), proc (ownerProcessor)
{
    auto scheme = juce::LookAndFeel_V4::getDarkColourScheme();
    scheme.setUIColour (juce::LookAndFeel_V4::ColourScheme::windowBackground, juce::Colour (kBgWindow));
    scheme.setUIColour (juce::LookAndFeel_V4::ColourScheme::widgetBackground, juce::Colour (kBgSurface));
    scheme.setUIColour (juce::LookAndFeel_V4::ColourScheme::menuBackground, juce::Colour (kBgSurface));
    scheme.setUIColour (juce::LookAndFeel_V4::ColourScheme::outline, juce::Colour (kBorderHair));
    scheme.setUIColour (juce::LookAndFeel_V4::ColourScheme::defaultText, juce::Colour (kTextPrimary));
    scheme.setUIColour (juce::LookAndFeel_V4::ColourScheme::defaultFill, juce::Colour (kBgControl));
    scheme.setUIColour (juce::LookAndFeel_V4::ColourScheme::highlightedText, juce::Colour (kAccentInk));
    scheme.setUIColour (juce::LookAndFeel_V4::ColourScheme::highlightedFill, juce::Colour (kAccentGreen));
    scheme.setUIColour (juce::LookAndFeel_V4::ColourScheme::menuText, juce::Colour (kTextPrimary));
    lookAndFeel.setColourScheme (scheme);
    lookAndFeel.setDefaultSansSerifTypefaceName ("Google Sans");
    setLookAndFeel (&lookAndFeel);

    auto& apvts = proc.getAPVTS();

    brandTitleLabel.setFont (juce::FontOptions ("Google Sans", 16.0f, juce::Font::bold));
    brandTitleLabel.setColour (juce::Label::textColourId, juce::Colour (kTextPrimary));
    addAndMakeVisible (brandTitleLabel);

    configureSmallLabel (bpmStatusLabel, juce::Justification::centredLeft, 11.5f, juce::Colour (kTextSecond));
    addAndMakeVisible (bpmStatusLabel);

    configureSmallLabel (timeLabel, juce::Justification::centredLeft, 11.5f, juce::Colour (kTextSecond));
    addAndMakeVisible (timeLabel);
    configureLinearSlider (timeSlider, juce::Slider::LinearHorizontal, 64, 22);
    timeSlider.setTextValueSuffix (" ms");
    addAndMakeVisible (timeSlider);
    timeAtt = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (apvts, "timeMs", timeSlider);

    configureToggleTextButton (syncBtn);
    addAndMakeVisible (syncBtn);
    syncAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (apvts, "sync", syncBtn);

    configureToggleTextButton (serialModeBtn);
    addAndMakeVisible (serialModeBtn);
    serialAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (apvts, "parallelSerial", serialModeBtn);

    configureSmallLabel (feedbackLabel, juce::Justification::centredLeft, 11.5f, juce::Colour (kTextSecond));
    addAndMakeVisible (feedbackLabel);
    configureLinearSlider (feedbackSlider, juce::Slider::LinearHorizontal, 50, 22);
    feedbackSlider.textFromValueFunction = [] (double val) { return juce::String (juce::roundToInt (val * 100.0)) + "%"; };
    feedbackSlider.valueFromTextFunction = [] (const juce::String& t) { return t.trimCharactersAtEnd ("%").getDoubleValue() * 0.01; };
    addAndMakeVisible (feedbackSlider);
    feedbackAtt = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (apvts, "feedback", feedbackSlider);

    configureSmallLabel (mixLabel, juce::Justification::centredLeft, 11.5f, juce::Colour (kTextSecond));
    addAndMakeVisible (mixLabel);
    configureLinearSlider (mixSlider, juce::Slider::LinearHorizontal, 48, 22);
    mixSlider.textFromValueFunction = [] (double val) { return juce::String (juce::roundToInt (val * 100.0)) + "%"; };
    mixSlider.valueFromTextFunction = [] (const juce::String& t) { return t.trimCharactersAtEnd ("%").getDoubleValue() * 0.01; };
    addAndMakeVisible (mixSlider);
    mixAtt = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (apvts, "mix", mixSlider);

    configureToggleTextButton (killDryBtn);
    addAndMakeVisible (killDryBtn);
    killDryAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (apvts, "killDry", killDryBtn);

    configureToggleTextButton (trailsBtn);
    addAndMakeVisible (trailsBtn);
    trailsAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (apvts, "trails", trailsBtn);

    configureActionButton (removeTapBtn);
    removeTapBtn.onClick = [this]
    {
        proc.setActiveTapCount (proc.getActiveTapCount() - 1);
        layoutTaps();
    };
    addAndMakeVisible (removeTapBtn);

    configureSmallLabel (tapCountLabel, juce::Justification::centred, 11.5f, juce::Colour (kTextPrimary));
    addAndMakeVisible (tapCountLabel);

    configureActionButton (addTapBtn);
    addTapBtn.onClick = [this]
    {
        proc.setActiveTapCount (proc.getActiveTapCount() + 1);
        layoutTaps();
    };
    addAndMakeVisible (addTapBtn);

    configureToggleTextButton (layoutToggleBtn);
    layoutToggleBtn.setToggleState (false, juce::dontSendNotification);
    layoutToggleBtn.setButtonText ("Rows");
    layoutToggleBtn.setTooltip ("Toggle between vertical stack (Rows) and horizontal stack (Cols)");
    layoutToggleBtn.onClick = [this]
    {
        stackVertical = ! layoutToggleBtn.getToggleState();
        layoutToggleBtn.setButtonText (stackVertical ? "Rows" : "Cols");
        for (auto& strip : tapStrips)
            if (strip != nullptr)
                strip->setRowMode (stackVertical);
        layoutTaps();
    };
    addAndMakeVisible (layoutToggleBtn);

    configureActionButton (scanBtn);
    scanBtn.onClick = [this] { openScannerDialog(); };
    addAndMakeVisible (scanBtn);

    configureActionButton (panicBtn);
    panicBtn.setColour (juce::TextButton::buttonColourId, juce::Colour (0xff2b1c1d));
    panicBtn.setColour (juce::TextButton::textColourOffId, juce::Colour (kDangerRed));
    panicBtn.onClick = [this] { proc.panic(); };
    addAndMakeVisible (panicBtn);

    tapViewport.setViewedComponent (&tapContainer, false);
    tapViewport.setScrollBarsShown (true, true);
    addAndMakeVisible (tapViewport);

    for (int i = 0; i < kNumTaps; ++i)
    {
        auto strip = std::make_unique<TapStrip> (*this, proc, i);
        strip->setRowMode (stackVertical);
        tapContainer.addAndMakeVisible (*strip);
        tapStrips[static_cast<size_t> (i)] = std::move (strip);
    }

    setSize (1200, 620);
    startTimerHz (30);
    timerCallback();
}

MegaDelayEditor::~MegaDelayEditor()
{
    stopTimer();
    activeFileChooser.reset();
    closeScannerDialog();
    closeAllHostWindows();
    setLookAndFeel (nullptr);
}

void MegaDelayEditor::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colour (kBgWindow));

    auto topBar = juce::Rectangle<float> (12.0f, 12.0f, static_cast<float> (getWidth() - 24), 80.0f);
    g.setColour (juce::Colour (kBgSurface));
    g.fillRoundedRectangle (topBar, 8.0f);
    g.setColour (juce::Colour (kBorderHair));
    g.drawRoundedRectangle (topBar.reduced (0.5f), 8.0f, 1.0f);
}

void MegaDelayEditor::resized()
{
    auto area = getLocalBounds().reduced (12);
    auto topBar = area.removeFromTop (80).reduced (10, 10);

    auto brandCol = topBar.removeFromLeft (98);
    brandTitleLabel.setBounds (brandCol.removeFromTop (24));
    bpmStatusLabel.setBounds (brandCol.removeFromTop (20));

    topBar.removeFromLeft (8);
    auto timeCol = topBar.removeFromLeft (158);
    timeLabel.setBounds (timeCol.removeFromTop (18));
    timeSlider.setBounds (timeCol);

    topBar.removeFromLeft (6);
    syncBtn.setBounds (topBar.removeFromLeft (50).withSizeKeepingCentre (50, 30));

    topBar.removeFromLeft (6);
    serialModeBtn.setBounds (topBar.removeFromLeft (64).withSizeKeepingCentre (64, 30));

    topBar.removeFromLeft (8);
    auto fbCol = topBar.removeFromLeft (142);
    feedbackLabel.setBounds (fbCol.removeFromTop (18));
    feedbackSlider.setBounds (fbCol);

    topBar.removeFromLeft (8);
    auto mixCol = topBar.removeFromLeft (134);
    mixLabel.setBounds (mixCol.removeFromTop (18));
    mixSlider.setBounds (mixCol);

    topBar.removeFromLeft (8);
    killDryBtn.setBounds (topBar.removeFromLeft (58).withSizeKeepingCentre (58, 30));
    topBar.removeFromLeft (6);
    trailsBtn.setBounds (topBar.removeFromLeft (50).withSizeKeepingCentre (50, 30));

    topBar.removeFromLeft (8);
    removeTapBtn.setBounds (topBar.removeFromLeft (24).withSizeKeepingCentre (24, 28));
    tapCountLabel.setBounds (topBar.removeFromLeft (46).withSizeKeepingCentre (46, 28));
    addTapBtn.setBounds (topBar.removeFromLeft (24).withSizeKeepingCentre (24, 28));

    topBar.removeFromLeft (6);
    layoutToggleBtn.setBounds (topBar.removeFromLeft (48).withSizeKeepingCentre (48, 30));

    panicBtn.setBounds (topBar.removeFromRight (54).withSizeKeepingCentre (54, 30));
    topBar.removeFromRight (6);
    scanBtn.setBounds (topBar.removeFromRight (56).withSizeKeepingCentre (56, 30));

    area.removeFromTop (12);
    tapViewport.setBounds (area);
    layoutTaps();
}

void MegaDelayEditor::layoutTaps()
{
    const int activeTaps = proc.getActiveTapCount();
    lastDisplayedTaps = activeTaps;

    const auto vpBounds = tapViewport.getLocalBounds();
    if (vpBounds.getWidth() <= 0 || vpBounds.getHeight() <= 0)
        return;

    const int gap = 4;
    if (stackVertical)
    {
        constexpr int kMinRowH = 52;
        const int availH = vpBounds.getHeight();
        const int naturalRowH = (availH - gap * (activeTaps - 1)) / activeTaps;
        const int rowH = juce::jmax (kMinRowH, naturalRowH);
        const int totalH = activeTaps * rowH + gap * (activeTaps - 1);
        const int scrollW = totalH > availH ? tapViewport.getScrollBarThickness() : 0;
        const int contentW = juce::jmax (960, vpBounds.getWidth() - scrollW);

        tapContainer.setSize (contentW, totalH);
        int y = 0;
        for (int i = 0; i < kNumTaps; ++i)
        {
            if (auto* strip = tapStrips[static_cast<size_t> (i)].get())
            {
                const bool visible = i < activeTaps;
                strip->setVisible (visible);
                if (visible)
                {
                    strip->setBounds (0, y, contentW, rowH);
                    y += rowH + gap;
                }
            }
        }
    }
    else
    {
        constexpr int kMinColW = 114;
        const int availW = vpBounds.getWidth();
        const int naturalColW = (availW - gap * (activeTaps - 1)) / activeTaps;
        const int colW = juce::jmax (kMinColW, naturalColW);
        const int totalW = activeTaps * colW + gap * (activeTaps - 1);
        const int scrollH = totalW > availW ? tapViewport.getScrollBarThickness() : 0;
        const int contentH = juce::jmax (420, vpBounds.getHeight() - scrollH);

        tapContainer.setSize (totalW, contentH);
        int x = 0;
        for (int i = 0; i < kNumTaps; ++i)
        {
            if (auto* strip = tapStrips[static_cast<size_t> (i)].get())
            {
                const bool visible = i < activeTaps;
                strip->setVisible (visible);
                if (visible)
                {
                    strip->setBounds (x, 0, colW, contentH);
                    x += colW + gap;
                }
            }
        }
    }
}

void MegaDelayEditor::timerCallback()
{
    const bool synced = syncBtn.getToggleState();
    timeSlider.setEnabled (! synced);

    const double bpm = proc.getCurrentBpm();
    bpmStatusLabel.setText (synced ? ("Sync " + juce::String (bpm, 1) + " BPM") : juce::String (MEGADELAY_BUILD_TIME), juce::dontSendNotification);
    serialModeBtn.setButtonText (serialModeBtn.getToggleState() ? "Serial" : "Parallel");

    const int activeTaps = proc.getActiveTapCount();
    tapCountLabel.setText (juce::String (activeTaps) + " Taps", juce::dontSendNotification);
    removeTapBtn.setEnabled (activeTaps > kMinTaps);
    addTapBtn.setEnabled (activeTaps < kMaxTaps);
    scanBtn.setButtonText (proc.isAutoScanning() ? "Scan..." : "Scan");

    if (activeTaps != lastDisplayedTaps)
    {
        for (int i = activeTaps; i < kNumTaps; ++i)
            closeHostWindow (i);
        layoutTaps();
    }

    for (int i = 0; i < activeTaps; ++i)
    {
        if (auto* strip = tapStrips[static_cast<size_t> (i)].get())
        {
            const bool guiOpen = hostWindows[static_cast<size_t> (i)] != nullptr;
            strip->refreshDynamicState (guiOpen);
        }
    }
}

void MegaDelayEditor::openHostWindow (int tapIndex)
{
    if (tapIndex < 0 || tapIndex >= kNumTaps)
        return;

    auto& winPtr = hostWindows[static_cast<size_t> (tapIndex)];
    if (winPtr != nullptr)
    {
        winPtr->toFront (true);
        return;
    }

    if (auto* pluginEditor = proc.getSlot (tapIndex).createEditor())
    {
        const auto title = "Tap " + juce::String (tapIndex + 1) + " - " + proc.getSlot (tapIndex).getPluginName();
        juce::Component::SafePointer<MegaDelayEditor> safeEd (this);

        auto win = std::make_unique<HostPluginWindow> (
            title,
            juce::Colour (kBgWindow),
            [safeEd, tapIndex]
            {
                if (safeEd != nullptr)
                    safeEd->closeHostWindow (tapIndex);
            });

        win->setContentOwned (pluginEditor, true);
        win->setResizable (pluginEditor->isResizable(), false);
        win->centreAroundComponent (this, juce::jmax (300, win->getWidth()), juce::jmax (200, win->getHeight()));
        win->setVisible (true);
        winPtr = std::move (win);
    }
}

void MegaDelayEditor::closeHostWindow (int tapIndex)
{
    if (tapIndex >= 0 && tapIndex < kNumTaps)
        hostWindows[static_cast<size_t> (tapIndex)].reset();
}

void MegaDelayEditor::closeAllHostWindows()
{
    for (auto& win : hostWindows)
        win.reset();
}

void MegaDelayEditor::openScannerDialog()
{
    if (scannerWindow != nullptr)
    {
        scannerWindow->toFront (true);
        return;
    }

    auto listComp = std::make_unique<juce::PluginListComponent> (
        proc.getFormatManager(),
        proc.getKnownPlugins(),
        proc.getDeadMansPedalFile(),
        proc.getScannerProperties(),
        false);
    listComp->setSize (720, 480);

    juce::DialogWindow::LaunchOptions opts;
    opts.dialogTitle = "Plugin Scanner (VST3 / AU)";
    opts.dialogBackgroundColour = juce::Colour (kBgSurface);
    opts.content.setOwned (listComp.release());
    opts.componentToCentreAround = this;
    opts.associatedComponent = this;
    opts.escapeKeyTriggersCloseButton = true;
    opts.useNativeTitleBar = true;
    opts.resizable = true;

    scannerWindow = opts.launchAsync();
}

void MegaDelayEditor::closeScannerDialog()
{
    if (scannerWindow != nullptr)
    {
        scannerWindow->exitModalState (0);
        delete scannerWindow.getComponent();
        scannerWindow = nullptr;
    }
}

void MegaDelayEditor::launchFileChooserForTap (int tapIndex)
{
    activeFileChooser = std::make_unique<juce::FileChooser> (
        "Select VST3 or AudioUnit Plugin",
        juce::File(),
        "*.vst3;*.component");

    juce::Component::SafePointer<MegaDelayEditor> safeEd (this);
    activeFileChooser->launchAsync (juce::FileBrowserComponent::openMode
                                    | juce::FileBrowserComponent::canSelectFiles
                                    | juce::FileBrowserComponent::canSelectDirectories,
                                    [safeEd, tapIndex] (const juce::FileChooser& chooser)
    {
        if (safeEd == nullptr)
            return;

        const auto file = chooser.getResult();
        safeEd->activeFileChooser.reset();
        if (! file.exists())
            return;

        juce::OwnedArray<juce::PluginDescription> found;
        safeEd->proc.getKnownPlugins().scanAndAddDragAndDroppedFiles (
            safeEd->proc.getFormatManager(),
            juce::StringArray { file.getFullPathName() },
            found);

        if (! found.isEmpty())
        {
            safeEd->closeHostWindow (tapIndex);
            safeEd->proc.loadPluginOnTap (tapIndex, *found.getFirst());
            safeEd->proc.saveKnownPluginsCache();
        }
    });
}
