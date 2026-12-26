#include "PluginEditor.h"
#include "EditorUiHelpers.h"
#include <cmath>

namespace
{
class StripInlineEditor : public juce::TextEditor
{
public:
    StripInlineEditor() : juce::TextEditor ("StripTapNameEditor") {}

    std::function<void()> onQuickDoubleClick;
    juce::uint32 openedMs = 0;
    bool userTyped = false;

    bool keyPressed (const juce::KeyPress& key) override
    {
        userTyped = true;
        const bool handled = juce::TextEditor::keyPressed (key);
        if (onTextChange != nullptr)
            onTextChange();
        return handled;
    }

    void mouseDoubleClick (const juce::MouseEvent& e) override
    {
        if (! userTyped && (juce::Time::getMillisecondCounter() - openedMs) < 420u && onQuickDoubleClick != nullptr)
        {
            auto cb = onQuickDoubleClick;
            cb();
            return;
        }
        juce::TextEditor::mouseDoubleClick (e);
    }
};
} // namespace

MegaDelayEditor::ZoneBDrawer::ZoneBDrawer (MegaDelayEditor& ownerEditor, MegaDelayProcessor& processor)
    : editor (ownerEditor), proc (processor)
{
    auto& apvts = proc.getAPVTS();

    configureSmallLabel (spacingLabel, juce::Justification::centredLeft, 10.5f, juce::Colour (kTextSecond));
    addAndMakeVisible (spacingLabel);
    configureVfdComboBox (spacingBox, { "Subdiv", "Golden", "Bounce", "Euclid", "QuadSw", "Prime", "SST282" }, "Tap spacing curve");
    addAndMakeVisible (spacingBox);
    spacingAtt = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (apvts, "spacingMode", spacingBox);

    configureSmallLabel (taperLabel, juce::Justification::centredLeft, 10.5f, juce::Colour (kTextSecond));
    addAndMakeVisible (taperLabel);
    configureLinearSlider (taperSlider, juce::Slider::LinearHorizontal, 48, 18);
    taperSlider.setTooltip ("Tap level taper");
    taperSlider.getProperties().set ("clapParamId", "taper");
    addAndMakeVisible (taperSlider);
    taperAtt = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (apvts, "taper", taperSlider);
    configureSignedPercentSliderFormatting (taperSlider);
    taperSlider.updateText();

    configureSmallLabel (dragLabel, juce::Justification::centredLeft, 10.5f, juce::Colour (kTextSecond));
    addAndMakeVisible (dragLabel);
    configureLinearSlider (dragSlider, juce::Slider::LinearHorizontal, 44, 18);
    dragSlider.setTooltip ("Resonator tap cluster");
    dragSlider.getProperties().set ("clapParamId", "drag");
    addAndMakeVisible (dragSlider);
    dragAtt = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (apvts, "drag", dragSlider);
    configurePercentSliderFormatting (dragSlider);
    dragSlider.updateText();

    configureSmallLabel (preampLabel, juce::Justification::centredLeft, 10.5f, juce::Colour (kTextSecond));
    addAndMakeVisible (preampLabel);
    configureVfdComboBox (preampBox, { "Clean", "EP-3", "DMM", "Tube", "Tape" }, "Input preamp model");
    addAndMakeVisible (preampBox);
    preampAtt = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (apvts, "preampModel", preampBox);

    configureSmallLabel (driveLabel, juce::Justification::centredLeft, 10.5f, juce::Colour (kTextSecond));
    addAndMakeVisible (driveLabel);
    configureLinearSlider (driveSlider, juce::Slider::LinearHorizontal, 44, 18);
    driveSlider.setTooltip ("Preamp input drive");
    driveSlider.getProperties().set ("clapParamId", "preampDrive");
    addAndMakeVisible (driveSlider);
    driveAtt = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (apvts, "preampDrive", driveSlider);
    configurePercentSliderFormatting (driveSlider);
    driveSlider.updateText();

    configureSmallLabel (swellLabel, juce::Justification::centredLeft, 10.5f, juce::Colour (kTextSecond));
    addAndMakeVisible (swellLabel);
    configureLinearSlider (swellSlider, juce::Slider::LinearHorizontal, 44, 18);
    swellSlider.setTooltip ("Input auto swell");
    swellSlider.getProperties().set ("clapParamId", "inputSwell");
    addAndMakeVisible (swellSlider);
    swellAtt = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (apvts, "inputSwell", swellSlider);
    configurePercentSliderFormatting (swellSlider);
    swellSlider.updateText();

    configureSmallLabel (dacLabel, juce::Justification::centredLeft, 10.5f, juce::Colour (kTextSecond));
    addAndMakeVisible (dacLabel);
    configureVfdComboBox (dacBox, { "Clean", "Tape", "BBD", "12-Bit", "10-Bit", "ADM", "18-Bit", "8-Bit", "PT2399", "OilCan" }, "Delay clock voicing");
    addAndMakeVisible (dacBox);
    dacAtt = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (apvts, "dacModel", dacBox);

    configureSmallLabel (clockLabel, juce::Justification::centredLeft, 10.5f, juce::Colour (kTextSecond));
    addAndMakeVisible (clockLabel);
    configureVfdComboBox (clockBox, { "1X", "2X", "4X", "8X" }, "Sample clock divider");
    addAndMakeVisible (clockBox);
    clockAtt = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (apvts, "clockMult", clockBox);

    configureSmallLabel (duckLabel, juce::Justification::centredLeft, 10.5f, juce::Colour (kTextSecond));
    addAndMakeVisible (duckLabel);
    configureLinearSlider (duckSlider, juce::Slider::LinearHorizontal, 44, 18);
    duckSlider.setTooltip ("Dynamic wet ducking");
    duckSlider.getProperties().set ("clapParamId", "duck");
    addAndMakeVisible (duckSlider);
    duckAtt = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (apvts, "duck", duckSlider);
    configurePercentSliderFormatting (duckSlider);
    duckSlider.updateText();

    configureToggleTextButton (sidechainBtn);
    sidechainBtn.setTooltip ("External sidechain key");
    addAndMakeVisible (sidechainBtn);
    sidechainAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (apvts, "sidechainExt", sidechainBtn);

    configureToggleTextButton (fbCompBtn);
    fbCompBtn.setTooltip ("Feedback loop compressor");
    addAndMakeVisible (fbCompBtn);
    fbCompAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (apvts, "fbComp", fbCompBtn);

    configureToggleTextButton (freezeBtn, juce::Colour (kSoloAmber), juce::Colour (kAccentInk));
    freezeBtn.setTooltip ("Freeze delay buffer");
    addAndMakeVisible (freezeBtn);
    freezeAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (apvts, "freeze", freezeBtn);

    configureToggleTextButton (delayOffBtn);
    delayOffBtn.setTooltip ("Zero delay mode");
    addAndMakeVisible (delayOffBtn);
    delayOffAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (apvts, "delayOff", delayOffBtn);

    configureSmallLabel (holdLabel, juce::Justification::centredLeft, 10.0f, juce::Colour (kTextMuted));
    addAndMakeVisible (holdLabel);

    rubberBtn.setTooltip ("Hold octave glide");
    rubberBtn.onHoldChanged = [this] (bool down) { proc.setMomentaryRubber (down); };
    addAndMakeVisible (rubberBtn);

    brakeBtn.setTooltip ("Hold tape brake");
    brakeBtn.onHoldChanged = [this] (bool down) { proc.setMomentaryBrake (down); };
    addAndMakeVisible (brakeBtn);

    warpBtn.setTooltip ("Hold feedback swell");
    warpBtn.onHoldChanged = [this] (bool down) { proc.setMomentaryWarp (down); };
    addAndMakeVisible (warpBtn);

    configureSmallLabel (macroLabel, juce::Justification::centredLeft, 10.5f, juce::Colour (kTextSecond));
    addAndMakeVisible (macroLabel);
    configureLinearSlider (vstMacroSlider, juce::Slider::LinearHorizontal, 44, 18);
    vstMacroSlider.setTooltip ("Hosted plugin macro");
    vstMacroSlider.getProperties().set ("clapParamId", "vstMacro");
    addAndMakeVisible (vstMacroSlider);
    vstMacroAtt = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (apvts, "vstMacro", vstMacroSlider);
    configurePercentSliderFormatting (vstMacroSlider);
    vstMacroSlider.updateText();
    vstMacroSlider.onValueChange = [this]
    {
        proc.pollVstMacroAutomation();
    };

    configureActionButton (macroMapBtn);
    macroMapBtn.getProperties().set ("chickletHasLed", true);
    macroMapBtn.getProperties().set ("chickletLedColour", static_cast<int> (kAccentGreen));
    macroMapBtn.getProperties().set ("chickletLedOn", false);
    macroMapBtn.setColour (juce::TextButton::textColourOffId, juce::Colour (kTextSecond));
    macroMapBtn.setTooltip ("Map macro parameters");
    macroMapBtn.onClick = [this] { showGlobalMacroMap(); };
    addAndMakeVisible (macroMapBtn);

    configureSmallLabel (xoverLabel, juce::Justification::centredLeft, 10.5f, juce::Colour (kTextSecond));
    addAndMakeVisible (xoverLabel);
    configureVfdComboBox (xoverBox, { "Off", "Split", "Odd/Ev" }, "Frequency crossover mode");
    addAndMakeVisible (xoverBox);
    xoverModeAtt = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (apvts, "xoverMode", xoverBox);
    xoverBox.onChange = [this] { refreshMacroMapState(); };

    configureSmallLabel (xoverFreqLabel, juce::Justification::centredLeft, 10.5f, juce::Colour (kTextSecond));
    addAndMakeVisible (xoverFreqLabel);
    configureLinearSlider (xoverFreqSlider, juce::Slider::LinearHorizontal, 46, 18);
    xoverFreqSlider.setTooltip ("Crossover split frequency");
    xoverFreqSlider.getProperties().set ("clapParamId", "xoverFreq");
    addAndMakeVisible (xoverFreqSlider);
    xoverFreqAtt = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (apvts, "xoverFreq", xoverFreqSlider);
    configureFreqSliderFormatting (xoverFreqSlider);
    xoverFreqSlider.updateText();

    configureSmallLabel (stereoLabel, juce::Justification::centredLeft, 10.5f, juce::Colour (kTextSecond));
    addAndMakeVisible (stereoLabel);
    configureVfdComboBox (stereoBox, { "Normal", "PingPong", "CrissX", "Mid/Side", "Haas", "Dim-W" }, "Stereo routing matrix");
    addAndMakeVisible (stereoBox);
    stereoModeAtt = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (apvts, "stereoMode", stereoBox);

    configureSmallLabel (widthLabel, juce::Justification::centredLeft, 10.5f, juce::Colour (kTextSecond));
    addAndMakeVisible (widthLabel);
    configureLinearSlider (widthSlider, juce::Slider::LinearHorizontal, 50, 18);
    widthSlider.setTooltip ("Wet stereo width");
    widthSlider.getProperties().set ("clapParamId", "stereoWidth");
    addAndMakeVisible (widthSlider);
    stereoWidthAtt = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (apvts, "stereoWidth", widthSlider);
    configureWidthPercentSliderFormatting (widthSlider);
    widthSlider.updateText();

    configureActionButton (shapeBtn);
    shapeBtn.getProperties().set ("chickletHasLed", true);
    shapeBtn.getProperties().set ("chickletLedColour", static_cast<int> (kAccentGreen));
    shapeBtn.getProperties().set ("chickletLedOn", false);
    shapeBtn.setColour (juce::TextButton::textColourOffId, juce::Colour (kTextSecond));
    shapeBtn.setTooltip ("Groove and tap shaping");
    shapeBtn.onClick = [this] { showTapShapeCallout(); };
    addAndMakeVisible (shapeBtn);

    configureActionButton (loopBtn);
    loopBtn.getProperties().set ("chickletHasLed", true);
    loopBtn.getProperties().set ("chickletLedColour", static_cast<int> (kSoloAmber));
    loopBtn.getProperties().set ("chickletLedOn", false);
    loopBtn.setColour (juce::TextButton::textColourOffId, juce::Colour (kTextSecond));
    loopBtn.setTooltip ("Looper mode and speed");
    loopBtn.onClick = [this] { showLooperCallout(); };
    addAndMakeVisible (loopBtn);

    configureSmallLabel (eraLabel, juce::Justification::centredLeft, 10.5f, juce::Colour (kTextSecond));
    addAndMakeVisible (eraLabel);
    configureVfdComboBox (eraBox, { "Present", "Past", "Future" }, "Converter era voicing");
    addAndMakeVisible (eraBox);
    eraModeAtt = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (apvts, "eraMode", eraBox);

    configureSmallLabel (densityLabel, juce::Justification::centredLeft, 10.5f, juce::Colour (kTextSecond));
    addAndMakeVisible (densityLabel);
    configureLinearSlider (densitySlider, juce::Slider::LinearHorizontal, 44, 18);
    densitySlider.setTooltip ("EchoVerb tap diffusion");
    densitySlider.getProperties().set ("clapParamId", "echoDensity");
    addAndMakeVisible (densitySlider);
    echoDensityAtt = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (apvts, "echoDensity", densitySlider);
    configurePercentSliderFormatting (densitySlider);
    densitySlider.updateText();

    configureSmallLabel (morphLabel, juce::Justification::centredLeft, 10.5f, juce::Colour (kTextSecond));
    addAndMakeVisible (morphLabel);

    configureActionButton (snapABtn);
    snapABtn.getProperties().set ("chickletHasLed", true);
    snapABtn.getProperties().set ("chickletLedColour", static_cast<int> (kAccentGreen));
    snapABtn.getProperties().set ("chickletLedOn", false);
    snapABtn.setColour (juce::TextButton::textColourOffId, juce::Colour (kTextSecond));
    snapABtn.setTooltip ("Capture snapshot A");
    snapABtn.onClick = [this]
    {
        proc.captureMorphSnapshot (0);
        refreshMacroMapState();
    };
    addAndMakeVisible (snapABtn);

    configureLinearSlider (abMorphSlider, juce::Slider::LinearHorizontal, 44, 18);
    abMorphSlider.setTooltip ("Morph between snapshots");
    addAndMakeVisible (abMorphSlider);
    abMorphAtt = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (apvts, "abMorph", abMorphSlider);
    configurePercentSliderFormatting (abMorphSlider);
    abMorphSlider.updateText();
    abMorphSlider.onValueChange = [this]
    {
        proc.pollMorphAutomation();
    };

    configureActionButton (snapBBtn);
    snapBBtn.getProperties().set ("chickletHasLed", true);
    snapBBtn.getProperties().set ("chickletLedColour", static_cast<int> (kAccentGreen));
    snapBBtn.getProperties().set ("chickletLedOn", false);
    snapBBtn.setColour (juce::TextButton::textColourOffId, juce::Colour (kTextSecond));
    snapBBtn.setTooltip ("Capture snapshot B");
    snapBBtn.onClick = [this]
    {
        proc.captureMorphSnapshot (1);
        refreshMacroMapState();
    };
    addAndMakeVisible (snapBBtn);

    auto setupCalloutBtn = [this] (juce::TextButton& btn, const char* tip, std::function<void()> cb)
    {
        configureActionButton (btn);
        btn.getProperties().set ("chickletHasLed", true);
        btn.getProperties().set ("chickletLedColour", static_cast<int> (kAccentGreen));
        btn.getProperties().set ("chickletLedOn", false);
        btn.setColour (juce::TextButton::textColourOffId, juce::Colour (kTextSecond));
        btn.setTooltip (tip);
        btn.onClick = std::move (cb);
        addAndMakeVisible (btn);
    };
    setupCalloutBtn (timeBtn,  "Tempo sync and pad",       [this] { showTempoSyncCallout(); });
    setupCalloutBtn (toneBtn,  "EQ and stereo matrix",     [this] { showToneStereoCallout(); });
    setupCalloutBtn (modBtn,   "Chaos and oil-can mod",    [this] { showClockModCallout(); });
    setupCalloutBtn (wearBtn,  "Tape wear and distress",   [this] { showTapeWearCallout(); });
    setupCalloutBtn (harmBtn,  "Harmony shimmer and scan", [this] { showHarmonyModCallout(); });
    setupCalloutBtn (shiftBtn, "Freq shift and flange",    [this] { showSpectralFxCallout(); });
    setupCalloutBtn (labBtn,   "Zone C lab tools",         [this] { showZoneCLabCallout (0); });
    setupCalloutBtn (insBtn,   "Global and tap inserts",   [this] { showGlobalInsertsCallout(); });
}

