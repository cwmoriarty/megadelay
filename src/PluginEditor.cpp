#include "PluginEditor.h"
#include "EditorUiHelpers.h"
#include "ProcessorHelpers.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <vector>

namespace
{
std::vector<MegaDelayEditor*>& liveEditors()
{
    static std::vector<MegaDelayEditor*> editors;
    return editors;
}

class HostPluginWindow : public juce::DocumentWindow
{
public:
    HostPluginWindow (const juce::String& title,
                      juce::Colour bgColour,
                      std::function<void (juce::DocumentWindow*)> onCloseCallback)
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
        {
            juce::Component::SafePointer<juce::DocumentWindow> safeWin (this);
            auto cb = onClose;
            juce::MessageManager::callAsync ([cb, safeWin]
            {
                cb (safeWin.getComponent());
            });
        }
    }

private:
    std::function<void (juce::DocumentWindow*)> onClose;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (HostPluginWindow)
};

} // namespace

void MegaDelayEditor::notifyTapPluginReplaced (const MegaDelayProcessor& ownerProc, int tapIndex)
{
    auto snapshot = liveEditors();
    for (auto* ed : snapshot)
    {
        if (ed != nullptr && &ed->proc == &ownerProc)
            ed->closeHostWindow (tapIndex);
    }
}

void MegaDelayEditor::notifyGlobalSlotPluginReplaced (const MegaDelayProcessor& ownerProc, int globalSlotIndex)
{
    auto snapshot = liveEditors();
    for (auto* ed : snapshot)
    {
        if (ed != nullptr && &ed->proc == &ownerProc)
            ed->closeGlobalHostWindow (globalSlotIndex);
    }
}

//==============================================================================
// MegaDelayEditor
//==============================================================================
MegaDelayEditor::ThemeInitGuard::ThemeInitGuard (bool light) noexcept
{
    setUiLightTheme (light);
}

MegaDelayEditor::MegaDelayEditor (MegaDelayProcessor& ownerProcessor)
    : AudioProcessorEditor (ownerProcessor),
      proc (ownerProcessor),
      themeInitGuard (ownerProcessor.isLightThemeEnabled()),
      toneModView (*this, ownerProcessor),
      timeline (ownerProcessor),
      routingDiagram (ownerProcessor),
      rigFaceplate (*this, ownerProcessor)
{
    liveEditors().push_back (this);
    proc.registerEditorOpen();
    setOpaque (true);

    uiZoomFactor = proc.getUiZoomFactor();
    lookAndFeel.setProcessor (&proc);
    updateLookAndFeelColourScheme();
    lookAndFeel.setDefaultSansSerifTypefaceName (juce::Font::getDefaultSansSerifFontName());
    setLookAndFeel (&lookAndFeel);
    setWantsKeyboardFocus (true);

    auto& apvts = proc.getAPVTS();

    brandBadge.setTooltip ("routing");
    brandBadge.onClick = [this] { toggleRoutingView(); };
    addAndMakeVisible (brandBadge);

    configureSmallLabel (timeLabel, juce::Justification::centredLeft, 11.5f, juce::Colour (kTextSecond));
    addAndMakeVisible (timeLabel);
    configureLinearSlider (timeSlider, juce::Slider::LinearHorizontal, 62, 20);
    timeSlider.setTooltip ("Base Delay Time");
    timeSlider.getProperties().set ("clapParamId", "timeMs");
    addAndMakeVisible (timeSlider);
    timeAtt = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (apvts, "timeMs", timeSlider);
    timeSlider.textFromValueFunction = [] (double val) { return juce::String (val, 1) + " MS"; };
    timeSlider.valueFromTextFunction = [] (const juce::String& t)
    {
        auto s = t.trim().toLowerCase();
        const bool isSec = s.endsWith ("s") && ! s.endsWith ("ms");
        const double v = s.trimCharactersAtEnd ("ms ").getDoubleValue();
        return juce::jlimit (1.0, 9000.0, isSec ? (v * 1000.0) : v);
    };
    if (auto* p = apvts.getParameter ("timeMs"))
        timeSlider.setDoubleClickReturnValue (true, p->convertFrom0to1 (p->getDefaultValue()));
    timeSlider.updateText();

    configureActionButton (serialModeBtn);
    serialModeBtn.getProperties().set ("chickletHasLed", true);
    serialModeBtn.getProperties().set ("chickletLedColour", static_cast<int> (kAccentGreen));
    serialModeBtn.getProperties().set ("chickletLedOn", proc.areAllActiveTapsSerial());
    serialModeBtn.setColour (juce::TextButton::textColourOffId, juce::Colour (kTextSecond));
    serialModeBtn.setTooltip ("Parallel or serial");
    serialModeBtn.onClick = [this]
    {
        const bool nextSerial = ! proc.areAllActiveTapsSerial();
        proc.setAllTapsSerialBlend (nextSerial ? 1.0f : 0.0f);
        serialModeBtn.setButtonText (nextSerial ? "Serial" : "Parallel");
        serialModeBtn.getProperties().set ("chickletLedOn", nextSerial);
        serialModeBtn.repaint();
        timeline.refresh();
        routingDiagram.refresh();
    };
    addAndMakeVisible (serialModeBtn);

    configureSmallLabel (feedbackLabel, juce::Justification::centredLeft, 11.5f, juce::Colour (kTextSecond));
    addAndMakeVisible (feedbackLabel);
    configureLinearSlider (feedbackSlider, juce::Slider::LinearHorizontal, 44, 20);
    feedbackSlider.setTooltip ("Feedback Percent");
    feedbackSlider.getProperties().set ("clapParamId", "feedback");
    addAndMakeVisible (feedbackSlider);
    feedbackAtt = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (apvts, "feedback", feedbackSlider);
    feedbackSlider.textFromValueFunction = [] (double val) { return juce::String (juce::roundToInt (val * 100.0)) + "%"; };
    feedbackSlider.valueFromTextFunction = [] (const juce::String& t) { return t.trimCharactersAtEnd ("%").getDoubleValue() * 0.01; };
    feedbackSlider.onValueChange = [this]
    {
        timeline.refresh();
        routingDiagram.refresh();
    };
    if (auto* p = apvts.getParameter ("feedback"))
        feedbackSlider.setDoubleClickReturnValue (true, p->convertFrom0to1 (p->getDefaultValue()));
    feedbackSlider.updateText();

    configureSmallLabel (mixLabel, juce::Justification::centredLeft, 11.5f, juce::Colour (kTextSecond));
    addAndMakeVisible (mixLabel);
    configureLinearSlider (mixSlider, juce::Slider::LinearHorizontal, 42, 20);
    mixSlider.setTooltip ("Wet Mix Percent");
    mixSlider.getProperties().set ("clapParamId", "mix");
    addAndMakeVisible (mixSlider);
    mixAtt = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (apvts, "mix", mixSlider);
    mixSlider.textFromValueFunction = [] (double val) { return juce::String (juce::roundToInt (val * 100.0)) + "%"; };
    mixSlider.valueFromTextFunction = [] (const juce::String& t) { return t.trimCharactersAtEnd ("%").getDoubleValue() * 0.01; };
    if (auto* p = apvts.getParameter ("mix"))
        mixSlider.setDoubleClickReturnValue (true, p->convertFrom0to1 (p->getDefaultValue()));
    mixSlider.updateText();

    configureToggleTextButton (killDryBtn);
    killDryBtn.setTooltip ("Mute dry output");
    addAndMakeVisible (killDryBtn);
    killDryAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (apvts, "killDry", killDryBtn);

    configureToggleTextButton (trailsBtn);
    trailsBtn.setTooltip ("Echoes ring after bypass");
    addAndMakeVisible (trailsBtn);
    trailsAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (apvts, "trails", trailsBtn);

    configureSmallLabel (fbTapLabel, juce::Justification::centredRight, 11.0f, juce::Colour (kTextSecond));
    addAndMakeVisible (fbTapLabel);

    configureActionButton (fbSourceBtn);
    fbSourceBtn.getProperties().set ("chickletHasLed", true);
    fbSourceBtn.getProperties().set ("chickletLedColour", static_cast<int> (kAccentGreen));
    fbSourceBtn.getProperties().set ("chickletLedOn", proc.isFeedbackAllTaps());
    fbSourceBtn.setButtonText (proc.isFeedbackAllTaps() ? "All" : "Last");
    fbSourceBtn.setColour (juce::TextButton::textColourOffId, juce::Colour (kTextSecond));
    fbSourceBtn.setTooltip ("Feedback tap source");
    fbSourceBtn.onClick = [this]
    {
        const bool nextAll = ! proc.isFeedbackAllTaps();
        proc.setFeedbackAllTaps (nextAll);
        fbSourceBtn.setButtonText (nextAll ? "All" : "Last");
        fbSourceBtn.getProperties().set ("chickletLedOn", nextAll);
        fbSourceBtn.repaint();
        timeline.refresh();
        routingDiagram.refresh();
    };
    addAndMakeVisible (fbSourceBtn);

    auto configureRailBtn = [] (juce::TextButton& btn, const juce::String& tip, bool withLed = true)
    {
        configureActionButton (btn);
        if (withLed)
        {
            btn.getProperties().set ("chickletHasLed", true);
            btn.getProperties().set ("chickletLedColour", static_cast<int> (kAccentGreen));
            btn.getProperties().set ("chickletLedOn", false);
        }
        btn.setColour (juce::TextButton::textColourOffId, juce::Colour (kTextSecond));
        btn.setTooltip (tip);
    };

    configureRailBtn (viewFaceplateBtn, "Stompbox rig faceplate");
    viewFaceplateBtn.onClick = [this] { setMainView (MainView::Faceplate); };
    addAndMakeVisible (viewFaceplateBtn);

    configureRailBtn (viewTapsBtn, "Taps and routing");
    viewTapsBtn.onClick = [this] { setMainView (MainView::TapsAndTape); };
    addAndMakeVisible (viewTapsBtn);

    configureRailBtn (viewToneModBtn, "Tone and modulation");
    viewToneModBtn.onClick = [this] { setMainView (MainView::ToneAndMod); };
    addAndMakeVisible (viewToneModBtn);

    static constexpr std::array<const char*, 4> kEraTips {
        "Ancient era rigs", "Vintage 80s rigs", "Modern era rigs", "Avant-Garde era rigs"
    };
    for (int e = 0; e < 4; ++e)
    {
        auto& btn = eraBtns[static_cast<size_t> (e)];
        configureRailBtn (btn, kEraTips[static_cast<size_t> (e)]);
        btn.onClick = [this, e]
        {
            const auto cats = PedalRigs::getCategoryOrder();
            if (e >= 0 && e < cats.size())
            {
                const auto targetEra = cats[e];
                const int curRig = proc.getActiveRigIndex();
                const int total = proc.getNumPedalRigs();
                int firstInEra = -1;
                int nextInEra = -1;
                for (int r = 0; r < total; ++r)
                {
                    if (proc.getPedalRigCategory (r) == targetEra)
                    {
                        if (firstInEra < 0) firstInEra = r;
                        if (r > curRig && nextInEra < 0) nextInEra = r;
                    }
                }
                const int pick = (curRig >= 0 && proc.getPedalRigCategory (curRig) == targetEra && nextInEra >= 0)
                                     ? nextInEra : firstInEra;
                if (pick >= 0)
                {
                    proc.loadPedalRig (pick);
                    refreshAfterPresetLoaded();
                }
            }
        };
        addChildComponent (btn);
    }

    configureRailBtn (subStripsBtn, "Tap strips view");
    subStripsBtn.onClick = [this]
    {
        routingViewOpen = false;
        setMainView (MainView::TapsAndTape);
    };
    addChildComponent (subStripsBtn);

    configureRailBtn (subTapeLoopBtn, "Endless tape loop");
    subTapeLoopBtn.onClick = [this]
    {
        routingViewOpen = true;
        routingCircularMode = true;
        routingDiagram.setCircularMode (true);
        setMainView (MainView::TapsAndTape);
    };
    addChildComponent (subTapeLoopBtn);

    configureRailBtn (subSchematicBtn, "Signal routing schematic");
    subSchematicBtn.onClick = [this]
    {
        routingViewOpen = true;
        routingCircularMode = false;
        routingDiagram.setCircularMode (false);
        setMainView (MainView::TapsAndTape);
    };
    addChildComponent (subSchematicBtn);

    configureRailBtn (globalInsertsBtn, "Global insert rack");
    globalInsertsBtn.onClick = [this] { showGlobalInsertsCallout(); };
    addChildComponent (globalInsertsBtn);

    static constexpr std::array<const char*, 4> kToneTabTips {
        "Core tone controls", "Tape and space", "Modulation and pitch", "Memory and lab"
    };
    for (int t = 0; t < ToneModView::kNumTabs; ++t)
    {
        auto& btn = toneTabBtns[static_cast<size_t> (t)];
        configureRailBtn (btn, kToneTabTips[static_cast<size_t> (t)]);
        btn.onClick = [this, t] { setToneModTab (t); };
        addChildComponent (btn);
    }

    configureActionButton (removeTapBtn);
    removeTapBtn.setTooltip ("Remove delay tap");
    removeTapBtn.onClick = [this]
    {
        proc.setActiveTapCount (proc.getActiveTapCount() - 1);
        applyDynamicWindowLimits (true);
        resized();
        layoutTaps();
        routingDiagram.refresh();
    };
    addAndMakeVisible (removeTapBtn);

    configureVfdLabel (tapCountLabel, juce::Justification::centred, 11.0f);
    addAndMakeVisible (tapCountLabel);

    configureActionButton (addTapBtn);
    addTapBtn.setTooltip ("Add delay tap");
    addTapBtn.onClick = [this]
    {
        proc.setActiveTapCount (proc.getActiveTapCount() + 1);
        applyDynamicWindowLimits (true);
        resized();
        layoutTaps();
        routingDiagram.refresh();
    };
    addAndMakeVisible (addTapBtn);

    stackVertical = proc.getStackVerticalPref();
    layoutToggleBtn.setShowingRows (stackVertical);
    layoutToggleBtn.setTooltip ("Row or column layout");
    layoutToggleBtn.onClick = [this]
    {
        if (routingViewOpen)
        {
            routingCircularMode = ! routingCircularMode;
            routingDiagram.setCircularMode (routingCircularMode);
            layoutToggleBtn.setRoutingMode (true, routingCircularMode);
            refreshModeRailState();
            return;
        }

        stackVertical = ! stackVertical;
        proc.setStackVerticalPref (stackVertical);
        layoutToggleBtn.setShowingRows (stackVertical);
        for (auto& strip : tapStrips)
            if (strip != nullptr)
                strip->setRowMode (stackVertical);
        applyDynamicWindowLimits (true);
        layoutTaps();
    };
    addAndMakeVisible (layoutToggleBtn);

    configureActionButton (presetBtn);
    presetBtn.getProperties().set ("chickletHasLed", true);
    presetBtn.getProperties().set ("chickletLedColour", static_cast<int> (kAccentGreen));
    presetBtn.getProperties().set ("chickletLedOn", proc.getCurrentProgram() > 0 || proc.isUserPresetActive() || proc.hasActiveRig());
    presetBtn.setColour (juce::TextButton::textColourOffId, juce::Colour (kTextSecond));
    presetBtn.setTooltip ("Factory or user presets");
    presetBtn.onClick = [this] { showPresetMenu(); };
    addAndMakeVisible (presetBtn);

    configureActionButton (scanBtn);
    scanBtn.setTooltip ("Scan audio plugins");
    scanBtn.onClick = [this] { openScannerDialog(); };
    addAndMakeVisible (scanBtn);

    limiterLed.setTooltip ("LIM: Safety limiter");
    addAndMakeVisible (limiterLed);

    ioMeter.setTooltip ("Stereo I/O meter");
    addAndMakeVisible (ioMeter);

    configureActionButton (panicBtn);
    panicBtn.setColour (juce::TextButton::textColourOffId, juce::Colour (kTextPrimary));
    panicBtn.setTooltip ("Clear delay buffers");
    panicBtn.onClick = [this] { proc.panic(); };
    addAndMakeVisible (panicBtn);

    configureActionButton (undoBtn);
    undoBtn.setTooltip ("Undo last edit");
    undoBtn.onClick = [this]
    {
        if (proc.performUndo())
            refreshAfterPresetLoaded();
    };
    addAndMakeVisible (undoBtn);

    configureActionButton (redoBtn);
    redoBtn.setTooltip ("Redo edit");
    redoBtn.onClick = [this]
    {
        if (proc.performRedo())
            refreshAfterPresetLoaded();
    };
    addAndMakeVisible (redoBtn);

    configureActionButton (abCompareBtn);
    abCompareBtn.getProperties().set ("chickletHasLed", true);
    abCompareBtn.getProperties().set ("chickletLedColour", static_cast<int> (kAccentGreen));
    abCompareBtn.getProperties().set ("chickletLedOn", proc.getActiveCompareSlot() == 1);
    abCompareBtn.setTooltip ("Toggle A/B compare");
    abCompareBtn.onClick = [this]
    {
        proc.switchCompareSlot (1 - proc.getActiveCompareSlot());
        refreshAfterPresetLoaded();
    };
    addAndMakeVisible (abCompareBtn);

    configureActionButton (abCopyBtn);
    abCopyBtn.setTooltip ("Copy A/B slot");
    abCopyBtn.onClick = [this]
    {
        proc.copyCompareSlotToOther();
    };
    addAndMakeVisible (abCopyBtn);

    configureActionButton (midiMapBtn);
    midiMapBtn.getProperties().set ("chickletHasLed", true);
    midiMapBtn.getProperties().set ("chickletLedColour", static_cast<int> (kAccentGreen));
    midiMapBtn.getProperties().set ("chickletLedOn", proc.hasMidiMappings());
    midiMapBtn.setTooltip ("MIDI CC mapping");
    midiMapBtn.onClick = [this] { showMidiMapCallout(); };
    addAndMakeVisible (midiMapBtn);

    registerMidiLearnTarget (timeSlider, "timeMs");
    registerMidiLearnTarget (feedbackSlider, "feedback");
    registerMidiLearnTarget (mixSlider, "mix");
    registerMidiLearnTarget (abCompareBtn, "__abToggle");

    setWantsKeyboardFocus (true);

    addChildComponent (toneModView);
    toneModView.buildContent();

    timeline.onOpenTapGui = [this] (int idx) { openTapGuiOrLoadMenu (idx); };
    addAndMakeVisible (timeline);

    routingDiagram.onOpenTapGui = [this] (int idx) { openTapGuiOrLoadMenu (idx); };
    routingDiagram.onOpenGlobalSlot = [this] (int slotIdx)
    {
        if (proc.getGlobalSlot (slotIdx).hasInstance())
            openGlobalHostWindow (slotIdx);
        else
            showGlobalInsertsCallout();
    };
    addChildComponent (routingDiagram);

    addChildComponent (rigFaceplate);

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

    sendLookAndFeelChange();
    rigFaceplate.enforceLabelMetrics();

    constructing = false;
    updateWorkspaceVisibility();
    refreshModeRailState();
    setResizable (true, true);
    applyDynamicWindowLimits (true);
    if (std::abs (uiZoomFactor - 1.0f) > 0.01f)
        AudioProcessorEditor::setScaleFactor (hostScaleFactor * uiZoomFactor);
    startTimerHz (30);
    timerCallback();
}

