#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include <functional>
#include <memory>

struct UiThemePalette
{
    juce::uint32 bgWindow;
    juce::uint32 bgSurface;
    juce::uint32 bgVfdScreen;
    juce::uint32 vfdBezel;
    juce::uint32 bgControl;
    juce::uint32 bgControlHi;
    juce::uint32 borderHair;
    juce::uint32 silkPinstripe;
    juce::uint32 chassisSeam;
    juce::uint32 ledCollar;
    juce::uint32 textPrimary;
    juce::uint32 textSecond;
    juce::uint32 textMuted;
    juce::uint32 accentGreen;
    juce::uint32 accentHover;
    juce::uint32 accentInk;
    juce::uint32 dangerRed;
    juce::uint32 soloAmber;

    // Constant high-contrast phosphor readouts inside dark VFD glass
    juce::uint32 vfdAccent;
    juce::uint32 vfdText;
    juce::uint32 vfdTextSecond;
    juce::uint32 vfdTextMuted;

    // Hardware fader, rotary, and LED bezel tones
    juce::uint32 slotWell;
    juce::uint32 slotRim;
    juce::uint32 capFill;
    juce::uint32 capRim;
    juce::uint32 ledUnlit;
    juce::uint32 ledCollarRim;
    juce::uint32 topHighlight;
    juce::uint32 chickletLedOff;
};

const UiThemePalette& getUiPalette() noexcept;
bool isUiLightTheme() noexcept;
void setUiLightTheme (bool light) noexcept;
void refreshThemeColoursRecursive (juce::Component& root);

// Legal-clean cross-platform native typography (zero proprietary font dependencies)
inline juce::FontOptions uiFont (float height, bool bold = false)
{
    return juce::FontOptions (juce::Font::getDefaultSansSerifFontName(), height, bold ? juce::Font::bold : juce::Font::plain);
}

inline juce::FontOptions uiMonoFont (float height, bool bold = false)
{
    return juce::FontOptions (juce::Font::getDefaultMonospacedFontName(), height, bold ? juce::Font::bold : juce::Font::plain);
}

#define kBgWindow        (getUiPalette().bgWindow)
#define kBgSurface       (getUiPalette().bgSurface)
#define kBgVfdScreen     (getUiPalette().bgVfdScreen)
#define kVfdBezel        (getUiPalette().vfdBezel)
#define kBgControl       (getUiPalette().bgControl)
#define kBgControlHi     (getUiPalette().bgControlHi)
#define kBorderHair      (getUiPalette().borderHair)
#define kSilkPinstripe   (getUiPalette().silkPinstripe)
#define kChassisSeam     (getUiPalette().chassisSeam)
#define kLedCollar       (getUiPalette().ledCollar)
#define kTextPrimary     (getUiPalette().textPrimary)
#define kTextSecond      (getUiPalette().textSecond)
#define kTextMuted       (getUiPalette().textMuted)
#define kAccentGreen     (getUiPalette().accentGreen)
#define kAccentHover     (getUiPalette().accentHover)
#define kAccentInk       (getUiPalette().accentInk)
#define kDangerRed       (getUiPalette().dangerRed)
#define kSoloAmber       (getUiPalette().soloAmber)
#define kVfdAccent       (getUiPalette().vfdAccent)
#define kVfdText         (getUiPalette().vfdText)
#define kVfdTextSecond   (getUiPalette().vfdTextSecond)
#define kVfdTextMuted    (getUiPalette().vfdTextMuted)
#define kSlotWell        (getUiPalette().slotWell)
#define kSlotRim         (getUiPalette().slotRim)
#define kCapFill         (getUiPalette().capFill)
#define kCapRim          (getUiPalette().capRim)
#define kLedUnlit        (getUiPalette().ledUnlit)
#define kLedCollarRim    (getUiPalette().ledCollarRim)
#define kTopHighlight    (getUiPalette().topHighlight)
#define kChickletLedOff  (getUiPalette().chickletLedOff)