MegaDelayEditor::ZoneBDrawer::~ZoneBDrawer()
{
    releaseMomentarySwitches();
}

void MegaDelayEditor::ZoneBDrawer::releaseMomentarySwitches()
{
    rubberBtn.setHeld (false);
    brakeBtn.setHeld (false);
    warpBtn.setHeld (false);
    proc.setMomentaryRubber (false);
    proc.setMomentaryBrake (false);
    proc.setMomentaryWarp (false);
    proc.setMomentaryFsrDrop (false);
}

void MegaDelayEditor::ZoneBDrawer::refreshMacroMapState()
{
    auto syncLed = [] (juce::TextButton& btn, bool on)
    {
        if (static_cast<bool> (btn.getProperties()["chickletLedOn"]) != on)
        {
            btn.getProperties().set ("chickletLedOn", on);
            btn.repaint();
        }
    };

    bool anyCustom = false;
    const int active = proc.getActiveTapCount();
    for (int i = 0; i < active; ++i)
    {
        if (proc.getTapMacroParamIndex (i) >= 0
            || proc.getTapMacroMin (i) > 0.005f
            || proc.getTapMacroMax (i) < 0.995f)
        {
            anyCustom = true;
            break;
        }
    }
    if (! anyCustom)
    {
        for (int g = 0; g < MegaDelayProcessor::kNumGlobalSlots; ++g)
        {
            if (proc.getGlobalSlotMacroParamIndex (g) >= 0
                || proc.getGlobalSlotMacroMin (g) > 0.005f
                || proc.getGlobalSlotMacroMax (g) < 0.995f)
            {
                anyCustom = true;
                break;
            }
        }
    }

    const bool hasA = proc.hasMorphSnapshot (0);
    const bool hasB = proc.hasMorphSnapshot (1);

    syncLed (macroMapBtn, anyCustom);
    syncLed (shapeBtn, proc.hasActiveTapShapeSettings());
    syncLed (loopBtn, proc.hasActiveLooperSettings());
    syncLed (timeBtn, proc.hasActiveTempoSettings());
    syncLed (toneBtn, proc.hasActiveToneSettings());
    syncLed (modBtn, proc.hasActiveClockModSettings());
    syncLed (wearBtn, proc.hasActiveWearSettings());
    syncLed (harmBtn, proc.hasActiveHarmonySettings());
    syncLed (shiftBtn, proc.hasActiveSpectralFxSettings());
    syncLed (labBtn, proc.hasActiveZoneCLabSettings());
    syncLed (insBtn, proc.hasActiveGlobalInserts());
    syncLed (snapABtn, hasA);
    syncLed (snapBBtn, hasB);

    const bool xoverActive = xoverBox.getSelectedItemIndex() > 0;
    if (xoverFreqSlider.isEnabled() != xoverActive
        || std::abs (xoverFreqSlider.getAlpha() - (xoverActive ? 1.0f : 0.42f)) > 0.01f)
    {
        xoverFreqSlider.setEnabled (xoverActive);
        xoverFreqSlider.setAlpha (xoverActive ? 1.0f : 0.42f);
        xoverFreqLabel.setAlpha (xoverActive ? 1.0f : 0.48f);
    }

    const bool morphReady = hasA && hasB;
    if (abMorphSlider.isEnabled() != morphReady
        || std::abs (abMorphSlider.getAlpha() - (morphReady ? 1.0f : 0.42f)) > 0.01f)
    {
        abMorphSlider.setEnabled (morphReady);
        abMorphSlider.setAlpha (morphReady ? 1.0f : 0.42f);
        morphLabel.setAlpha (morphReady ? 1.0f : 0.48f);
    }

    const float prevDuckGr = liveDuckGrDb;
    const float incomingGr = proc.consumeDuckGainReductionDb();
    liveDuckGrDb = juce::jmax (incomingGr, liveDuckGrDb * 0.78f);
    if (liveDuckGrDb < 0.05f)
        liveDuckGrDb = 0.0f;
    if (std::abs (liveDuckGrDb - prevDuckGr) > 0.04f && ! duckSlider.getBounds().isEmpty())
        repaint (duckSlider.getBounds().expanded (2));
}

void MegaDelayEditor::ZoneBDrawer::paint (juce::Graphics& g)
{
    const auto bounds = getLocalBounds().toFloat();
    if (bounds.isEmpty())
        return;

    g.setColour (juce::Colour (kChassisSeam));
    g.fillRoundedRectangle (bounds, 2.0f);
    const auto face = bounds.reduced (1.0f);
    g.setColour (juce::Colour (kBgSurface));
    g.fillRoundedRectangle (face, 1.5f);
    g.setColour (juce::Colour (kBorderHair));
    g.drawRoundedRectangle (face.reduced (0.5f), 1.5f, 1.0f);

    if (numRows == 4)
    {
        const float step = bounds.getHeight() / 4.0f;
        const float y1 = step;
        const float y2 = step * 2.0f;
        const float y3 = step * 3.0f;
        g.drawHorizontalLine (juce::roundToInt (y1), face.getX() + 8.0f, face.getRight() - 8.0f);
        g.drawHorizontalLine (juce::roundToInt (y2), face.getX() + 8.0f, face.getRight() - 8.0f);
        g.drawHorizontalLine (juce::roundToInt (y3), face.getX() + 8.0f, face.getRight() - 8.0f);

        if (vertDividers[0] > 0.0f)
            g.drawVerticalLine (juce::roundToInt (vertDividers[0]), face.getY() + 5.0f, y1 - 3.0f);
        if (vertDividers[1] > 0.0f)
            g.drawVerticalLine (juce::roundToInt (vertDividers[1]), face.getY() + 5.0f, y1 - 3.0f);
        if (vertDividers[2] > 0.0f)
            g.drawVerticalLine (juce::roundToInt (vertDividers[2]), y1 + 3.0f, y2 - 3.0f);
        if (vertDividers[3] > 0.0f)
            g.drawVerticalLine (juce::roundToInt (vertDividers[3]), y1 + 3.0f, y2 - 3.0f);
        if (vertDividers[4] > 0.0f)
            g.drawVerticalLine (juce::roundToInt (vertDividers[4]), y2 + 3.0f, y3 - 3.0f);
        if (vertDividers[5] > 0.0f)
            g.drawVerticalLine (juce::roundToInt (vertDividers[5]), y3 + 3.0f, face.getBottom() - 5.0f);
    }
    else
    {
        const float step = bounds.getHeight() / 5.0f;
        for (int i = 1; i < 5; ++i)
            g.drawHorizontalLine (juce::roundToInt (step * static_cast<float> (i)), face.getX() + 8.0f, face.getRight() - 8.0f);
    }

    // Live DUCK / SC gain-reduction meter bar nestled cleanly along the bottom edge of the DUCK slider
    if (liveDuckGrDb > 0.08f && ! duckSlider.getBounds().isEmpty())
    {
        const auto db = duckSlider.getBounds().toFloat();
        const float meterW = juce::jmax (16.0f, db.getWidth() - 48.0f);
        const juce::Rectangle<float> track (db.getX() + 2.0f, db.getBottom() - 3.0f, meterW, 2.5f);
        g.setColour (juce::Colour (kBgVfdScreen));
        g.fillRoundedRectangle (track, 1.0f);

        const float frac = juce::jlimit (0.0f, 1.0f, liveDuckGrDb / 18.0f);
        const float fillW = track.getWidth() * frac;
        const bool extSc = sidechainBtn.getToggleState();
        const auto barCol = extSc ? juce::Colour (kAccentGreen) : juce::Colour (kSoloAmber);
        const juce::Rectangle<float> fill (track.getRight() - fillW, track.getY(), fillW, track.getHeight());
        g.setColour (barCol.withAlpha (0.92f));
        g.fillRoundedRectangle (fill, 1.0f);
    }
}