void MegaDelayEditor::updateLookAndFeelColourScheme()
{
    auto scheme = isUiLightTheme() ? juce::LookAndFeel_V4::getLightColourScheme()
                                   : juce::LookAndFeel_V4::getDarkColourScheme();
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
}

void MegaDelayEditor::setScaleFactor (float newScale)
{
    hostScaleFactor = (std::isfinite (newScale) && newScale > 0.1f) ? newScale : 1.0f;
    AudioProcessorEditor::setScaleFactor (hostScaleFactor * uiZoomFactor);
}

void MegaDelayEditor::applyUiZoom (float zoom, bool persist)
{
    const float clamped = std::isfinite (zoom) ? juce::jlimit (0.75f, 1.5f, zoom) : 1.0f;
    uiZoomFactor = clamped;
    proc.setUiZoomFactor (clamped, persist);
    AudioProcessorEditor::setScaleFactor (hostScaleFactor * uiZoomFactor);
    repaint();
}

void MegaDelayEditor::refreshThemeFromGlobal()
{
    updateLookAndFeelColourScheme();
    refreshThemeColoursRecursive (*this);
    toneModView.refreshThemeColours();
    sendLookAndFeelChange();
    if (scannerWindow != nullptr)
    {
        scannerWindow->setBackgroundColour (juce::Colour (kBgSurface));
        if (auto* content = scannerWindow->getContentComponent())
            refreshThemeColoursRecursive (*content);
        scannerWindow->repaint();
    }
    rigFaceplate.enforceLabelMetrics();
    const int activeTaps = proc.getActiveTapCount();
    for (int i = 0; i < activeTaps; ++i)
        if (auto* strip = tapStrips[static_cast<size_t> (i)].get())
            strip->refreshDynamicState (hostWindows[static_cast<size_t> (i)] != nullptr);
    repaint();
}

void MegaDelayEditor::applyUiTheme (bool lightTheme, bool persist)
{
    setUiLightTheme (lightTheme);
    proc.setLightThemeEnabled (lightTheme, persist);
    for (auto* ed : liveEditors())
    {
        if (ed != nullptr)
            ed->refreshThemeFromGlobal();
    }
}

bool MegaDelayEditor::isUiLightThemeActive() const noexcept
{
    return isUiLightTheme();
}

MegaDelayEditor::~MegaDelayEditor()
{
    juce::PopupMenu::dismissAllActiveMenus();
    stopTimer();
    proc.registerEditorClosed();
    auto& eds = liveEditors();
    eds.erase (std::remove (eds.begin(), eds.end(), this), eds.end());

    toneModView.releaseMomentarySwitches();
    rigFaceplate.releaseMomentarySwitches();
    activeFileChooser.reset();
    closeScannerDialog();
    closeAllHostWindows();

    for (int i = getNumChildComponents() - 1; i >= 0; --i)
    {
        if (auto* callout = dynamic_cast<juce::CallOutBox*> (getChildComponent (i)))
        {
            for (int c = 0; c < callout->getNumChildComponents(); ++c)
            {
                auto* child = callout->getChildComponent (c);
                if (auto* owned = dynamic_cast<EditorOwnedCallout*> (child))
                    owned->detachFromProcessor();
                if (child != nullptr)
                    child->setLookAndFeel (nullptr);
            }

            callout->setLookAndFeel (nullptr);
            callout->exitModalState (0);
            callout->setVisible (false);
            removeChildComponent (callout);
        }
    }

    lookAndFeel.setProcessor (nullptr);
    setLookAndFeel (nullptr);
}