void drawHardwareLed (juce::Graphics& g,
                      juce::Point<float> centre,
                      float outerRadius,
                      bool lit,
                      juce::Colour litColour,
                      juce::Colour unlitLensColour = juce::Colour (kLedUnlit));
void drawSilkscreenArrowRight (juce::Graphics& g, float cx, float cy);
void drawSilkscreenArrowDown (juce::Graphics& g, float cx, float cy);

void configureToggleTextButton (juce::TextButton& btn,
                                juce::Colour ledCol = juce::Colour (kAccentGreen),
                                juce::Colour unusedOnTxt = juce::Colour (kAccentInk));
inline juce::String formatWholeRamMb (size_t bytes)
{
    const int mb = juce::jmax (0, juce::roundToInt (static_cast<double> (bytes) / (1024.0 * 1024.0)));
    return juce::String (mb) + "MB";
}
void configureActionButton (juce::TextButton& btn);
void configureLinearSlider (juce::Slider& s, juce::Slider::SliderStyle style, int tbWidth, int tbHeight);
void configureVfdLabel (juce::Label& l, juce::Justification just, float height);
void configureFreqSliderFormatting (juce::Slider& s);
void configureDbGainSliderFormatting (juce::Slider& s);
void configurePanSliderFormatting (juce::Slider& s);
void configureSmallLabel (juce::Label& l, juce::Justification just, float height, juce::Colour col);
void configureVfdComboBox (juce::ComboBox& box, const juce::StringArray& items, const juce::String& tooltip);
void configurePercentSliderFormatting (juce::Slider& s);
void configureWidthPercentSliderFormatting (juce::Slider& s);
void configureSignedPercentSliderFormatting (juce::Slider& s);

class MidiLearnSlider : public juce::Slider
{
public:
    using juce::Slider::Slider;

    void mouseDown (const juce::MouseEvent& e) override
    {
        if (e.mods.isPopupMenu() || e.mods.isRightButtonDown())
            return;
        juce::Slider::mouseDown (e);
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (e.mods.isPopupMenu() || e.mods.isRightButtonDown())
            return;
        juce::Slider::mouseDrag (e);
    }

    void mouseUp (const juce::MouseEvent& e) override
    {
        if (e.mods.isPopupMenu() || e.mods.isRightButtonDown())
            return;
        juce::Slider::mouseUp (e);
    }
};

class MidiLearnButton : public juce::TextButton
{
public:
    using juce::TextButton::TextButton;

    void mouseDown (const juce::MouseEvent& e) override
    {
        if (e.mods.isPopupMenu() || e.mods.isRightButtonDown())
            return;
        juce::TextButton::mouseDown (e);
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (e.mods.isPopupMenu() || e.mods.isRightButtonDown())
            return;
        juce::TextButton::mouseDrag (e);
    }

    void mouseUp (const juce::MouseEvent& e) override
    {
        if (e.mods.isPopupMenu() || e.mods.isRightButtonDown())
            return;
        juce::TextButton::mouseUp (e);
    }
};

class QuickFilterSearchBox : public juce::TextEditor
{
public:
    explicit QuickFilterSearchBox (const juce::String& name) : juce::TextEditor (name) {}

    std::function<bool (const juce::KeyPress&)> onNavigationKey;

    bool keyPressed (const juce::KeyPress& key) override
    {
        if (onNavigationKey != nullptr && onNavigationKey (key))
            return true;
        return juce::TextEditor::keyPressed (key);
    }
};

struct EditorOwnedCallout : public juce::Component
{
    virtual void detachFromProcessor() = 0;

    bool keyPressed (const juce::KeyPress& key) override
    {
        if (key == juce::KeyPress::escapeKey)
        {
            if (auto* box = findParentComponentOfClass<juce::CallOutBox>())
            {
                box->dismiss();
                return true;
            }
        }
        return false;
    }
};

void applyCalloutLabelMetrics (juce::Component& root);
juce::CallOutBox& launchStyledCallout (juce::Component& parent,
                                       juce::LookAndFeel& lf,
                                       std::unique_ptr<EditorOwnedCallout> content,
                                       juce::Rectangle<int> targetInParent);