void MegaDelayEditor::ZoneBDrawer::resized()
{
    auto r = getLocalBounds().reduced (10, 6);
    if (r.isEmpty())
        return;

    vertDividers = { 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f };

    if (getWidth() >= 900)
    {
        numRows = 4;
        holdLabel.setVisible (true);
        morphLabel.setVisible (true);
        const int rowH = (r.getHeight() - 12) / 4;
        auto row1 = r.removeFromTop (rowH);
        r.removeFromTop (4);
        auto row2 = r.removeFromTop (rowH);
        r.removeFromTop (4);
        auto row3 = r.removeFromTop (rowH);
        r.removeFromTop (4);
        auto row4 = r;

        auto place1 = [&] (juce::Rectangle<int> slot, int h = 24) { return slot.withSizeKeepingCentre (slot.getWidth(), juce::jmin (h, slot.getHeight())); };

        constexpr int kFixedRow1 = 34 + 70 + 4 + 46 + 6 + 40 + 6 + 36 + 10 + 28 + 62 + 6 + 38 + 6 + 40 + 10 + 28 + 62 + 5 + 26 + 48;
        const int s1W = juce::jmax (64, (row1.getWidth() - kFixedRow1) / 4);

        spacingLabel.setBounds (row1.removeFromLeft (34));
        spacingBox.setBounds (place1 (row1.removeFromLeft (70)));
        row1.removeFromLeft (4);
        shapeBtn.setBounds (place1 (row1.removeFromLeft (46), 24));
        row1.removeFromLeft (6);

        taperLabel.setBounds (row1.removeFromLeft (40));
        taperSlider.setBounds (row1.removeFromLeft (s1W));
        row1.removeFromLeft (6);

        dragLabel.setBounds (row1.removeFromLeft (36));
        dragSlider.setBounds (row1.removeFromLeft (s1W));
        vertDividers[0] = static_cast<float> (row1.removeFromLeft (10).getCentreX());

        preampLabel.setBounds (row1.removeFromLeft (28));
        preampBox.setBounds (place1 (row1.removeFromLeft (62)));
        row1.removeFromLeft (6);

        driveLabel.setBounds (row1.removeFromLeft (38));
        driveSlider.setBounds (row1.removeFromLeft (s1W));
        row1.removeFromLeft (6);

        swellLabel.setBounds (row1.removeFromLeft (40));
        swellSlider.setBounds (row1.removeFromLeft (s1W));
        vertDividers[1] = static_cast<float> (row1.removeFromLeft (10).getCentreX());

        dacLabel.setBounds (row1.removeFromLeft (28));
        dacBox.setBounds (place1 (row1.removeFromLeft (62)));
        row1.removeFromLeft (5);

        clockLabel.setBounds (row1.removeFromLeft (26));
        clockBox.setBounds (place1 (row1));

        constexpr int kFixedRow2 = 36 + 4 + 36 + 6 + 58 + 4 + 50 + 4 + 42 + 4 + 50 + 10 + 34 + 52 + 4 + 46 + 4 + 44 + 10 + 46 + 5 + 38 + 4 + 38 + 4 + 38;
        const int flexRow2 = juce::jmax (150, row2.getWidth() - kFixedRow2);
        const int duckW = flexRow2 / 2;

        duckLabel.setBounds (row2.removeFromLeft (36));
        duckSlider.setBounds (row2.removeFromLeft (duckW));
        row2.removeFromLeft (4);
        sidechainBtn.setBounds (place1 (row2.removeFromLeft (36), 24));
        row2.removeFromLeft (6);

        fbCompBtn.setBounds (place1 (row2.removeFromLeft (58), 24));
        row2.removeFromLeft (4);
        freezeBtn.setBounds (place1 (row2.removeFromLeft (50), 24));
        row2.removeFromLeft (4);
        loopBtn.setBounds (place1 (row2.removeFromLeft (42), 24));
        row2.removeFromLeft (4);
        delayOffBtn.setBounds (place1 (row2.removeFromLeft (50), 24));
        vertDividers[2] = static_cast<float> (row2.removeFromLeft (10).getCentreX());

        holdLabel.setBounds (row2.removeFromLeft (34));
        rubberBtn.setBounds (place1 (row2.removeFromLeft (52), 24));
        row2.removeFromLeft (4);
        brakeBtn.setBounds (place1 (row2.removeFromLeft (46), 24));
        row2.removeFromLeft (4);
        warpBtn.setBounds (place1 (row2.removeFromLeft (44), 24));
        vertDividers[3] = static_cast<float> (row2.removeFromLeft (10).getCentreX());

        macroLabel.setBounds (row2.removeFromLeft (46));
        labBtn.setBounds (place1 (row2.removeFromRight (38), 24));
        row2.removeFromRight (4);
        insBtn.setBounds (place1 (row2.removeFromRight (38), 24));
        row2.removeFromRight (4);
        macroMapBtn.setBounds (place1 (row2.removeFromRight (38), 24));
        row2.removeFromRight (5);
        vstMacroSlider.setBounds (row2);

        constexpr int kFixedRow3 = 38 + 72 + 8 + 30 + 14 + 48 + 86 + 8 + 44 + 8 + 46 + 4 + 46 + 4 + 46;
        const int flexRow3 = juce::jmax (160, row3.getWidth() - kFixedRow3);
        const int xoverFreqW = flexRow3 / 2;

        xoverLabel.setBounds (row3.removeFromLeft (38));
        xoverBox.setBounds (place1 (row3.removeFromLeft (72)));
        row3.removeFromLeft (8);
        xoverFreqLabel.setBounds (row3.removeFromLeft (30));
        xoverFreqSlider.setBounds (row3.removeFromLeft (xoverFreqW));
        vertDividers[4] = static_cast<float> (row3.removeFromLeft (14).getCentreX());

        stereoLabel.setBounds (row3.removeFromLeft (48));
        stereoBox.setBounds (place1 (row3.removeFromLeft (86)));
        row3.removeFromLeft (8);
        widthLabel.setBounds (row3.removeFromLeft (44));
        modBtn.setBounds (place1 (row3.removeFromRight (46), 24));
        row3.removeFromRight (4);
        toneBtn.setBounds (place1 (row3.removeFromRight (46), 24));
        row3.removeFromRight (4);
        timeBtn.setBounds (place1 (row3.removeFromRight (46), 24));
        row3.removeFromRight (8);
        widthSlider.setBounds (row3);

        constexpr int kFixedRow4 = 28 + 76 + 10 + 36 + 14 + 46 + 44 + 6 + 6 + 44 + 8 + 46 + 4 + 46 + 4 + 46;
        const int flexRow4 = juce::jmax (160, row4.getWidth() - kFixedRow4);
        const int densW = flexRow4 / 2;

        eraLabel.setBounds (row4.removeFromLeft (28));
        eraBox.setBounds (place1 (row4.removeFromLeft (76)));
        row4.removeFromLeft (10);
        densityLabel.setBounds (row4.removeFromLeft (36));
        densitySlider.setBounds (row4.removeFromLeft (densW));
        vertDividers[5] = static_cast<float> (row4.removeFromLeft (14).getCentreX());

        shiftBtn.setBounds (place1 (row4.removeFromRight (46), 24));
        row4.removeFromRight (4);
        harmBtn.setBounds (place1 (row4.removeFromRight (46), 24));
        row4.removeFromRight (4);
        wearBtn.setBounds (place1 (row4.removeFromRight (46), 24));
        row4.removeFromRight (8);

        morphLabel.setBounds (row4.removeFromLeft (46));
        snapABtn.setBounds (place1 (row4.removeFromLeft (44), 24));
        row4.removeFromLeft (6);
        snapBBtn.setBounds (place1 (row4.removeFromRight (44), 24));
        row4.removeFromRight (6);
        abMorphSlider.setBounds (row4);
        return;
    }

    // Compact 5-row layout for narrow Column-mode windows (down to 580 px)
    numRows = 5;
    holdLabel.setVisible (false);
    morphLabel.setVisible (false);
    const int rowH = (r.getHeight() - 12) / 5;
    auto row1 = r.removeFromTop (rowH);
    r.removeFromTop (3);
    auto row2 = r.removeFromTop (rowH);
    r.removeFromTop (3);
    auto row3 = r.removeFromTop (rowH);
    r.removeFromTop (3);
    auto row4 = r.removeFromTop (rowH);
    r.removeFromTop (3);
    auto row5 = r;

    auto placeC = [&] (juce::Rectangle<int> slot, int h = 22) { return slot.withSizeKeepingCentre (slot.getWidth(), juce::jmin (h, slot.getHeight())); };

    spacingLabel.setBounds (row1.removeFromLeft (32));
    spacingBox.setBounds (placeC (row1.removeFromLeft (64)));
    row1.removeFromLeft (4);
    shapeBtn.setBounds (placeC (row1.removeFromLeft (44)));
    row1.removeFromLeft (5);
    preampLabel.setBounds (row1.removeFromLeft (26));
    preampBox.setBounds (placeC (row1.removeFromLeft (56)));
    row1.removeFromLeft (5);
    dacLabel.setBounds (row1.removeFromLeft (28));
    dacBox.setBounds (placeC (row1.removeFromLeft (58)));
    row1.removeFromLeft (5);
    clockLabel.setBounds (row1.removeFromLeft (26));
    clockBox.setBounds (placeC (row1.removeFromLeft (44)));
    row1.removeFromLeft (5);
    eraLabel.setBounds (row1.removeFromLeft (26));
    labBtn.setBounds (placeC (row1.removeFromRight (38)));
    row1.removeFromRight (3);
    insBtn.setBounds (placeC (row1.removeFromRight (38)));
    row1.removeFromRight (4);
    eraBox.setBounds (placeC (row1));

    constexpr int kFixedC2 = 38 + 4 + 34 + 4 + 36 + 4 + 38;
    const int sC2 = juce::jmax (84, (row2.getWidth() - kFixedC2) / 4);
    taperLabel.setBounds (row2.removeFromLeft (38));
    taperSlider.setBounds (row2.removeFromLeft (sC2));
    row2.removeFromLeft (4);
    dragLabel.setBounds (row2.removeFromLeft (34));
    dragSlider.setBounds (row2.removeFromLeft (sC2));
    row2.removeFromLeft (4);
    driveLabel.setBounds (row2.removeFromLeft (36));
    driveSlider.setBounds (row2.removeFromLeft (sC2));
    row2.removeFromLeft (4);
    swellLabel.setBounds (row2.removeFromLeft (38));
    swellSlider.setBounds (row2);

    constexpr int kFixedC3 = 30 + 54 + 2 + 22 + 3 + 38 + 64 + 2 + 32 + 3 + 42 + 2 + 42 + 2 + 42;
    const int availC3 = juce::jmax (96, row3.getWidth() - kFixedC3);
    const int xoverW3 = availC3 * 4 / 10;
    xoverLabel.setBounds (row3.removeFromLeft (30));
    xoverBox.setBounds (placeC (row3.removeFromLeft (54)));
    row3.removeFromLeft (2);
    xoverFreqLabel.setBounds (row3.removeFromLeft (22));
    xoverFreqSlider.setBounds (row3.removeFromLeft (xoverW3));
    row3.removeFromLeft (3);
    stereoLabel.setBounds (row3.removeFromLeft (38));
    stereoBox.setBounds (placeC (row3.removeFromLeft (64)));
    row3.removeFromLeft (2);
    widthLabel.setBounds (row3.removeFromLeft (32));
    modBtn.setBounds (placeC (row3.removeFromRight (42)));
    row3.removeFromRight (2);
    toneBtn.setBounds (placeC (row3.removeFromRight (42)));
    row3.removeFromRight (2);
    timeBtn.setBounds (placeC (row3.removeFromRight (42)));
    row3.removeFromRight (3);
    widthSlider.setBounds (row3);

    constexpr int kFixedC4 = 34 + 3 + 34 + 4 + 56 + 3 + 48 + 3 + 42 + 3 + 48 + 5 + 52 + 3 + 46 + 3 + 44;
    const int duckC4 = juce::jmax (74, row4.getWidth() - kFixedC4);
    duckLabel.setBounds (row4.removeFromLeft (34));
    duckSlider.setBounds (row4.removeFromLeft (duckC4));
    row4.removeFromLeft (3);
    sidechainBtn.setBounds (placeC (row4.removeFromLeft (34)));
    row4.removeFromLeft (4);
    fbCompBtn.setBounds (placeC (row4.removeFromLeft (56)));
    row4.removeFromLeft (3);
    freezeBtn.setBounds (placeC (row4.removeFromLeft (48)));
    row4.removeFromLeft (3);
    loopBtn.setBounds (placeC (row4.removeFromLeft (42)));
    row4.removeFromLeft (3);
    delayOffBtn.setBounds (placeC (row4.removeFromLeft (48)));
    row4.removeFromLeft (5);
    rubberBtn.setBounds (placeC (row4.removeFromLeft (52)));
    row4.removeFromLeft (3);
    brakeBtn.setBounds (placeC (row4.removeFromLeft (46)));
    row4.removeFromLeft (3);
    warpBtn.setBounds (placeC (row4));

    constexpr int kFixedC5 = 30 + 3 + 38 + 2 + 34 + 3 + 36 + 2 + 36 + 3 + 42 + 2 + 42 + 2 + 42;
    const int sC5 = juce::jmax (48, (row5.getWidth() - kFixedC5) / 3);
    densityLabel.setBounds (row5.removeFromLeft (30));
    densitySlider.setBounds (row5.removeFromLeft (sC5));
    row5.removeFromLeft (3);
    macroLabel.setBounds (row5.removeFromLeft (38));
    vstMacroSlider.setBounds (row5.removeFromLeft (sC5));
    row5.removeFromLeft (2);
    macroMapBtn.setBounds (placeC (row5.removeFromLeft (34)));
    row5.removeFromLeft (3);
    shiftBtn.setBounds (placeC (row5.removeFromRight (42)));
    row5.removeFromRight (2);
    harmBtn.setBounds (placeC (row5.removeFromRight (42)));
    row5.removeFromRight (2);
    wearBtn.setBounds (placeC (row5.removeFromRight (42)));
    row5.removeFromRight (3);
    snapABtn.setBounds (placeC (row5.removeFromLeft (36)));
    row5.removeFromLeft (2);
    snapBBtn.setBounds (placeC (row5.removeFromRight (36)));
    row5.removeFromRight (2);
    abMorphSlider.setBounds (row5);
}