void MegaDelayEditor::updateWorkspaceVisibility()
{
    const bool inFaceplate = (currentView == MainView::Faceplate);
    const bool inTaps      = (currentView == MainView::TapsAndTape);
    const bool inTone      = (currentView == MainView::ToneAndMod);

    rigFaceplate.setVisible (inFaceplate);
    toneModView.setVisible (inTone);
    routingDiagram.setVisible (inTaps && routingViewOpen);
    timeline.setVisible (inTaps && ! routingViewOpen);
    tapViewport.setVisible (inTaps && ! routingViewOpen);

    for (auto& b : eraBtns)
        b.setVisible (inFaceplate);

    subStripsBtn.setVisible (inTaps);
    subTapeLoopBtn.setVisible (inTaps);
    subSchematicBtn.setVisible (inTaps);
    globalInsertsBtn.setVisible (inTaps);

    for (auto& b : toneTabBtns)
        b.setVisible (inTone);

    layoutToggleBtn.setRoutingMode (inTaps && routingViewOpen, routingCircularMode);
    layoutToggleBtn.setTooltip ((inTaps && routingViewOpen) ? "Schematic or tape loop" : "Row or column layout");
}

void MegaDelayEditor::refreshModeRailState()
{
    auto stylePrimary = [] (juce::TextButton& btn, bool selected, bool ledOn)
    {
        const bool nextLed = ledOn || selected;
        const auto nextTxtCol = juce::Colour (selected ? kAccentGreen : kTextSecond);
        const auto nextBgCol  = juce::Colour (selected ? kBgControlHi : kBgControl);
        bool changed = false;
        if (btn.getToggleState() != selected)
        {
            btn.setToggleState (selected, juce::dontSendNotification);
            changed = true;
        }
        if (static_cast<bool> (btn.getProperties()["chickletLedOn"]) != nextLed)
        {
            btn.getProperties().set ("chickletLedOn", nextLed);
            changed = true;
        }
        if (btn.findColour (juce::TextButton::textColourOffId) != nextTxtCol)
        {
            btn.setColour (juce::TextButton::textColourOffId, nextTxtCol);
            changed = true;
        }
        if (btn.findColour (juce::TextButton::buttonColourId) != nextBgCol)
        {
            btn.setColour (juce::TextButton::buttonColourId, nextBgCol);
            changed = true;
        }
        if (changed)
            btn.repaint();
    };

    bool anyHostedPlugin = proc.hasActiveGlobalInserts();
    if (! anyHostedPlugin)
    {
        const int active = proc.getActiveTapCount();
        for (int i = 0; i < active; ++i)
            if (proc.getSlot (i).hasInstance()) { anyHostedPlugin = true; break; }
    }

    stylePrimary (viewFaceplateBtn, currentView == MainView::Faceplate, false);
    stylePrimary (viewTapsBtn,      currentView == MainView::TapsAndTape, anyHostedPlugin);
    stylePrimary (viewToneModBtn,   currentView == MainView::ToneAndMod, toneModView.isAnyStageActiveInDsp());

    if (currentView == MainView::Faceplate)
    {
        const auto curEra = proc.getActiveRigCategory();
        const auto cats = PedalRigs::getCategoryOrder();
        for (int e = 0; e < 4; ++e)
        {
            const bool activeEra = (e < cats.size() && cats[e] == curEra);
            stylePrimary (eraBtns[static_cast<size_t> (e)], activeEra, activeEra);
        }
    }
    else if (currentView == MainView::TapsAndTape)
    {
        stylePrimary (subStripsBtn,    ! routingViewOpen, false);
        stylePrimary (subTapeLoopBtn,  routingViewOpen && routingCircularMode, false);
        stylePrimary (subSchematicBtn, routingViewOpen && ! routingCircularMode, false);
        const bool insLit = proc.hasActiveGlobalInserts();
        const auto insCol = juce::Colour (insLit ? kAccentGreen : kTextSecond);
        bool insChanged = false;
        if (static_cast<bool> (globalInsertsBtn.getProperties()["chickletLedOn"]) != insLit)
        {
            globalInsertsBtn.getProperties().set ("chickletLedOn", insLit);
            insChanged = true;
        }
        if (globalInsertsBtn.findColour (juce::TextButton::textColourOffId) != insCol)
        {
            globalInsertsBtn.setColour (juce::TextButton::textColourOffId, insCol);
            insChanged = true;
        }
        if (insChanged)
            globalInsertsBtn.repaint();
    }
    else if (currentView == MainView::ToneAndMod)
    {
        const int curTab = toneModView.getActiveTab();
        for (int t = 0; t < ToneModView::kNumTabs; ++t)
            stylePrimary (toneTabBtns[static_cast<size_t> (t)], curTab == t, toneModView.isTabActiveInDsp (t));
    }

    lastRailStateRev = proc.getStateRevision();
    lastRailRigVer   = proc.getRigVersion();
    lastRailViewKey  = (static_cast<int> (currentView) << 8)
                     | (routingViewOpen ? 0x20 : 0)
                     | (routingCircularMode ? 0x10 : 0)
                     | (toneModView.getActiveTab() & 0x0f);
}

void MegaDelayEditor::setMainView (MainView view)
{
    if (view == MainView::Faceplate && ! proc.hasActiveRig())
        proc.loadPedalRig (0);

    const MainView prev = currentView;
    currentView = view;

    if (prev == MainView::Faceplate && view != MainView::Faceplate)
        rigFaceplate.releaseMomentarySwitches();
    if (prev == MainView::ToneAndMod && view != MainView::ToneAndMod)
        toneModView.releaseMomentarySwitches();

    if (currentView == MainView::Faceplate)
        rigFaceplate.syncFromProcessor();
    else if (currentView == MainView::ToneAndMod)
        toneModView.refreshLiveState();
    else if (currentView == MainView::TapsAndTape && ! routingViewOpen)
    {
        const int activeTaps = proc.getActiveTapCount();
        for (int i = 0; i < activeTaps; ++i)
            if (auto* strip = tapStrips[static_cast<size_t> (i)].get())
                strip->refreshDynamicState (hostWindows[static_cast<size_t> (i)] != nullptr);
    }

    routingDiagram.setCircularMode (routingCircularMode);
    updateWorkspaceVisibility();
    refreshModeRailState();
    applyDynamicWindowLimits (true);
    resized();
    if (currentView == MainView::TapsAndTape && ! routingViewOpen)
        layoutTaps();
    repaint();
}

void MegaDelayEditor::setToneModTab (int tabIndex)
{
    toneModView.setActiveTab (tabIndex);
    if (currentView != MainView::ToneAndMod)
        setMainView (MainView::ToneAndMod);
    else
        refreshModeRailState();
}

void MegaDelayEditor::toggleRoutingView()
{
    if (currentView != MainView::TapsAndTape)
    {
        routingViewOpen = true;
        setMainView (MainView::TapsAndTape);
        return;
    }

    routingViewOpen = ! routingViewOpen;
    setMainView (MainView::TapsAndTape);
}

void MegaDelayEditor::setRigViewVisible (bool visible)
{
    if (visible)
        setMainView (MainView::Faceplate);
    else if (currentView == MainView::Faceplate)
        setMainView (MainView::TapsAndTape);
}

void MegaDelayEditor::toggleRigView()
{
    setRigViewVisible (currentView != MainView::Faceplate);
}

void MegaDelayEditor::toggleVoiceDrawer()
{
    if (currentView == MainView::ToneAndMod)
        setMainView (MainView::TapsAndTape);
    else
        setMainView (MainView::ToneAndMod);
}

int MegaDelayEditor::getTopBarHeight() const noexcept
{
    return (getWidth() > 0 && getWidth() < 1086) ? 104 : 76;
}

void MegaDelayEditor::onTapFxExpansionChanged()
{
    applyDynamicWindowLimits (true);
    resized();
    layoutTaps();
}

void MegaDelayEditor::updateTapStripDragReorder (int fromIndex, juce::Point<float> posInTapContainer)
{
    const int activeTaps = juce::jlimit (kMinTaps, kNumTaps, proc.getActiveTapCount());
    if (fromIndex < 0 || fromIndex >= activeTaps)
        return;

    int targetIdx = fromIndex;
    float bestDist = 1.0e9f;
    for (int i = 0; i < activeTaps; ++i)
    {
        if (const auto* strip = tapStrips[static_cast<size_t> (i)].get())
        {
            const auto b = strip->getBounds().toFloat();
            const float d = stackVertical ? std::abs (posInTapContainer.y - b.getCentreY())
                                          : std::abs (posInTapContainer.x - b.getCentreX());
            if (d < bestDist)
            {
                bestDist = d;
                targetIdx = i;
            }
        }
    }

    if (dragReorderFromIndex != fromIndex || dragReorderTargetIndex != targetIdx)
    {
        dragReorderFromIndex = fromIndex;
        dragReorderTargetIndex = targetIdx;
        for (int i = 0; i < activeTaps; ++i)
            if (auto* strip = tapStrips[static_cast<size_t> (i)].get())
                strip->repaint();
    }
}

void MegaDelayEditor::commitTapStripDragReorder()
{
    const int fromIdx = dragReorderFromIndex;
    const int toIdx = dragReorderTargetIndex;
    cancelTapStripDragReorder();

    const int activeTaps = proc.getActiveTapCount();
    if (fromIdx >= 0 && toIdx >= 0 && fromIdx != toIdx && fromIdx < activeTaps && toIdx < activeTaps)
    {
        proc.moveTapStrip (fromIdx, toIdx);
        refreshAfterPresetLoaded();
    }
}

void MegaDelayEditor::cancelTapStripDragReorder()
{
    const bool hadDrag = (dragReorderFromIndex >= 0 || dragReorderTargetIndex >= 0);
    dragReorderFromIndex = -1;
    dragReorderTargetIndex = -1;
    if (hadDrag)
    {
        const int activeTaps = juce::jlimit (kMinTaps, kNumTaps, proc.getActiveTapCount());
        for (int i = 0; i < activeTaps; ++i)
            if (auto* strip = tapStrips[static_cast<size_t> (i)].get())
                strip->repaint();
    }
}

