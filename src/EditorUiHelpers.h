#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include <functional>
#include <memory>

constexpr juce::uint32 kBgWindow      = 0xff121315;
constexpr juce::uint32 kBgSurface     = 0xff1a1c1f;
constexpr juce::uint32 kBgVfdScreen   = 0xff0a0e0c;
constexpr juce::uint32 kVfdBezel      = 0xff2b332f;
constexpr juce::uint32 kBgControl     = 0xff25282c;
constexpr juce::uint32 kBgControlHi   = 0xff2f3339;
constexpr juce::uint32 kBorderHair    = 0x24e6e8eb;
constexpr juce::uint32 kSilkPinstripe = 0x38e6e8eb;
constexpr juce::uint32 kChassisSeam   = 0xff0a0b0d;
constexpr juce::uint32 kLedCollar     = 0xff090a0c;
constexpr juce::uint32 kTextPrimary   = 0xffe6e8eb;
constexpr juce::uint32 kTextSecond    = 0xff9aa0a6;
constexpr juce::uint32 kTextMuted     = 0xff686e75;
constexpr juce::uint32 kAccentGreen   = 0xff74c69d;
constexpr juce::uint32 kAccentInk     = 0xff0c1f17;
constexpr juce::uint32 kDangerRed     = 0xffde4f4f;
constexpr juce::uint32 kSoloAmber     = 0xffe5a93c;

void drawHardwareLed (juce::Graphics& g,
                      juce::Point<float> centre,
                      float outerRadius,
                      bool lit,
                      juce::Colour litColour,
                      juce::Colour unlitLensColour = juce::Colour (0xff262a2f));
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
};

void applyCalloutLabelMetrics (juce::Component& root);
juce::CallOutBox& launchStyledCallout (juce::Component& parent,
                                       juce::LookAndFeel& lf,
                                       std::unique_ptr<EditorOwnedCallout> content,
                                       juce::Rectangle<int> targetInParent);