//==============================================================================
// MegaDelayEditor::TapStrip
//==============================================================================
MegaDelayEditor::TapStrip::TapStrip (MegaDelayEditor& ownerEditor, MegaDelayProcessor& processor, int tapIndex)
    : editor (ownerEditor), proc (processor), index (tapIndex)
{
    auto& apvts = proc.getAPVTS();
    auto paramId = [this] (const char* suffix) { return "tap" + juce::String (index) + suffix; };

    rawMute      = apvts.getRawParameterValue (paramId ("mute"));
    rawScaleDeg  = apvts.getRawParameterValue (paramId ("scaleDeg"));
    rawDetune    = apvts.getRawParameterValue (paramId ("detune"));
    rawClkRate   = apvts.getRawParameterValue (paramId ("clkRate"));
    rawTransRev  = apvts.getRawParameterValue (paramId ("transRev"));
    rawModTarget = apvts.getRawParameterValue (paramId ("modTarget"));
    rawModDepth  = apvts.getRawParameterValue (paramId ("modDepth"));

    titleLabel.setText ("Empty", juce::dontSendNotification);
    configureSmallLabel (titleLabel, juce::Justification::centredLeft, 11.5f, juce::Colour (kTextSecond));
    titleLabel.setEditable (false, true, false);
    titleLabel.setTooltip ("Click to rename");
    titleLabel.setInterceptsMouseClicks (false, false);
    addAndMakeVisible (titleLabel);

    configureActionButton (fxBtn);
    fxBtn.getProperties().set ("chickletHasLed", true);
    fxBtn.getProperties().set ("chickletLedColour", static_cast<int> (kAccentGreen));
    fxBtn.getProperties().set ("chickletLedOn", false);
    fxBtn.setColour (juce::TextButton::textColourOffId, juce::Colour (kTextSecond));
    fxBtn.setTooltip ("Toggle FX or delay");
    fxBtn.onClick = [this]
    {
        setFxBayActive (! fxBayActive);
    };
    addAndMakeVisible (fxBtn);

    resourceMeter.updateMetrics (index, 0.0f, proc.getTapMemoryBytes (index));
    addChildComponent (resourceMeter);

    configureToggleTextButton (sleepBtn);
    sleepBtn.getProperties().set ("chickletIcon", "sleep");
    sleepBtn.setTooltip ("Auto sleep tap");
    addChildComponent (sleepBtn);
    sleepAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (apvts, paramId ("autoSleep"), sleepBtn);

    if (index == 0)
    {
        configureActionButton (sourceBtn);
        sourceBtn.getProperties().set ("chickletIcon", "route_in");
        sourceBtn.setEnabled (false);
        sourceBtn.setTooltip ("Direct input feed");
    }
    else
    {
        configureToggleTextButton (sourceBtn);
        sourceBtn.getProperties().set ("chickletIcon", "route_parallel");
        sourceBtn.setTooltip ("Parallel or serial");
        sourceBtn.onClick = [this]
        {
            const bool makeSerial = sourceBtn.getToggleState();
            proc.setTapSerialBlendParam (index, makeSerial ? 1.0f : 0.0f);
            sourceBtn.getProperties().set ("chickletIcon", makeSerial ? "route_serial" : "route_parallel");
            sourceBtn.repaint();
        };
    }
    addAndMakeVisible (sourceBtn);

    for (int i = 0; i < kNumSubdivs; ++i)
        subdivBox.addItem (kSubdivTable[static_cast<size_t> (i)].label, i + 1);
    subdivBox.setColour (juce::ComboBox::backgroundColourId, juce::Colour (kBgVfdScreen));
    subdivBox.setColour (juce::ComboBox::textColourId, juce::Colour (kVfdAccent));
    subdivBox.setColour (juce::ComboBox::outlineColourId, juce::Colour (kVfdBezel));
    subdivBox.setTooltip ("Tap delay subdivision");
    addAndMakeVisible (subdivBox);
    if (auto* subdivParam = apvts.getParameter (paramId ("subdiv")))
    {
        subdivAtt = std::make_unique<juce::ParameterAttachment> (
            *subdivParam,
            [this] (float plainVal)
            {
                const juce::ScopedValueSetter<bool> guard (ignoreSubdivChange, true);
                const int idx = juce::jlimit (0, kNumSubdivs - 1, juce::roundToInt (plainVal));
                subdivBox.setSelectedItemIndex (idx, juce::dontSendNotification);
            });
        subdivAtt->sendInitialUpdate();
    }
    subdivBox.onChange = [this]
    {
        if (constructing || ignoreSubdivChange)
            return;
        const int selIdx = subdivBox.getSelectedItemIndex();
        if (selIdx >= 0 && selIdx < kNumSubdivs && subdivAtt != nullptr)
            subdivAtt->setValueAsCompleteGesture (static_cast<float> (selIdx));
        if (proc.isTapUsingFreeTime (index))
            proc.clearTapFreeTime (index);
    };

    configureVfdLabel (delayReadoutLabel, juce::Justification::centredRight, 11.0f);
    delayReadoutLabel.setTooltip ("Double-click to edit");
    delayReadoutLabel.setInterceptsMouseClicks (false, false);
    addAndMakeVisible (delayReadoutLabel);

    configureSmallLabel (pluginNameLabel, juce::Justification::centred, 11.0f, juce::Colour (kTextMuted));
    pluginNameLabel.setVisible (false);

    configureActionButton (pluginActionBtn);
    pluginActionBtn.setTooltip ("Load tap plugin");
    pluginActionBtn.onClick = [this] { triggerLoadOrClear(); };
    addChildComponent (pluginActionBtn);

    configureToggleTextButton (guiBtn);
    guiBtn.setClickingTogglesState (false);
    guiBtn.setTooltip ("Plugin editor window");
    guiBtn.onClick = [this]
    {
        if (editor.hostWindows[static_cast<size_t> (index)] != nullptr)
            editor.closeHostWindow (index);
        else
            editor.openHostWindow (index);
    };
    addChildComponent (guiBtn);

    configureToggleTextButton (bypassBtn, juce::Colour (kSoloAmber), juce::Colour (kAccentInk));
    bypassBtn.setTooltip ("Bypass hosted plugin");
    addChildComponent (bypassBtn);
    bypassAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (apvts, paramId ("bypass"), bypassBtn);

    configureActionButton (dspBtn);
    dspBtn.getProperties().set ("chickletHasLed", true);
    dspBtn.getProperties().set ("chickletLedColour", static_cast<int> (kAccentGreen));
    dspBtn.getProperties().set ("chickletLedOn", proc.hasActiveTapZoneBEffects (index));
    dspBtn.setColour (juce::TextButton::textColourOffId, juce::Colour (kTextSecond));
    dspBtn.setTooltip ("Tap playhead voicing");
    dspBtn.onClick = [this]
    {
        setFxExpanded (! fxExpanded);
        editor.onTapFxExpansionChanged();
    };
    addChildComponent (dspBtn);

    configureToggleTextButton (phaseBtn);
    phaseBtn.setTooltip ("Invert tap polarity");
    addAndMakeVisible (phaseBtn);
    phaseAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (apvts, paramId ("phase"), phaseBtn);

    configureToggleTextButton (muteBtn, juce::Colour (kDangerRed), juce::Colour (kTextPrimary));
    muteBtn.setTooltip ("Mute this tap");
    addAndMakeVisible (muteBtn);
    muteAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (apvts, paramId ("mute"), muteBtn);

    configureToggleTextButton (soloBtn, juce::Colour (kSoloAmber), juce::Colour (kAccentInk));
    soloBtn.setTooltip ("Solo this tap");
    addAndMakeVisible (soloBtn);
    soloAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (apvts, paramId ("solo"), soloBtn);

    configureSmallLabel (lpLabel, juce::Justification::centredLeft, 11.0f, juce::Colour (kTextSecond));
    addAndMakeVisible (lpLabel);
    configureLinearSlider (lpSlider, juce::Slider::LinearHorizontal, 44, 18);
    lpSlider.setTooltip ("Low-pass filter cutoff");
    lpSlider.getProperties().set ("clapParamId", paramId ("hiCut"));
    addAndMakeVisible (lpSlider);
    lpAtt = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (apvts, paramId ("hiCut"), lpSlider);
    configureFreqSliderFormatting (lpSlider);
    lpSlider.updateText();

    configureSmallLabel (hpLabel, juce::Justification::centredLeft, 11.0f, juce::Colour (kTextSecond));
    addAndMakeVisible (hpLabel);
    configureLinearSlider (hpSlider, juce::Slider::LinearHorizontal, 44, 18);
    hpSlider.setTooltip ("High-pass filter cutoff");
    hpSlider.getProperties().set ("clapParamId", paramId ("loCut"));
    addAndMakeVisible (hpSlider);
    hpAtt = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (apvts, paramId ("loCut"), hpSlider);
    configureFreqSliderFormatting (hpSlider);
    hpSlider.updateText();

    configureSmallLabel (pnLabel, juce::Justification::centredLeft, 11.0f, juce::Colour (kTextSecond));
    addAndMakeVisible (pnLabel);
    configureLinearSlider (pnSlider, juce::Slider::LinearHorizontal, 44, 18);
    pnSlider.setTooltip ("Stereo pan position");
    pnSlider.getProperties().set ("clapParamId", paramId ("pan"));
    addAndMakeVisible (pnSlider);
    pnAtt = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (apvts, paramId ("pan"), pnSlider);
    configurePanSliderFormatting (pnSlider);
    pnSlider.updateText();

    configureSmallLabel (gainLabel, juce::Justification::centredLeft, 11.0f, juce::Colour (kTextSecond));
    addAndMakeVisible (gainLabel);
    configureLinearSlider (gainSlider, juce::Slider::LinearHorizontal, 46, 18);
    gainSlider.setTooltip ("Tap output level");
    gainSlider.getProperties().set ("clapParamId", paramId ("gain"));
    addAndMakeVisible (gainSlider);
    gainAtt = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (apvts, paramId ("gain"), gainSlider);
    configureDbGainSliderFormatting (gainSlider);
    gainSlider.updateText();

    // Expandable Zone B per-tap controls
    configureToggleTextButton (revBtn, juce::Colour (kSoloAmber), juce::Colour (kAccentInk));
    revBtn.setTooltip ("Reverse tap playhead");
    addChildComponent (revBtn);
    revAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (apvts, paramId ("reverse"), revBtn);

    configureSmallLabel (pitchLabel, juce::Justification::centredLeft, 10.5f, juce::Colour (kTextSecond));
    addChildComponent (pitchLabel);
    configureVfdComboBox (pitchBox, { "-12", "-7", "-5", "0", "+5", "+7", "+12" }, "Tap pitch shift");
    addChildComponent (pitchBox);
    pitchAtt = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (apvts, paramId ("pitch"), pitchBox);

    configureSmallLabel (fltLabel, juce::Justification::centredLeft, 10.5f, juce::Colour (kTextSecond));
    addChildComponent (fltLabel);
    configureVfdComboBox (fltModeBox, { "12DB", "24LP", "24BP", "24HP" }, "Tap filter slope");
    addChildComponent (fltModeBox);
    fltModeAtt = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (apvts, paramId ("fltMode"), fltModeBox);

    configureSmallLabel (bandLabel, juce::Justification::centredLeft, 10.5f, juce::Colour (kTextSecond));
    addChildComponent (bandLabel);
    configureVfdComboBox (bandBox, { "Auto", "Full", "Low", "High" }, "Tap crossover band");
    addChildComponent (bandBox);
    bandAtt = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (apvts, paramId ("band"), bandBox);

    configureSmallLabel (msLabel, juce::Justification::centredLeft, 10.5f, juce::Colour (kTextSecond));
    addChildComponent (msLabel);
    configureVfdComboBox (msBox, { "Auto", "L/R", "Mid", "Side", "Ping" }, "Tap stereo channel");
    addChildComponent (msBox);
    msAtt = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (apvts, paramId ("msMode"), msBox);

    configureActionButton (macBtn);
    macBtn.getProperties().set ("chickletHasLed", true);
    macBtn.getProperties().set ("chickletLedColour", static_cast<int> (kAccentGreen));
    macBtn.getProperties().set ("chickletLedOn", false);
    macBtn.setColour (juce::TextButton::textColourOffId, juce::Colour (kTextSecond));
    macBtn.setTooltip ("Pick macro parameter");
    macBtn.onClick = [this] { showMacroPicker(); };
    addChildComponent (macBtn);

    configureActionButton (tapModBtn);
    tapModBtn.getProperties().set ("chickletHasLed", true);
    tapModBtn.getProperties().set ("chickletLedColour", static_cast<int> (kAccentGreen));
    tapModBtn.getProperties().set ("chickletLedOn", false);
    tapModBtn.setColour (juce::TextButton::textColourOffId, juce::Colour (kTextSecond));
    tapModBtn.setTooltip ("Per-tap pitch and clock");
    tapModBtn.onClick = [this] { showTapVoiceCallout(); };
    addChildComponent (tapModBtn);

    configureSmallLabel (resLabel, juce::Justification::centredLeft, 11.0f, juce::Colour (kTextSecond));
    addAndMakeVisible (resLabel);
    configureLinearSlider (resSlider, juce::Slider::RotaryHorizontalVerticalDrag, 40, 18);
    resSlider.setTooltip ("Tap filter resonance");
    resSlider.getProperties().set ("clapParamId", paramId ("res"));
    addAndMakeVisible (resSlider);
    resAtt = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (apvts, paramId ("res"), resSlider);
    configurePercentSliderFormatting (resSlider);
    resSlider.updateText();

    configureSmallLabel (dispLabel, juce::Justification::centredLeft, 10.5f, juce::Colour (kTextSecond));
    addChildComponent (dispLabel);
    configureLinearSlider (dispSlider, juce::Slider::LinearHorizontal, 42, 18);
    dispSlider.setTooltip ("All-pass tap dispersion");
    dispSlider.getProperties().set ("clapParamId", paramId ("disp"));
    addChildComponent (dispSlider);
    dispAtt = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (apvts, paramId ("disp"), dispSlider);
    configurePercentSliderFormatting (dispSlider);
    dispSlider.updateText();

    configureSmallLabel (atkLabel, juce::Justification::centredLeft, 10.5f, juce::Colour (kTextSecond));
    addChildComponent (atkLabel);
    configureLinearSlider (atkSlider, juce::Slider::LinearHorizontal, 42, 18);
    atkSlider.setTooltip ("Soften tap attack");
    atkSlider.getProperties().set ("clapParamId", paramId ("attack"));
    addChildComponent (atkSlider);
    atkAtt = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (apvts, paramId ("attack"), atkSlider);
    configurePercentSliderFormatting (atkSlider);
    atkSlider.updateText();

    configureSmallLabel (vstMixLabel, juce::Justification::centredLeft, 10.5f, juce::Colour (kTextSecond));
    addChildComponent (vstMixLabel);
    configureLinearSlider (vstMixSlider, juce::Slider::LinearHorizontal, 42, 18);
    vstMixSlider.setTooltip ("Hosted plugin wet mix");
    vstMixSlider.getProperties().set ("clapParamId", paramId ("vstMix"));
    addChildComponent (vstMixSlider);
    vstMixAtt = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (apvts, paramId ("vstMix"), vstMixSlider);
    configurePercentSliderFormatting (vstMixSlider);
    vstMixSlider.updateText();

    setRowMode (true);
    constructing = false;
}