void MegaDelayEditor::applyDynamicWindowLimits (bool snapToIdealSize)
{
    if (updatingWindowLimits)
        return;

    const juce::ScopedValueSetter<bool> guard (updatingWindowLimits, true);
    const int activeTaps = proc.getActiveTapCount();
    closeOutOfRangeHostWindows (activeTaps);
    lastDisplayedTaps = activeTaps;

    const int prevW = getWidth();
    const int prevH = getHeight();

    const int railExtraH = getModeRailHeight() + 6;

    if (currentView == MainView::Faceplate)
    {
        const int minW = 940;
        const int maxW = 1480;
        const int minH = 420 + railExtraH;
        const int maxH = 540 + railExtraH;

        setResizeLimits (minW, minH, maxW, maxH);

        const int targetW = juce::jlimit (minW, maxW, prevW >= minW ? juce::jmin (prevW, 1180) : 1080);
        const int idealH = 446 + railExtraH;
        const int targetH = snapToIdealSize ? idealH : juce::jlimit (minH, maxH, prevH >= minH ? prevH : idealH);
        setSize (targetW, targetH);
        return;
    }

    if (currentView == MainView::ToneAndMod)
    {
        const int minW = 960;
        const int maxW = 1920;
        const int minH = 540;
        const int maxH = 1100;

        setResizeLimits (minW, minH, maxW, maxH);

        const int targetW = juce::jlimit (minW, maxW, prevW >= minW ? prevW : 1240);
        const int idealH = 668;
        const int targetH = snapToIdealSize ? idealH : juce::jlimit (minH, maxH, prevH >= minH ? prevH : idealH);
        setSize (targetW, targetH);
        return;
    }

    if (routingViewOpen)
    {
        const int minW = 980;
        const int maxW = 1920;
        const int minH = 520 + railExtraH;
        const int maxH = 1100;

        setResizeLimits (minW, minH, maxW, maxH);

        const int targetW = juce::jlimit (minW, maxW, prevW >= minW ? prevW : 1240);
        const int idealH = juce::jlimit (minH, 790, 560 + railExtraH + juce::jmax (0, activeTaps - 6) * 14);
        const int targetH = snapToIdealSize ? juce::jmax (prevH, idealH)
                                            : juce::jlimit (minH, maxH, prevH >= minH ? prevH : idealH);
        setSize (targetW, targetH);
        return;
    }

    constexpr int gap = 4;
    const int drawerExtraH = railExtraH;

    int numFxExpanded = 0;
    for (int i = 0; i < activeTaps; ++i)
        if (const auto* strip = tapStrips[static_cast<size_t> (i)].get())
            if (strip->isFxExpanded())
                ++numFxExpanded;

    if (stackVertical)
    {
        const int kChromeH = 220 + drawerExtraH;
        constexpr int kMinRowH = 48;
        constexpr int kIdealRowH = 52;
        constexpr int kMaxRowH = 58;
        const int fxRowsExtra = numFxExpanded * 28;

        const int visibleCap = juce::jmin (activeTaps, 8);
        const int minRowsH = visibleCap * kMinRowH + (visibleCap - 1) * gap + juce::jmin (fxRowsExtra, 84);
        const int idealRowsH = activeTaps * kIdealRowH + (activeTaps - 1) * gap + fxRowsExtra;
        const int maxRowsH = activeTaps * kMaxRowH + (activeTaps - 1) * gap + fxRowsExtra;

        const int minW = 1108;
        const int maxW = 1920;
        const int minH = juce::jlimit (316, 680, kChromeH + minRowsH);
        const int maxH = juce::jlimit (minH, 1200, kChromeH + maxRowsH);

        setResizeLimits (minW, minH, maxW, maxH);

        const int targetW = juce::jlimit (minW, maxW, prevW >= minW ? prevW : 1240);
        const int idealH = juce::jlimit (minH, juce::jmin (maxH, 960), kChromeH + idealRowsH);
        const int targetH = snapToIdealSize ? idealH : juce::jlimit (minH, maxH, prevH > 0 ? prevH : idealH);
        setSize (targetW, targetH);
    }
    else
    {
        constexpr int kMinColW = 132;
        constexpr int kIdealColW = 148;
        constexpr int kMaxColW = 280;

        const int visibleCap = juce::jmin (activeTaps, 6);
        const int minColsW = visibleCap * kMinColW + (visibleCap - 1) * gap;
        const int idealColsW = activeTaps * kIdealColW + (activeTaps - 1) * gap;
        const int maxColsW = activeTaps * kMaxColW + (activeTaps - 1) * gap;
        const int fxColExtraH = numFxExpanded > 0 ? 136 : 0;

        const int minW = juce::jlimit (580, 960, 24 + minColsW);
        const int maxW = juce::jlimit (minW, 1920, 24 + maxColsW);
        const int minH = 620 + drawerExtraH + fxColExtraH;
        const int maxH = 1120 + drawerExtraH;

        setResizeLimits (minW, minH, maxW, maxH);

        const int idealW = juce::jlimit (minW, juce::jmin (maxW, 1560), 24 + idealColsW);
        const int idealH = juce::jlimit (minH, maxH, 680 + drawerExtraH + fxColExtraH);
        const int targetW = snapToIdealSize ? idealW : juce::jlimit (minW, maxW, prevW > 0 ? prevW : idealW);
        const int targetH = snapToIdealSize ? idealH : juce::jlimit (minH, maxH, prevH >= minH ? prevH : idealH);
        setSize (targetW, targetH);
    }
}

void MegaDelayEditor::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colour (kBgWindow));

    const auto topBar = juce::Rectangle<float> (12.0f, 12.0f, static_cast<float> (getWidth() - 24), static_cast<float> (getTopBarHeight()));

    // Stamped 80s top control faceplate + classic inset silkscreen pinstripe frame
    g.setColour (juce::Colour (kChassisSeam));
    g.fillRoundedRectangle (topBar, 2.0f);
    const auto face = topBar.reduced (1.0f);
    g.setColour (juce::Colour (kBgSurface));
    g.fillRoundedRectangle (face, 1.5f);
    g.setColour (juce::Colour (kSilkPinstripe));
    g.drawRoundedRectangle (face.reduced (2.5f), 1.0f, 1.0f);

    if (getTopBarHeight() <= 80)
    {
        const float divTop = face.getY() + 8.0f;
        const float divBot = face.getBottom() - 8.0f;
        g.setColour (juce::Colour (kBorderHair));

        if (brandBadge.getRight() > 0 && timeLabel.getX() > brandBadge.getRight())
            g.drawVerticalLine ((brandBadge.getRight() + timeLabel.getX()) / 2, divTop, divBot);
        if (mixSlider.getRight() > 0 && serialModeBtn.getX() > mixSlider.getRight())
            g.drawVerticalLine ((mixSlider.getRight() + serialModeBtn.getX()) / 2, divTop, divBot);
        if (layoutToggleBtn.getRight() > 0 && presetBtn.getX() > layoutToggleBtn.getRight())
            g.drawVerticalLine ((layoutToggleBtn.getRight() + presetBtn.getX()) / 2, divTop, divBot);
    }
    else
    {
        const float midY = face.getY() + 51.0f;
        g.setColour (juce::Colour (kBorderHair));
        g.drawHorizontalLine (juce::roundToInt (midY), face.getX() + 8.0f, face.getRight() - 8.0f);
        if (brandBadge.getRight() > 0 && timeLabel.getX() > brandBadge.getRight())
            g.drawVerticalLine ((brandBadge.getRight() + timeLabel.getX()) / 2, face.getY() + 7.0f, midY - 4.0f);
    }

    // Recessed brushed chassis rail for 3-View navigation & context sub-controls
    if (! modeRailRect.isEmpty())
    {
        const auto rf = modeRailRect.toFloat();
        g.setColour (juce::Colour (kChassisSeam));
        g.fillRoundedRectangle (rf, 2.0f);
        g.setColour (juce::Colour (kBgSurface));
        g.fillRoundedRectangle (rf.reduced (1.0f), 1.5f);
        g.setColour (juce::Colour (kBorderHair));
        g.drawRoundedRectangle (rf.reduced (0.5f), 2.0f, 1.0f);
    }
}