MegaDelayEditor::TapStrip::~TapStrip()
{
    // Tear the inline editors down without touching the parent editor, whose members may already be gone.
    // A pending rename is kept, not reverted.
    if (nameEditor != nullptr)
    {
        auto ed = std::move (nameEditor);
        ed->onTextChange = nullptr;
        ed->onReturnKey = nullptr;
        ed->onEscapeKey = nullptr;
        ed->onFocusLost = nullptr;
        proc.setTapCustomName (index, ed->getText());
        removeChildComponent (ed.get());
    }

    if (delayEditor != nullptr)
    {
        auto ed = std::move (delayEditor);
        ed->onReturnKey = nullptr;
        ed->onEscapeKey = nullptr;
        ed->onFocusLost = nullptr;
        removeChildComponent (ed.get());
    }
}

void MegaDelayEditor::TapStrip::updateDelayEditorBounds()
{
    if (delayEditor == nullptr)
        return;

    auto b = delayReadoutLabel.getBounds();
    b.setWidth (juce::jmax (62, b.getWidth()));
    b.setHeight (juce::jmax (18, b.getHeight()));
    delayEditor->setBounds (b.constrainedWithin (getLocalBounds().reduced (2)));
}

void MegaDelayEditor::TapStrip::beginDelayEdit()
{
    struct DelayInlineEditor : public juce::TextEditor
    {
        DelayInlineEditor() : juce::TextEditor ("TapDelayMsEditor") {}
        bool keyPressed (const juce::KeyPress& key) override
        {
            if (key == juce::KeyPress::returnKey && onReturnKey != nullptr)
            {
                auto cb = onReturnKey;
                cb();
                return true;
            }
            if (key == juce::KeyPress::escapeKey && onEscapeKey != nullptr)
            {
                auto cb = onEscapeKey;
                cb();
                return true;
            }
            return juce::TextEditor::keyPressed (key);
        }
    };

    commitNameEdit();
    commitDelayEdit();
    delayEditingStartMs = juce::Time::getMillisecondCounter();

    auto ed = std::make_unique<DelayInlineEditor>();
    ed->setMultiLine (false);
    ed->setReturnKeyStartsNewLine (false);
    ed->setScrollbarsShown (false);
    ed->setPopupMenuEnabled (true);
    ed->setWantsKeyboardFocus (true);
    ed->setInputRestrictions (12, "0123456789. mMsS");
    ed->setFont (juce::FontOptions ("Google Sans", 11.0f, juce::Font::bold));
    ed->setIndents (4, 1);
    ed->setBorder (juce::BorderSize<int> (1));
    ed->setColour (juce::TextEditor::backgroundColourId, juce::Colour (kBgVfdScreen));
    ed->setColour (juce::TextEditor::textColourId, juce::Colour (kVfdAccent));
    ed->setColour (juce::TextEditor::highlightColourId, juce::Colour (0x4474c69d));
    ed->setColour (juce::TextEditor::highlightedTextColourId, juce::Colour (0xffffffff));
    ed->setColour (juce::TextEditor::outlineColourId, juce::Colour (kAccentGreen));
    ed->setColour (juce::TextEditor::focusedOutlineColourId, juce::Colour (0xff8fd4b2));
    editingDelayInitialText = juce::String (proc.getTapEffectiveDelayMs (index), 1);
    ed->setText (editingDelayInitialText, false);
    ed->selectAll();

    juce::Component::SafePointer<TapStrip> safeThis (this);
    ed->onReturnKey = [safeThis]
    {
        if (safeThis != nullptr)
            safeThis->commitDelayEdit();
    };
    ed->onEscapeKey = [safeThis]
    {
        if (safeThis != nullptr)
            safeThis->cancelDelayEdit();
    };
    ed->onFocusLost = [safeThis]
    {
        if (safeThis == nullptr || safeThis->delayEditor == nullptr)
            return;

        if ((juce::Time::getMillisecondCounter() - safeThis->delayEditingStartMs) < 180u)
        {
            safeThis->delayEditor->grabKeyboardFocus();
            return;
        }
        safeThis->commitDelayEdit();
    };

    delayEditor = std::move (ed);
    updateDelayEditorBounds();
    addAndMakeVisible (*delayEditor);
    delayEditor->toFront (true);

    juce::Component::SafePointer<juce::TextEditor> safeEd (delayEditor.get());
    juce::MessageManager::callAsync ([safeEd]
    {
        if (safeEd != nullptr && safeEd->isShowing())
        {
            safeEd->grabKeyboardFocus();
            safeEd->selectAll();
        }
    });
    repaint();
}

void MegaDelayEditor::TapStrip::commitDelayEdit()
{
    if (delayEditor == nullptr)
        return;

    auto ed = std::move (delayEditor);
    ed->onReturnKey = nullptr;
    ed->onEscapeKey = nullptr;
    ed->onFocusLost = nullptr;

    const auto rawText = ed->getText().trim();
    if (rawText != editingDelayInitialText.trim())
    {
        const auto upper = rawText.toUpperCase();
        const bool inSeconds = upper.endsWithChar ('S') && ! upper.endsWith ("MS"); // "0.5 s" means seconds
        const auto cleaned = upper.trimCharactersAtEnd ("MS ").trim();
        if (cleaned.isNotEmpty() && cleaned.containsAnyOf ("0123456789"))
        {
            const float parsedMs = static_cast<float> (cleaned.getDoubleValue()) * (inSeconds ? 1000.0f : 1.0f);
            if (std::isfinite (parsedMs) && parsedMs > 0.0f)
            {
                auto& apvtsRef = proc.getAPVTS();
                auto* ft = apvtsRef.getParameter ("tap" + juce::String (index) + "freeTime");
                auto* fr = apvtsRef.getParameter ("tap" + juce::String (index) + "freeRatio");
                if (ft != nullptr) ft->beginChangeGesture();
                if (fr != nullptr) fr->beginChangeGesture();
                proc.setTapFreeDelayMs (index, parsedMs);
                if (fr != nullptr) fr->endChangeGesture();
                if (ft != nullptr) ft->endChangeGesture();
                editor.timeline.refresh();
                editor.routingDiagram.refresh();
            }
        }
    }

    removeChildComponent (ed.get());
    refreshDynamicState (editor.hostWindows[static_cast<size_t> (index)] != nullptr);
    repaint();
}

void MegaDelayEditor::TapStrip::cancelDelayEdit()
{
    if (delayEditor == nullptr)
        return;

    auto ed = std::move (delayEditor);
    ed->onReturnKey = nullptr;
    ed->onEscapeKey = nullptr;
    ed->onFocusLost = nullptr;

    removeChildComponent (ed.get());
    refreshDynamicState (editor.hostWindows[static_cast<size_t> (index)] != nullptr);
    repaint();
}

void MegaDelayEditor::TapStrip::updateNameEditorBounds()
{
    if (nameEditor == nullptr)
        return;

    auto b = titleLabel.getBounds();
    if (rowMode)
        b.setWidth (juce::jmax (108, b.getWidth()));
    b.setHeight (juce::jmax (18, b.getHeight()));
    nameEditor->setBounds (b.constrainedWithin (getLocalBounds().reduced (2)));
}

void MegaDelayEditor::TapStrip::beginNameEdit()
{
    commitNameEdit();
    editingOriginalName = proc.getTapCustomName (index);
    editingStartMs = juce::Time::getMillisecondCounter();

    auto ed = std::make_unique<StripInlineEditor>();
    ed->openedMs = editingStartMs;
    ed->setMultiLine (false);
    ed->setReturnKeyStartsNewLine (false);
    ed->setScrollbarsShown (false);
    ed->setPopupMenuEnabled (true);
    ed->setWantsKeyboardFocus (true);
    ed->setInputRestrictions (32);
    ed->setFont (juce::FontOptions ("Google Sans", 11.0f, juce::Font::bold));
    ed->setIndents (4, 1);
    ed->setBorder (juce::BorderSize<int> (1));
    ed->setColour (juce::TextEditor::backgroundColourId, juce::Colour (kBgVfdScreen));
    ed->setColour (juce::TextEditor::textColourId, juce::Colour (kVfdAccent));
    ed->setColour (juce::TextEditor::highlightColourId, juce::Colour (0x4474c69d));
    ed->setColour (juce::TextEditor::highlightedTextColourId, juce::Colour (0xffffffff));
    ed->setColour (juce::TextEditor::outlineColourId, juce::Colour (kAccentGreen));
    ed->setColour (juce::TextEditor::focusedOutlineColourId, juce::Colour (0xff8fd4b2));
    ed->setTextToShowWhenEmpty ("Tap " + juce::String (index + 1).paddedLeft ('0', 2),
                                juce::Colour (kTextMuted));
    ed->setText (editingOriginalName, false);
    ed->selectAll();

    juce::Component::SafePointer<TapStrip> safeThis (this);
    ed->onTextChange = [safeThis]
    {
        if (safeThis != nullptr && safeThis->nameEditor != nullptr)
            safeThis->proc.setTapCustomName (safeThis->index, safeThis->nameEditor->getText());
    };
    ed->onReturnKey = [safeThis]
    {
        if (safeThis != nullptr)
            safeThis->commitNameEdit();
    };
    ed->onEscapeKey = [safeThis]
    {
        if (safeThis != nullptr)
            safeThis->cancelNameEdit();
    };
    ed->onFocusLost = [safeThis]
    {
        if (safeThis == nullptr || safeThis->nameEditor == nullptr)
            return;

        if ((juce::Time::getMillisecondCounter() - safeThis->editingStartMs) < 180u)
        {
            safeThis->nameEditor->grabKeyboardFocus();
            return;
        }
        safeThis->commitNameEdit();
    };
    ed->onQuickDoubleClick = [safeThis]
    {
        if (safeThis != nullptr)
        {
            safeThis->cancelNameEdit();
            safeThis->editor.openTapGuiOrLoadMenu (safeThis->index);
        }
    };

    nameEditor = std::move (ed);
    updateNameEditorBounds();
    addAndMakeVisible (*nameEditor);
    nameEditor->toFront (true);

    juce::Component::SafePointer<juce::TextEditor> safeEd (nameEditor.get());
    juce::MessageManager::callAsync ([safeEd]
    {
        if (safeEd != nullptr && safeEd->isShowing())
        {
            safeEd->grabKeyboardFocus();
            safeEd->selectAll();
        }
    });
    repaint();
}

void MegaDelayEditor::TapStrip::commitNameEdit()
{
    if (nameEditor == nullptr)
        return;

    auto ed = std::move (nameEditor);
    ed->onTextChange = nullptr;
    ed->onReturnKey = nullptr;
    ed->onEscapeKey = nullptr;
    ed->onFocusLost = nullptr;

    proc.setTapCustomName (index, ed->getText());
    removeChildComponent (ed.get());
    refreshDynamicState (editor.hostWindows[static_cast<size_t> (index)] != nullptr);
    repaint();
}

void MegaDelayEditor::TapStrip::cancelNameEdit()
{
    if (nameEditor == nullptr)
        return;

    auto ed = std::move (nameEditor);
    ed->onTextChange = nullptr;
    ed->onReturnKey = nullptr;
    ed->onEscapeKey = nullptr;
    ed->onFocusLost = nullptr;

    proc.setTapCustomName (index, editingOriginalName);
    removeChildComponent (ed.get());
    refreshDynamicState (editor.hostWindows[static_cast<size_t> (index)] != nullptr);
    repaint();
}

juce::String MegaDelayEditor::TapStrip::getTooltip()
{
    if (badgeHovered)
        return proc.getSlot (index).hasInstance() ? "Clear tap plugin" : "Load tap plugin";

    const auto mouseLocal = getMouseXYRelative();
    if (! fxBayActive && delayReadoutLabel.isVisible() && delayReadoutLabel.getBounds().expanded (2).contains (mouseLocal))
        return "Double-click to edit";

    if (titleLabel.getBounds().expanded (2).contains (mouseLocal))
        return "Click to rename";

    return {};
}

void MegaDelayEditor::TapStrip::mouseMove (const juce::MouseEvent& e)
{
    const bool overBadge = badgeBounds.expanded (2.0f).contains (e.position);
    const bool overTitle = titleLabel.getBounds().expanded (2).toFloat().contains (e.position);
    const bool overDelay = ! fxBayActive && delayReadoutLabel.isVisible() && delayReadoutLabel.getBounds().expanded (2).toFloat().contains (e.position);
    setMouseCursor ((overBadge || overTitle || overDelay) ? juce::MouseCursor::PointingHandCursor
                                                          : juce::MouseCursor::NormalCursor);

    if (overBadge != badgeHovered)
    {
        badgeHovered = overBadge;
        repaint (badgeBounds.expanded (3.0f).toNearestInt());
    }
}

void MegaDelayEditor::TapStrip::mouseExit (const juce::MouseEvent&)
{
    setMouseCursor (juce::MouseCursor::NormalCursor);
    if (badgeHovered)
    {
        badgeHovered = false;
        repaint (badgeBounds.expanded (3.0f).toNearestInt());
    }
}

void MegaDelayEditor::TapStrip::mouseDown (const juce::MouseEvent& e)
{
    proc.setSelectedTapForTempo (index);
    if (nameEditor != nullptr && ! nameEditor->getBounds().toFloat().contains (e.position))
        commitNameEdit();
    if (delayEditor != nullptr && ! delayEditor->getBounds().toFloat().contains (e.position))
        commitDelayEdit();

    if (e.mods.isPopupMenu() || e.mods.isRightButtonDown())
    {
        juce::PopupMenu menu;
        menu.setLookAndFeel (&editor.lookAndFeel);
        const int activeTaps = proc.getActiveTapCount();
        menu.addSectionHeader ("Tap " + juce::String (index + 1).paddedLeft ('0', 2));
        menu.addItem (1, "Copy Tap Strip");
        menu.addItem (2, "Paste Tap Strip", proc.hasTapStripClipboard());
        menu.addSeparator();
        menu.addItem (3, "Move Tap Earlier", index > 0);
        menu.addItem (4, "Move Tap Later", index + 1 < activeTaps);
        menu.addSeparator();
        menu.addItem (5, "Open Tap Voice & Mod...");
        menu.addItem (6, "Reset Tap to Default");

        juce::Component::SafePointer<TapStrip> safeStrip (this);
        menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this),
                            [safeStrip] (int id)
                            {
                                if (safeStrip == nullptr || id <= 0)
                                    return;
                                auto& p = safeStrip->proc;
                                const int idx = safeStrip->index;
                                if (id == 1)      p.copyTapStrip (idx);
                                else if (id == 2) { p.pasteTapStrip (idx, true); safeStrip->editor.refreshAfterPresetLoaded(); }
                                else if (id == 3) { p.moveTapStrip (idx, idx - 1); safeStrip->editor.refreshAfterPresetLoaded(); }
                                else if (id == 4) { p.moveTapStrip (idx, idx + 1); safeStrip->editor.refreshAfterPresetLoaded(); }
                                else if (id == 5) safeStrip->showTapVoiceCallout();
                                else if (id == 6) { p.resetTapStrip (idx); safeStrip->editor.refreshAfterPresetLoaded(); }
                            });
        return;
    }

    if (e.mods.isLeftButtonDown() && nameEditor == nullptr && delayEditor == nullptr)
    {
        reorderDragCandidate = true;
        reorderDragging = false;
    }
}

void MegaDelayEditor::TapStrip::mouseDrag (const juce::MouseEvent& e)
{
    if (! reorderDragCandidate)
        return;

    if (! reorderDragging && e.getDistanceFromDragStart() >= 7)
    {
        reorderDragging = true;
        ++badgeClickToken; // cancel any pending badge load/clear click
        setMouseCursor (juce::MouseCursor::DraggingHandCursor);
    }

    if (reorderDragging)
    {
        const auto posInContainer = e.getEventRelativeTo (&editor.tapContainer).position;
        editor.updateTapStripDragReorder (index, posInContainer);
    }
}

void MegaDelayEditor::TapStrip::mouseUp (const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu() || e.mods.isRightButtonDown())
    {
        if (reorderDragging)
        {
            reorderDragging = false;
            setMouseCursor (juce::MouseCursor::NormalCursor);
            editor.cancelTapStripDragReorder();
        }
        reorderDragCandidate = false;
        return;
    }

    if (reorderDragging)
    {
        reorderDragging = false;
        reorderDragCandidate = false;
        setMouseCursor (juce::MouseCursor::NormalCursor);
        editor.commitTapStripDragReorder();
        return;
    }
    reorderDragCandidate = false;
    if (! e.mouseWasDraggedSinceMouseDown() && e.getNumberOfClicks() == 1)
    {
        if (badgeBounds.expanded (2.0f).contains (e.position))
        {
            if (proc.getSlot (index).hasInstance())
            {
                // Wait out the double-click window so a double-click opens the GUI instead of clearing the plugin
                const int token = ++badgeClickToken;
                juce::Component::SafePointer<TapStrip> safeThis (this);
                juce::Timer::callAfterDelay (juce::MouseEvent::getDoubleClickTimeout() + 40, [safeThis, token]
                {
                    if (safeThis != nullptr && safeThis->badgeClickToken == token)
                        safeThis->triggerLoadOrClear();
                });
            }
            else
            {
                triggerLoadOrClear();
            }
            return;
        }

        const auto titleHit = titleLabel.getBounds().expanded (2).toFloat();
        if (titleHit.contains (e.position))
            beginNameEdit();
    }
}

void MegaDelayEditor::TapStrip::mouseDoubleClick (const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu() || e.mods.isRightButtonDown())
        return;

    ++badgeClickToken; // cancels a pending badge clear
    cancelNameEdit();
    if (! fxBayActive && delayReadoutLabel.isVisible() && delayReadoutLabel.getBounds().expanded (2).toFloat().contains (e.position))
    {
        beginDelayEdit();
        return;
    }

    cancelDelayEdit();
    editor.openTapGuiOrLoadMenu (index);
}

void MegaDelayEditor::TapStrip::updateBayVisibility()
{
    // Delay Time + Ø/M/S section (when fxBayActive == false)
    sourceBtn.setVisible (! fxBayActive);
    subdivBox.setVisible (! fxBayActive);
    delayReadoutLabel.setVisible (! fxBayActive);
    phaseBtn.setVisible (! fxBayActive);
    muteBtn.setVisible (! fxBayActive);
    soloBtn.setVisible (! fxBayActive);

    // Load(or Clear)/0%-0MB + Sleep/BYP/GUI/VOX section (when fxBayActive == true)
    pluginActionBtn.setVisible (fxBayActive);
    resourceMeter.setVisible (fxBayActive);
    sleepBtn.setVisible (fxBayActive);
    bypassBtn.setVisible (fxBayActive);
    guiBtn.setVisible (fxBayActive);
    dspBtn.setVisible (fxBayActive);
}

void MegaDelayEditor::TapStrip::setFxBayActive (bool active)
{
    fxBayActive = active;
    if (fxBayActive)
        commitDelayEdit();

    if (! fxBayActive && fxExpanded)
    {
        setFxExpanded (false);
        editor.onTapFxExpansionChanged();
    }

    fxBtn.setButtonText (fxBayActive ? "DLY" : "FX");
    fxBtn.getProperties().set ("chickletLedOn", fxBayActive);
    fxBtn.repaint();
    if (fxBayActive)
        resourceMeter.updateMetrics (index, proc.getTapCpuPercent (index), proc.getTapMemoryBytes (index));
    updateBayVisibility();
    refreshDynamicState (editor.hostWindows[static_cast<size_t> (index)] != nullptr);
    resized();
    repaint();
}

void MegaDelayEditor::TapStrip::setFxExpanded (bool expanded)
{
    fxExpanded = expanded;
    revBtn.setVisible (fxExpanded);
    pitchLabel.setVisible (fxExpanded && rowMode);
    pitchBox.setVisible (fxExpanded);
    fltLabel.setVisible (fxExpanded);
    fltModeBox.setVisible (fxExpanded);
    bandLabel.setVisible (fxExpanded && rowMode);
    bandBox.setVisible (fxExpanded);
    msLabel.setVisible (fxExpanded && rowMode);
    msBox.setVisible (fxExpanded);
    macBtn.setVisible (fxExpanded);
    tapModBtn.setVisible (fxExpanded);
    dispLabel.setVisible (fxExpanded);
    dispSlider.setVisible (fxExpanded);
    atkLabel.setVisible (fxExpanded);
    atkSlider.setVisible (fxExpanded);
    vstMixLabel.setVisible (fxExpanded);
    vstMixSlider.setVisible (fxExpanded);

    dspBtn.getProperties().set ("chickletLedOn", fxExpanded || proc.hasActiveTapZoneBEffects (index));
    dspBtn.repaint();
    refreshDynamicState (editor.hostWindows[static_cast<size_t> (index)] != nullptr);
    resized();
    repaint();
}