void MegaDelayEditor::resized()
{
    if (constructing || getWidth() <= 0 || getHeight() <= 0)
        return;

    auto area = getLocalBounds().reduced (12);
    if (area.getWidth() <= 0 || area.getHeight() <= 0)
        return;
    const int topH = getTopBarHeight();
    auto topBar = area.removeFromTop (topH).reduced (10, 8);

    if (topH > 80)
    {
        // Compact 2-row Top Bar for narrow Column-mode / compact windows (down to 580 px)
        auto row1 = topBar.removeFromTop (48);
        topBar.removeFromTop (6);
        auto row2 = topBar;

        auto row1Right = row1.removeFromRight (128);
        auto r1Top = row1Right.removeFromTop (22);
        row1Right.removeFromTop (4);
        auto r1Bot = row1Right;

        panicBtn.setBounds (r1Top.removeFromRight (46));
        r1Top.removeFromRight (3);
        limiterLed.setBounds (r1Top.removeFromRight (35));
        r1Top.removeFromRight (4);
        abCompareBtn.setBounds (r1Top.removeFromRight (40));

        midiMapBtn.setBounds (r1Bot.removeFromRight (40));
        r1Bot.removeFromRight (2);
        abCopyBtn.setBounds (r1Bot.removeFromRight (34));
        r1Bot.removeFromRight (2);
        redoBtn.setBounds (r1Bot.removeFromRight (24));
        r1Bot.removeFromRight (2);
        undoBtn.setBounds (r1Bot.removeFromRight (24));
        row1.removeFromRight (6);

        row1.removeFromLeft (4);
        auto brandCol = row1.removeFromLeft (132);
        brandBadge.setBounds (brandCol);
        row1.removeFromLeft (14);

        const int sliderAvail = juce::jmax (228, row1.getWidth() - 12);
        const int timeW1 = (sliderAvail * 40) / 100;
        const int fbW1   = (sliderAvail * 30) / 100;
        auto timeCol = row1.removeFromLeft (timeW1);
        timeLabel.setBounds (timeCol.removeFromTop (15));
        timeSlider.setBounds (timeCol.removeFromTop (24));
        row1.removeFromLeft (6);

        auto fbCol = row1.removeFromLeft (fbW1);
        feedbackLabel.setBounds (fbCol.removeFromTop (15));
        feedbackSlider.setBounds (fbCol.removeFromTop (24));
        row1.removeFromLeft (6);

        auto mixCol = row1;
        mixLabel.setBounds (mixCol.removeFromTop (15));
        mixSlider.setBounds (mixCol.removeFromTop (24));

        ioMeter.setBounds (row2.removeFromRight (24).withSizeKeepingCentre (24, 28));
        row2.removeFromRight (3);
        scanBtn.setBounds (row2.removeFromRight (54).withSizeKeepingCentre (54, 28));
        row2.removeFromRight (3);
        presetBtn.setBounds (row2.removeFromRight (46).withSizeKeepingCentre (46, 28));

        serialModeBtn.setBounds (row2.removeFromLeft (54).withSizeKeepingCentre (54, 28));
        row2.removeFromLeft (3);
        killDryBtn.setBounds (row2.removeFromLeft (50).withSizeKeepingCentre (50, 28));
        row2.removeFromLeft (3);
        trailsBtn.setBounds (row2.removeFromLeft (42).withSizeKeepingCentre (42, 28));
        row2.removeFromLeft (4);
        fbTapLabel.setBounds (row2.removeFromLeft (42).withSizeKeepingCentre (42, 24));
        row2.removeFromLeft (2);
        fbSourceBtn.setBounds (row2.removeFromLeft (34).withSizeKeepingCentre (34, 28));
        row2.removeFromLeft (5);
        removeTapBtn.setBounds (row2.removeFromLeft (21).withSizeKeepingCentre (21, 26));
        tapCountLabel.setBounds (row2.removeFromLeft (44).withSizeKeepingCentre (44, 26));
        addTapBtn.setBounds (row2.removeFromLeft (21).withSizeKeepingCentre (21, 26));
        row2.removeFromLeft (4);
        layoutToggleBtn.setBounds (row2.removeFromLeft (28).withSizeKeepingCentre (28, 28));
    }
    else
    {
        ioMeter.setBounds (topBar.removeFromRight (32));
        topBar.removeFromRight (5);

        auto rightBay = topBar.removeFromRight (197);
        auto rtTop = rightBay.removeFromTop (28);
        rightBay.removeFromTop (4);
        auto rtBot = rightBay;

        panicBtn.setBounds (rtTop.removeFromRight (46));
        rtTop.removeFromRight (4);
        limiterLed.setBounds (rtTop.removeFromRight (35));
        rtTop.removeFromRight (4);
        scanBtn.setBounds (rtTop.removeFromRight (54));
        rtTop.removeFromRight (4);
        presetBtn.setBounds (rtTop.removeFromRight (50));

        midiMapBtn.setBounds (rtBot.removeFromRight (48));
        rtBot.removeFromRight (3);
        abCopyBtn.setBounds (rtBot.removeFromRight (40));
        rtBot.removeFromRight (3);
        abCompareBtn.setBounds (rtBot.removeFromRight (40));
        rtBot.removeFromRight (3);
        redoBtn.setBounds (rtBot.removeFromRight (28));
        rtBot.removeFromRight (3);
        undoBtn.setBounds (rtBot.removeFromRight (28));

        topBar.removeFromRight (4);

        topBar.removeFromLeft (4);
        auto brandCol = topBar.removeFromLeft (128);
        brandBadge.setBounds (brandCol);
        topBar.removeFromLeft (19);

        // Exact sum of fixed buttons & gaps after sliders = 364 px (44 px freed by Mode Rail goes straight to sliders!)
        constexpr int kFixedButtonsW = 6 + 6 + 6 + 52 + 3 + 48 + 3 + 40 + 4 + 40 + 2 + 32 + 5 + (20 + 42 + 20) + 4 + 27 + 2;
        const int flexAvail = juce::jmax (248, topBar.getWidth() - kFixedButtonsW);
        const int timeW = juce::jlimit (100, 210, (flexAvail * 38) / 100);
        const int fbW   = juce::jlimit (84, 178, (flexAvail * 31) / 100);
        const int mixW  = juce::jlimit (80, 172, flexAvail - timeW - fbW);

        auto timeCol = topBar.removeFromLeft (timeW);
        timeLabel.setBounds (timeCol.removeFromTop (16));
        timeSlider.setBounds (timeCol);

        topBar.removeFromLeft (6);
        auto fbCol = topBar.removeFromLeft (fbW);
        feedbackLabel.setBounds (fbCol.removeFromTop (16));
        feedbackSlider.setBounds (fbCol);

        topBar.removeFromLeft (6);
        auto mixCol = topBar.removeFromLeft (mixW);
        mixLabel.setBounds (mixCol.removeFromTop (16));
        mixSlider.setBounds (mixCol);

        topBar.removeFromLeft (6);
        serialModeBtn.setBounds (topBar.removeFromLeft (52).withSizeKeepingCentre (52, 30));
        topBar.removeFromLeft (3);
        killDryBtn.setBounds (topBar.removeFromLeft (48).withSizeKeepingCentre (48, 30));
        topBar.removeFromLeft (3);
        trailsBtn.setBounds (topBar.removeFromLeft (40).withSizeKeepingCentre (40, 30));
        topBar.removeFromLeft (4);
        fbTapLabel.setBounds (topBar.removeFromLeft (40).withSizeKeepingCentre (40, 26));
        topBar.removeFromLeft (2);
        fbSourceBtn.setBounds (topBar.removeFromLeft (32).withSizeKeepingCentre (32, 30));

        topBar.removeFromLeft (5);
        removeTapBtn.setBounds (topBar.removeFromLeft (20).withSizeKeepingCentre (20, 28));
        tapCountLabel.setBounds (topBar.removeFromLeft (42).withSizeKeepingCentre (42, 28));
        addTapBtn.setBounds (topBar.removeFromLeft (20).withSizeKeepingCentre (20, 28));

        topBar.removeFromLeft (4);
        layoutToggleBtn.setBounds (topBar.removeFromLeft (27).withSizeKeepingCentre (27, 30));
    }

    // 3-View Navigation Rail + context sub-controls (responsive down to 580 px Cols minW)
    area.removeFromTop (6);
    modeRailRect = area.removeFromTop (getModeRailHeight());
    auto rail = modeRailRect.reduced (6, 3);
    const bool compactRail = rail.getWidth() < 640;
    const int railGap = compactRail ? 3 : 4;

    viewFaceplateBtn.setBounds (rail.removeFromLeft (compactRail ? 72 : 86));
    rail.removeFromLeft (railGap);
    viewTapsBtn.setBounds (rail.removeFromLeft (compactRail ? 84 : 98));
    rail.removeFromLeft (railGap);
    viewToneModBtn.setBounds (rail.removeFromLeft (compactRail ? 82 : 98));

    if (currentView == MainView::Faceplate)
    {
        const int eraWidths[4] { compactRail ? 56 : 72, compactRail ? 76 : 88, compactRail ? 56 : 70, compactRail ? 80 : 92 };
        for (int e = 3; e >= 0; --e)
        {
            eraBtns[static_cast<size_t> (e)].setBounds (rail.removeFromRight (eraWidths[e]));
            if (e > 0) rail.removeFromRight (railGap);
        }
    }
    else if (currentView == MainView::TapsAndTape)
    {
        globalInsertsBtn.setBounds (rail.removeFromRight (compactRail ? 56 : 72));
        rail.removeFromRight (compactRail ? 6 : 10);
        subSchematicBtn.setBounds (rail.removeFromRight (compactRail ? 68 : 80));
        rail.removeFromRight (railGap);
        subTapeLoopBtn.setBounds (rail.removeFromRight (compactRail ? 68 : 80));
        rail.removeFromRight (railGap);
        subStripsBtn.setBounds (rail.removeFromRight (compactRail ? 48 : 64));
    }
    else if (currentView == MainView::ToneAndMod)
    {
        const int tabWidths[4] { compactRail ? 44 : 64, compactRail ? 80 : 96, compactRail ? 76 : 92, compactRail ? 84 : 98 };
        for (int t = ToneModView::kNumTabs - 1; t >= 0; --t)
        {
            toneTabBtns[static_cast<size_t> (t)].setBounds (rail.removeFromRight (tabWidths[t]));
            if (t > 0) rail.removeFromRight (railGap);
        }
    }

    area.removeFromTop (6);
    if (currentView == MainView::Faceplate)
    {
        rigFaceplate.setBounds (area);
        return;
    }

    if (currentView == MainView::ToneAndMod)
    {
        toneModView.setBounds (area);
        return;
    }

    if (routingViewOpen)
    {
        routingDiagram.setBounds (area);
        return;
    }

    timeline.setBounds (area.removeFromTop (104));

    area.removeFromTop (8);
    tapViewport.setBounds (area);
    layoutTaps();
}