void MegaDelayEditor::TapStrip::setRowMode (bool isRowMode)
{
    rowMode = isRowMode;
    pluginNameLabel.setVisible (false);
    pitchLabel.setVisible (fxExpanded && rowMode);
    bandLabel.setVisible (fxExpanded && rowMode);
    msLabel.setVisible (fxExpanded && rowMode);
    dspBtn.setButtonText ("VOX");

    if (rowMode)
    {
        titleLabel.setJustificationType (juce::Justification::centredLeft);
        lpLabel.setJustificationType (juce::Justification::centredLeft);
        hpLabel.setJustificationType (juce::Justification::centredLeft);
        resLabel.setJustificationType (juce::Justification::centredLeft);
        pnLabel.setJustificationType (juce::Justification::centredLeft);
        gainLabel.setJustificationType (juce::Justification::centredLeft);

        // Row mode: LPF, HPF, RES, and PAN are rotary dials with right VFD readouts; DB is horizontal fader
        lpSlider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        lpSlider.setTextBoxStyle (juce::Slider::TextBoxRight, false, 44, 18);
        hpSlider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        hpSlider.setTextBoxStyle (juce::Slider::TextBoxRight, false, 44, 18);
        resSlider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        resSlider.setTextBoxStyle (juce::Slider::TextBoxRight, false, 40, 18);
        pnSlider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        pnSlider.setTextBoxStyle (juce::Slider::TextBoxRight, false, 44, 18);
        gainSlider.setSliderStyle (juce::Slider::LinearHorizontal);
        gainSlider.setTextBoxStyle (juce::Slider::TextBoxRight, false, 46, 18);
        dispSlider.setTextBoxStyle (juce::Slider::TextBoxRight, false, 42, 18);
        atkSlider.setTextBoxStyle (juce::Slider::TextBoxRight, false, 42, 18);
        vstMixSlider.setTextBoxStyle (juce::Slider::TextBoxRight, false, 42, 18);
        delayReadoutLabel.setJustificationType (juce::Justification::centredRight);
    }
    else
    {
        titleLabel.setJustificationType (juce::Justification::centredLeft);
        lpLabel.setJustificationType (juce::Justification::centred);
        hpLabel.setJustificationType (juce::Justification::centred);
        resLabel.setJustificationType (juce::Justification::centred);
        pnLabel.setJustificationType (juce::Justification::centred);
        gainLabel.setJustificationType (juce::Justification::centred);

        // Column mode: LPF, HPF, RES, and PAN are rotary knobs in a 2x2 grid above primary vertical DB fader
        lpSlider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        lpSlider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 48, 14);
        hpSlider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        hpSlider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 48, 14);
        resSlider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        resSlider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 48, 14);
        pnSlider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        pnSlider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 48, 14);
        gainSlider.setSliderStyle (juce::Slider::LinearVertical);
        gainSlider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 48, 15);
        dispSlider.setTextBoxStyle (juce::Slider::TextBoxRight, false, 38, 16);
        atkSlider.setTextBoxStyle (juce::Slider::TextBoxRight, false, 38, 16);
        vstMixSlider.setTextBoxStyle (juce::Slider::TextBoxRight, false, 38, 16);
        delayReadoutLabel.setJustificationType (juce::Justification::centred);
    }

    updateBayVisibility();
    refreshDynamicState (editor.hostWindows[static_cast<size_t> (index)] != nullptr);
    resized();
    repaint();
}

void MegaDelayEditor::TapStrip::paint (juce::Graphics& g)
{
    const auto bounds = getLocalBounds().toFloat();

    // Stamped 80s rack module bezel (2px corner radius + silkscreen hairline)
    g.setColour (juce::Colour (kChassisSeam));
    g.fillRoundedRectangle (bounds, 2.0f);
    const auto face = bounds.reduced (1.0f);
    g.setColour (juce::Colour (kBgSurface));
    g.fillRoundedRectangle (face, 1.5f);
    g.setColour (juce::Colour (kBorderHair));
    g.drawRoundedRectangle (face.reduced (0.5f), 1.5f, 1.0f);

    if (editor.dragReorderFromIndex == index)
    {
        g.setColour (juce::Colour (kAccentGreen).withAlpha (0.72f));
        g.drawRoundedRectangle (face.reduced (1.0f), 1.5f, 1.5f);
    }
    else if (editor.dragReorderTargetIndex == index && editor.dragReorderFromIndex >= 0
             && editor.dragReorderFromIndex != index)
    {
        g.setColour (juce::Colour (kAccentGreen));
        const bool movingEarlier = editor.dragReorderTargetIndex < editor.dragReorderFromIndex;
        if (rowMode)
        {
            const float barY = movingEarlier ? (face.getY() + 1.0f) : (face.getBottom() - 4.0f);
            g.fillRoundedRectangle (face.getX() + 4.0f, barY, face.getWidth() - 8.0f, 3.0f, 1.5f);
        }
        else
        {
            const float barX = movingEarlier ? (face.getX() + 1.0f) : (face.getRight() - 4.0f);
            g.fillRoundedRectangle (barX, face.getY() + 4.0f, 3.0f, face.getHeight() - 8.0f, 1.5f);
        }
    }

    if (fxExpanded && fxDividerY > 0.0f)
    {
        g.setColour (juce::Colour (kBorderHair));
        g.drawHorizontalLine (juce::roundToInt (fxDividerY), face.getX() + 8.0f, face.getRight() - 8.0f);
    }

    // Hardware 3mm status LED in dark recessed collar
    const bool activeLed = ! sleepingState && ! mutedState;
    drawHardwareLed (g, ledCentre, 4.6f, activeLed, juce::Colour (kAccentGreen), isUiLightTheme() ? juce::Colour (kLedUnlit) : juce::Colour (0xff19231f));

    // Inverted silkscreen numbered block badge ("01" .. "16") - click to Load or Clear plugin
    const auto badgeCol = badgeHovered ? juce::Colour (kAccentHover)
                                       : (activeLed ? juce::Colour (kAccentGreen) : juce::Colour (kTextMuted));
    g.setColour (badgeCol);
    g.fillRoundedRectangle (badgeBounds, 1.5f);
    if (badgeHovered || proc.getSlot (index).hasInstance())
    {
        g.setColour (juce::Colour (0xffffffff).withAlpha (badgeHovered ? 0.85f : 0.45f));
        g.drawRoundedRectangle (badgeBounds.reduced (0.4f), 1.5f, 1.0f);
    }
    g.setFont (juce::FontOptions ("Google Sans", 10.5f, juce::Font::bold));
    g.setColour (juce::Colour (kAccentInk));
    g.drawText (juce::String (index + 1).paddedLeft ('0', 2), badgeBounds, juce::Justification::centred, false);

    // Silkscreened stage divider lines and signal-flow arrows ("▸" / "▾")
    if (rowMode)
    {
        const float cy = ledCentre.y;
        for (float ax : stageArrowPos)
        {
            if (ax > 0.0f)
                drawSilkscreenArrowRight (g, ax, cy);
        }
    }
    else
    {
        const float cx = bounds.getCentreX();
        for (float ay : stageArrowPos)
        {
            if (ay > 0.0f)
            {
                g.setColour (juce::Colour (kBorderHair));
                g.drawHorizontalLine (juce::roundToInt (ay), 8.0f, cx - 7.0f);
                g.drawHorizontalLine (juce::roundToInt (ay), cx + 7.0f, bounds.getWidth() - 8.0f);
                drawSilkscreenArrowDown (g, cx, ay);
            }
        }
    }
}