void MegaDelayEditor::layoutTaps()
{
    if (constructing)
        return;

    const int activeTaps = juce::jlimit (kMinTaps, kNumTaps, proc.getActiveTapCount());
    const auto vpBounds = tapViewport.getLocalBounds();
    if (vpBounds.getWidth() <= 0 || vpBounds.getHeight() <= 0)
        return;

    int numFxExpanded = 0;
    for (int i = 0; i < activeTaps; ++i)
        if (const auto* strip = tapStrips[static_cast<size_t> (i)].get())
            if (strip->isFxExpanded())
                ++numFxExpanded;

    constexpr int gap = 4;
    if (stackVertical)
    {
        constexpr int kMinRowH = 48;
        constexpr int kMaxRowH = 58;
        const int fxExtraTotal = numFxExpanded * 28;
        const int availH = vpBounds.getHeight();
        const int naturalRowH = (availH - fxExtraTotal - gap * (activeTaps - 1)) / activeTaps;
        const int rowH = juce::jlimit (kMinRowH, kMaxRowH, naturalRowH);
        const int totalH = activeTaps * rowH + fxExtraTotal + gap * (activeTaps - 1);
        const int scrollW = totalH > availH ? tapViewport.getScrollBarThickness() : 0;
        const int contentW = juce::jmax (1020, vpBounds.getWidth() - scrollW);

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
                    const int h = rowH + (strip->isFxExpanded() ? 28 : 0);
                    strip->setBounds (0, y, contentW, h);
                    y += h + gap;
                }
            }
        }
    }
    else
    {
        constexpr int kMinColW = 132;
        constexpr int kMaxColW = 280;
        const int availW = vpBounds.getWidth();
        const int naturalColW = (availW - gap * (activeTaps - 1)) / activeTaps;
        const int colW = juce::jlimit (kMinColW, kMaxColW, naturalColW);
        const int totalW = activeTaps * colW + gap * (activeTaps - 1);
        const int scrollH = totalW > availW ? tapViewport.getScrollBarThickness() : 0;
        const int minContentH = numFxExpanded > 0 ? 512 : 356;
        const int contentH = juce::jmax (minContentH, vpBounds.getHeight() - scrollH);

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
    const bool firstTick = (lastTopBarActiveTaps < 0);
    const uint64_t stateRev = proc.getStateRevision();
    const uint64_t rigVer = proc.getRigVersion();
    const bool stateChanged = firstTick || (stateRev != lastTopBarStateRev) || (rigVer != lastTopBarRigVer);

    if (stateChanged)
    {
        lastTopBarStateRev = stateRev;
        lastTopBarRigVer = rigVer;

        const bool allSerial = proc.areAllActiveTapsSerial();
        const juce::String serialTxt = allSerial ? "Serial" : "Parallel";
        if (serialModeBtn.getButtonText() != serialTxt)
            serialModeBtn.setButtonText (serialTxt);
        const bool prevLed = static_cast<bool> (serialModeBtn.getProperties()["chickletLedOn"]);
        if (prevLed != allSerial)
        {
            serialModeBtn.getProperties().set ("chickletLedOn", allSerial);
            serialModeBtn.repaint();
        }

        const bool fbAll = proc.isFeedbackAllTaps();
        const juce::String fbTxt = fbAll ? "All" : "Last";
        if (fbSourceBtn.getButtonText() != fbTxt)
            fbSourceBtn.setButtonText (fbTxt);
        const bool prevFbLed = static_cast<bool> (fbSourceBtn.getProperties()["chickletLedOn"]);
        if (prevFbLed != fbAll)
        {
            fbSourceBtn.getProperties().set ("chickletLedOn", fbAll);
            fbSourceBtn.repaint();
        }

        const bool presetLed = proc.getCurrentProgram() > 0 || proc.isUserPresetActive() || proc.hasActiveRig();
        if (static_cast<bool> (presetBtn.getProperties()["chickletLedOn"]) != presetLed)
        {
            presetBtn.getProperties().set ("chickletLedOn", presetLed);
            presetBtn.repaint();
        }

        const int cmpSlot = proc.getActiveCompareSlot();
        const juce::String cmpTxt = (cmpSlot == 1) ? "B" : "A";
        if (abCompareBtn.getButtonText() != cmpTxt)
            abCompareBtn.setButtonText (cmpTxt);
        if (static_cast<bool> (abCompareBtn.getProperties()["chickletLedOn"]) != (cmpSlot == 1))
        {
            abCompareBtn.getProperties().set ("chickletLedOn", cmpSlot == 1);
            abCompareBtn.repaint();
        }
        const juce::String copyTxt = (cmpSlot == 1) ? "B>A" : "A>B";
        if (abCopyBtn.getButtonText() != copyTxt)
            abCopyBtn.setButtonText (copyTxt);
    }

    const bool canU = proc.canUndo();
    const bool canR = proc.canRedo();
    if (firstTick || canU != lastTopBarCanUndo)
    {
        lastTopBarCanUndo = canU;
        undoBtn.setEnabled (canU);
    }
    if (firstTick || canR != lastTopBarCanRedo)
    {
        lastTopBarCanRedo = canR;
        redoBtn.setEnabled (canR);
    }

    const uint64_t midiVer = proc.getMidiMapVersion();
    if (firstTick || midiVer != lastTopBarMidiVer)
    {
        lastTopBarMidiVer = midiVer;
        lastTopBarHasMidiMaps = proc.hasMidiMappings();
    }
    const bool midiLearning = proc.isMidiLearning();
    const bool midiLit = midiLearning || lastTopBarHasMidiMaps;
    const int midiLedCol = static_cast<int> (midiLearning ? kSoloAmber : kAccentGreen);
    if (static_cast<bool> (midiMapBtn.getProperties()["chickletLedOn"]) != midiLit
        || static_cast<int> (midiMapBtn.getProperties()["chickletLedColour"]) != midiLedCol)
    {
        midiMapBtn.getProperties().set ("chickletLedOn", midiLit);
        midiMapBtn.getProperties().set ("chickletLedColour", midiLedCol);
        midiMapBtn.repaint();
    }

    if (currentView == MainView::ToneAndMod)
        toneModView.refreshLiveState();

    const int curRailViewKey = (static_cast<int> (currentView) << 8)
                             | (routingViewOpen ? 0x20 : 0)
                             | (routingCircularMode ? 0x10 : 0)
                             | (toneModView.getActiveTab() & 0x0f);
    if (firstTick || stateRev != lastRailStateRev || rigVer != lastRailRigVer || curRailViewKey != lastRailViewKey)
        refreshModeRailState();

    const bool prefVertical = proc.getStackVerticalPref();
    if (prefVertical != stackVertical)
    {
        stackVertical = prefVertical;
        layoutToggleBtn.setShowingRows (stackVertical);
        for (auto& strip : tapStrips)
            if (strip != nullptr)
                strip->setRowMode (stackVertical);
        applyDynamicWindowLimits (true);
        layoutTaps();
    }

    const int activeTaps = proc.getActiveTapCount();
    if (activeTaps != lastTopBarActiveTaps)
    {
        lastTopBarActiveTaps = activeTaps;
        tapCountLabel.setText (juce::String (activeTaps) + " Taps", juce::dontSendNotification);
        removeTapBtn.setEnabled (activeTaps > kMinTaps);
        addTapBtn.setEnabled (activeTaps < kMaxTaps);
    }

    const bool autoScanning = proc.isAutoScanning();
    if (firstTick || autoScanning != lastTopBarAutoScanning)
    {
        lastTopBarAutoScanning = autoScanning;
        scanBtn.setButtonText (autoScanning ? "Plugins..." : "Plugins");
    }

    if (activeTaps != lastDisplayedTaps)
    {
        closeOutOfRangeHostWindows (activeTaps);
        applyDynamicWindowLimits (true);
        layoutTaps();
    }

    limiterLed.updateGainReduction (proc.consumeGainReductionDb());
    {
        const auto inPk = proc.consumeInputPeaksLinear();
        const auto outPk = proc.consumeOutputPeaksLinear();
        ioMeter.updatePeaks (inPk.first, inPk.second, outPk.first, outPk.second);
    }

    const uint64_t clapModRev = proc.getClapModRevision();
    const uint64_t paramIndRev = proc.getParamIndicationRevision();
    if (clapModRev != lastClapModRev || paramIndRev != lastParamIndRev)
    {
        lastClapModRev = clapModRev;
        lastParamIndRev = paramIndRev;
        timeSlider.repaint();
        feedbackSlider.repaint();
        mixSlider.repaint();
        if (currentView == MainView::ToneAndMod)
            toneModView.repaint();
        else if (currentView == MainView::Faceplate)
            rigFaceplate.repaint();
        else if (! routingViewOpen)
            tapContainer.repaint();
    }
    if (currentView == MainView::Faceplate)
    {
        rigFaceplate.tickAnimation();
    }
    else if (currentView == MainView::TapsAndTape && routingViewOpen)
    {
        const bool animating = routingDiagram.advancePlayhead (1.0f / 30.0f);
        routingDiagram.refreshIfNeeded (animating);
    }
    else if (currentView == MainView::TapsAndTape)
    {
        const bool metersMoved = timeline.advanceMeters (1.0f / 30.0f);
        timeline.refreshIfNeeded (metersMoved);

        for (int i = 0; i < activeTaps; ++i)
        {
            if (auto* strip = tapStrips[static_cast<size_t> (i)].get())
            {
                const bool guiOpen = hostWindows[static_cast<size_t> (i)] != nullptr;
                strip->refreshDynamicState (guiOpen);
            }
        }
    }
}

void MegaDelayEditor::openTapGuiOrLoadMenu (int tapIndex)
{
    if (tapIndex < 0 || tapIndex >= kNumTaps)
        return;

    if (proc.getSlot (tapIndex).hasInstance())
    {
        openHostWindow (tapIndex);
        return;
    }

    if (auto* strip = tapStrips[static_cast<size_t> (tapIndex)].get())
        strip->showLoadMenu();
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
            [safeEd, tapIndex] (juce::DocumentWindow* closingWin)
            {
                if (safeEd != nullptr && closingWin != nullptr
                    && safeEd->hostWindows[static_cast<size_t> (tapIndex)].get() == closingWin)
                {
                    safeEd->closeHostWindow (tapIndex);
                }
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

void MegaDelayEditor::openGlobalHostWindow (int globalSlotIndex)
{
    if (globalSlotIndex < 0 || globalSlotIndex >= MegaDelayProcessor::kNumGlobalSlots)
        return;

    auto& winPtr = globalHostWindows[static_cast<size_t> (globalSlotIndex)];
    if (winPtr != nullptr)
    {
        winPtr->toFront (true);
        return;
    }

    auto& slot = proc.getGlobalSlot (globalSlotIndex);
    if (auto* pluginEditor = slot.createEditor())
    {
        const auto prefix = (globalSlotIndex == MegaDelayProcessor::kGlobalSlotFeedback)  ? juce::String ("Feedback - ")
                          : (globalSlotIndex == MegaDelayProcessor::kGlobalSlotOdd)       ? juce::String ("Odd Taps - ")
                          : (globalSlotIndex == MegaDelayProcessor::kGlobalSlotEven)      ? juce::String ("Even Taps - ")
                                                                                          : juce::String ("Master - ");
        const auto title = prefix + slot.getPluginName();
        juce::Component::SafePointer<MegaDelayEditor> safeEd (this);

        auto win = std::make_unique<HostPluginWindow> (
            title,
            juce::Colour (kBgWindow),
            [safeEd, globalSlotIndex] (juce::DocumentWindow* closingWin)
            {
                if (safeEd != nullptr && closingWin != nullptr
                    && safeEd->globalHostWindows[static_cast<size_t> (globalSlotIndex)].get() == closingWin)
                {
                    safeEd->closeGlobalHostWindow (globalSlotIndex);
                }
            });

        win->setContentOwned (pluginEditor, true);
        win->setResizable (pluginEditor->isResizable(), false);
        win->centreAroundComponent (this, juce::jmax (300, win->getWidth()), juce::jmax (200, win->getHeight()));
        win->setVisible (true);
        winPtr = std::move (win);
    }
}

void MegaDelayEditor::closeGlobalHostWindow (int globalSlotIndex)
{
    if (globalSlotIndex >= 0 && globalSlotIndex < MegaDelayProcessor::kNumGlobalSlots)
        globalHostWindows[static_cast<size_t> (globalSlotIndex)].reset();
}

void MegaDelayEditor::closeOutOfRangeHostWindows (int activeTaps)
{
    for (int i = juce::jmax (0, activeTaps); i < kNumTaps; ++i)
        closeHostWindow (i);
}

void MegaDelayEditor::closeAllHostWindows()
{
    for (auto& win : hostWindows)
        win.reset();
    for (auto& win : globalHostWindows)
        win.reset();
}

void MegaDelayEditor::refreshAfterPresetLoaded()
{
    presetBtn.getProperties().set ("chickletLedOn", proc.getCurrentProgram() > 0 || proc.isUserPresetActive() || proc.hasActiveRig());
    presetBtn.repaint();
    if (currentView == MainView::ToneAndMod)
        toneModView.refreshLiveState();
    refreshModeRailState();
    rigFaceplate.syncFromProcessor();
    const int prevW = getWidth();
    const int prevH = getHeight();
    applyDynamicWindowLimits (true);
    if (getWidth() == prevW && getHeight() == prevH)
        resized();
    timeline.refresh();
    routingDiagram.refresh();
    repaint();
}

bool MegaDelayEditor::keyPressed (const juce::KeyPress& key)
{
    const auto mods = key.getModifiers();
    if (mods.isCommandDown() && (key.getKeyCode() == 'Z' || key.getKeyCode() == 'z'))
    {
        const bool ok = mods.isShiftDown() ? proc.performRedo() : proc.performUndo();
        if (ok)
            refreshAfterPresetLoaded();
        return true;
    }
    if (mods.isCommandDown() && ! mods.isShiftDown() && (key.getKeyCode() == 'Y' || key.getKeyCode() == 'y'))
    {
        if (proc.performRedo())
            refreshAfterPresetLoaded();
        return true;
    }
    if (mods.isCommandDown() && ! mods.isShiftDown() && (key.getKeyCode() == 'K' || key.getKeyCode() == 'k'))
    {
        showPresetBrowserCallout();
        return true;
    }
    if (mods.isCommandDown() && ! mods.isShiftDown() && key.getKeyCode() == '0')
    {
        applyUiZoom (1.0f, true);
        return true;
    }
    return false;
}

void MegaDelayEditor::registerMidiLearnTarget (juce::Component& comp, const juce::String& targetId)
{
    comp.getProperties().set ("midiTargetId", targetId);
    comp.addMouseListener (&midiLearnMouseListener, true);
}

void MegaDelayEditor::showPresetMenu()
{
    const int count = proc.getNumPrograms();
    if (onShowPresetMenuForTest != nullptr)
    {
        onShowPresetMenuForTest (count);
        return;
    }

    juce::PopupMenu menu;
    menu.setLookAndFeel (&lookAndFeel);
    const int activeRig = proc.getActiveRigIndex();
    const bool userActive = proc.isUserPresetActive();

    menu.addItem (3502, "Browse All Rigs & Presets...  (Cmd+K)");
    menu.addSeparator();

    juce::PopupMenu rigMenu;
    const auto cats = PedalRigs::getCategoryOrder();
    const int totalRigs = proc.getNumPedalRigs();
    for (const auto& cat : cats)
    {
        juce::PopupMenu catMenu;
        int catCount = 0;
        for (int r = 0; r < totalRigs; ++r)
        {
            if (proc.getPedalRigCategory (r) != cat)
                continue;
            catMenu.addItem (3000 + r, proc.getPedalRigName (r), true, (! userActive) && (r == activeRig));
            ++catCount;
        }
        if (catCount > 0)
            rigMenu.addSubMenu (cat, catMenu);
    }
    menu.addSubMenu ("Pedal Rigs (" + juce::String (totalRigs) + ")", rigMenu);
    menu.addItem (3500, "Rig View (Stompbox)", true, isRigViewVisible());
    menu.addItem (3503, "Edit Rig Macros...");
    menu.addItem (3501, "Lock Time / Mix / Taps", true, proc.isPresetLockCoreEnabled());
    menu.addItem (3504, "Mutate Current Patch");
    menu.addItem (3505, "Randomize Delay");
    menu.addItem (3506, "Init (Default)");

    juce::PopupMenu viewMenu;
    viewMenu.addSectionHeader ("UI Zoom");
    viewMenu.addItem (3601, "75%",  true, std::abs (uiZoomFactor - 0.75f) < 0.03f);
    viewMenu.addItem (3602, "100%", true, std::abs (uiZoomFactor - 1.00f) < 0.03f);
    viewMenu.addItem (3603, "125%", true, std::abs (uiZoomFactor - 1.25f) < 0.03f);
    viewMenu.addItem (3604, "150%", true, std::abs (uiZoomFactor - 1.50f) < 0.03f);
    viewMenu.addSeparator();
    viewMenu.addSectionHeader ("Theme");
    viewMenu.addItem (3610, "Dark Studio", true, ! isUiLightTheme());
    viewMenu.addItem (3611, "Light Aluminum", true, isUiLightTheme());
    menu.addSubMenu ("View", viewMenu);

    menu.addSeparator();
    menu.addSectionHeader ("Factory Presets");
    const int current = proc.getCurrentProgram();
    for (int i = 0; i < count; ++i)
    {
        const auto label = juce::String (i + 1) + ". " + proc.getProgramName (i);
        menu.addItem (i + 1, label, true, (! userActive) && (activeRig < 0) && (i == current));
    }

    menu.addSeparator();
    menu.addSectionHeader ("User Presets");
    const auto userFiles = proc.getUserPresetFiles();
    const auto activeUserFile = proc.getActiveUserPresetFile();
    if (userFiles.isEmpty())
    {
        menu.addItem (999, "(No user presets saved)", false, false);
    }
    else
    {
        for (int i = 0; i < userFiles.size(); ++i)
        {
            const auto& f = userFiles.getReference (i);
            menu.addItem (1000 + i, f.getFileNameWithoutExtension(), true, userActive && f == activeUserFile);
        }
    }

    menu.addSeparator();
    menu.addItem (2001, "Save Preset...");
    menu.addItem (2002, "Save Preset As File...");
    menu.addItem (2003, "Load Preset File...");
    menu.addItem (2004, "Delete Current User Preset", userActive && activeUserFile.existsAsFile());
    menu.addItem (2005, "Reveal Presets Folder");
    menu.addSeparator();
    menu.addItem (2006, "About & Licenses...");

    juce::Component::SafePointer<MegaDelayEditor> safeEd (this);
    auto opts = juce::PopupMenu::Options().withTargetComponent (&presetBtn);
    menu.showMenuAsync (opts, [safeEd, count, userFiles, activeUserFile] (int chosenId)
    {
        if (safeEd == nullptr || chosenId <= 0)
            return;

        if (chosenId >= 3000 && chosenId < 3000 + safeEd->proc.getNumPedalRigs())
        {
            safeEd->proc.loadPedalRig (chosenId - 3000);
            safeEd->closeOutOfRangeHostWindows (safeEd->proc.getActiveTapCount());
            safeEd->refreshAfterPresetLoaded();
            return;
        }

        if (chosenId == 3502)
        {
            safeEd->showPresetBrowserCallout();
            return;
        }

        if (chosenId == 3500)
        {
            safeEd->toggleRigView();
            return;
        }

        if (chosenId == 3503)
        {
            safeEd->showRigMacroEditorCallout();
            return;
        }

        if (chosenId == 3501)
        {
            safeEd->proc.setPresetLockCore (! safeEd->proc.isPresetLockCoreEnabled());
            safeEd->rigFaceplate.syncFromProcessor();
            return;
        }

        if (chosenId == 3504 || chosenId == 3505)
        {
            safeEd->proc.randomizeParameters (chosenId == 3504);
            safeEd->closeOutOfRangeHostWindows (safeEd->proc.getActiveTapCount());
            safeEd->refreshAfterPresetLoaded();
            return;
        }

        if (chosenId == 3506)
        {
            safeEd->closeAllHostWindows();
            safeEd->proc.resetToInitPatch();
            if (safeEd->isRigViewVisible())
                safeEd->setRigViewVisible (false);
            else
                safeEd->refreshAfterPresetLoaded();
            return;
        }

        if (chosenId == 3601) { safeEd->applyUiZoom (0.75f, true); return; }
        if (chosenId == 3602) { safeEd->applyUiZoom (1.00f, true); return; }
        if (chosenId == 3603) { safeEd->applyUiZoom (1.25f, true); return; }
        if (chosenId == 3604) { safeEd->applyUiZoom (1.50f, true); return; }
        if (chosenId == 3610) { safeEd->applyUiTheme (false, true); return; }
        if (chosenId == 3611) { safeEd->applyUiTheme (true, true); return; }

        if (chosenId >= 1 && chosenId <= count)
        {
            safeEd->proc.setCurrentProgram (chosenId - 1);
            safeEd->closeOutOfRangeHostWindows (safeEd->proc.getActiveTapCount());
            if (safeEd->isRigViewVisible())
                safeEd->setRigViewVisible (false);
            else
                safeEd->refreshAfterPresetLoaded();
            return;
        }

        if (chosenId >= 1000 && (chosenId - 1000) < userFiles.size())
        {
            safeEd->closeAllHostWindows();
            if (safeEd->proc.loadUserPresetFromFile (userFiles[chosenId - 1000]))
                safeEd->refreshAfterPresetLoaded();
            return;
        }

        if (chosenId == 2001)
        {
            safeEd->showSavePresetCallout();
            return;
        }

        if (chosenId == 2002)
        {
            const auto startDir = safeEd->proc.getUserPresetsDirectory();
            const auto suggested = startDir.getChildFile (safeEd->proc.getActivePresetDisplayName() + ".mdpreset");
            safeEd->activeFileChooser = std::make_unique<juce::FileChooser> (
                "Save MegaDelay Preset", suggested, "*.mdpreset");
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
            return;
        }

        if (chosenId == 2003)
        {
            const auto startDir = safeEd->proc.getUserPresetsDirectory();
            safeEd->activeFileChooser = std::make_unique<juce::FileChooser> (
                "Load MegaDelay Preset", startDir, "*.mdpreset");
            constexpr int flags = juce::FileBrowserComponent::openMode
                                | juce::FileBrowserComponent::canSelectFiles;
            safeEd->activeFileChooser->launchAsync (flags, [safeEd] (const juce::FileChooser& fc)
            {
                if (safeEd == nullptr)
                    return;
                const auto src = fc.getResult();
                safeEd->activeFileChooser.reset();
                if (src.existsAsFile())
                {
                    safeEd->closeAllHostWindows();
                    if (safeEd->proc.loadUserPresetFromFile (src))
                        safeEd->refreshAfterPresetLoaded();
                }
            });
            return;
        }

        if (chosenId == 2004)
        {
            if (activeUserFile.existsAsFile() && safeEd->proc.deleteUserPreset (activeUserFile))
                safeEd->refreshAfterPresetLoaded();
            return;
        }

        if (chosenId == 2005)
        {
            safeEd->proc.getUserPresetsDirectory().revealToUser();
            return;
        }

        if (chosenId == 2006)
        {
            safeEd->showAboutCallout();
        }
    });
}


void MegaDelayEditor::launchFileChooserForTap (int tapIndex)
{
   #if JUCE_MAC
    const juce::String chooserTitle = "Select VST3, AudioUnit, or CLAP Plugin";
    const juce::String chooserFilter = "*.vst3;*.component;*.clap";
   #else
    const juce::String chooserTitle = "Select VST3 or CLAP Plugin";
    const juce::String chooserFilter = "*.vst3;*.clap";
   #endif
    activeFileChooser = std::make_unique<juce::FileChooser> (
        chooserTitle,
        juce::File(),
        chooserFilter);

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
        if (! file.exists() || file.getFileName().containsIgnoreCase ("MegaDelay"))
            return;

        safeEd->proc.scanPluginFileAsync (file, [safeEd, tapIndex] (bool ok, juce::Array<juce::PluginDescription> found, juce::String)
        {
            if (safeEd != nullptr && ok && ! found.isEmpty())
            {
                safeEd->closeHostWindow (tapIndex);
                safeEd->proc.loadPluginOnTap (tapIndex, found[0]);
            }
        });
    });
}

void MegaDelayEditor::launchFileChooserForGlobalSlot (int globalSlotIndex)
{
   #if JUCE_MAC
    const juce::String chooserTitle = "Select VST3, AudioUnit, or CLAP Plugin";
    const juce::String chooserFilter = "*.vst3;*.component;*.clap";
   #else
    const juce::String chooserTitle = "Select VST3 or CLAP Plugin";
    const juce::String chooserFilter = "*.vst3;*.clap";
   #endif
    activeFileChooser = std::make_unique<juce::FileChooser> (
        chooserTitle,
        juce::File(),
        chooserFilter);

    juce::Component::SafePointer<MegaDelayEditor> safeEd (this);
    activeFileChooser->launchAsync (juce::FileBrowserComponent::openMode
                                    | juce::FileBrowserComponent::canSelectFiles
                                    | juce::FileBrowserComponent::canSelectDirectories,
                                    [safeEd, globalSlotIndex] (const juce::FileChooser& chooser)
    {
        if (safeEd == nullptr)
            return;

        const auto file = chooser.getResult();
        safeEd->activeFileChooser.reset();
        if (! file.exists() || file.getFileName().containsIgnoreCase ("MegaDelay"))
            return;

        safeEd->proc.scanPluginFileAsync (file, [safeEd, globalSlotIndex] (bool ok, juce::Array<juce::PluginDescription> found, juce::String)
        {
            if (safeEd != nullptr && ok && ! found.isEmpty())
            {
                safeEd->closeGlobalHostWindow (globalSlotIndex);
                safeEd->proc.loadPluginOnGlobalSlot (globalSlotIndex, found[0]);
                if (safeEd != nullptr)
                {
                    safeEd->toneModView.refreshLiveState();
                    safeEd->refreshModeRailState();
                }
            }
        });
    });
}

//==============================================================================
// File Drag-and-Drop (.vst3 / .component / .clap / .mdpreset)
//==============================================================================
namespace
{
bool isPresetDropFile (const juce::File& f)
{
    return f.existsAsFile() && f.hasFileExtension (".mdpreset");
}

bool isPluginDropFile (const juce::File& f)
{
    if (! f.exists() || f.getFileName().containsIgnoreCase ("MegaDelay"))
        return false;
    if (f.hasFileExtension (".vst3") || f.hasFileExtension (".clap"))
        return true;
   #if JUCE_MAC
    if (f.hasFileExtension (".component"))
        return true;
   #endif
    return false;
}
} // namespace