void MegaDelayEditor::TapStrip::resized()
{
    fxDividerY = 0.0f;
    stageArrowPos = { 0.0f, 0.0f, 0.0f, 0.0f };

    if (rowMode)
    {
        auto fullR = getLocalBounds().reduced (8, 4);
        const int extraFlex = juce::jmax (0, fullR.getWidth() - 1024);

        auto r = fxExpanded ? fullR.removeFromTop (juce::jmax (38, fullR.getHeight() - 28)) : fullR;
        const float cy = static_cast<float> (r.getCentreY());

        const auto ledSlot = r.removeFromLeft (10);
        ledCentre = { static_cast<float> (ledSlot.getCentreX()), cy };
        r.removeFromLeft (3);

        const auto badgeSlot = r.removeFromLeft (22);
        badgeBounds = badgeSlot.toFloat().withSizeKeepingCentre (22.0f, 16.0f);
        r.removeFromLeft (4);

        const int btnH = juce::jmin (24, r.getHeight());
        auto placeV = [btnH] (juce::Rectangle<int> slot) { return slot.withSizeKeepingCentre (slot.getWidth(), btnH); };

        const int titleW = 96 + juce::jmin (48, extraFlex / 5);
        titleLabel.setBounds (r.removeFromLeft (titleW));
        r.removeFromLeft (4);

        // FX / DLY mode toggle button (32 px fits both "FX" and "DLY")
        fxBtn.setBounds (placeV (r.removeFromLeft (32)));

        stageArrowPos[0] = static_cast<float> (r.removeFromLeft (8).getCentreX());

        // Fixed-width 244 px center bay so rotary pots & DB fader on right never jump when FX/DLY toggles
        auto bay = r.removeFromLeft (244);
        if (! fxBayActive)
        {
            sourceBtn.setBounds (placeV (bay.removeFromLeft (28)));
            bay.removeFromLeft (4);
            subdivBox.setBounds (placeV (bay.removeFromLeft (54)));
            bay.removeFromLeft (4);
            delayReadoutLabel.setBounds (placeV (bay.removeFromLeft (64)).withSizeKeepingCentre (64, 18));

            stageArrowPos[1] = static_cast<float> (bay.removeFromLeft (8).getCentreX());

            phaseBtn.setBounds (placeV (bay.removeFromLeft (25)));
            bay.removeFromLeft (3);
            muteBtn.setBounds (placeV (bay.removeFromLeft (25)));
            bay.removeFromLeft (3);
            soloBtn.setBounds (placeV (bay));
        }
        else
        {
            pluginActionBtn.setBounds (placeV (bay.removeFromLeft (46)));
            bay.removeFromLeft (4);
            const int meterH = juce::jmin (26, r.getHeight());
            resourceMeter.setBounds (bay.removeFromLeft (44).withSizeKeepingCentre (44, meterH));

            stageArrowPos[1] = static_cast<float> (bay.removeFromLeft (8).getCentreX());

            sleepBtn.setBounds (placeV (bay.removeFromLeft (26)));
            bay.removeFromLeft (3);
            bypassBtn.setBounds (placeV (bay.removeFromLeft (34)));
            bay.removeFromLeft (3);
            guiBtn.setBounds (placeV (bay.removeFromLeft (34)));
            bay.removeFromLeft (3);
            dspBtn.setBounds (placeV (bay));
        }

        stageArrowPos[2] = static_cast<float> (r.removeFromLeft (8).getCentreX());

        // Rotary dials for LPF, HPF, RES, and PAN (knob + right VFD readout) followed by primary horizontal DB fader
        const int dialH = juce::jlimit (30, 40, r.getHeight());
        const int dialExtra = juce::jmin (10, extraFlex / 24);
        const int dialW = 79 + dialExtra;
        const int resDialW = 75 + dialExtra;

        lpLabel.setBounds (r.removeFromLeft (26));
        lpSlider.setBounds (r.removeFromLeft (dialW).withSizeKeepingCentre (dialW, dialH));
        r.removeFromLeft (5);

        hpLabel.setBounds (r.removeFromLeft (26));
        hpSlider.setBounds (r.removeFromLeft (dialW).withSizeKeepingCentre (dialW, dialH));
        r.removeFromLeft (5);

        resLabel.setBounds (r.removeFromLeft (29));
        resSlider.setBounds (r.removeFromLeft (resDialW).withSizeKeepingCentre (resDialW, dialH));
        r.removeFromLeft (5);

        pnLabel.setBounds (r.removeFromLeft (28));
        pnSlider.setBounds (r.removeFromLeft (dialW).withSizeKeepingCentre (dialW, dialH));
        r.removeFromLeft (8);

        gainLabel.setBounds (r.removeFromLeft (22));
        gainSlider.setBounds (r);

        if (fxExpanded)
        {
            fxDividerY = static_cast<float> (fullR.getY() + 2);
            fullR.removeFromTop (4);
            auto fxRow = fullR;
            fxRow.removeFromLeft (39);

            const int fxBtnH = juce::jmin (22, fxRow.getHeight());
            auto placeFx = [fxBtnH] (juce::Rectangle<int> slot) { return slot.withSizeKeepingCentre (slot.getWidth(), fxBtnH); };

            revBtn.setBounds (placeFx (fxRow.removeFromLeft (38)));
            fxRow.removeFromLeft (8);
            pitchLabel.setBounds (fxRow.removeFromLeft (36));
            pitchBox.setBounds (placeFx (fxRow.removeFromLeft (52)));
            fxRow.removeFromLeft (8);
            fltLabel.setBounds (fxRow.removeFromLeft (24));
            fltModeBox.setBounds (placeFx (fxRow.removeFromLeft (58)));
            fxRow.removeFromLeft (8);
            bandLabel.setBounds (fxRow.removeFromLeft (34));
            bandBox.setBounds (placeFx (fxRow.removeFromLeft (56)));
            fxRow.removeFromLeft (8);
            msLabel.setBounds (fxRow.removeFromLeft (20));
            msBox.setBounds (placeFx (fxRow.removeFromLeft (56)));
            fxRow.removeFromLeft (8);
            macBtn.setBounds (placeFx (fxRow.removeFromLeft (40)));
            fxRow.removeFromLeft (5);
            tapModBtn.setBounds (placeFx (fxRow.removeFromLeft (40)));
            fxRow.removeFromLeft (8);

            constexpr int kFxLabelsAndGaps = 24 + 8 + 32 + 8 + 28;
            const int fxSlidersW = juce::jmax (180, fxRow.getWidth() - kFxLabelsAndGaps);
            const int sFxW = fxSlidersW / 3;

            vstMixLabel.setBounds (fxRow.removeFromLeft (24));
            vstMixSlider.setBounds (fxRow.removeFromLeft (sFxW));
            fxRow.removeFromLeft (8);

            dispLabel.setBounds (fxRow.removeFromLeft (32));
            dispSlider.setBounds (fxRow.removeFromLeft (sFxW));
            fxRow.removeFromLeft (8);

            atkLabel.setBounds (fxRow.removeFromLeft (28));
            atkSlider.setBounds (fxRow);
        }

        updateNameEditorBounds();
        updateDelayEditorBounds();
        return;
    }

    // Column mode:
    // - Header: [01 badge] ... [FX / DLY button]
    // - Name row: [LED] [Tap Name]
    // - Center Bay (66 px): toggles between Delay Time + Ø/M/S and Load(or Clear)/0%-0MB + Sleep/BYP/GUI/VOX
    // - 2x2 Rotary pots: [LPF | HPF] over [RES | PAN]
    // - Primary tall vertical fader: DB
    auto r = getLocalBounds().reduced (8);
    const int halfW = (r.getWidth() - 4) / 2;

    auto header = r.removeFromTop (20);
    fxBtn.setBounds (header.removeFromRight (34));
    const auto badgeSlot = header.removeFromLeft (22);
    badgeBounds = badgeSlot.toFloat().withSizeKeepingCentre (22.0f, 16.0f);

    r.removeFromTop (3);
    auto nameRow = r.removeFromTop (18);
    const auto ledSlot = nameRow.removeFromLeft (11);
    ledCentre = { static_cast<float> (ledSlot.getCentreX()), static_cast<float> (ledSlot.getCentreY()) };
    nameRow.removeFromLeft (3);
    titleLabel.setBounds (nameRow);

    stageArrowPos[0] = static_cast<float> (r.removeFromTop (7).getCentreY());

    auto bayArea = r.removeFromTop (66);
    if (! fxBayActive)
    {
        auto subdivRow = bayArea.removeFromTop (21);
        sourceBtn.setBounds (subdivRow.removeFromLeft (26));
        subdivRow.removeFromLeft (4);
        subdivBox.setBounds (subdivRow);

        bayArea.removeFromTop (3);
        delayReadoutLabel.setBounds (bayArea.removeFromTop (18));

        bayArea.removeFromTop (3);
        auto togRow = bayArea;
        const int thirdW = (togRow.getWidth() - 6) / 3;
        phaseBtn.setBounds (togRow.removeFromLeft (thirdW));
        togRow.removeFromLeft (3);
        muteBtn.setBounds (togRow.removeFromLeft (thirdW));
        togRow.removeFromLeft (3);
        soloBtn.setBounds (togRow);
    }
    else
    {
        auto slotRow = bayArea.removeFromTop (22);
        const int meterColW = juce::jlimit (42, 48, slotRow.getWidth() * 2 / 5);
        resourceMeter.setBounds (slotRow.removeFromRight (meterColW));
        slotRow.removeFromRight (4);
        pluginActionBtn.setBounds (slotRow);

        bayArea.removeFromTop (2);
        auto vstTogRow = bayArea.removeFromTop (21);
        const int thirdW = (vstTogRow.getWidth() - 6) / 3;
        sleepBtn.setBounds (vstTogRow.removeFromLeft (thirdW));
        vstTogRow.removeFromLeft (3);
        bypassBtn.setBounds (vstTogRow.removeFromLeft (thirdW));
        vstTogRow.removeFromLeft (3);
        guiBtn.setBounds (vstTogRow);

        bayArea.removeFromTop (2);
        dspBtn.setBounds (bayArea);
    }

    if (fxExpanded)
    {
        fxDividerY = static_cast<float> (r.removeFromTop (6).getCentreY());

        auto fxRow1 = r.removeFromTop (20);
        revBtn.setBounds (fxRow1.removeFromLeft (halfW));
        fxRow1.removeFromLeft (4);
        pitchBox.setBounds (fxRow1);

        r.removeFromTop (2);
        auto fxRow2 = r.removeFromTop (20);
        fltLabel.setBounds (fxRow2.removeFromLeft (26));
        fltModeBox.setBounds (fxRow2);

        r.removeFromTop (2);
        auto fxRow3 = r.removeFromTop (20);
        bandBox.setBounds (fxRow3.removeFromLeft (halfW));
        fxRow3.removeFromLeft (4);
        msBox.setBounds (fxRow3);

        r.removeFromTop (2);
        auto fxRow4 = r.removeFromTop (20);
        macBtn.setBounds (fxRow4.removeFromLeft (halfW));
        fxRow4.removeFromLeft (4);
        tapModBtn.setBounds (fxRow4);

        r.removeFromTop (3);
        auto dispRow = r.removeFromTop (18);
        dispLabel.setBounds (dispRow.removeFromLeft (32));
        dispSlider.setBounds (dispRow);

        r.removeFromTop (2);
        auto atkRow = r.removeFromTop (18);
        atkLabel.setBounds (atkRow.removeFromLeft (28));
        atkSlider.setBounds (atkRow);

        r.removeFromTop (2);
        auto mixRow = r.removeFromTop (18);
        vstMixLabel.setBounds (mixRow.removeFromLeft (28));
        vstMixSlider.setBounds (mixRow);
    }

    stageArrowPos[1] = static_cast<float> (r.removeFromTop (7).getCentreY());

    // Symmetric 2x2 rotary pots: [LPF | HPF] over [RES | PAN]
    auto rot1 = r.removeFromTop (60);
    auto rot1Labels = rot1.removeFromTop (12);
    lpLabel.setBounds (rot1Labels.removeFromLeft (halfW));
    rot1Labels.removeFromLeft (4);
    hpLabel.setBounds (rot1Labels);
    lpSlider.setBounds (rot1.removeFromLeft (halfW));
    rot1.removeFromLeft (4);
    hpSlider.setBounds (rot1);

    r.removeFromTop (3);
    auto rot2 = r.removeFromTop (60);
    auto rot2Labels = rot2.removeFromTop (12);
    resLabel.setBounds (rot2Labels.removeFromLeft (halfW));
    rot2Labels.removeFromLeft (4);
    pnLabel.setBounds (rot2Labels);
    resSlider.setBounds (rot2.removeFromLeft (halfW));
    rot2.removeFromLeft (4);
    pnSlider.setBounds (rot2);

    stageArrowPos[2] = static_cast<float> (r.removeFromTop (6).getCentreY());

    // Primary tall vertical DB fader
    gainLabel.setBounds (r.removeFromTop (14));
    gainSlider.setBounds (r.withSizeKeepingCentre (juce::jmin (r.getWidth(), 64), juce::jmax (54, r.getHeight())));

    updateNameEditorBounds();
    updateDelayEditorBounds();
}

void MegaDelayEditor::TapStrip::refreshDynamicState (bool guiWindowOpen)
{
    const bool firstRun = (lastDelayTenths < 0);
    const auto& slot = proc.getSlot (index);
    const bool hasPlugin = slot.hasInstance();
    const bool nowSleeping = proc.getTap (index).isSleeping();
    const bool nowMuted = (rawMute != nullptr) && (rawMute->load (std::memory_order_relaxed) > 0.5f);

    if (nowSleeping != sleepingState || nowMuted != mutedState || hasPlugin != lastHasPlugin)
    {
        sleepingState = nowSleeping;
        mutedState = nowMuted;
        repaint();
    }

    const float ms = proc.getTapEffectiveDelayMs (index);
    const int delayTenths = juce::roundToInt (ms * 10.0f);
    if (delayTenths != lastDelayTenths)
    {
        lastDelayTenths = delayTenths;
        delayReadoutLabel.setText (juce::String (ms, 1) + " MS", juce::dontSendNotification);
    }
    if (fxBayActive)
        resourceMeter.updateMetrics (index, proc.getTapCpuPercent (index), proc.getTapMemoryBytes (index));

    const auto name = slot.getPluginName();
    const auto custom = proc.getTapCustomName (index);

    if (nameEditor == nullptr)
    {
        const auto slotStr = (hasPlugin && name.isNotEmpty()) ? name : juce::String ("Empty");
        const auto display = custom.isNotEmpty() ? (custom + juce::String::fromUTF8 (" \xc2\xb7 ") + slotStr) : slotStr;
        const auto titleCol = (hasPlugin && name.isNotEmpty()) ? juce::Colour (kAccentGreen)
                                                               : (custom.isNotEmpty() ? juce::Colour (kTextPrimary)
                                                                                      : juce::Colour (kTextSecond));
        if (firstRun || display != lastTitleDisplay)
        {
            lastTitleDisplay = display;
            titleLabel.setText (display, juce::dontSendNotification);
        }
        const juce::uint32 colArgb = titleCol.getARGB();
        if (firstRun || colArgb != lastTitleColourArgb)
        {
            lastTitleColourArgb = colArgb;
            titleLabel.setColour (juce::Label::textColourId, titleCol);
        }
    }

    // Load only appears on a blank tap; on a loaded tap it becomes Clear
    if (firstRun || hasPlugin != lastHasPlugin)
    {
        lastHasPlugin = hasPlugin;
        pluginActionBtn.setButtonText (hasPlugin ? "Clear" : "Load");
        pluginActionBtn.setTooltip (hasPlugin ? "Clear tap plugin" : "Load tap plugin");
        guiBtn.setEnabled (hasPlugin);
        bypassBtn.setEnabled (hasPlugin);
        const float mixAlpha = hasPlugin ? 1.0f : 0.52f;
        if (std::abs (vstMixSlider.getAlpha() - mixAlpha) > 0.01f)
        {
            vstMixSlider.setAlpha (mixAlpha);
            vstMixLabel.setAlpha (mixAlpha);
        }
    }

    if (firstRun || guiWindowOpen != lastGuiOpen)
    {
        lastGuiOpen = guiWindowOpen;
        guiBtn.setToggleState (guiWindowOpen, juce::dontSendNotification);
    }

    if (fxBayActive || firstRun)
    {
        const bool dspLit = fxExpanded || proc.hasActiveTapZoneBEffects (index);
        if (static_cast<bool> (dspBtn.getProperties()["chickletLedOn"]) != dspLit)
        {
            dspBtn.getProperties().set ("chickletLedOn", dspLit);
            dspBtn.repaint();
        }
    }

    if (fxExpanded)
    {
        const bool macLit = proc.getTapMacroParamIndex (index) >= 0
                            || proc.getTapMacroMin (index) > 0.005f
                            || proc.getTapMacroMax (index) < 0.995f;
        if (static_cast<bool> (macBtn.getProperties()["chickletLedOn"]) != macLit)
        {
            macBtn.getProperties().set ("chickletLedOn", macLit);
            macBtn.repaint();
        }

        bool modLit = false;
        if (rawScaleDeg != nullptr)
            modLit = modLit || (juce::roundToInt (rawScaleDeg->load (std::memory_order_relaxed)) != 0);
        if (rawDetune != nullptr)
            modLit = modLit || (std::abs (rawDetune->load (std::memory_order_relaxed)) > 0.1f);
        if (rawClkRate != nullptr)
            modLit = modLit || (juce::roundToInt (rawClkRate->load (std::memory_order_relaxed)) != 3);
        if (rawTransRev != nullptr)
            modLit = modLit || (rawTransRev->load (std::memory_order_relaxed) > 0.5f);
        if (rawModTarget != nullptr && rawModDepth != nullptr)
            modLit = modLit || (juce::roundToInt (rawModTarget->load (std::memory_order_relaxed)) > 0
                                && rawModDepth->load (std::memory_order_relaxed) > 0.005f);
        if (static_cast<bool> (tapModBtn.getProperties()["chickletLedOn"]) != modLit)
        {
            tapModBtn.getProperties().set ("chickletLedOn", modLit);
            tapModBtn.repaint();
        }
    }

    if (index > 0)
    {
        const bool isSerial = proc.getTapSerialBlend (index) >= 0.5f;
        if (sourceBtn.getToggleState() != isSerial)
            sourceBtn.setToggleState (isSerial, juce::dontSendNotification);
        const char* wantedIcon = isSerial ? "route_serial" : "route_parallel";
        if (sourceBtn.getProperties()["chickletIcon"].toString() != wantedIcon)
        {
            sourceBtn.getProperties().set ("chickletIcon", wantedIcon);
            sourceBtn.repaint();
        }
    }
}

void MegaDelayEditor::TapStrip::triggerLoadOrClear()
{
    if (proc.getSlot (index).hasInstance())
    {
        editor.closeHostWindow (index);
        proc.clearPluginOnTap (index);
        refreshDynamicState (false);
        return;
    }

    showLoadMenu();
}