bool MegaDelayEditor::isInterestedInFileDrag (const juce::StringArray& files)
{
    for (const auto& path : files)
    {
        const juce::File f (path);
        if (isPresetDropFile (f) || isPluginDropFile (f))
            return true;
    }
    return false;
}

void MegaDelayEditor::updateFileDropVisual (const juce::StringArray& files, juce::Point<int> pos)
{
    const auto prevKind  = fileDropKind;
    const int  prevIdx   = fileDropTargetIndex;
    const auto prevRect  = fileDropHighlightRect;
    const auto prevLabel = fileDropLabel;

    auto finishDropVisual = [&]
    {
        if (fileDropKind != prevKind || fileDropTargetIndex != prevIdx
            || fileDropHighlightRect != prevRect || fileDropLabel != prevLabel)
        {
            repaint();
        }
    };

    fileDropKind = FileDropKind::None;
    fileDropTargetIndex = 0;
    fileDropHighlightRect = {};
    fileDropLabel.clear();

    bool foundPreset = false;
    bool foundPlugin = false;
    for (const auto& path : files)
    {
        const juce::File f (path);
        if (isPresetDropFile (f))
        {
            foundPreset = true;
            break;
        }
        if (isPluginDropFile (f))
            foundPlugin = true;
    }

    if (foundPreset)
    {
        fileDropKind = FileDropKind::Preset;
        fileDropHighlightRect = getLocalBounds().reduced (6);
        fileDropLabel = "Drop preset to load";
        finishDropVisual();
        return;
    }

    if (! foundPlugin)
    {
        finishDropVisual();
        return;
    }

    const int activeTaps = proc.getActiveTapCount();

    if (routingViewOpen && routingDiagram.isVisible() && routingDiagram.getBounds().contains (pos))
    {
        const auto ptInDiag = (pos - routingDiagram.getPosition()).toFloat();
        juce::Rectangle<float> busRect;
        const int busSlot = routingDiagram.hitTestGlobalBusAt (ptInDiag, &busRect);
        if (busSlot >= 0)
        {
            fileDropKind = FileDropKind::GlobalPlugin;
            fileDropTargetIndex = busSlot;
            fileDropHighlightRect = busRect.translated (static_cast<float> (routingDiagram.getX()),
                                                        static_cast<float> (routingDiagram.getY()))
                                        .expanded (6.0f).toNearestInt()
                                        .getIntersection (routingDiagram.getBounds());
            fileDropLabel = (busSlot == MegaDelayProcessor::kGlobalSlotOdd) ? "Drop plugin -> Odd Bus"
                                                                            : "Drop plugin -> Even Bus";
            finishDropVisual();
            return;
        }

        const int tapHit = routingDiagram.hitTestTapAt (ptInDiag);
        if (tapHit >= 0 && tapHit < activeTaps)
        {
            fileDropKind = FileDropKind::TapPlugin;
            fileDropTargetIndex = tapHit;
            fileDropHighlightRect = routingDiagram.getTapNodeBounds (tapHit)
                                        .translated (static_cast<float> (routingDiagram.getX()),
                                                     static_cast<float> (routingDiagram.getY()))
                                        .expanded (4.0f).toNearestInt()
                                        .getIntersection (routingDiagram.getBounds());
            fileDropLabel = "Drop plugin -> Tap " + juce::String (tapHit + 1).paddedLeft ('0', 2);
            finishDropVisual();
            return;
        }
    }

    if (currentView == MainView::ToneAndMod && toneModView.isVisible() && toneModView.getBounds().contains (pos))
    {
        fileDropKind = FileDropKind::GlobalPlugin;
        fileDropTargetIndex = MegaDelayProcessor::kGlobalSlotMasterWet;
        fileDropHighlightRect = toneModView.getBounds().reduced (2);
        fileDropLabel = "Drop plugin -> Master Insert";
        finishDropVisual();
        return;
    }

    if (timeline.isVisible() && timeline.getBounds().contains (pos))
    {
        const auto ptInTimeline = (pos - timeline.getPosition()).toFloat();
        int bestTap = 0;
        float bestDist = 1.0e9f;
        for (int i = 0; i < activeTaps; ++i)
        {
            const float d = timeline.getTapHandlePosition (i).getDistanceFrom (ptInTimeline);
            if (d < bestDist)
            {
                bestDist = d;
                bestTap = i;
            }
        }
        fileDropKind = FileDropKind::TapPlugin;
        fileDropTargetIndex = bestTap;
        const auto h = timeline.getTapHandlePosition (bestTap) + timeline.getPosition().toFloat();
        fileDropHighlightRect = juce::Rectangle<int> (juce::roundToInt (h.x) - 34, juce::roundToInt (h.y) - 24, 68, 48)
                                    .getIntersection (timeline.getBounds());
        if (fileDropHighlightRect.isEmpty())
            fileDropHighlightRect = timeline.getBounds().reduced (4);
        fileDropLabel = "Drop plugin -> Tap " + juce::String (bestTap + 1).paddedLeft ('0', 2);
        finishDropVisual();
        return;
    }

    if (tapViewport.isVisible() && tapViewport.getBounds().contains (pos))
    {
        for (int i = 0; i < activeTaps; ++i)
        {
            if (auto* strip = tapStrips[static_cast<size_t> (i)].get())
            {
                if (strip->isVisible())
                {
                    const auto rectInEditor = getLocalArea (strip, strip->getLocalBounds())
                                                  .getIntersection (tapViewport.getBounds());
                    if (rectInEditor.contains (pos))
                    {
                        fileDropKind = FileDropKind::TapPlugin;
                        fileDropTargetIndex = i;
                        fileDropHighlightRect = rectInEditor.reduced (2);
                        fileDropLabel = "Drop plugin -> Tap " + juce::String (i + 1).paddedLeft ('0', 2);
                        finishDropVisual();
                        return;
                    }
                }
            }
        }
    }

    // Default fallback (e.g. Stompbox Rig View or Routing View): load on Tap 01.
    fileDropKind = FileDropKind::TapPlugin;
    fileDropTargetIndex = 0;
    fileDropHighlightRect = isRigViewVisible() && rigFaceplate.isVisible()
                                ? rigFaceplate.getBounds().reduced (6)
                                : getLocalBounds().reduced (8);
    fileDropLabel = "Drop plugin -> Tap 01";
    finishDropVisual();
}

void MegaDelayEditor::fileDragEnter (const juce::StringArray& files, int x, int y)
{
    updateFileDropVisual (files, { x, y });
}

void MegaDelayEditor::fileDragMove (const juce::StringArray& files, int x, int y)
{
    updateFileDropVisual (files, { x, y });
}

void MegaDelayEditor::fileDragExit (const juce::StringArray&)
{
    if (fileDropKind != FileDropKind::None)
    {
        fileDropKind = FileDropKind::None;
        fileDropHighlightRect = {};
        fileDropLabel.clear();
        repaint();
    }
}

bool MegaDelayEditor::processDroppedFiles (const juce::StringArray& files, juce::Point<int> pos)
{
    updateFileDropVisual (files, pos);
    const auto dropKind = fileDropKind;
    const int targetIdx = fileDropTargetIndex;

    fileDropKind = FileDropKind::None;
    fileDropHighlightRect = {};
    fileDropLabel.clear();
    repaint();

    if (dropKind == FileDropKind::Preset)
    {
        for (const auto& path : files)
        {
            const juce::File f (path);
            if (isPresetDropFile (f))
            {
                closeAllHostWindows();
                if (proc.loadUserPresetFromFile (f))
                {
                    refreshAfterPresetLoaded();
                    return true;
                }
                return false;
            }
        }
        return false;
    }

    if (dropKind == FileDropKind::TapPlugin || dropKind == FileDropKind::GlobalPlugin)
    {
        for (const auto& path : files)
        {
            const juce::File f (path);
            if (! isPluginDropFile (f))
                continue;

            const bool isGlobal = (dropKind == FileDropKind::GlobalPlugin);
            juce::Component::SafePointer<MegaDelayEditor> safeEd (this);
            proc.scanPluginFileAsync (f, [safeEd, isGlobal, targetIdx] (bool ok, juce::Array<juce::PluginDescription> found, juce::String err)
            {
                if (safeEd == nullptr)
                    return;
                if (! ok || found.isEmpty())
                {
                    juce::AlertWindow::showMessageBoxAsync (
                        juce::AlertWindow::WarningIcon,
                        "Plugin Load Failed",
                        err.isNotEmpty() ? err : "No compatible plugin found in dropped file.");
                    return;
                }
                juce::String loadErr;
                if (isGlobal)
                {
                    safeEd->closeGlobalHostWindow (targetIdx);
                    if (! safeEd->proc.loadPluginOnGlobalSlot (targetIdx, found[0], &loadErr) && loadErr.isNotEmpty())
                        juce::AlertWindow::showMessageBoxAsync (juce::AlertWindow::WarningIcon, "Plugin Load Failed", loadErr);
                    safeEd->toneModView.refreshLiveState();
                    safeEd->refreshModeRailState();
                    return;
                }
                safeEd->closeHostWindow (targetIdx);
                if (! safeEd->proc.loadPluginOnTap (targetIdx, found[0], &loadErr) && loadErr.isNotEmpty())
                    juce::AlertWindow::showMessageBoxAsync (juce::AlertWindow::WarningIcon, "Plugin Load Failed", loadErr);
                safeEd->timeline.refresh();
                safeEd->routingDiagram.refresh();
            });
            return true;
        }
    }

    return false;
}

void MegaDelayEditor::filesDropped (const juce::StringArray& files, int x, int y)
{
    processDroppedFiles (files, { x, y });
}

bool MegaDelayEditor::handleDroppedFilesForTest (const juce::StringArray& files, juce::Point<int> pos)
{
    return processDroppedFiles (files, pos);
}

void MegaDelayEditor::paintOverChildren (juce::Graphics& g)
{
    if (fileDropKind == FileDropKind::None || fileDropHighlightRect.isEmpty())
        return;

    const auto r = fileDropHighlightRect.toFloat();
    g.setColour (juce::Colour (kAccentGreen).withAlpha (0.14f));
    g.fillRoundedRectangle (r, 4.0f);
    g.setColour (juce::Colour (kAccentGreen));
    g.drawRoundedRectangle (r.reduced (1.0f), 4.0f, 2.0f);

    if (fileDropLabel.isNotEmpty())
    {
        const float pillW = juce::jlimit (150.0f, juce::jmax (150.0f, r.getWidth() - 16.0f), 220.0f);
        const juce::Rectangle<float> pill (r.getCentreX() - pillW * 0.5f, r.getCentreY() - 14.0f, pillW, 28.0f);
        g.setColour (juce::Colour (kBgVfdScreen).withAlpha (0.94f));
        g.fillRoundedRectangle (pill, 3.0f);
        g.setColour (juce::Colour (kAccentGreen));
        g.drawRoundedRectangle (pill, 3.0f, 1.25f);
        g.setFont (juce::FontOptions (juce::Font::getDefaultSansSerifFontName(), 11.5f, juce::Font::bold));
        g.setColour (juce::Colour (kVfdAccent));
        g.drawText (fileDropLabel, pill.toNearestInt(), juce::Justification::centred, true);
    }
}
