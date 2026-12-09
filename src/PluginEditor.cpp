#include "PluginEditor.h"
#if __has_include("MegaDelayBuildStamp.h")
 #include "MegaDelayBuildStamp.h"
#endif
#ifndef MEGADELAY_BUILD_TIME
 #define MEGADELAY_BUILD_TIME "dev"
#endif
#include <cmath>
#include <cstring>

namespace
{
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
                      juce::Colour unlitLensColour)
{
    const juce::Rectangle<float> collar (centre.x - outerRadius, centre.y - outerRadius,
                                         outerRadius * 2.0f, outerRadius * 2.0f);
    g.setColour (juce::Colour (kLedCollar));
    g.fillEllipse (collar);
    g.setColour (juce::Colour (0xff2b2f35));
    g.drawEllipse (collar.reduced (0.5f), 1.0f);

    const float lensR = juce::jmax (1.5f, outerRadius - 2.0f);
    const juce::Rectangle<float> lens (centre.x - lensR, centre.y - lensR, lensR * 2.0f, lensR * 2.0f);

    if (lit)
    {
        g.setColour (litColour.withAlpha (0.28f));
        g.fillEllipse (lens.expanded (1.5f));
        g.setColour (litColour);
        g.fillEllipse (lens);
        g.setColour (juce::Colour (0x70ffffff));
        g.fillEllipse (centre.x - lensR * 0.45f, centre.y - lensR * 0.45f, lensR * 0.55f, lensR * 0.55f);
    }
    else
    {
        g.setColour (unlitLensColour);
        g.fillEllipse (lens);
    }
}

void drawSilkscreenArrowRight (juce::Graphics& g, float cx, float cy)
{
    juce::Path p;
    p.addTriangle ({ cx - 2.0f, cy - 2.8f }, { cx - 2.0f, cy + 2.8f }, { cx + 2.4f, cy });
    g.setColour (juce::Colour (kTextMuted).withAlpha (0.75f));
    g.fillPath (p);
}

void drawSilkscreenArrowDown (juce::Graphics& g, float cx, float cy)
{
    juce::Path p;
    p.addTriangle ({ cx - 2.8f, cy - 1.8f }, { cx + 2.8f, cy - 1.8f }, { cx, cy + 2.2f });
    g.setColour (juce::Colour (kTextMuted).withAlpha (0.75f));
    g.fillPath (p);
}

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
                                juce::Colour ledCol = juce::Colour (kAccentGreen),
                                juce::Colour = juce::Colour (kAccentInk))
{
    btn.setClickingTogglesState (true);
    btn.setColour (juce::TextButton::buttonColourId, juce::Colour (kBgControl));
    btn.setColour (juce::TextButton::buttonOnColourId, juce::Colour (kBgControl));
    btn.setColour (juce::TextButton::textColourOffId, juce::Colour (kTextSecond));
    btn.setColour (juce::TextButton::textColourOnId, juce::Colour (kTextPrimary));
    btn.getProperties().set ("chickletHasLed", true);
    btn.getProperties().set ("chickletLedColour", static_cast<int> (ledCol.getARGB()));
}

void configureActionButton (juce::TextButton& btn)
{
    btn.setColour (juce::TextButton::buttonColourId, juce::Colour (kBgControl));
    btn.setColour (juce::TextButton::buttonOnColourId, juce::Colour (kBgControlHi));
    btn.setColour (juce::TextButton::textColourOffId, juce::Colour (kTextPrimary));
    btn.setColour (juce::TextButton::textColourOnId, juce::Colour (kTextPrimary));
}

void configureLinearSlider (juce::Slider& s, juce::Slider::SliderStyle style, int tbWidth, int tbHeight)
{
    s.setSliderStyle (style);
    s.setTextBoxStyle (style == juce::Slider::LinearVertical ? juce::Slider::TextBoxBelow : juce::Slider::TextBoxRight,
                       false, tbWidth, tbHeight);
    s.setColour (juce::Slider::trackColourId, juce::Colour (kAccentGreen));
    s.setColour (juce::Slider::backgroundColourId, juce::Colour (kBgVfdScreen));
    s.setColour (juce::Slider::thumbColourId, juce::Colour (kTextPrimary));
    s.setColour (juce::Slider::textBoxTextColourId, juce::Colour (kAccentGreen));
    s.setColour (juce::Slider::textBoxBackgroundColourId, juce::Colour (kBgVfdScreen));
    s.setColour (juce::Slider::textBoxOutlineColourId, juce::Colour (kVfdBezel));
}

void configureVfdLabel (juce::Label& l, juce::Justification just, float height)
{
    l.setJustificationType (just);
    l.setFont (juce::FontOptions ("Google Sans", height, juce::Font::plain));
    l.setMinimumHorizontalScale (1.0f);
    l.setBorderSize (juce::BorderSize<int> (0, 2, 0, 2));
    l.setColour (juce::Label::backgroundColourId, juce::Colour (kBgVfdScreen));
    l.setColour (juce::Label::outlineColourId, juce::Colour (kVfdBezel));
    l.setColour (juce::Label::textColourId, juce::Colour (kAccentGreen));
}

void configureFreqSliderFormatting (juce::Slider& s)
{
    s.textFromValueFunction = [] (double val)
    {
        if (val >= 1000.0)
            return juce::String (val * 0.001, val >= 10000.0 ? 0 : 1) + "K";
        return juce::String (juce::roundToInt (val));
    };
    s.valueFromTextFunction = [] (const juce::String& text)
    {
        const auto t = text.trim().toLowerCase();
        if (t.endsWithChar ('k'))
            return t.dropLastCharacters (1).getDoubleValue() * 1000.0;
        return t.trimCharactersAtEnd ("hz ").getDoubleValue();
    };
}

void configureDbGainSliderFormatting (juce::Slider& s)
{
    s.textFromValueFunction = [] (double val)
    {
        if (val <= 0.001)
            return juce::String ("-INF");
        const float db = juce::Decibels::gainToDecibels (static_cast<float> (val));
        return (db > 0.05f ? "+" : "") + juce::String (db, 1);
    };
    s.valueFromTextFunction = [] (const juce::String& text)
    {
        const auto t = text.trim().toUpperCase();
        if (t.startsWith ("-INF"))
            return 0.0;
        const float db = t.trimCharactersAtEnd ("DB ").getFloatValue();
        return juce::jlimit (0.0, 2.0, static_cast<double> (juce::Decibels::decibelsToGain (db)));
    };
}

void configurePanSliderFormatting (juce::Slider& s)
{
    s.textFromValueFunction = [] (double val)
    {
        const double clean = std::abs (val) < 0.005 ? 0.0 : val;
        return juce::String (clean, 2);
    };
    s.valueFromTextFunction = [] (const juce::String& text)
    {
        return juce::jlimit (-1.0, 1.0, text.trim().getDoubleValue());
    };
}

void configureSmallLabel (juce::Label& l, juce::Justification just, float height, juce::Colour col)
{
    l.setJustificationType (just);
    l.setFont (juce::FontOptions ("Google Sans", height, juce::Font::plain));
    l.setMinimumHorizontalScale (1.0f);
    l.setBorderSize (juce::BorderSize<int> (0, 2, 0, 2));
    l.setColour (juce::Label::textColourId, col);
}

void configureVfdComboBox (juce::ComboBox& box, const juce::StringArray& items, const juce::String& tooltip)
{
    for (int i = 0; i < items.size(); ++i)
        box.addItem (items[i], i + 1);
    box.setColour (juce::ComboBox::backgroundColourId, juce::Colour (kBgVfdScreen));
    box.setColour (juce::ComboBox::textColourId, juce::Colour (kAccentGreen));
    box.setColour (juce::ComboBox::outlineColourId, juce::Colour (kVfdBezel));
    box.setTooltip (tooltip);
}

void configurePercentSliderFormatting (juce::Slider& s)
{
    s.textFromValueFunction = [] (double val)
    {
        return juce::String (juce::roundToInt (val * 100.0)) + "%";
    };
    s.valueFromTextFunction = [] (const juce::String& text)
    {
        return juce::jlimit (0.0, 1.0, text.trim().trimCharactersAtEnd ("%").getDoubleValue() * 0.01);
    };
}

void configureWidthPercentSliderFormatting (juce::Slider& s)
{
    s.textFromValueFunction = [] (double val)
    {
        return juce::String (juce::roundToInt (val * 100.0)) + "%";
    };
    s.valueFromTextFunction = [] (const juce::String& text)
    {
        return juce::jlimit (-1.0, 2.0, text.trim().trimCharactersAtEnd ("%").getDoubleValue() * 0.01);
    };
}

void configureSignedPercentSliderFormatting (juce::Slider& s)
{
    s.textFromValueFunction = [] (double val)
    {
        const int pct = juce::roundToInt (val * 100.0);
        if (pct > 0)
            return "+" + juce::String (pct) + "%";
        return juce::String (pct) + "%";
    };
    s.valueFromTextFunction = [] (const juce::String& text)
    {
        return juce::jlimit (-1.0, 1.0, text.trim().trimCharactersAtEnd ("%").getDoubleValue() * 0.01);
    };
}
} // namespace

//==============================================================================
// MegaDelayEditor::MegaDelayLookAndFeel
//==============================================================================
void MegaDelayEditor::MegaDelayLookAndFeel::drawButtonBackground (juce::Graphics& g,
                                                                  juce::Button& button,
                                                                  const juce::Colour&,
                                                                  bool highlighted,
                                                                  bool down)
{
    const auto b = button.getLocalBounds().toFloat();
    if (b.isEmpty())
        return;

    const auto& props = button.getProperties();
    const bool hasLed = static_cast<bool> (props["chickletHasLed"]);
    const bool ledOn = props.contains ("chickletLedOn") ? static_cast<bool> (props["chickletLedOn"])
                                                        : button.getToggleState();

    // Recessed mounting well + squared matte chicklet switch cap (2px radius)
    g.setColour (juce::Colour (kChassisSeam));
    g.fillRoundedRectangle (b, 2.0f);

    const auto cap = b.reduced (1.0f);
    const auto capCol = juce::Colour ((down || (highlighted && button.isEnabled())) ? kBgControlHi : kBgControl)
                            .withMultipliedAlpha (button.isEnabled() ? 1.0f : 0.6f);
    g.setColour (capCol);
    g.fillRoundedRectangle (cap, 1.5f);

    g.setColour (juce::Colour (0x18ffffff));
    g.drawHorizontalLine (juce::roundToInt (cap.getY()), cap.getX() + 1.0f, cap.getRight() - 1.0f);

    if (button.getButtonText() == "Panic")
    {
        g.setColour (juce::Colour (kDangerRed).withAlpha (0.85f));
        g.fillRect (cap.getX() + 2.0f, cap.getY() + 1.0f, juce::jmax (4.0f, cap.getWidth() - 4.0f), 2.0f);
    }
    else if (hasLed)
    {
        const float slotW = juce::jmin (10.0f, juce::jmax (6.0f, cap.getWidth() - 8.0f));
        const juce::Rectangle<float> ledWell (cap.getCentreX() - slotW * 0.5f - 1.0f, cap.getY() + 1.8f, slotW + 2.0f, 3.8f);
        g.setColour (juce::Colour (kLedCollar));
        g.fillRoundedRectangle (ledWell, 1.0f);

        const auto rawArgb = static_cast<juce::uint32> (static_cast<int> (props.getWithDefault ("chickletLedColour", static_cast<int> (kAccentGreen))));
        const juce::Colour ledCol (rawArgb);
        const auto lens = ledWell.reduced (1.0f, 0.9f);

        if (ledOn && button.isEnabled())
        {
            g.setColour (ledCol.withAlpha (0.28f));
            g.fillRoundedRectangle (ledWell.expanded (0.8f), 1.2f);
            g.setColour (ledCol);
            g.fillRoundedRectangle (lens, 0.8f);
        }
        else
        {
            g.setColour (juce::Colour (0xff191e1c));
            g.fillRoundedRectangle (lens, 0.8f);
        }
    }
}

void MegaDelayEditor::MegaDelayLookAndFeel::drawButtonText (juce::Graphics& g, juce::TextButton& button, bool, bool)
{
    const auto& props = button.getProperties();
    const bool hasLed = static_cast<bool> (props["chickletHasLed"]);
    const bool ledOn = props.contains ("chickletLedOn") ? static_cast<bool> (props["chickletLedOn"])
                                                        : button.getToggleState();

    const int topOffset = hasLed ? 4 : 0;
    const int availH = juce::jmax (8, button.getHeight() - topOffset);

    const auto textCol = button.findColour (ledOn ? juce::TextButton::textColourOnId
                                                  : juce::TextButton::textColourOffId)
                             .withMultipliedAlpha (button.isEnabled() ? 1.0f : 0.50f);

    if (props.contains ("chickletIcon"))
    {
        const auto iconType = props["chickletIcon"].toString();
        const auto area = juce::Rectangle<float> (2.0f, static_cast<float> (topOffset),
                                                  static_cast<float> (juce::jmax (6, button.getWidth() - 4)),
                                                  static_cast<float> (availH));
        const float cx = area.getCentreX();
        const float cy = area.getCentreY();
        g.setColour (textCol);

        if (iconType == "sleep")
        {
            // Clean crescent moon sleep icon with clearance below top chicklet LED
            constexpr float kOuterR = 3.9f;
            constexpr float kInnerR = 3.3f;
            constexpr float kOffsetD = 2.2f;
            constexpr float kTheta1 = 1.007f;
            constexpr float kTheta2 = 1.607f;

            juce::Path moon;
            constexpr int kSegs = 20;
            for (int s = 0; s <= kSegs; ++s)
            {
                const float a = kTheta1 + (juce::MathConstants<float>::twoPi - 2.0f * kTheta1) * (static_cast<float> (s) / static_cast<float> (kSegs));
                const float px = std::cos (a) * kOuterR;
                const float py = std::sin (a) * kOuterR;
                if (s == 0) moon.startNewSubPath (px, py);
                else        moon.lineTo (px, py);
            }
            for (int s = 0; s <= kSegs; ++s)
            {
                const float a = -kTheta2 - (juce::MathConstants<float>::twoPi - 2.0f * kTheta2) * (static_cast<float> (s) / static_cast<float> (kSegs));
                const float px = kOffsetD + std::cos (a) * kInnerR;
                const float py = std::sin (a) * kInnerR;
                moon.lineTo (px, py);
            }
            moon.closeSubPath();
            moon.applyTransform (juce::AffineTransform::rotation (-0.55f).translated (cx - 0.2f, cy + 1.2f));
            g.setColour (ledOn ? juce::Colour (kAccentGreen) : textCol);
            g.fillPath (moon);
            return;
        }

        if (iconType == "route_in")
        {
            g.drawLine (cx - 5.5f, cy, cx + 2.5f, cy, 1.5f);
            juce::Path arr;
            arr.addTriangle ({ cx + 3.5f, cy }, { cx - 0.5f, cy - 2.6f }, { cx - 0.5f, cy + 2.6f });
            g.fillPath (arr);
            g.drawLine (cx + 5.0f, cy - 3.6f, cx + 5.0f, cy + 3.6f, 1.5f);
            return;
        }

        if (iconType == "route_parallel")
        {
            for (float dy : { -2.6f, 2.6f })
            {
                g.drawLine (cx - 6.0f, cy + dy, cx + 3.0f, cy + dy, 1.35f);
                juce::Path arr;
                arr.addTriangle ({ cx + 6.0f, cy + dy }, { cx + 2.3f, cy + dy - 2.0f }, { cx + 2.3f, cy + dy + 2.0f });
                g.fillPath (arr);
            }
            return;
        }

        if (iconType == "route_serial")
        {
            g.setColour (ledOn ? juce::Colour (kAccentGreen) : textCol);
            g.drawRect (juce::Rectangle<float> (cx - 7.0f, cy - 3.0f, 4.6f, 6.0f), 1.25f);
            g.drawLine (cx - 2.4f, cy, cx + 1.8f, cy, 1.3f);
            juce::Path arr;
            arr.addTriangle ({ cx + 2.6f, cy }, { cx - 0.2f, cy - 2.0f }, { cx - 0.2f, cy + 2.0f });
            g.fillPath (arr);
            g.drawRect (juce::Rectangle<float> (cx + 2.6f, cy - 3.0f, 4.6f, 6.0f), 1.25f);
            return;
        }
    }

    const float fontSize = juce::jmin (11.5f, static_cast<float> (availH) * 0.58f);
    g.setFont (juce::FontOptions ("Google Sans", fontSize, juce::Font::plain));
    g.setColour (textCol);

    const int leftIndent = 3;
    const int textWidth = button.getWidth() - leftIndent * 2;
    if (textWidth > 0)
        g.drawFittedText (button.getButtonText(), leftIndent, topOffset, textWidth, availH,
                          juce::Justification::centred, 1, 1.0f);
}

int MegaDelayEditor::MegaDelayLookAndFeel::getSliderThumbRadius (juce::Slider&)
{
    return 7;
}

void MegaDelayEditor::MegaDelayLookAndFeel::drawLinearSlider (juce::Graphics& g,
                                                              int x, int y, int width, int height,
                                                              float sliderPos, float, float,
                                                              juce::Slider::SliderStyle style, juce::Slider& slider)
{
    float detentFrac = 0.5f;
    if (slider.getMinimum() < 0.0 && slider.getMaximum() > 0.0)
        detentFrac = 0.5f;
    else if (std::abs (slider.getMaximum() - 2.0) < 0.01)
        detentFrac = static_cast<float> (slider.valueToProportionOfLength (1.0));

    const float ticks[5] = { 0.0f, 0.25f, detentFrac, 0.75f, 1.0f };

    if (style == juce::Slider::LinearVertical)
    {
        const float cx = static_cast<float> (x) + static_cast<float> (width) * 0.5f;
        const float topY = static_cast<float> (y);
        const float botY = static_cast<float> (y + height);
        const float len = juce::jmax (4.0f, botY - topY);

        for (int i = 0; i < 5; ++i)
        {
            const float ty = botY - ticks[i] * len;
            const bool isDetent = (i == 2);
            const float halfSpan = isDetent ? 7.5f : 5.0f;
            g.setColour (isDetent ? juce::Colour (kAccentGreen).withAlpha (0.65f)
                                  : juce::Colour (kSilkPinstripe).withAlpha (0.55f));
            g.drawHorizontalLine (juce::roundToInt (ty), cx - halfSpan, cx + halfSpan);
        }

        const juce::Rectangle<float> slot (cx - 2.0f, topY - 2.0f, 4.0f, len + 4.0f);
        g.setColour (juce::Colour (0xff07090a));
        g.fillRoundedRectangle (slot, 1.0f);
        g.setColour (juce::Colour (0xff262b30));
        g.drawRoundedRectangle (slot, 1.0f, 1.0f);

        const float cy = juce::jlimit (topY, botY, sliderPos);
        const juce::Rectangle<float> cap (cx - 8.5f, cy - 5.0f, 17.0f, 10.0f);
        g.setColour (juce::Colour (kChassisSeam));
        g.fillRoundedRectangle (cap.expanded (1.0f), 1.5f);
        g.setColour (juce::Colour (0xff2d3239));
        g.fillRoundedRectangle (cap, 1.2f);
        g.setColour (juce::Colour (0xff414852));
        g.drawHorizontalLine (juce::roundToInt (cap.getY() + 1.0f), cap.getX() + 1.0f, cap.getRight() - 1.0f);
        g.drawHorizontalLine (juce::roundToInt (cap.getBottom() - 2.0f), cap.getX() + 1.0f, cap.getRight() - 1.0f);

        g.setColour (juce::Colour (kAccentGreen));
        g.fillRect (cap.getX() + 1.0f, cy - 1.0f, cap.getWidth() - 2.0f, 2.0f);
        return;
    }

    const float cy = static_cast<float> (y) + static_cast<float> (height) * 0.5f;
    const float leftX = static_cast<float> (x);
    const float rightX = static_cast<float> (x + width);
    const float len = juce::jmax (4.0f, rightX - leftX);

    for (int i = 0; i < 5; ++i)
    {
        const float tx = leftX + ticks[i] * len;
        const bool isDetent = (i == 2);
        const float halfSpan = isDetent ? 6.5f : 4.5f;
        g.setColour (isDetent ? juce::Colour (kAccentGreen).withAlpha (0.65f)
                              : juce::Colour (kSilkPinstripe).withAlpha (0.55f));
        g.drawVerticalLine (juce::roundToInt (tx), cy - halfSpan, cy + halfSpan);
    }

    const juce::Rectangle<float> slot (leftX - 2.0f, cy - 2.0f, len + 4.0f, 4.0f);
    g.setColour (juce::Colour (0xff07090a));
    g.fillRoundedRectangle (slot, 1.0f);
    g.setColour (juce::Colour (0xff262b30));
    g.drawRoundedRectangle (slot, 1.0f, 1.0f);

    const float cx = juce::jlimit (leftX, rightX, sliderPos);
    const juce::Rectangle<float> cap (cx - 5.0f, cy - 7.5f, 10.0f, 15.0f);
    g.setColour (juce::Colour (kChassisSeam));
    g.fillRoundedRectangle (cap.expanded (1.0f), 1.5f);
    g.setColour (juce::Colour (0xff2d3239));
    g.fillRoundedRectangle (cap, 1.2f);
    g.setColour (juce::Colour (0xff414852));
    g.drawVerticalLine (juce::roundToInt (cap.getX() + 1.0f), cap.getY() + 1.0f, cap.getBottom() - 1.0f);
    g.drawVerticalLine (juce::roundToInt (cap.getRight() - 2.0f), cap.getY() + 1.0f, cap.getBottom() - 1.0f);

    g.setColour (juce::Colour (kAccentGreen));
    g.fillRect (cx - 1.0f, cap.getY() + 1.0f, 2.0f, cap.getHeight() - 2.0f);
}

void MegaDelayEditor::MegaDelayLookAndFeel::drawRotarySlider (juce::Graphics& g,
                                                              int x, int y, int width, int height,
                                                              float sliderPos, float rotaryStartAngle,
                                                              float rotaryEndAngle, juce::Slider& slider)
{
    const float cx = static_cast<float> (x) + static_cast<float> (width) * 0.5f;
    const float cy = static_cast<float> (y) + static_cast<float> (height) * 0.5f;
    const float radius = juce::jmax (8.0f, juce::jmin (static_cast<float> (width), static_cast<float> (height)) * 0.5f - 3.5f);
    const float angle = rotaryStartAngle + sliderPos * (rotaryEndAngle - rotaryStartAngle);
    const bool bipolar = (slider.getMinimum() < 0.0 && slider.getMaximum() > 0.0);

    // Outer silkscreen scale ticks (5 positions)
    for (int i = 0; i < 5; ++i)
    {
        const float frac = static_cast<float> (i) * 0.25f;
        const float ta = rotaryStartAngle + frac * (rotaryEndAngle - rotaryStartAngle) - juce::MathConstants<float>::halfPi;
        const float r0 = radius + 1.5f;
        const float r1 = radius + ((i == 2) ? 3.8f : 2.8f);
        g.setColour ((i == 2) ? juce::Colour (kAccentGreen).withAlpha (0.75f)
                              : juce::Colour (kSilkPinstripe).withAlpha (0.6f));
        g.drawLine (cx + std::cos (ta) * r0, cy + std::sin (ta) * r0,
                    cx + std::cos (ta) * r1, cy + std::sin (ta) * r1, 1.1f);
    }

    // Active phosphor arc
    juce::Path trackArc;
    trackArc.addCentredArc (cx, cy, radius + 0.5f, radius + 0.5f, 0.0f, rotaryStartAngle, rotaryEndAngle, true);
    g.setColour (juce::Colour (0xff07090a));
    g.strokePath (trackArc, juce::PathStrokeType (2.2f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    const float originAng = bipolar ? (0.5f * (rotaryStartAngle + rotaryEndAngle)) : rotaryStartAngle;
    if (std::abs (angle - originAng) > 0.02f)
    {
        juce::Path valArc;
        valArc.addCentredArc (cx, cy, radius + 0.5f, radius + 0.5f, 0.0f,
                              juce::jmin (originAng, angle), juce::jmax (originAng, angle), true);
        g.setColour (juce::Colour (kAccentGreen));
        g.strokePath (valArc, juce::PathStrokeType (2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    // Recessed mounting collar + fluted matte hardware knob cap
    const float capR = juce::jmax (6.0f, radius - 2.2f);
    g.setColour (juce::Colour (kChassisSeam));
    g.fillEllipse (cx - capR - 1.2f, cy - capR - 1.2f, (capR + 1.2f) * 2.0f, (capR + 1.2f) * 2.0f);
    g.setColour (juce::Colour (0xff2b3037));
    g.fillEllipse (cx - capR, cy - capR, capR * 2.0f, capR * 2.0f);
    g.setColour (juce::Colour (0xff414852));
    g.drawEllipse (cx - capR + 0.6f, cy - capR + 0.6f, (capR - 0.6f) * 2.0f, (capR - 0.6f) * 2.0f, 1.0f);

    // Crisp phosphor pointer line
    const float pa = angle - juce::MathConstants<float>::halfPi;
    g.setColour (juce::Colour (kAccentGreen));
    g.drawLine (cx + std::cos (pa) * (capR * 0.25f), cy + std::sin (pa) * (capR * 0.25f),
                cx + std::cos (pa) * (capR - 1.5f),  cy + std::sin (pa) * (capR - 1.5f), 2.0f);
}

void MegaDelayEditor::MegaDelayLookAndFeel::drawComboBox (juce::Graphics& g, int width, int height, bool,
                                                          int, int, int, int, juce::ComboBox& box)
{
    const juce::Rectangle<float> boxBounds (0.0f, 0.0f, static_cast<float> (width), static_cast<float> (height));
    g.setColour (box.findColour (juce::ComboBox::backgroundColourId));
    g.fillRoundedRectangle (boxBounds, 1.5f);

    g.setColour (juce::Colour (0x50000000));
    g.drawHorizontalLine (1, 1.0f, static_cast<float> (width - 1));

    g.setColour (box.findColour (juce::ComboBox::outlineColourId));
    g.drawRoundedRectangle (boxBounds.reduced (0.5f), 1.5f, 1.0f);

    // Compact downward caret (5.5 x 3 px) inside a narrow 13 px right zone
    const float cx = static_cast<float> (width) - 7.5f;
    const float cy = static_cast<float> (height) * 0.5f;
    juce::Path caret;
    caret.startNewSubPath (cx - 2.75f, cy - 1.5f);
    caret.lineTo (cx, cy + 1.5f);
    caret.lineTo (cx + 2.75f, cy - 1.5f);

    g.setColour (juce::Colour (kAccentGreen).withAlpha (box.isEnabled() ? 0.9f : 0.4f));
    g.strokePath (caret, juce::PathStrokeType (1.25f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

void MegaDelayEditor::MegaDelayLookAndFeel::positionComboBoxText (juce::ComboBox& box, juce::Label& label)
{
    label.setBounds (4, 1, juce::jmax (8, box.getWidth() - 16), juce::jmax (8, box.getHeight() - 2));
    label.setFont (juce::FontOptions ("Google Sans", 11.5f, juce::Font::plain));
    label.setMinimumHorizontalScale (1.0f);
}

juce::Label* MegaDelayEditor::MegaDelayLookAndFeel::createSliderTextBox (juce::Slider& slider)
{
    auto* l = juce::LookAndFeel_V4::createSliderTextBox (slider);
    l->setFont (juce::FontOptions ("Google Sans", 11.0f, juce::Font::plain));
    l->setMinimumHorizontalScale (1.0f);
    l->setBorderSize (juce::BorderSize<int> (0, 2, 0, 2));
    return l;
}

void MegaDelayEditor::MegaDelayLookAndFeel::drawLabel (juce::Graphics& g, juce::Label& label)
{
    if (label.isBeingEdited())
    {
        juce::LookAndFeel_V4::drawLabel (g, label);
        return;
    }

    const auto bounds = label.getLocalBounds().toFloat();
    const auto bgCol = label.findColour (juce::Label::backgroundColourId);
    if (! bgCol.isTransparent())
    {
        g.setColour (bgCol);
        g.fillRoundedRectangle (bounds, 1.5f);
        g.setColour (juce::Colour (0x55000000));
        g.drawHorizontalLine (1, 1.0f, bounds.getWidth() - 1.0f);
    }

    const auto outCol = label.findColour (juce::Label::outlineColourId);
    if (! outCol.isTransparent())
    {
        g.setColour (outCol);
        g.drawRoundedRectangle (bounds.reduced (0.5f), 1.5f, 1.0f);
    }

    const float alpha = label.isEnabled() ? 1.0f : 0.5f;
    g.setColour (label.findColour (juce::Label::textColourId).withMultipliedAlpha (alpha));
    g.setFont (label.getFont());

    const auto textArea = label.getBorderSize().subtractedFrom (label.getLocalBounds());
    g.drawFittedText (label.getText(), textArea, label.getJustificationType(),
                      juce::jmax (1, static_cast<int> (static_cast<float> (textArea.getHeight()) / label.getFont().getHeight())),
                      label.getMinimumHorizontalScale());
}

//==============================================================================
// MegaDelayEditor::BrandBadge
//==============================================================================
MegaDelayEditor::BrandBadge::BrandBadge()
{
    setMouseCursor (juce::MouseCursor::PointingHandCursor);

    // Unified static lockup: "Mega Delay" across top, smaller "MD-1" wrapped flush-right, build timestamp flush-left
    static const char* kBadgeSvgXml = R"svg(
<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 340 80.5">
  <g fill="#74c69d">
    <path d="M 0,38 V 0 H 9.5 L 22,26.5 L 34.5,0 H 44 V 38 H 37.6 V 10.5 L 25,37 H 19 L 6.4,10.5 V 38 Z"/>
    <path transform="translate(50, 10)" fill-rule="evenodd" d="M 32,16.2 H 6.2 V 19.5 C 6.2,21.5 7.4,22.5 9.8,22.5 H 22.2 C 24.4,22.5 25.6,21.6 25.8,19.8 H 32 V 20.5 C 32,25.5 28.5,28 22.5,28 H 9.5 C 3.2,28 0,25.0 0,19.2 V 8.8 C 0,3.0 3.2,0 9.5,0 H 22.5 C 28.8,0 32,3.0 32,8.8 Z M 6.2,11.2 H 25.8 V 8.5 C 25.8,6.5 24.6,5.5 22.2,5.5 H 9.8 C 7.4,5.5 6.2,6.5 6.2,8.5 Z"/>
    <path transform="translate(88, 10)" fill-rule="evenodd" d="M 25.8,0 H 32 V 28.2 C 32,34.4 28.6,37.2 22.0,37.2 H 8.5 C 3.0,37.2 0.4,35.0 0.2,30.8 H 6.4 C 6.6,32.0 7.8,32.4 10.2,32.4 H 21.8 C 24.6,32.4 25.8,31.2 25.8,28.4 V 24.5 C 24.0,26.4 21.0,27.2 17.0,27.2 H 9.2 C 3.0,27.2 0,24.2 0,18.4 V 8.8 C 0,3.0 3.0,0 9.2,0 H 17.0 C 21.0,0 24.0,0.9 25.8,2.8 Z M 6.2,8.6 V 18.6 C 6.2,20.8 7.4,21.8 10.0,21.8 H 22.0 C 24.6,21.8 25.8,20.8 25.8,18.6 V 8.6 C 25.8,6.4 24.6,5.4 22.0,5.4 H 10.0 C 7.4,5.4 6.2,6.4 6.2,8.6 Z"/>
    <path transform="translate(126, 10)" fill-rule="evenodd" d="M 1.0,7.5 C 1.2,2.4 4.5,0 10.8,0 H 22.5 C 28.8,0 32,2.8 32,8.6 V 28 H 26.0 V 25.2 C 24.0,27.2 20.8,28 16.2,28 H 8.8 C 2.8,28 0,25.4 0,20.2 V 18.0 C 0,13.0 3.0,10.6 9.2,10.6 H 25.8 V 8.4 C 25.8,6.2 24.5,5.2 21.8,5.2 H 10.8 C 8.2,5.2 7.0,5.9 6.8,7.5 Z M 6.0,18.2 V 20.0 C 6.0,21.9 7.2,22.8 9.8,22.8 H 21.8 C 24.5,22.8 25.8,21.8 25.8,19.8 V 15.4 H 10.0 C 7.2,15.4 6.0,16.3 6.0,18.2 Z"/>
    <path transform="translate(176, 0)" fill-rule="evenodd" d="M 0,0 H 25.5 C 34.0,0 38,4.2 38,12.5 V 25.5 C 38,33.8 34.0,38 25.5,38 H 0 Z M 6.4,5.8 V 32.2 H 24.8 C 29.6,32.2 31.6,30.0 31.6,25.0 V 13.0 C 31.6,8.0 29.6,5.8 24.8,5.8 Z"/>
    <path transform="translate(220, 10)" fill-rule="evenodd" d="M 32,16.2 H 6.2 V 19.5 C 6.2,21.5 7.4,22.5 9.8,22.5 H 22.2 C 24.4,22.5 25.6,21.6 25.8,19.8 H 32 V 20.5 C 32,25.5 28.5,28 22.5,28 H 9.5 C 3.2,28 0,25.0 0,19.2 V 8.8 C 0,3.0 3.2,0 9.5,0 H 22.5 C 28.8,0 32,3.0 32,8.8 Z M 6.2,11.2 H 25.8 V 8.5 C 25.8,6.5 24.6,5.5 22.2,5.5 H 9.8 C 7.4,5.5 6.2,6.5 6.2,8.5 Z"/>
    <rect x="258" y="0" width="6.2" height="38"/>
    <path transform="translate(270, 10)" fill-rule="evenodd" d="M 1.0,7.5 C 1.2,2.4 4.5,0 10.8,0 H 22.5 C 28.8,0 32,2.8 32,8.6 V 28 H 26.0 V 25.2 C 24.0,27.2 20.8,28 16.2,28 H 8.8 C 2.8,28 0,25.4 0,20.2 V 18.0 C 0,13.0 3.0,10.6 9.2,10.6 H 25.8 V 8.4 C 25.8,6.2 24.5,5.2 21.8,5.2 H 10.8 C 8.2,5.2 7.0,5.9 6.8,7.5 Z M 6.0,18.2 V 20.0 C 6.0,21.9 7.2,22.8 9.8,22.8 H 21.8 C 24.5,22.8 25.8,21.8 25.8,19.8 V 15.4 H 10.0 C 7.2,15.4 6.0,16.3 6.0,18.2 Z"/>
    <path transform="translate(308, 10)" d="M 0,0 H 6.2 V 18.4 C 6.2,20.8 7.4,21.8 10.0,21.8 H 25.8 V 0 H 32 V 28.2 C 32,34.4 28.6,37.2 22.0,37.2 H 8.5 C 3.2,37.2 0.8,35.2 0.5,31.2 H 6.6 C 6.9,32.1 8.1,32.4 10.5,32.4 H 21.8 C 24.6,32.4 25.8,31.2 25.8,28.4 V 27.0 H 9.2 C 3.0,27.0 0,24.0 0,18.2 Z"/>
  </g>
  <g fill="#e6e8eb">
    <path transform="translate(232, 54)" d="M 0,26.5 V 0 H 7.2 L 16.5,18.5 L 25.8,0 H 33 V 26.5 H 28.2 V 7.5 L 18.8,25.8 H 14.2 L 4.8,7.5 V 26.5 Z"/>
    <path transform="translate(271, 54)" fill-rule="evenodd" d="M 0,0 H 18.8 C 25.0,0 28,3.0 28,8.8 V 17.7 C 28,23.5 25.0,26.5 18.8,26.5 H 0 Z M 4.8,4.2 V 22.3 H 18.2 C 21.8,22.3 23.2,20.8 23.2,17.3 V 9.2 C 23.2,5.7 21.8,4.2 18.2,4.2 Z"/>
    <rect x="305" y="65.2" width="14" height="4.4"/>
    <path transform="translate(324, 54)" d="M 3.0,4.2 L 10.6,0 H 16.0 V 26.5 H 11.0 V 5.0 L 3.0,8.8 Z"/>
  </g>
</svg>)svg";

    badgeSvg = juce::Drawable::createFromImageData (kBadgeSvgXml, std::strlen (kBadgeSvgXml));

    configureSmallLabel (buildTimeLabel, juce::Justification::bottomLeft, 8.5f, juce::Colour (kTextMuted));
    buildTimeLabel.setBorderSize (juce::BorderSize<int> (0));
    buildTimeLabel.setText (juce::String (MEGADELAY_BUILD_TIME), juce::dontSendNotification);
    buildTimeLabel.setInterceptsMouseClicks (false, false);
    addAndMakeVisible (buildTimeLabel);
}

void MegaDelayEditor::BrandBadge::resized()
{
    const auto b = getLocalBounds().toFloat().reduced (4.0f, 3.0f);
    if (b.isEmpty())
        return;

    const float scale = juce::jmin (b.getWidth() / 340.0f, b.getHeight() / 80.5f);
    const float renderedH = 80.5f * scale;
    const float topY = b.getY() + (b.getHeight() - renderedH) * 0.5f;
    const int labelBottom = juce::roundToInt (topY + renderedH) + 1;
    const int labelW = juce::jmax (56, juce::roundToInt (226.0f * scale));
    buildTimeLabel.setBounds (juce::roundToInt (b.getX()), labelBottom - 13, labelW, 13);
}

void MegaDelayEditor::BrandBadge::mouseUp (const juce::MouseEvent& e)
{
    if (getLocalBounds().toFloat().contains (e.position) && onClick != nullptr)
        onClick();
}

void MegaDelayEditor::BrandBadge::paint (juce::Graphics& g)
{
    if (badgeSvg != nullptr)
        badgeSvg->drawWithin (g, getLocalBounds().toFloat().reduced (4.0f, 3.0f), juce::RectanglePlacement::xLeft | juce::RectanglePlacement::yMid, 1.0f);
}

//==============================================================================
// MegaDelayEditor::LayoutModeButton
//==============================================================================
void MegaDelayEditor::LayoutModeButton::setShowingRows (bool rows) noexcept
{
    if (showingRows != rows)
    {
        showingRows = rows;
        repaint();
    }
}

void MegaDelayEditor::LayoutModeButton::setRoutingMode (bool inRoutingView, bool circularRouting) noexcept
{
    if (routingMode != inRoutingView || circularMode != circularRouting)
    {
        routingMode = inRoutingView;
        circularMode = circularRouting;
        repaint();
    }
}

void MegaDelayEditor::LayoutModeButton::paintButton (juce::Graphics& g, bool highlighted, bool down)
{
    const auto b = getLocalBounds().toFloat();
    g.setColour (juce::Colour (kChassisSeam));
    g.fillRoundedRectangle (b, 2.0f);

    const auto cap = b.reduced (1.0f);
    g.setColour (juce::Colour ((highlighted || down) ? kBgControlHi : kBgControl));
    g.fillRoundedRectangle (cap, 1.5f);
    g.setColour (juce::Colour (0x18ffffff));
    g.drawHorizontalLine (juce::roundToInt (cap.getY()), cap.getX() + 1.0f, cap.getRight() - 1.0f);

    g.setColour (juce::Colour (kAccentGreen));
    const auto icon = b.withSizeKeepingCentre (15.0f, 15.0f);

    if (routingMode)
    {
        if (circularMode)
        {
            // Tape-loop icon: rounded loop track + two reels + top head
            const auto ring = icon.reduced (1.0f, 2.5f);
            g.drawRoundedRectangle (ring, 4.0f, 1.3f);
            g.fillEllipse (ring.getX() + 2.5f, ring.getCentreY() - 1.3f, 2.6f, 2.6f);
            g.fillEllipse (ring.getRight() - 5.1f, ring.getCentreY() - 1.3f, 2.6f, 2.6f);
            g.fillRect (ring.getCentreX() - 1.5f, ring.getY() - 2.0f, 3.0f, 2.5f);
        }
        else
        {
            // Left-to-right schematic icon: two blocks connected by arrow
            const float cy = icon.getCentreY();
            g.drawRect (juce::Rectangle<float> (icon.getX(), cy - 3.5f, 5.0f, 7.0f), 1.3f);
            g.drawLine (icon.getX() + 5.0f, cy, icon.getRight() - 5.5f, cy, 1.3f);
            juce::Path arr;
            arr.addTriangle ({ icon.getRight() - 5.0f, cy }, { icon.getRight() - 7.5f, cy - 2.2f }, { icon.getRight() - 7.5f, cy + 2.2f });
            g.fillPath (arr);
            g.drawRect (juce::Rectangle<float> (icon.getRight() - 5.0f, cy - 3.5f, 5.0f, 7.0f), 1.3f);
        }
        return;
    }

    const auto bars = b.withSizeKeepingCentre (14.0f, 14.0f);
    if (showingRows)
    {
        // 3 horizontal bars (vertical stack of rows)
        for (int i = 0; i < 3; ++i)
        {
            const float y = bars.getY() + static_cast<float> (i) * 5.0f + 0.5f;
            g.fillRect (bars.getX(), y, bars.getWidth(), 2.5f);
        }
    }
    else
    {
        // 3 vertical bars (horizontal stack of columns)
        for (int i = 0; i < 3; ++i)
        {
            const float x = bars.getX() + static_cast<float> (i) * 5.0f + 0.5f;
            g.fillRect (x, bars.getY(), 2.5f, bars.getHeight());
        }
    }
}

//==============================================================================
// MegaDelayEditor::LimiterLed
//==============================================================================
void MegaDelayEditor::LimiterLed::updateGainReduction (float newGrDb) noexcept
{
    const float decayed = displayGrDb * 0.85f;
    float next = juce::jlimit (0.0f, 24.0f, juce::jmax (decayed, newGrDb));
    if (next < 0.05f)
        next = 0.0f;

    if (std::abs (next - displayGrDb) > 1.0e-2f)
    {
        displayGrDb = next;
        repaint();
    }
}

void MegaDelayEditor::LimiterLed::paint (juce::Graphics& g)
{
    const auto b = getLocalBounds().toFloat();
    const bool engaged = displayGrDb > 0.05f;
    const auto litCol = displayGrDb > 3.0f ? juce::Colour (kDangerRed) : juce::Colour (kSoloAmber);

    // Hardware 3mm panel-mounted LED in dark recessed plastic bezel collar
    const juce::Point<float> ledPos (b.getX() + 6.5f, b.getCentreY());
    drawHardwareLed (g, ledPos, 5.2f, engaged, litCol, juce::Colour (0xff2a1416));

    g.setFont (juce::FontOptions ("Google Sans", 10.5f, juce::Font::bold));
    g.setColour (engaged ? juce::Colour (kTextPrimary) : juce::Colour (kTextSecond));
    g.drawText ("LIM",
                juce::Rectangle<float> (ledPos.x + 7.5f, 0.0f, juce::jmax (16.0f, b.getWidth() - 15.0f), b.getHeight()),
                juce::Justification::centredLeft,
                false);
}

//==============================================================================
// MegaDelayEditor::TapResourceMeter
//==============================================================================
namespace
{
juce::String formatWholeRamMb (size_t bytes)
{
    const int mb = juce::jmax (0, juce::roundToInt (static_cast<double> (bytes) / (1024.0 * 1024.0)));
    return juce::String (mb) + "MB";
}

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

void MegaDelayEditor::TapResourceMeter::updateMetrics (int /*tapIndex*/, float newCpuPct, size_t newRamBytes)
{
    const float clampedCpu = juce::jlimit (0.0f, 999.0f, newCpuPct);
    const int prevCpuWhole = juce::roundToInt (cpuPct);
    const int nextCpuWhole = juce::roundToInt (clampedCpu);
    const int prevMb = juce::roundToInt (static_cast<double> (ramUsed) / (1024.0 * 1024.0));
    const int nextMb = juce::roundToInt (static_cast<double> (newRamBytes) / (1024.0 * 1024.0));
    const bool changed = (prevCpuWhole != nextCpuWhole) || (prevMb != nextMb);

    cpuPct = clampedCpu;
    ramUsed = newRamBytes;

    setTooltip ("CPU " + juce::String (nextCpuWhole) + "% RAM " + formatWholeRamMb (ramUsed));

    if (changed)
        repaint();
}

void MegaDelayEditor::TapResourceMeter::paint (juce::Graphics& g)
{
    const auto b = getLocalBounds().toFloat();
    if (b.isEmpty())
        return;

    g.setColour (juce::Colour (kBgVfdScreen));
    g.fillRoundedRectangle (b, 1.5f);
    g.setColour (juce::Colour (0x50000000));
    g.drawHorizontalLine (1, 1.0f, b.getWidth() - 1.0f);
    g.setColour (juce::Colour (kVfdBezel));
    g.drawRoundedRectangle (b.reduced (0.5f), 1.5f, 1.0f);

    const int cpuWhole = juce::jlimit (0, 999, juce::roundToInt (cpuPct));
    const juce::String cpuText = juce::String (cpuWhole) + "%";
    const juce::String ramText = formatWholeRamMb (ramUsed);

    auto inner = b.reduced (2.0f, 1.5f);
    auto topHalf = inner.removeFromTop (inner.getHeight() * 0.5f);
    auto botHalf = inner;

    g.setColour (juce::Colour (0x16ffffff));
    g.drawHorizontalLine (juce::roundToInt (b.getCentreY()), b.getX() + 3.0f, b.getRight() - 3.0f);

    g.setFont (juce::FontOptions ("Google Sans", 8.5f, juce::Font::bold));
    g.setColour (cpuWhole >= 25 ? juce::Colour (kSoloAmber) : juce::Colour (0xffffffff));
    g.drawFittedText (cpuText, topHalf.toNearestInt(), juce::Justification::centred, 1, 1.0f);

    g.setFont (juce::FontOptions ("Google Sans", 8.0f, juce::Font::bold));
    g.setColour (juce::Colour (kTextPrimary));
    g.drawFittedText (ramText, botHalf.toNearestInt(), juce::Justification::centred, 1, 1.0f);
}

//==============================================================================
// MegaDelayEditor::MomentaryChickletButton & ZoneBDrawer
//==============================================================================
MegaDelayEditor::MomentaryChickletButton::MomentaryChickletButton (const juce::String& text)
    : juce::TextButton (text)
{
    configureActionButton (*this);
    setClickingTogglesState (false);
    setColour (juce::TextButton::textColourOffId, juce::Colour (kTextSecond));
    setColour (juce::TextButton::textColourOnId, juce::Colour (kTextPrimary));
    getProperties().set ("chickletHasLed", true);
    getProperties().set ("chickletLedColour", static_cast<int> (kSoloAmber));
    getProperties().set ("chickletLedOn", false);
}

MegaDelayEditor::MomentaryChickletButton::~MomentaryChickletButton()
{
    setHeld (false);
}

void MegaDelayEditor::MomentaryChickletButton::setHeld (bool shouldBeHeld)
{
    if (held == shouldBeHeld)
        return;

    held = shouldBeHeld;
    getProperties().set ("chickletLedOn", held);
    if (onHoldChanged != nullptr)
        onHoldChanged (held);
    repaint();
}

void MegaDelayEditor::MomentaryChickletButton::mouseDown (const juce::MouseEvent& e)
{
    juce::TextButton::mouseDown (e);
    if (isEnabled())
        setHeld (true);
}

void MegaDelayEditor::MomentaryChickletButton::mouseUp (const juce::MouseEvent& e)
{
    juce::TextButton::mouseUp (e);
    setHeld (false);
}

void MegaDelayEditor::MomentaryChickletButton::visibilityChanged()
{
    if (! isVisible())
        setHeld (false);
}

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
    addAndMakeVisible (taperSlider);
    taperAtt = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (apvts, "taper", taperSlider);
    configureSignedPercentSliderFormatting (taperSlider);
    taperSlider.updateText();

    configureSmallLabel (dragLabel, juce::Justification::centredLeft, 10.5f, juce::Colour (kTextSecond));
    addAndMakeVisible (dragLabel);
    configureLinearSlider (dragSlider, juce::Slider::LinearHorizontal, 44, 18);
    dragSlider.setTooltip ("Resonator tap cluster");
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
    addAndMakeVisible (driveSlider);
    driveAtt = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (apvts, "preampDrive", driveSlider);
    configurePercentSliderFormatting (driveSlider);
    driveSlider.updateText();

    configureSmallLabel (swellLabel, juce::Justification::centredLeft, 10.5f, juce::Colour (kTextSecond));
    addAndMakeVisible (swellLabel);
    configureLinearSlider (swellSlider, juce::Slider::LinearHorizontal, 44, 18);
    swellSlider.setTooltip ("Input auto swell");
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
    addAndMakeVisible (duckSlider);
    duckAtt = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (apvts, "duck", duckSlider);
    configurePercentSliderFormatting (duckSlider);
    duckSlider.updateText();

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
    addAndMakeVisible (vstMacroSlider);
    vstMacroAtt = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (apvts, "vstMacro", vstMacroSlider);
    configurePercentSliderFormatting (vstMacroSlider);
    vstMacroSlider.updateText();
    vstMacroSlider.onValueChange = [this]
    {
        proc.applyVstMacroEscalation (static_cast<float> (vstMacroSlider.getValue()));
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
        if (proc.hasMorphSnapshot (0) && proc.hasMorphSnapshot (1))
            proc.applyMorphPosition (static_cast<float> (abMorphSlider.getValue()));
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

        constexpr int kFixedRow2 = 36 + 6 + 58 + 4 + 50 + 4 + 42 + 4 + 50 + 10 + 34 + 52 + 4 + 46 + 4 + 44 + 10 + 46 + 5 + 40 + 4 + 40;
        const int flexRow2 = juce::jmax (160, row2.getWidth() - kFixedRow2);
        const int duckW = flexRow2 / 2;

        duckLabel.setBounds (row2.removeFromLeft (36));
        duckSlider.setBounds (row2.removeFromLeft (duckW));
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
        labBtn.setBounds (place1 (row2.removeFromRight (40), 24));
        row2.removeFromRight (4);
        macroMapBtn.setBounds (place1 (row2.removeFromRight (40), 24));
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
    labBtn.setBounds (placeC (row1.removeFromRight (42)));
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

    constexpr int kFixedC4 = 34 + 5 + 56 + 3 + 48 + 3 + 42 + 3 + 48 + 5 + 52 + 3 + 46 + 3 + 44;
    const int duckC4 = juce::jmax (80, row4.getWidth() - kFixedC4);
    duckLabel.setBounds (row4.removeFromLeft (34));
    duckSlider.setBounds (row4.removeFromLeft (duckC4));
    row4.removeFromLeft (5);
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

    titleLabel.setText ("Empty", juce::dontSendNotification);
    configureSmallLabel (titleLabel, juce::Justification::centredLeft, 11.5f, juce::Colour (kTextSecond));
    titleLabel.setEditable (false, true, false);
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
    subdivBox.setColour (juce::ComboBox::textColourId, juce::Colour (kAccentGreen));
    subdivBox.setColour (juce::ComboBox::outlineColourId, juce::Colour (kVfdBezel));
    subdivBox.setTooltip ("Tap delay subdivision");
    addAndMakeVisible (subdivBox);
    subdivAtt = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (apvts, paramId ("subdiv"), subdivBox);
    subdivBox.onChange = [this]
    {
        if (! constructing && proc.isTapUsingFreeTime (index))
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
    addAndMakeVisible (lpSlider);
    lpAtt = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (apvts, paramId ("hiCut"), lpSlider);
    configureFreqSliderFormatting (lpSlider);
    lpSlider.updateText();

    configureSmallLabel (hpLabel, juce::Justification::centredLeft, 11.0f, juce::Colour (kTextSecond));
    addAndMakeVisible (hpLabel);
    configureLinearSlider (hpSlider, juce::Slider::LinearHorizontal, 44, 18);
    hpSlider.setTooltip ("High-pass filter cutoff");
    addAndMakeVisible (hpSlider);
    hpAtt = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (apvts, paramId ("loCut"), hpSlider);
    configureFreqSliderFormatting (hpSlider);
    hpSlider.updateText();

    configureSmallLabel (pnLabel, juce::Justification::centredLeft, 11.0f, juce::Colour (kTextSecond));
    addAndMakeVisible (pnLabel);
    configureLinearSlider (pnSlider, juce::Slider::LinearHorizontal, 44, 18);
    pnSlider.setTooltip ("Stereo pan position");
    addAndMakeVisible (pnSlider);
    pnAtt = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (apvts, paramId ("pan"), pnSlider);
    configurePanSliderFormatting (pnSlider);
    pnSlider.updateText();

    configureSmallLabel (gainLabel, juce::Justification::centredLeft, 11.0f, juce::Colour (kTextSecond));
    addAndMakeVisible (gainLabel);
    configureLinearSlider (gainSlider, juce::Slider::LinearHorizontal, 46, 18);
    gainSlider.setTooltip ("Tap output level");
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
    addAndMakeVisible (resSlider);
    resAtt = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (apvts, paramId ("res"), resSlider);
    configurePercentSliderFormatting (resSlider);
    resSlider.updateText();

    configureSmallLabel (dispLabel, juce::Justification::centredLeft, 10.5f, juce::Colour (kTextSecond));
    addChildComponent (dispLabel);
    configureLinearSlider (dispSlider, juce::Slider::LinearHorizontal, 42, 18);
    dispSlider.setTooltip ("All-pass tap dispersion");
    addChildComponent (dispSlider);
    dispAtt = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (apvts, paramId ("disp"), dispSlider);
    configurePercentSliderFormatting (dispSlider);
    dispSlider.updateText();

    configureSmallLabel (atkLabel, juce::Justification::centredLeft, 10.5f, juce::Colour (kTextSecond));
    addChildComponent (atkLabel);
    configureLinearSlider (atkSlider, juce::Slider::LinearHorizontal, 42, 18);
    atkSlider.setTooltip ("Soften tap attack");
    addChildComponent (atkSlider);
    atkAtt = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (apvts, paramId ("attack"), atkSlider);
    configurePercentSliderFormatting (atkSlider);
    atkSlider.updateText();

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
    ed->setColour (juce::TextEditor::textColourId, juce::Colour (kAccentGreen));
    ed->setColour (juce::TextEditor::highlightColourId, juce::Colour (0x4474c69d));
    ed->setColour (juce::TextEditor::highlightedTextColourId, juce::Colour (0xffffffff));
    ed->setColour (juce::TextEditor::outlineColourId, juce::Colour (kAccentGreen));
    ed->setColour (juce::TextEditor::focusedOutlineColourId, juce::Colour (0xff8fd4b2));
    ed->setText (juce::String (proc.getTapEffectiveDelayMs (index), 1), false);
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

    const auto upper = ed->getText().toUpperCase().trim();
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
    ed->setColour (juce::TextEditor::textColourId, juce::Colour (kAccentGreen));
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
}

void MegaDelayEditor::TapStrip::mouseUp (const juce::MouseEvent& e)
{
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

    dspBtn.getProperties().set ("chickletLedOn", fxExpanded || proc.hasActiveTapZoneBEffects (index));
    dspBtn.repaint();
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

    if (fxExpanded && fxDividerY > 0.0f)
    {
        g.setColour (juce::Colour (kBorderHair));
        g.drawHorizontalLine (juce::roundToInt (fxDividerY), face.getX() + 8.0f, face.getRight() - 8.0f);
    }

    // Hardware 3mm status LED in dark recessed collar
    const bool activeLed = ! sleepingState && ! mutedState;
    drawHardwareLed (g, ledCentre, 4.6f, activeLed, juce::Colour (kAccentGreen), juce::Colour (0xff19231f));

    // Inverted silkscreen numbered block badge ("01" .. "16") - click to Load or Clear plugin
    const auto badgeCol = badgeHovered ? juce::Colour (0xff8fd4b2)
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

            constexpr int kFxLabelsAndGaps = 32 + 10 + 28;
            const int fxSlidersW = juce::jmax (160, fxRow.getWidth() - kFxLabelsAndGaps);
            const int sFxW = fxSlidersW / 2;

            dispLabel.setBounds (fxRow.removeFromLeft (32));
            dispSlider.setBounds (fxRow.removeFromLeft (sFxW));
            fxRow.removeFromLeft (10);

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
    const auto& slot = proc.getSlot (index);
    const bool hasPlugin = slot.hasInstance();
    const bool nowSleeping = proc.getTap (index).isSleeping();

    bool nowMuted = false;
    if (const auto* mutePtr = proc.getAPVTS().getRawParameterValue ("tap" + juce::String (index) + "mute"))
        nowMuted = mutePtr->load (std::memory_order_relaxed) > 0.5f;

    if (nowSleeping != sleepingState || nowMuted != mutedState)
    {
        sleepingState = nowSleeping;
        mutedState = nowMuted;
        repaint();
    }

    const float ms = proc.getTapEffectiveDelayMs (index);
    delayReadoutLabel.setText (juce::String (ms, 1) + " MS", juce::dontSendNotification);
    if (fxBayActive)
        resourceMeter.updateMetrics (index, proc.getTapCpuPercent (index), proc.getTapMemoryBytes (index));

    const auto name = slot.getPluginName();
    const auto custom = proc.getTapCustomName (index);

    if (nameEditor == nullptr)
    {
        const auto slotStr = (hasPlugin && name.isNotEmpty()) ? name : juce::String ("Empty");
        const auto display = custom.isNotEmpty() ? (custom + juce::String::fromUTF8 (" \xc2\xb7 ") + slotStr) : slotStr;
        titleLabel.setText (display, juce::dontSendNotification);
        titleLabel.setColour (juce::Label::textColourId,
                              (hasPlugin && name.isNotEmpty()) ? juce::Colour (kAccentGreen)
                                                               : (custom.isNotEmpty() ? juce::Colour (kTextPrimary)
                                                                                      : juce::Colour (kTextSecond)));
        titleLabel.setTooltip ("Click to rename");
    }

    // Load only appears on a blank tap; on a loaded tap it becomes Clear
    pluginActionBtn.setButtonText (hasPlugin ? "Clear" : "Load");
    pluginActionBtn.setTooltip (hasPlugin ? "Clear tap plugin" : "Load tap plugin");

    guiBtn.setEnabled (hasPlugin);
    guiBtn.setToggleState (guiWindowOpen, juce::dontSendNotification);
    bypassBtn.setEnabled (hasPlugin);

    const bool dspLit = fxExpanded || proc.hasActiveTapZoneBEffects (index);
    if (static_cast<bool> (dspBtn.getProperties()["chickletLedOn"]) != dspLit)
    {
        dspBtn.getProperties().set ("chickletLedOn", dspLit);
        dspBtn.repaint();
    }

    const bool macLit = proc.getTapMacroParamIndex (index) >= 0
                        || proc.getTapMacroMin (index) > 0.005f
                        || proc.getTapMacroMax (index) < 0.995f;
    if (static_cast<bool> (macBtn.getProperties()["chickletLedOn"]) != macLit)
    {
        macBtn.getProperties().set ("chickletLedOn", macLit);
        macBtn.repaint();
    }

    bool modLit = false;
    {
        auto& apvts = proc.getAPVTS();
        const auto pfx = "tap" + juce::String (index);
        if (const auto* p = apvts.getRawParameterValue (pfx + "scaleDeg"))
            modLit = modLit || (juce::roundToInt (p->load (std::memory_order_relaxed)) != 0);
        if (const auto* p = apvts.getRawParameterValue (pfx + "detune"))
            modLit = modLit || (std::abs (p->load (std::memory_order_relaxed)) > 0.1f);
        if (const auto* p = apvts.getRawParameterValue (pfx + "clkRate"))
            modLit = modLit || (juce::roundToInt (p->load (std::memory_order_relaxed)) != 3);
        if (const auto* p = apvts.getRawParameterValue (pfx + "transRev"))
            modLit = modLit || (p->load (std::memory_order_relaxed) > 0.5f);
    }
    if (static_cast<bool> (tapModBtn.getProperties()["chickletLedOn"]) != modLit)
    {
        tapModBtn.getProperties().set ("chickletLedOn", modLit);
        tapModBtn.repaint();
    }

    if (index > 0)
    {
        const bool isSerial = proc.getTapSerialBlend (index) >= 0.5f;
        const auto wantedIcon = juce::String (isSerial ? "route_serial" : "route_parallel");
        sourceBtn.setToggleState (isSerial, juce::dontSendNotification);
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

namespace
{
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

class PluginQuickLoader : public EditorOwnedCallout,
                          private juce::ListBoxModel
{
public:
    PluginQuickLoader (MegaDelayProcessor& processor,
                       std::function<void (const juce::PluginDescription&)> onPickPlugin,
                       std::function<void()> onOpenManager,
                       std::function<void()> onLoadFile)
        : proc (&processor),
          pickCallback (std::move (onPickPlugin)),
          managerCallback (std::move (onOpenManager)),
          fileCallback (std::move (onLoadFile))
    {
        searchBox.setMultiLine (false);
        searchBox.setReturnKeyStartsNewLine (false);
        searchBox.setScrollbarsShown (false);
        searchBox.setWantsKeyboardFocus (true);
        searchBox.setFont (juce::FontOptions ("Google Sans", 12.0f, juce::Font::plain));
        searchBox.setIndents (6, 4);
        searchBox.setBorder (juce::BorderSize<int> (1));
        searchBox.setColour (juce::TextEditor::backgroundColourId, juce::Colour (kBgVfdScreen));
        searchBox.setColour (juce::TextEditor::textColourId, juce::Colour (kAccentGreen));
        searchBox.setColour (juce::TextEditor::highlightColourId, juce::Colour (0x4474c69d));
        searchBox.setColour (juce::TextEditor::highlightedTextColourId, juce::Colour (0xffffffff));
        searchBox.setColour (juce::TextEditor::outlineColourId, juce::Colour (kVfdBezel));
        searchBox.setColour (juce::TextEditor::focusedOutlineColourId, juce::Colour (kAccentGreen));
        searchBox.setTextToShowWhenEmpty ("Type to filter plugins...", juce::Colour (kTextMuted));
        searchBox.setTooltip ("Filter available plugins");
        searchBox.onTextChange = [this] { rebuildList(); };
        searchBox.onNavigationKey = [this] (const juce::KeyPress& key) -> bool
        {
            if (key == juce::KeyPress::downKey)
            {
                if (! filtered.isEmpty())
                    listBox.selectRow (juce::jlimit (0, filtered.size() - 1, listBox.getSelectedRow() + 1));
                return true;
            }
            if (key == juce::KeyPress::upKey)
            {
                if (! filtered.isEmpty())
                    listBox.selectRow (juce::jlimit (0, filtered.size() - 1, listBox.getSelectedRow() - 1));
                return true;
            }
            if (key == juce::KeyPress::returnKey)
            {
                const int sel = listBox.getSelectedRow();
                if (juce::isPositiveAndBelow (sel, filtered.size()))
                    chooseRow (sel);
                return true;
            }
            if (key == juce::KeyPress::escapeKey)
            {
                dismissParentCallOut();
                return true;
            }
            return false;
        };
        addAndMakeVisible (searchBox);

        listBox.setModel (this);
        listBox.setRowHeight (26);
        listBox.setColour (juce::ListBox::backgroundColourId, juce::Colour (kBgVfdScreen));
        listBox.setColour (juce::ListBox::outlineColourId, juce::Colour (kBorderHair));
        listBox.setOutlineThickness (1);
        addAndMakeVisible (listBox);

        configureSmallLabel (emptyLabel, juce::Justification::centred, 11.5f, juce::Colour (kTextMuted));
        emptyLabel.setInterceptsMouseClicks (false, false);
        addAndMakeVisible (emptyLabel);

        configureActionButton (manageBtn);
        manageBtn.setTooltip ("Open plugin manager");
        manageBtn.onClick = [this]
        {
            auto cb = managerCallback;
            dismissParentCallOut();
            if (cb != nullptr)
                cb();
        };
        addAndMakeVisible (manageBtn);

        configureActionButton (fileBtn);
        fileBtn.setTooltip ("Load plugin file");
        fileBtn.onClick = [this]
        {
            auto cb = fileCallback;
            dismissParentCallOut();
            if (cb != nullptr)
                cb();
        };
        addAndMakeVisible (fileBtn);

        setSize (336, 332);
        rebuildList();

        juce::Component::SafePointer<juce::TextEditor> safeSearch (&searchBox);
        juce::MessageManager::callAsync ([safeSearch]
        {
            if (safeSearch != nullptr && safeSearch->isShowing())
                safeSearch->grabKeyboardFocus();
        });
    }

    ~PluginQuickLoader() override
    {
        detachFromProcessor();
    }

    void detachFromProcessor() override
    {
        searchBox.onTextChange = nullptr;
        searchBox.onNavigationKey = nullptr;
        manageBtn.onClick = nullptr;
        fileBtn.onClick = nullptr;
        listBox.setModel (nullptr);
        pickCallback = nullptr;
        managerCallback = nullptr;
        fileCallback = nullptr;
        proc = nullptr;
        setLookAndFeel (nullptr);
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (juce::Colour (kBgSurface));
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (8);
        searchBox.setBounds (r.removeFromTop (28));
        r.removeFromTop (6);

        auto footer = r.removeFromBottom (26);
        const int halfW = (footer.getWidth() - 6) / 2;
        manageBtn.setBounds (footer.removeFromLeft (halfW));
        footer.removeFromLeft (6);
        fileBtn.setBounds (footer);

        r.removeFromBottom (6);
        listBox.setBounds (r);
        emptyLabel.setBounds (r.reduced (10));
    }

    int getNumRows() override
    {
        return filtered.size();
    }

    void paintListBoxItem (int rowNumber, juce::Graphics& g, int width, int height, bool rowIsSelected) override
    {
        if (! juce::isPositiveAndBelow (rowNumber, filtered.size()))
            return;

        const auto& desc = filtered.getReference (rowNumber);
        const auto rowRect = juce::Rectangle<float> (0.0f, 0.0f, static_cast<float> (width), static_cast<float> (height));

        if (rowIsSelected)
        {
            g.setColour (juce::Colour (kAccentGreen));
            g.fillRect (rowRect.reduced (1.0f, 0.5f));
        }

        const auto fmtShort = desc.pluginFormatName.containsIgnoreCase ("AudioUnit") ? juce::String ("AU")
                                                                                     : desc.pluginFormatName;
        const float badgeW = 38.0f;
        const juce::Rectangle<float> fmtBox (static_cast<float> (width) - badgeW - 6.0f, 4.0f, badgeW, static_cast<float> (height) - 8.0f);
        g.setColour (rowIsSelected ? juce::Colour (0x26000000) : juce::Colour (kBgControl));
        g.fillRoundedRectangle (fmtBox, 2.0f);
        g.setFont (juce::FontOptions ("Google Sans", 9.5f, juce::Font::bold));
        g.setColour (rowIsSelected ? juce::Colour (kAccentInk) : juce::Colour (kAccentGreen));
        g.drawText (fmtShort, fmtBox, juce::Justification::centred, false);

        const int textAvailW = juce::jmax (40, width - static_cast<int> (badgeW) - 18);
        const int nameW = (textAvailW * 62) / 100;
        g.setFont (juce::FontOptions ("Google Sans", 11.5f, juce::Font::bold));
        g.setColour (rowIsSelected ? juce::Colour (kAccentInk) : juce::Colour (kTextPrimary));
        g.drawFittedText (desc.name, 8, 0, nameW, height, juce::Justification::centredLeft, 1, 1.0f);

        g.setFont (juce::FontOptions ("Google Sans", 10.5f, juce::Font::plain));
        g.setColour (rowIsSelected ? juce::Colour (kAccentInk).withAlpha (0.8f) : juce::Colour (kTextSecond));
        g.drawFittedText (desc.manufacturerName, 8 + nameW + 6, 0, textAvailW - nameW - 6, height, juce::Justification::centredRight, 1, 1.0f);
    }

    void listBoxItemClicked (int row, const juce::MouseEvent&) override
    {
        if (juce::isPositiveAndBelow (row, filtered.size()))
            chooseRow (row);
    }

    void returnKeyPressed (int lastRowSelected) override
    {
        if (juce::isPositiveAndBelow (lastRowSelected, filtered.size()))
            chooseRow (lastRowSelected);
    }

private:
    void rebuildList()
    {
        if (proc == nullptr)
            return;

        filtered = proc->getFilteredKnownPlugins (searchBox.getText(), true);
        listBox.updateContent();
        if (! filtered.isEmpty())
            listBox.selectRow (0);

        const bool noneScanned = proc->getKnownPlugins().getNumTypes() == 0;
        emptyLabel.setText (noneScanned ? "No scanned plugins yet — click Plugins..."
                                        : "No matching enabled plugins",
                            juce::dontSendNotification);
        emptyLabel.setVisible (filtered.isEmpty());
        listBox.repaint();
    }

    void chooseRow (int row)
    {
        if (! juce::isPositiveAndBelow (row, filtered.size()))
            return;

        const auto chosen = filtered[row];
        auto cb = pickCallback;
        dismissParentCallOut();
        if (cb != nullptr)
            cb (chosen);
    }

    void dismissParentCallOut()
    {
        if (auto* callOut = findParentComponentOfClass<juce::CallOutBox>())
            callOut->dismiss();
    }

    juce::WeakReference<MegaDelayProcessor> proc;
    std::function<void (const juce::PluginDescription&)> pickCallback;
    std::function<void()> managerCallback;
    std::function<void()> fileCallback;

    QuickFilterSearchBox searchBox { "QuickPluginFilter" };
    juce::ListBox listBox { "QuickPluginList" };
    juce::Label emptyLabel { {}, "" };
    juce::TextButton manageBtn { "Plugins..." };
    juce::TextButton fileBtn { "Load File..." };
    juce::Array<juce::PluginDescription> filtered;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PluginQuickLoader)
};

class TapMacroPickerCallout : public EditorOwnedCallout,
                              private juce::ListBoxModel
{
public:
    TapMacroPickerCallout (MegaDelayProcessor& processor, int tapIndex, std::function<void()> onChanged)
        : proc (&processor), tapIdx (tapIndex), changedCallback (std::move (onChanged))
    {
        auto& apvts = processor.getAPVTS();
        const auto& slot = processor.getSlot (tapIdx);
        const auto headerText = "Tap " + juce::String (tapIdx + 1).paddedLeft ('0', 2) + " \xc2\xb7 "
                              + (slot.hasInstance() ? slot.getPluginName() : juce::String ("No plugin loaded"));
        headerLabel.setText (headerText, juce::dontSendNotification);
        configureSmallLabel (headerLabel, juce::Justification::centredLeft, 11.5f,
                             slot.hasInstance() ? juce::Colour (kAccentGreen) : juce::Colour (kTextSecond));
        addAndMakeVisible (headerLabel);

        searchBox.setMultiLine (false);
        searchBox.setReturnKeyStartsNewLine (false);
        searchBox.setScrollbarsShown (false);
        searchBox.setWantsKeyboardFocus (true);
        searchBox.setFont (juce::FontOptions ("Google Sans", 11.5f, juce::Font::plain));
        searchBox.setIndents (6, 4);
        searchBox.setBorder (juce::BorderSize<int> (1));
        searchBox.setColour (juce::TextEditor::backgroundColourId, juce::Colour (kBgVfdScreen));
        searchBox.setColour (juce::TextEditor::textColourId, juce::Colour (kAccentGreen));
        searchBox.setColour (juce::TextEditor::highlightColourId, juce::Colour (0x4474c69d));
        searchBox.setColour (juce::TextEditor::highlightedTextColourId, juce::Colour (0xffffffff));
        searchBox.setColour (juce::TextEditor::outlineColourId, juce::Colour (kVfdBezel));
        searchBox.setColour (juce::TextEditor::focusedOutlineColourId, juce::Colour (kAccentGreen));
        searchBox.setTextToShowWhenEmpty ("Type to filter parameters...", juce::Colour (kTextMuted));
        searchBox.setTooltip ("Filter plugin parameters");
        searchBox.onTextChange = [this] { rebuildList(); };
        searchBox.onNavigationKey = [this] (const juce::KeyPress& key) -> bool
        {
            if (key == juce::KeyPress::downKey)
            {
                if (! entries.isEmpty())
                    listBox.selectRow (juce::jlimit (0, entries.size() - 1, listBox.getSelectedRow() + 1));
                return true;
            }
            if (key == juce::KeyPress::upKey)
            {
                if (! entries.isEmpty())
                    listBox.selectRow (juce::jlimit (0, entries.size() - 1, listBox.getSelectedRow() - 1));
                return true;
            }
            if (key == juce::KeyPress::returnKey)
            {
                const int sel = listBox.getSelectedRow();
                if (juce::isPositiveAndBelow (sel, entries.size()))
                    chooseRow (sel);
                return true;
            }
            if (key == juce::KeyPress::escapeKey)
            {
                if (auto* callOut = findParentComponentOfClass<juce::CallOutBox>())
                    callOut->dismiss();
                return true;
            }
            return false;
        };
        addAndMakeVisible (searchBox);

        listBox.setModel (this);
        listBox.setRowHeight (24);
        listBox.setColour (juce::ListBox::backgroundColourId, juce::Colour (kBgVfdScreen));
        listBox.setColour (juce::ListBox::outlineColourId, juce::Colour (kBorderHair));
        listBox.setOutlineThickness (1);
        addAndMakeVisible (listBox);

        const auto prefix = "tap" + juce::String (tapIdx);
        configureSmallLabel (minLabel, juce::Justification::centredLeft, 10.5f, juce::Colour (kTextSecond));
        addAndMakeVisible (minLabel);
        configureLinearSlider (minSlider, juce::Slider::LinearHorizontal, 44, 18);
        minSlider.setTooltip ("Macro minimum range");
        addAndMakeVisible (minSlider);
        minAtt = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (apvts, prefix + "macroMin", minSlider);
        configurePercentSliderFormatting (minSlider);
        minSlider.updateText();
        minSlider.onValueChange = [this] { reapplyMacroNow(); };

        configureSmallLabel (maxLabel, juce::Justification::centredLeft, 10.5f, juce::Colour (kTextSecond));
        addAndMakeVisible (maxLabel);
        configureLinearSlider (maxSlider, juce::Slider::LinearHorizontal, 44, 18);
        maxSlider.setTooltip ("Macro maximum range");
        addAndMakeVisible (maxSlider);
        maxAtt = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (apvts, prefix + "macroMax", maxSlider);
        configurePercentSliderFormatting (maxSlider);
        maxSlider.updateText();
        maxSlider.onValueChange = [this] { reapplyMacroNow(); };

        setSize (332, 308);
        rebuildList();

        juce::Component::SafePointer<juce::TextEditor> safeSearch (&searchBox);
        juce::MessageManager::callAsync ([safeSearch]
        {
            if (safeSearch != nullptr && safeSearch->isShowing())
                safeSearch->grabKeyboardFocus();
        });
    }

    ~TapMacroPickerCallout() override
    {
        detachFromProcessor();
    }

    void detachFromProcessor() override
    {
        searchBox.onTextChange = nullptr;
        searchBox.onNavigationKey = nullptr;
        minSlider.onValueChange = nullptr;
        maxSlider.onValueChange = nullptr;
        minAtt.reset();
        maxAtt.reset();
        listBox.setModel (nullptr);
        changedCallback = nullptr;
        proc = nullptr;
        setLookAndFeel (nullptr);
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (juce::Colour (kBgSurface));
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (8);
        headerLabel.setBounds (r.removeFromTop (18));
        r.removeFromTop (4);
        searchBox.setBounds (r.removeFromTop (26));
        r.removeFromTop (6);

        auto rangeArea = r.removeFromBottom (48);
        auto rowMin = rangeArea.removeFromTop (22);
        minLabel.setBounds (rowMin.removeFromLeft (32));
        minSlider.setBounds (rowMin);
        rangeArea.removeFromTop (4);
        auto rowMax = rangeArea;
        maxLabel.setBounds (rowMax.removeFromLeft (32));
        maxSlider.setBounds (rowMax);

        r.removeFromBottom (6);
        listBox.setBounds (r);
    }

    int getNumRows() override { return entries.size(); }

    void paintListBoxItem (int rowNumber, juce::Graphics& g, int width, int height, bool rowIsSelected) override
    {
        if (proc == nullptr || ! juce::isPositiveAndBelow (rowNumber, entries.size()))
            return;

        const auto& item = entries.getReference (rowNumber);
        const bool isActiveTarget = (item.index == proc->getTapMacroParamIndex (tapIdx));
        const auto rowRect = juce::Rectangle<float> (0.0f, 0.0f, static_cast<float> (width), static_cast<float> (height));

        if (isActiveTarget)
        {
            g.setColour (juce::Colour (kAccentGreen));
            g.fillRect (rowRect.reduced (1.0f, 0.5f));
        }
        else if (rowIsSelected)
        {
            g.setColour (juce::Colour (kBgControlHi));
            g.fillRect (rowRect.reduced (1.0f, 0.5f));
        }

        g.setFont (juce::FontOptions ("Google Sans", 11.5f, isActiveTarget ? juce::Font::bold : juce::Font::plain));
        g.setColour (isActiveTarget ? juce::Colour (kAccentInk) : juce::Colour (kTextPrimary));
        g.drawFittedText (item.name, 8, 0, juce::jmax (24, width - 16), height, juce::Justification::centredLeft, 1, 1.0f);
    }

    void listBoxItemClicked (int row, const juce::MouseEvent&) override
    {
        if (juce::isPositiveAndBelow (row, entries.size()))
            chooseRow (row);
    }

    void returnKeyPressed (int lastRowSelected) override
    {
        if (juce::isPositiveAndBelow (lastRowSelected, entries.size()))
            chooseRow (lastRowSelected);
    }

private:
    void rebuildList()
    {
        if (proc == nullptr)
            return;

        entries.clear();
        const auto q = searchBox.getText().trim();
        if (q.isEmpty() || juce::String ("Auto (First Parameter)").containsIgnoreCase (q))
            entries.add ({ -1, "Auto (First Parameter)" });

        const auto allParams = proc->getSlot (tapIdx).getAutomatableParameters();
        for (const auto& p : allParams)
        {
            if (q.isEmpty() || p.name.containsIgnoreCase (q))
                entries.add (p);
        }

        listBox.updateContent();
        const int activeIdx = proc->getTapMacroParamIndex (tapIdx);
        int rowToSelect = 0;
        for (int i = 0; i < entries.size(); ++i)
        {
            if (entries[i].index == activeIdx)
            {
                rowToSelect = i;
                break;
            }
        }
        if (! entries.isEmpty())
            listBox.selectRow (rowToSelect);
        listBox.repaint();
    }

    void chooseRow (int row)
    {
        if (proc == nullptr || ! juce::isPositiveAndBelow (row, entries.size()))
            return;

        proc->setTapMacroParamIndex (tapIdx, entries[row].index);
        reapplyMacroNow();
        listBox.repaint();
    }

    void reapplyMacroNow()
    {
        if (proc == nullptr)
            return;
        if (const auto* macroPtr = proc->getAPVTS().getRawParameterValue ("vstMacro"))
            proc->applyVstMacroEscalation (macroPtr->load (std::memory_order_relaxed));
        if (changedCallback != nullptr)
            changedCallback();
    }

    juce::WeakReference<MegaDelayProcessor> proc;
    int tapIdx = 0;
    std::function<void()> changedCallback;

    juce::Label headerLabel;
    QuickFilterSearchBox searchBox { "MacroParamFilter" };
    juce::ListBox listBox { "MacroParamList" };
    juce::Label minLabel { {}, "MIN" };
    juce::Slider minSlider;
    juce::Label maxLabel { {}, "MAX" };
    juce::Slider maxSlider;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> minAtt;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> maxAtt;
    juce::Array<HostedSlot::HostedParamInfo> entries;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (TapMacroPickerCallout)
};

class GlobalMacroMapCallout : public EditorOwnedCallout
{
public:
    GlobalMacroMapCallout (MegaDelayProcessor& processor, std::function<void()> onChanged)
        : proc (&processor), changedCallback (std::move (onChanged))
    {
        headerLabel.setText ("MACRO PARAMETER MAPPING", juce::dontSendNotification);
        configureSmallLabel (headerLabel, juce::Justification::centredLeft, 11.0f, juce::Colour (kTextSecond));
        addAndMakeVisible (headerLabel);

        viewport.setViewedComponent (&container, false);
        viewport.setScrollBarsShown (true, false);
        addAndMakeVisible (viewport);

        auto& apvts = processor.getAPVTS();
        const int activeTaps = processor.getActiveTapCount();
        for (int i = 0; i < activeTaps; ++i)
        {
            auto row = std::make_unique<TapMapRow>();
            const auto& slot = processor.getSlot (i);
            const auto plugStr = slot.hasInstance() ? slot.getPluginName() : juce::String ("Empty");
            row->tapLabel.setText (juce::String (i + 1).paddedLeft ('0', 2) + " \xc2\xb7 " + plugStr, juce::dontSendNotification);
            configureSmallLabel (row->tapLabel, juce::Justification::centredLeft, 11.0f,
                                 slot.hasInstance() ? juce::Colour (kAccentGreen) : juce::Colour (kTextMuted));
            container.addAndMakeVisible (row->tapLabel);

            configureActionButton (row->targetBtn);
            row->targetBtn.setButtonText (slot.getMacroTargetLabel (processor.getTapMacroParamIndex (i)));
            row->targetBtn.setTooltip ("Choose macro parameter");
            const int capturedTap = i;
            auto* rawBtn = &row->targetBtn;
            row->targetBtn.onClick = [this, capturedTap, rawBtn]
            {
                showParamMenuForTap (capturedTap, *rawBtn);
            };
            container.addAndMakeVisible (row->targetBtn);

            const auto prefix = "tap" + juce::String (i);
            configureSmallLabel (row->minLabel, juce::Justification::centredRight, 10.0f, juce::Colour (kTextSecond));
            container.addAndMakeVisible (row->minLabel);
            configureLinearSlider (row->minSlider, juce::Slider::LinearHorizontal, 38, 18);
            row->minSlider.setTooltip ("Macro minimum range");
            container.addAndMakeVisible (row->minSlider);
            row->minAtt = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (apvts, prefix + "macroMin", row->minSlider);
            configurePercentSliderFormatting (row->minSlider);
            row->minSlider.updateText();
            row->minSlider.onValueChange = [this] { notifyChanged(); };

            configureSmallLabel (row->maxLabel, juce::Justification::centredRight, 10.0f, juce::Colour (kTextSecond));
            container.addAndMakeVisible (row->maxLabel);
            configureLinearSlider (row->maxSlider, juce::Slider::LinearHorizontal, 38, 18);
            row->maxSlider.setTooltip ("Macro maximum range");
            container.addAndMakeVisible (row->maxSlider);
            row->maxAtt = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (apvts, prefix + "macroMax", row->maxSlider);
            configurePercentSliderFormatting (row->maxSlider);
            row->maxSlider.updateText();
            row->maxSlider.onValueChange = [this] { notifyChanged(); };

            rows.push_back (std::move (row));
        }

        const int idealH = juce::jlimit (140, 340, 42 + activeTaps * 30);
        setSize (476, idealH);
    }

    ~GlobalMacroMapCallout() override
    {
        detachFromProcessor();
    }

    void detachFromProcessor() override
    {
        for (auto& r : rows)
        {
            if (r != nullptr)
            {
                r->targetBtn.onClick = nullptr;
                r->minSlider.onValueChange = nullptr;
                r->maxSlider.onValueChange = nullptr;
                r->minAtt.reset();
                r->maxAtt.reset();
            }
        }
        changedCallback = nullptr;
        proc = nullptr;
        setLookAndFeel (nullptr);
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (juce::Colour (kBgSurface));
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (8);
        headerLabel.setBounds (r.removeFromTop (18));
        r.removeFromTop (6);
        viewport.setBounds (r);

        const int rowH = 26;
        const int gap = 4;
        const int totalH = static_cast<int> (rows.size()) * rowH + juce::jmax (0, static_cast<int> (rows.size()) - 1) * gap;
        const int scrollW = totalH > r.getHeight() ? viewport.getScrollBarThickness() : 0;
        const int contentW = juce::jmax (380, r.getWidth() - scrollW);
        container.setSize (contentW, juce::jmax (r.getHeight(), totalH));

        int y = 0;
        for (auto& row : rows)
        {
            auto line = juce::Rectangle<int> (0, y, contentW, rowH);
            row->tapLabel.setBounds (line.removeFromLeft (98));
            line.removeFromLeft (4);
            row->targetBtn.setBounds (line.removeFromLeft (126).withSizeKeepingCentre (126, 22));
            line.removeFromLeft (6);

            const int sliderW = juce::jmax (72, (line.getWidth() - 26 - 6 - 28) / 2);
            row->minLabel.setBounds (line.removeFromLeft (26));
            row->minSlider.setBounds (line.removeFromLeft (sliderW));
            line.removeFromLeft (6);
            row->maxLabel.setBounds (line.removeFromLeft (28));
            row->maxSlider.setBounds (line);
            y += rowH + gap;
        }
    }

private:
    struct TapMapRow
    {
        juce::Label tapLabel;
        juce::TextButton targetBtn;
        juce::Label minLabel { {}, "MIN" };
        juce::Slider minSlider;
        juce::Label maxLabel { {}, "MAX" };
        juce::Slider maxSlider;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> minAtt;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> maxAtt;
    };

    void showParamMenuForTap (int tapIdx, juce::TextButton& btn)
    {
        if (proc == nullptr)
            return;

        juce::PopupMenu menu;
        const int cur = proc->getTapMacroParamIndex (tapIdx);
        menu.addItem (1, "Auto (First Parameter)", true, cur < 0);

        const auto params = proc->getSlot (tapIdx).getAutomatableParameters();
        if (! params.empty())
        {
            menu.addSeparator();
            for (const auto& p : params)
                menu.addItem (100 + p.index, p.name, true, p.index == cur);
        }

        juce::Component::SafePointer<GlobalMacroMapCallout> safeThis (this);
        juce::Component::SafePointer<juce::TextButton> safeBtn (&btn);
        menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&btn),
                            [safeThis, safeBtn, tapIdx] (int chosenId)
                            {
                                if (safeThis == nullptr || safeThis->proc == nullptr || chosenId <= 0)
                                    return;

                                const int newIdx = (chosenId == 1) ? -1 : (chosenId - 100);
                                safeThis->proc->setTapMacroParamIndex (tapIdx, newIdx);
                                if (safeBtn != nullptr)
                                    safeBtn->setButtonText (safeThis->proc->getSlot (tapIdx).getMacroTargetLabel (newIdx));
                                safeThis->notifyChanged();
                            });
    }

    void notifyChanged()
    {
        if (proc == nullptr)
            return;
        if (const auto* macroPtr = proc->getAPVTS().getRawParameterValue ("vstMacro"))
            proc->applyVstMacroEscalation (macroPtr->load (std::memory_order_relaxed));
        if (changedCallback != nullptr)
            changedCallback();
    }

    juce::WeakReference<MegaDelayProcessor> proc;
    std::function<void()> changedCallback;
    juce::Label headerLabel;
    juce::Viewport viewport;
    juce::Component container;
    std::vector<std::unique_ptr<TapMapRow>> rows;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (GlobalMacroMapCallout)
};

class PresetSaveCallout : public EditorOwnedCallout
{
public:
    PresetSaveCallout (MegaDelayProcessor& processor, std::function<void()> onSaved)
        : proc (&processor), savedCallback (std::move (onSaved))
    {
        headerLabel.setText ("Save User Preset", juce::dontSendNotification);
        configureSmallLabel (headerLabel, juce::Justification::centredLeft, 11.5f, juce::Colour (kTextSecond));
        addAndMakeVisible (headerLabel);

        nameBox.setMultiLine (false);
        nameBox.setReturnKeyStartsNewLine (false);
        nameBox.setScrollbarsShown (false);
        nameBox.setWantsKeyboardFocus (true);
        nameBox.setInputRestrictions (64);
        nameBox.setFont (juce::FontOptions ("Google Sans", 12.0f, juce::Font::plain));
        nameBox.setIndents (6, 4);
        nameBox.setBorder (juce::BorderSize<int> (1));
        nameBox.setColour (juce::TextEditor::backgroundColourId, juce::Colour (kBgVfdScreen));
        nameBox.setColour (juce::TextEditor::textColourId, juce::Colour (kAccentGreen));
        nameBox.setColour (juce::TextEditor::highlightColourId, juce::Colour (0x4474c69d));
        nameBox.setColour (juce::TextEditor::highlightedTextColourId, juce::Colour (0xffffffff));
        nameBox.setColour (juce::TextEditor::outlineColourId, juce::Colour (kVfdBezel));
        nameBox.setColour (juce::TextEditor::focusedOutlineColourId, juce::Colour (kAccentGreen));
        nameBox.setTooltip ("Enter preset name");
        const auto initial = processor.isUserPresetActive() ? processor.getActivePresetDisplayName() : juce::String ("Custom Preset");
        nameBox.setText (initial, false);
        nameBox.selectAll();
        nameBox.onNavigationKey = [this] (const juce::KeyPress& key) -> bool
        {
            if (key == juce::KeyPress::returnKey)
            {
                commitSave();
                return true;
            }
            if (key == juce::KeyPress::escapeKey)
            {
                if (auto* callOut = findParentComponentOfClass<juce::CallOutBox>())
                    callOut->dismiss();
                return true;
            }
            return false;
        };
        addAndMakeVisible (nameBox);

        configureActionButton (saveBtn);
        saveBtn.setTooltip ("Save user preset");
        saveBtn.onClick = [this] { commitSave(); };
        addAndMakeVisible (saveBtn);

        setSize (296, 72);

        juce::Component::SafePointer<juce::TextEditor> safeName (&nameBox);
        juce::MessageManager::callAsync ([safeName]
        {
            if (safeName != nullptr && safeName->isShowing())
            {
                safeName->grabKeyboardFocus();
                safeName->selectAll();
            }
        });
    }

    ~PresetSaveCallout() override
    {
        detachFromProcessor();
    }

    void detachFromProcessor() override
    {
        nameBox.onNavigationKey = nullptr;
        saveBtn.onClick = nullptr;
        savedCallback = nullptr;
        proc = nullptr;
        setLookAndFeel (nullptr);
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (juce::Colour (kBgSurface));
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (8);
        headerLabel.setBounds (r.removeFromTop (18));
        r.removeFromTop (6);
        saveBtn.setBounds (r.removeFromRight (56));
        r.removeFromRight (6);
        nameBox.setBounds (r);
    }

private:
    void commitSave()
    {
        if (proc == nullptr)
            return;

        const auto trimmed = nameBox.getText().trim();
        if (trimmed.isEmpty())
            return;

        if (proc->saveUserPreset (trimmed))
        {
            auto cb = savedCallback;
            if (auto* callOut = findParentComponentOfClass<juce::CallOutBox>())
                callOut->dismiss();
            if (cb != nullptr)
                cb();
        }
    }

    juce::WeakReference<MegaDelayProcessor> proc;
    std::function<void()> savedCallback;
    juce::Label headerLabel;
    QuickFilterSearchBox nameBox { "PresetSaveName" };
    juce::TextButton saveBtn { "Save" };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PresetSaveCallout)
};

class TapShapeCallout : public EditorOwnedCallout
{
public:
    TapShapeCallout (MegaDelayProcessor& processor, std::function<void()> onChanged)
        : proc (&processor), changedCallback (std::move (onChanged))
    {
        auto& apvts = processor.getAPVTS();

        headerLabel.setText ("GROOVE, ACCENTS & P/S ROUTING", juce::dontSendNotification);
        configureSmallLabel (headerLabel, juce::Justification::centredLeft, 10.5f, juce::Colour (kTextSecond));
        addAndMakeVisible (headerLabel);

        configureActionButton (resetBtn);
        resetBtn.setTooltip ("Reset tap shaping");
        resetBtn.onClick = [this]
        {
            if (proc == nullptr)
                return;
            auto resetParam = [this] (const char* id, float plainVal)
            {
                if (auto* p = proc->getAPVTS().getParameter (id))
                {
                    p->beginChangeGesture();
                    p->setValueNotifyingHost (p->convertTo0to1 (plainVal));
                    p->endChangeGesture();
                }
            };
            resetParam ("grooveSwing", 0.0f);
            resetParam ("grooveFeel", 0.0f);
            resetParam ("tapSpread", 1.0f);
            resetParam ("tapSkew", 0.0f);
            resetParam ("tapRandom", 0.0f);
            resetParam ("accentCurve", 0.0f);
            resetParam ("accentDepth", 0.5f);
            resetParam ("psModMode", 0.0f);
            resetParam ("psModRateHz", 0.4f);
            resetParam ("psModDepth", 0.0f);
            resetParam ("loopTopology", 0.0f);
            if (changedCallback != nullptr)
                changedCallback();
        };
        addAndMakeVisible (resetBtn);

        auto setupRow = [&] (juce::Label& lbl, juce::Slider& s, const char* paramId,
                             const char* tip, bool signedPct,
                             std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment>& att)
        {
            configureSmallLabel (lbl, juce::Justification::centredLeft, 10.0f, juce::Colour (kTextSecond));
            addAndMakeVisible (lbl);
            configureLinearSlider (s, juce::Slider::LinearHorizontal, 54, 18);
            s.setTooltip (tip);
            addAndMakeVisible (s);
            att = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (apvts, paramId, s);
            if (signedPct)
                configureSignedPercentSliderFormatting (s);
            else
                configurePercentSliderFormatting (s);
            s.updateText();
            s.onValueChange = [this] { if (changedCallback != nullptr) changedCallback(); };
        };

        setupRow (swingLabel,    swingSlider,    "grooveSwing", "Groove swing offset",   true,  swingAtt);
        setupRow (feelLabel,     feelSlider,     "grooveFeel",  "Rush or drag feel",     true,  feelAtt);
        setupRow (spreadLabel,   spreadSlider,   "tapSpread",   "Multi-tap time spread", false, spreadAtt);
        setupRow (skewLabel,     skewSlider,     "tapSkew",     "Early or late skew",    true,  skewAtt);
        setupRow (randomLabel,   randomSlider,   "tapRandom",   "Organic tap jitter",    false, randomAtt);

        configureSmallLabel (accentLabel, juce::Justification::centredLeft, 10.0f, juce::Colour (kTextSecond));
        addAndMakeVisible (accentLabel);
        configureVfdComboBox (accentBox, { "Flat", "Downbt", "Backbt", "RampUp", "RampDn", "Pulse3", "Syncop" }, "Tap accent curve");
        addAndMakeVisible (accentBox);
        accentAtt = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (apvts, "accentCurve", accentBox);
        accentBox.onChange = [this] { if (changedCallback != nullptr) changedCallback(); };
        setupRow (accentDepthLabel, accentDepthSlider, "accentDepth", "Accent curve depth", false, accentDepthAtt);

        configureSmallLabel (patLabel, juce::Justification::centredLeft, 10.0f, juce::Colour (kTextSecond));
        addAndMakeVisible (patLabel);
        const char* patNames[6] = { "Par", "Ser", "2xN", "4x4", "Pyr", "Rnd" };
        const char* patTips[6]  = { "All parallel routing", "All serial routing", "Paired serial cascades",
                                    "Quad serial cascades", "Pyramid serial cascades", "Randomize serial pattern" };
        for (int p = 0; p < 6; ++p)
        {
            auto& b = patBtns[static_cast<size_t> (p)];
            b.setButtonText (patNames[p]);
            configureActionButton (b);
            b.setTooltip (patTips[p]);
            b.onClick = [this, p]
            {
                if (proc == nullptr)
                    return;
                if (p == 5)
                    proc->randomizeSerialPattern();
                else
                    proc->applyRoutingPattern (p);
                if (changedCallback != nullptr)
                    changedCallback();
            };
            addAndMakeVisible (b);
        }

        configureSmallLabel (psModLabel, juce::Justification::centredLeft, 10.0f, juce::Colour (kTextSecond));
        addAndMakeVisible (psModLabel);
        configureVfdComboBox (psModBox, { "Off", "LFO", "Env" }, "Serial blend mod source");
        addAndMakeVisible (psModBox);
        psModAtt = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (apvts, "psModMode", psModBox);
        psModBox.onChange = [this] { if (changedCallback != nullptr) changedCallback(); };

        configureSmallLabel (psRateLabel, juce::Justification::centredLeft, 10.0f, juce::Colour (kTextSecond));
        addAndMakeVisible (psRateLabel);
        configureLinearSlider (psRateSlider, juce::Slider::LinearHorizontal, 56, 18);
        psRateSlider.setTooltip ("Serial mod rate");
        addAndMakeVisible (psRateSlider);
        psRateAtt = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (apvts, "psModRateHz", psRateSlider);
        psRateSlider.textFromValueFunction = [] (double v) { return juce::String (v, 2) + "Hz"; };
        psRateSlider.valueFromTextFunction = [] (const juce::String& t) { return juce::jlimit (0.05, 6.0, t.trimCharactersAtEnd ("Hzhz ").getDoubleValue()); };
        psRateSlider.updateText();
        setupRow (psDepthLabel, psDepthSlider, "psModDepth", "Serial mod depth", false, psDepthAtt);

        configureSmallLabel (topoLabel, juce::Justification::centredLeft, 10.0f, juce::Colour (kTextSecond));
        addAndMakeVisible (topoLabel);
        configureVfdComboBox (topoBox, { "Repeats", "Direct" }, "External feedback topology");
        addAndMakeVisible (topoBox);
        topoAtt = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (apvts, "loopTopology", topoBox);
        topoBox.onChange = [this] { if (changedCallback != nullptr) changedCallback(); };

        setSize (364, 336);
    }

    ~TapShapeCallout() override { detachFromProcessor(); }

    void detachFromProcessor() override
    {
        resetBtn.onClick = nullptr;
        for (auto& b : patBtns) b.onClick = nullptr;
        swingSlider.onValueChange = nullptr;
        feelSlider.onValueChange = nullptr;
        spreadSlider.onValueChange = nullptr;
        skewSlider.onValueChange = nullptr;
        randomSlider.onValueChange = nullptr;
        accentDepthSlider.onValueChange = nullptr;
        psDepthSlider.onValueChange = nullptr;
        accentBox.onChange = nullptr;
        psModBox.onChange = nullptr;
        topoBox.onChange = nullptr;
        swingAtt.reset(); feelAtt.reset(); spreadAtt.reset(); skewAtt.reset(); randomAtt.reset();
        accentAtt.reset(); accentDepthAtt.reset();
        psModAtt.reset(); psRateAtt.reset(); psDepthAtt.reset(); topoAtt.reset();
        changedCallback = nullptr;
        proc = nullptr;
        setLookAndFeel (nullptr);
    }

    void paint (juce::Graphics& g) override { g.fillAll (juce::Colour (kBgSurface)); }

    void resized() override
    {
        auto r = getLocalBounds().reduced (8);
        auto top = r.removeFromTop (20);
        resetBtn.setBounds (top.removeFromRight (48));
        headerLabel.setBounds (top);
        r.removeFromTop (5);

        auto placeRow = [&] (juce::Label& lbl, juce::Slider& s)
        {
            auto line = r.removeFromTop (22);
            r.removeFromTop (3);
            lbl.setBounds (line.removeFromLeft (54));
            s.setBounds (line);
        };

        placeRow (swingLabel, swingSlider);
        placeRow (feelLabel, feelSlider);
        placeRow (spreadLabel, spreadSlider);
        placeRow (skewLabel, skewSlider);
        placeRow (randomLabel, randomSlider);

        auto accLine = r.removeFromTop (22);
        r.removeFromTop (3);
        accentLabel.setBounds (accLine.removeFromLeft (54));
        accentBox.setBounds (accLine.removeFromLeft (86));
        accLine.removeFromLeft (6);
        accentDepthLabel.setBounds (accLine.removeFromLeft (32));
        accentDepthSlider.setBounds (accLine);

        auto patLine = r.removeFromTop (22);
        r.removeFromTop (4);
        patLabel.setBounds (patLine.removeFromLeft (54));
        const int bw = (patLine.getWidth() - 15) / 6;
        for (int p = 0; p < 6; ++p)
        {
            patBtns[static_cast<size_t> (p)].setBounds (patLine.removeFromLeft (bw));
            if (p < 5) patLine.removeFromLeft (3);
        }

        auto psLine = r.removeFromTop (22);
        r.removeFromTop (3);
        psModLabel.setBounds (psLine.removeFromLeft (54));
        psModBox.setBounds (psLine.removeFromLeft (64));
        psLine.removeFromLeft (6);
        topoLabel.setBounds (psLine.removeFromLeft (36));
        topoBox.setBounds (psLine);

        placeRow (psRateLabel, psRateSlider);
        placeRow (psDepthLabel, psDepthSlider);
    }

private:
    juce::WeakReference<MegaDelayProcessor> proc;
    std::function<void()> changedCallback;
    juce::Label headerLabel;
    juce::TextButton resetBtn { "Reset" };
    juce::Label swingLabel  { {}, "SWING" }, feelLabel { {}, "FEEL" }, spreadLabel { {}, "SPREAD" },
                skewLabel   { {}, "SKEW" }, randomLabel { {}, "RAND" }, accentLabel { {}, "ACCENT" },
                accentDepthLabel { {}, "AMT" }, patLabel { {}, "P/S PAT" }, psModLabel { {}, "P/S MOD" },
                psRateLabel { {}, "MOD HZ" }, psDepthLabel { {}, "MOD %" }, topoLabel { {}, "LOOP" };
    juce::Slider swingSlider, feelSlider, spreadSlider, skewSlider, randomSlider, accentDepthSlider, psRateSlider, psDepthSlider;
    juce::ComboBox accentBox, psModBox, topoBox;
    std::array<juce::TextButton, 6> patBtns;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> swingAtt, feelAtt, spreadAtt, skewAtt, randomAtt, accentDepthAtt, psRateAtt, psDepthAtt;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> accentAtt, psModAtt, topoAtt;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (TapShapeCallout)
};

class LooperCallout : public EditorOwnedCallout
{
public:
    LooperCallout (MegaDelayProcessor& processor, std::function<void()> onChanged)
        : proc (&processor), changedCallback (std::move (onChanged))
    {
        auto& apvts = processor.getAPVTS();

        headerLabel.setText ("FREEZE LOOPER CONTROLS", juce::dontSendNotification);
        configureSmallLabel (headerLabel, juce::Justification::centredLeft, 11.0f, juce::Colour (kTextSecond));
        addAndMakeVisible (headerLabel);

        configureSmallLabel (modeLabel, juce::Justification::centredLeft, 10.5f, juce::Colour (kTextSecond));
        addAndMakeVisible (modeLabel);
        configureVfdComboBox (modeBox, { "Lock", "Overdub", "Replace", "S&H" }, "Freeze loop mode");
        addAndMakeVisible (modeBox);
        modeAtt = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (apvts, "freezeMode", modeBox);
        modeBox.onChange = [this] { if (changedCallback != nullptr) changedCallback(); };

        configureSmallLabel (shLabel, juce::Justification::centredLeft, 10.0f, juce::Colour (kTextSecond));
        addAndMakeVisible (shLabel);
        configureLinearSlider (shSlider, juce::Slider::LinearHorizontal, 52, 18);
        shSlider.setTooltip ("Sample hold threshold");
        addAndMakeVisible (shSlider);
        shAtt = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (apvts, "shThreshold", shSlider);
        configurePercentSliderFormatting (shSlider);
        shSlider.updateText();

        configureToggleTextButton (halfBtn, juce::Colour (kSoloAmber), juce::Colour (kAccentInk));
        halfBtn.setTooltip ("Half speed loop");
        addAndMakeVisible (halfBtn);
        halfAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (apvts, "loopHalfSpeed", halfBtn);
        halfBtn.onClick = [this] { if (changedCallback != nullptr) changedCallback(); };

        configureToggleTextButton (revBtn, juce::Colour (kSoloAmber), juce::Colour (kAccentInk));
        revBtn.setTooltip ("Reverse frozen loop");
        addAndMakeVisible (revBtn);
        revAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (apvts, "loopReverse", revBtn);
        revBtn.onClick = [this] { if (changedCallback != nullptr) changedCallback(); };

        configureToggleTextButton (postFxBtn, juce::Colour (kAccentGreen), juce::Colour (kAccentInk));
        postFxBtn.setTooltip ("Post FX looper routing");
        addAndMakeVisible (postFxBtn);
        postFxAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (apvts, "looperPostFx", postFxBtn);
        postFxBtn.onClick = [this] { if (changedCallback != nullptr) changedCallback(); };

        setSize (296, 146);
    }

    ~LooperCallout() override { detachFromProcessor(); }

    void detachFromProcessor() override
    {
        modeBox.onChange = nullptr;
        halfBtn.onClick = nullptr;
        revBtn.onClick = nullptr;
        postFxBtn.onClick = nullptr;
        modeAtt.reset(); shAtt.reset(); halfAtt.reset(); revAtt.reset(); postFxAtt.reset();
        changedCallback = nullptr;
        proc = nullptr;
        setLookAndFeel (nullptr);
    }

    void paint (juce::Graphics& g) override { g.fillAll (juce::Colour (kBgSurface)); }

    void resized() override
    {
        auto r = getLocalBounds().reduced (8);
        headerLabel.setBounds (r.removeFromTop (18));
        r.removeFromTop (5);

        auto row1 = r.removeFromTop (22);
        modeLabel.setBounds (row1.removeFromLeft (48));
        modeBox.setBounds (row1);
        r.removeFromTop (5);

        auto row2 = r.removeFromTop (22);
        shLabel.setBounds (row2.removeFromLeft (48));
        shSlider.setBounds (row2);
        r.removeFromTop (6);

        auto row3 = r.removeFromTop (24);
        const int halfW = (row3.getWidth() - 6) / 2;
        halfBtn.setBounds (row3.removeFromLeft (halfW));
        row3.removeFromLeft (6);
        revBtn.setBounds (row3);
        r.removeFromTop (5);

        postFxBtn.setBounds (r.removeFromTop (22));
    }

private:
    juce::WeakReference<MegaDelayProcessor> proc;
    std::function<void()> changedCallback;
    juce::Label headerLabel;
    juce::Label modeLabel { {}, "MODE" }, shLabel { {}, "S&H THR" };
    juce::ComboBox modeBox;
    juce::Slider shSlider;
    juce::TextButton halfBtn { "1/2 Spd" }, revBtn { "Reverse" }, postFxBtn { "Post-FX Looper" };
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> modeAtt;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> shAtt;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> halfAtt, revAtt, postFxAtt;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LooperCallout)
};

class TapographicPad : public juce::Component,
                       public juce::SettableTooltipClient
{
public:
    std::function<void (float velocity01)> onHit;

    TapographicPad() { setTooltip ("Tap velocity rhythm pad"); }

    void setHitCount (int n) noexcept { hitCount = n; repaint(); }

    void paint (juce::Graphics& g) override
    {
        auto b = getLocalBounds().toFloat();
        g.setColour (juce::Colour (kBgVfdScreen));
        g.fillRoundedRectangle (b, 3.0f);
        g.setColour (juce::Colour (lastFlash > 0.05f ? kAccentGreen : kVfdBezel));
        g.drawRoundedRectangle (b.reduced (0.5f), 3.0f, 1.2f);

        // Velocity band guide ticks (top = hard 100%, bottom = soft 15%)
        g.setColour (juce::Colour (0x2474c69d));
        for (int k = 1; k < 4; ++k)
            g.drawHorizontalLine (juce::roundToInt (b.getY() + b.getHeight() * (static_cast<float> (k) / 4.0f)), b.getX() + 6.0f, b.getRight() - 6.0f);

        if (lastVel > 0.0f)
        {
            const float barH = b.getHeight() * lastVel;
            g.setColour (juce::Colour (kAccentGreen).withAlpha (0.20f + 0.25f * lastFlash));
            g.fillRoundedRectangle (b.getX() + 2.0f, b.getBottom() - barH, b.getWidth() - 4.0f, barH - 2.0f, 2.0f);
        }

        g.setColour (juce::Colour (kAccentGreen));
        g.setFont (juce::FontOptions ("Google Sans", 10.5f, juce::Font::bold));
        const auto txt = (hitCount > 0)
                             ? ("TAPO PAD - " + juce::String (hitCount) + " HITS (TOP=LOUD)")
                             : juce::String ("TAPO VELOCITY PAD (TOP=LOUD)");
        g.drawText (txt, getLocalBounds(), juce::Justification::centred, false);
        lastFlash *= 0.5f;
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        const float h = juce::jmax (1.0f, static_cast<float> (getHeight()));
        lastVel = juce::jlimit (0.15f, 1.0f, 1.0f - (e.position.y / h));
        lastFlash = 1.0f;
        if (onHit != nullptr)
            onHit (lastVel);
        repaint();
    }

private:
    float lastVel = 0.0f;
    float lastFlash = 0.0f;
    int hitCount = 0;
};

class TempoSyncCallout : public EditorOwnedCallout,
                         private juce::Timer
{
public:
    TempoSyncCallout (MegaDelayProcessor& processor, std::function<void()> onChanged)
        : proc (&processor), changedCallback (std::move (onChanged))
    {
        auto& apvts = processor.getAPVTS();

        headerLabel.setText ("TEMPO, SLEW & TAPOGRAPHY", juce::dontSendNotification);
        configureSmallLabel (headerLabel, juce::Justification::centredLeft, 10.5f, juce::Colour (kTextSecond));
        addAndMakeVisible (headerLabel);

        configureVfdLabel (bpmLabel, juce::Justification::centred, 10.0f);
        addAndMakeVisible (bpmLabel);

        configureToggleTextButton (syncBtn);
        syncBtn.setTooltip ("Sync to host BPM");
        addAndMakeVisible (syncBtn);
        syncAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (apvts, "tempoSync", syncBtn);
        syncBtn.onClick = [this] { refreshStatus(); if (changedCallback != nullptr) changedCallback(); };

        configureActionButton (tapBtn);
        tapBtn.setTooltip ("Tap delay tempo");
        tapBtn.onClick = [this]
        {
            if (proc == nullptr) return;
            proc->triggerTapTempo (proc->getSelectedTapForTempo());
            refreshStatus();
            if (changedCallback != nullptr) changedCallback();
        };
        addAndMakeVisible (tapBtn);

        configureVfdComboBox (tapModeBox, { "Global", "Tap" }, "Global or tap tempo");
        addAndMakeVisible (tapModeBox);
        tapModeAtt = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (apvts, "tapTempoMode", tapModeBox);

        configureActionButton (strumBtn);
        strumBtn.getProperties().set ("chickletHasLed", true);
        strumBtn.getProperties().set ("chickletLedColour", static_cast<int> (kSoloAmber));
        strumBtn.setTooltip ("Capture strummed rhythm");
        strumBtn.onClick = [this]
        {
            if (proc == nullptr) return;
            proc->armStrumCapture (! proc->isStrumCaptureArmed());
            refreshStatus();
            if (changedCallback != nullptr) changedCallback();
        };
        addAndMakeVisible (strumBtn);

        configureSmallLabel (timeModeLabel, juce::Justification::centredLeft, 10.0f, juce::Colour (kTextSecond));
        addAndMakeVisible (timeModeLabel);
        configureVfdComboBox (timeModeBox, { "Tape", "Fade" }, "Tape or crossfade mode");
        addAndMakeVisible (timeModeBox);
        timeModeAtt = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (apvts, "timeChangeMode", timeModeBox);
        timeModeBox.onChange = [this] { if (changedCallback != nullptr) changedCallback(); };

        configureSmallLabel (densityStepLabel, juce::Justification::centredLeft, 10.0f, juce::Colour (kTextSecond));
        addAndMakeVisible (densityStepLabel);
        configureActionButton (halfTimeBtn);
        halfTimeBtn.setTooltip ("Halve delay time");
        halfTimeBtn.onClick = [this]
        {
            if (proc == nullptr) return;
            proc->scaleBaseTimeByFactor (0.5f);
            refreshStatus();
            if (changedCallback != nullptr) changedCallback();
        };
        addAndMakeVisible (halfTimeBtn);

        configureActionButton (doubleTimeBtn);
        doubleTimeBtn.setTooltip ("Double delay time");
        doubleTimeBtn.onClick = [this]
        {
            if (proc == nullptr) return;
            proc->scaleBaseTimeByFactor (2.0f);
            refreshStatus();
            if (changedCallback != nullptr) changedCallback();
        };
        addAndMakeVisible (doubleTimeBtn);

        auto setupMsSlider = [&] (juce::Label& lbl, juce::Slider& s, const char* id, const char* tip,
                                  double lo, double hi,
                                  std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment>& att)
        {
            configureSmallLabel (lbl, juce::Justification::centredLeft, 10.0f, juce::Colour (kTextSecond));
            addAndMakeVisible (lbl);
            configureLinearSlider (s, juce::Slider::LinearHorizontal, 54, 18);
            s.setTooltip (tip);
            addAndMakeVisible (s);
            att = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (apvts, id, s);
            s.textFromValueFunction = [] (double v) { return juce::String (juce::roundToInt (v)) + "ms"; };
            s.valueFromTextFunction = [lo, hi] (const juce::String& t) { return juce::jlimit (lo, hi, t.trimCharactersAtEnd ("msMS ").getDoubleValue()); };
            s.updateText();
            s.onValueChange = [this] { if (changedCallback != nullptr) changedCallback(); };
        };

        setupMsSlider (slewLabel, slewSlider, "delaySlewMs", "Delay time glide rate", 5.0, 1000.0, slewAtt);
        setupMsSlider (rubLabel,  rubSlider,  "rubberSlewMs", "Rubberneck glide rate", 20.0, 800.0, rubAtt);

        configureSmallLabel (mashLabel, juce::Justification::centredLeft, 10.0f, juce::Colour (kTextSecond));
        addAndMakeVisible (mashLabel);
        configureLinearSlider (mashSlider, juce::Slider::LinearHorizontal, 50, 18);
        mashSlider.setTooltip ("MASH expression macro");
        addAndMakeVisible (mashSlider);
        mashAtt = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (apvts, "mashAmount", mashSlider);
        configurePercentSliderFormatting (mashSlider);
        mashSlider.updateText();
        mashSlider.onValueChange = [this] { if (changedCallback != nullptr) changedCallback(); };

        tapoPad.onHit = [this] (float vel)
        {
            if (proc == nullptr) return;
            proc->recordTapographicHit (vel, juce::Time::getMillisecondCounterHiRes() * 0.001);
            tapoPad.setHitCount (proc->getTapographicHitCount());
            if (changedCallback != nullptr) changedCallback();
        };
        addAndMakeVisible (tapoPad);

        configureActionButton (tapoClearBtn);
        tapoClearBtn.setTooltip ("Clear tapped pattern");
        tapoClearBtn.onClick = [this]
        {
            if (proc == nullptr) return;
            proc->clearTapographicSession();
            tapoPad.setHitCount (0);
        };
        addAndMakeVisible (tapoClearBtn);

        for (int b = 0; b < MegaDelayProcessor::kNumTapoBanks; ++b)
        {
            auto& btn = bankBtns[static_cast<size_t> (b)];
            btn.setButtonText ("B" + juce::String (b + 1));
            configureActionButton (btn);
            btn.getProperties().set ("chickletHasLed", true);
            btn.getProperties().set ("chickletLedColour", static_cast<int> (kAccentGreen));
            btn.setTooltip ("Click recall shift save");
            btn.onClick = [this, b]
            {
                if (proc == nullptr) return;
                if (juce::ModifierKeys::currentModifiers.isShiftDown() || ! proc->hasTapographicBank (b))
                    proc->storeTapographicBank (b);
                else
                    proc->recallTapographicBank (b);
                refreshStatus();
                if (changedCallback != nullptr) changedCallback();
            };
            addAndMakeVisible (btn);
        }

        refreshStatus();
        startTimerHz (10);
        setSize (344, 258);
    }

    ~TempoSyncCallout() override { detachFromProcessor(); }

    void detachFromProcessor() override
    {
        stopTimer();
        syncBtn.onClick = nullptr;
        tapBtn.onClick = nullptr;
        strumBtn.onClick = nullptr;
        halfTimeBtn.onClick = nullptr;
        doubleTimeBtn.onClick = nullptr;
        timeModeBox.onChange = nullptr;
        slewSlider.onValueChange = nullptr;
        rubSlider.onValueChange = nullptr;
        mashSlider.onValueChange = nullptr;
        tapoPad.onHit = nullptr;
        tapoClearBtn.onClick = nullptr;
        for (auto& b : bankBtns) b.onClick = nullptr;
        syncAtt.reset(); tapModeAtt.reset(); timeModeAtt.reset();
        slewAtt.reset(); rubAtt.reset(); mashAtt.reset();
        changedCallback = nullptr;
        proc = nullptr;
        setLookAndFeel (nullptr);
    }

    void paint (juce::Graphics& g) override { g.fillAll (juce::Colour (kBgSurface)); }

    void resized() override
    {
        auto r = getLocalBounds().reduced (8);
        auto top = r.removeFromTop (20);
        bpmLabel.setBounds (top.removeFromRight (92));
        headerLabel.setBounds (top);
        r.removeFromTop (5);

        auto row1 = r.removeFromTop (24);
        syncBtn.setBounds (row1.removeFromLeft (60));
        row1.removeFromLeft (4);
        tapBtn.setBounds (row1.removeFromLeft (54));
        row1.removeFromLeft (4);
        tapModeBox.setBounds (row1.removeFromLeft (66));
        row1.removeFromLeft (4);
        strumBtn.setBounds (row1);
        r.removeFromTop (5);

        auto row2 = r.removeFromTop (22);
        timeModeLabel.setBounds (row2.removeFromLeft (60));
        timeModeBox.setBounds (row2.removeFromLeft (86));
        row2.removeFromLeft (10);
        densityStepLabel.setBounds (row2.removeFromLeft (46));
        halfTimeBtn.setBounds (row2.removeFromLeft (46));
        row2.removeFromLeft (4);
        doubleTimeBtn.setBounds (row2.removeFromLeft (46));
        r.removeFromTop (4);

        auto placeSl = [&] (juce::Label& l, juce::Slider& s)
        {
            auto line = r.removeFromTop (22);
            r.removeFromTop (3);
            l.setBounds (line.removeFromLeft (60));
            s.setBounds (line);
        };
        placeSl (slewLabel, slewSlider);
        placeSl (rubLabel,  rubSlider);
        placeSl (mashLabel, mashSlider);

        r.removeFromTop (3);
        tapoPad.setBounds (r.removeFromTop (46));
        r.removeFromTop (4);

        auto bankRow = r.removeFromTop (22);
        tapoClearBtn.setBounds (bankRow.removeFromRight (52));
        bankRow.removeFromRight (6);
        const int bw = (bankRow.getWidth() - 9) / 4;
        for (int b = 0; b < MegaDelayProcessor::kNumTapoBanks; ++b)
        {
            bankBtns[static_cast<size_t> (b)].setBounds (bankRow.removeFromLeft (bw));
            if (b < 3) bankRow.removeFromLeft (3);
        }
    }

private:
    void timerCallback() override { refreshStatus(); }

    void refreshStatus()
    {
        if (proc == nullptr) return;
        const float ms = proc->getEffectiveBaseTimeMs();
        const double bpm = 60000.0 / juce::jmax (1.0, static_cast<double> (ms));
        const juce::String src = (proc->isTempoSyncEnabled() && proc->hasValidHostBpm()) ? "HOST " : "";
        bpmLabel.setText (src + juce::String (bpm, 1) + " BPM", juce::dontSendNotification);

        const bool armed = proc->isStrumCaptureArmed();
        strumBtn.getProperties().set ("chickletLedOn", armed);
        strumBtn.setButtonText (armed ? ("Strum " + juce::String (proc->getStrumCapturedCount())) : "Strum");
        strumBtn.repaint();

        tapoPad.setHitCount (proc->getTapographicHitCount());
        for (int b = 0; b < MegaDelayProcessor::kNumTapoBanks; ++b)
        {
            auto& btn = bankBtns[static_cast<size_t> (b)];
            btn.getProperties().set ("chickletLedOn", proc->hasTapographicBank (b));
            btn.repaint();
        }
    }

    juce::WeakReference<MegaDelayProcessor> proc;
    std::function<void()> changedCallback;
    juce::Label headerLabel, bpmLabel;
    juce::TextButton syncBtn { "Sync" }, tapBtn { "Tap" }, strumBtn { "Strum" }, tapoClearBtn { "Reset" };
    juce::TextButton halfTimeBtn { "/2" }, doubleTimeBtn { "2x" };
    juce::ComboBox tapModeBox, timeModeBox;
    juce::Label timeModeLabel { {}, "SLEW MD" }, densityStepLabel { {}, "SCALE" },
                slewLabel { {}, "WARP MS" }, rubLabel { {}, "RUBR MS" }, mashLabel { {}, "MASH" };
    juce::Slider slewSlider, rubSlider, mashSlider;
    TapographicPad tapoPad;
    std::array<juce::TextButton, MegaDelayProcessor::kNumTapoBanks> bankBtns;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> syncAtt;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> tapModeAtt, timeModeAtt;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> slewAtt, rubAtt, mashAtt;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (TempoSyncCallout)
};

class ToneStereoCallout : public EditorOwnedCallout
{
public:
    ToneStereoCallout (MegaDelayProcessor& processor, std::function<void()> onChanged)
        : proc (&processor), changedCallback (std::move (onChanged))
    {
        auto& apvts = processor.getAPVTS();

        headerLabel.setText ("EQ, SWEEP & STEREO MATRIX", juce::dontSendNotification);
        configureSmallLabel (headerLabel, juce::Justification::centredLeft, 10.5f, juce::Colour (kTextSecond));
        addAndMakeVisible (headerLabel);

        configureActionButton (resetBtn);
        resetBtn.setTooltip ("Reset EQ and stereo");
        resetBtn.onClick = [this]
        {
            if (proc == nullptr) return;
            auto rst = [this] (const char* id, float val)
            {
                if (auto* p = proc->getAPVTS().getParameter (id))
                {
                    p->beginChangeGesture();
                    p->setValueNotifyingHost (p->convertTo0to1 (val));
                    p->endChangeGesture();
                }
            };
            rst ("fbEqFreq", 1000.0f); rst ("fbEqQ", 1.0f); rst ("fbEqGainDb", 0.0f);
            rst ("tiltEqDb", 0.0f); rst ("sweepRateHz", 0.8f); rst ("sweepDepth", 0.0f);
            rst ("autopanRateHz", 0.6f); rst ("autopanDepth", 0.0f);
            rst ("stereoRatio", 1.0f); rst ("stereoSpreadMs", 0.0f); rst ("wetPhaseMode", 0.0f);
            rst ("fbPolarity", 1.0f); rst ("crossFeedback", 0.0f);
            rst ("leftClockDiv", 3.0f); rst ("rightClockDiv", 3.0f);
            if (changedCallback != nullptr) changedCallback();
        };
        addAndMakeVisible (resetBtn);

        auto bindSl = [&] (juce::Label& l, juce::Slider& s, const char* id, const char* tip,
                           std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment>& att)
        {
            configureSmallLabel (l, juce::Justification::centredLeft, 10.0f, juce::Colour (kTextSecond));
            addAndMakeVisible (l);
            configureLinearSlider (s, juce::Slider::LinearHorizontal, 58, 18);
            s.setTooltip (tip);
            addAndMakeVisible (s);
            att = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (apvts, id, s);
            s.onValueChange = [this] { if (changedCallback != nullptr) changedCallback(); };
        };

        bindSl (eqFreqLbl, eqFreqSl, "fbEqFreq", "Parametric EQ frequency", eqFreqAtt);
        configureFreqSliderFormatting (eqFreqSl); eqFreqSl.updateText();

        bindSl (eqQLbl, eqQSl, "fbEqQ", "Parametric EQ bandwidth", eqQAtt);
        eqQSl.textFromValueFunction = [] (double v) { return juce::String (v, v >= 10.0 ? 1 : 2); };
        eqQSl.valueFromTextFunction = [] (const juce::String& t) { return juce::jlimit (0.27, 34.6, t.trim().getDoubleValue()); };
        eqQSl.updateText();

        bindSl (eqGainLbl, eqGainSl, "fbEqGainDb", "Parametric EQ gain", eqGainAtt);
        eqGainSl.textFromValueFunction = [] (double v) { return (v > 0.05 ? "+" : "") + juce::String (v, 1) + "dB"; };
        eqGainSl.valueFromTextFunction = [] (const juce::String& t) { return juce::jlimit (-15.0, 15.0, t.trimCharactersAtEnd ("dBDB ").getDoubleValue()); };
        eqGainSl.updateText();

        bindSl (tiltLbl, tiltSl, "tiltEqDb", "Spectral tilt EQ", tiltAtt);
        tiltSl.textFromValueFunction = [] (double v) { return (v > 0.05 ? "+" : "") + juce::String (v, 1) + "dB"; };
        tiltSl.valueFromTextFunction = [] (const juce::String& t) { return juce::jlimit (-12.0, 12.0, t.trimCharactersAtEnd ("dBDB ").getDoubleValue()); };
        tiltSl.updateText();

        bindSl (swRateLbl, swRateSl, "sweepRateHz", "Sweep filter rate", swRateAtt);
        swRateSl.textFromValueFunction = [] (double v) { return juce::String (v, 2) + "Hz"; };
        swRateSl.valueFromTextFunction = [] (const juce::String& t) { return juce::jlimit (0.05, 8.0, t.trimCharactersAtEnd ("Hzhz ").getDoubleValue()); };
        swRateSl.updateText();

        bindSl (swDepthLbl, swDepthSl, "sweepDepth", "Sweep filter depth", swDepthAtt);
        configurePercentSliderFormatting (swDepthSl); swDepthSl.updateText();

        bindSl (apRateLbl, apRateSl, "autopanRateHz", "Stereo autopan rate", apRateAtt);
        apRateSl.textFromValueFunction = [] (double v) { return juce::String (v, 2) + "Hz"; };
        apRateSl.valueFromTextFunction = [] (const juce::String& t) { return juce::jlimit (0.05, 8.0, t.trimCharactersAtEnd ("Hzhz ").getDoubleValue()); };
        apRateSl.updateText();

        bindSl (apDepthLbl, apDepthSl, "autopanDepth", "Stereo autopan depth", apDepthAtt);
        configurePercentSliderFormatting (apDepthSl); apDepthSl.updateText();

        bindSl (ratioLbl, ratioSl, "stereoRatio", "Right channel delay ratio", ratioAtt);
        ratioSl.textFromValueFunction = [] (double v) { return juce::String (v * 100.0, 1) + "%"; };
        ratioSl.valueFromTextFunction = [] (const juce::String& t) { return juce::jlimit (0.25, 1.75, t.trimCharactersAtEnd ("% ").getDoubleValue() * 0.01); };
        ratioSl.updateText();

        configureActionButton (phiBtn);
        phiBtn.setTooltip ("Set golden ratio");
        phiBtn.onClick = [this]
        {
            if (proc == nullptr) return;
            if (auto* p = proc->getAPVTS().getParameter ("stereoRatio"))
            {
                p->beginChangeGesture();
                p->setValueNotifyingHost (p->convertTo0to1 (0.618f));
                p->endChangeGesture();
            }
            if (changedCallback != nullptr) changedCallback();
        };
        addAndMakeVisible (phiBtn);

        bindSl (spreadLbl, spreadSl, "stereoSpreadMs", "Symmetrical stereo offset", spreadAtt);
        spreadSl.textFromValueFunction = [] (double v) { return (v > 0.05 ? "+" : "") + juce::String (v, 1) + "ms"; };
        spreadSl.valueFromTextFunction = [] (const juce::String& t) { return juce::jlimit (-40.0, 40.0, t.trimCharactersAtEnd ("msMS ").getDoubleValue()); };
        spreadSl.updateText();

        bindSl (xfbLbl, xfbSl, "crossFeedback", "Stereo cross feedback", xfbAtt);
        configurePercentSliderFormatting (xfbSl); xfbSl.updateText();

        bindSl (fbPolLbl, fbPolSl, "fbPolarity", "Bipolar feedback polarity", fbPolAtt);
        configureSignedPercentSliderFormatting (fbPolSl); fbPolSl.updateText();

        juce::StringArray lrItems;
        for (const auto& entry : kLrClockDivTable) lrItems.add (entry.label);
        configureSmallLabel (lDivLbl, juce::Justification::centredLeft, 10.0f, juce::Colour (kTextSecond));
        addAndMakeVisible (lDivLbl);
        configureVfdComboBox (lDivBox, lrItems, "Left clock multiplier");
        addAndMakeVisible (lDivBox);
        lDivAtt = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (apvts, "leftClockDiv", lDivBox);
        lDivBox.onChange = [this] { if (changedCallback != nullptr) changedCallback(); };

        configureSmallLabel (rDivLbl, juce::Justification::centredLeft, 10.0f, juce::Colour (kTextSecond));
        addAndMakeVisible (rDivLbl);
        configureVfdComboBox (rDivBox, lrItems, "Right clock multiplier");
        addAndMakeVisible (rDivBox);
        rDivAtt = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (apvts, "rightClockDiv", rDivBox);
        rDivBox.onChange = [this] { if (changedCallback != nullptr) changedCallback(); };

        configureSmallLabel (phaseLbl, juce::Justification::centredLeft, 10.0f, juce::Colour (kTextSecond));
        addAndMakeVisible (phaseLbl);
        configureVfdComboBox (phaseBox, { "Normal", "InvBoth", juce::String::fromUTF8 ("Dry\xc2\xb1Wet") }, "Wet output polarity");
        addAndMakeVisible (phaseBox);
        phaseAtt = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (apvts, "wetPhaseMode", phaseBox);
        phaseBox.onChange = [this] { if (changedCallback != nullptr) changedCallback(); };

        configureSmallLabel (polPatLbl, juce::Justification::centredLeft, 10.0f, juce::Colour (kTextSecond));
        addAndMakeVisible (polPatLbl);
        const char* pTxt[4] = { "All+", "Alt", "++--", "Inv" };
        const char* pTip[4] = { "All positive phase", "Alternating tap phase", "Paired tap phase", "Invert all taps" };
        const int pIdx[4]   = { 0, 1, 2, 4 };
        for (int k = 0; k < 4; ++k)
        {
            auto& b = polBtns[static_cast<size_t> (k)];
            b.setButtonText (pTxt[k]);
            configureActionButton (b);
            b.setTooltip (pTip[k]);
            const int preset = pIdx[k];
            b.onClick = [this, preset]
            {
                if (proc == nullptr) return;
                proc->applyTapPolarityPreset (preset);
                if (changedCallback != nullptr) changedCallback();
            };
            addAndMakeVisible (b);
        }

        setSize (378, 392);
    }

    ~ToneStereoCallout() override { detachFromProcessor(); }

    void detachFromProcessor() override
    {
        resetBtn.onClick = nullptr;
        phiBtn.onClick = nullptr;
        for (auto& b : polBtns) b.onClick = nullptr;
        lDivBox.onChange = nullptr; rDivBox.onChange = nullptr; phaseBox.onChange = nullptr;
        eqFreqSl.onValueChange = nullptr; eqQSl.onValueChange = nullptr; eqGainSl.onValueChange = nullptr;
        tiltSl.onValueChange = nullptr; swRateSl.onValueChange = nullptr; swDepthSl.onValueChange = nullptr;
        apRateSl.onValueChange = nullptr; apDepthSl.onValueChange = nullptr; ratioSl.onValueChange = nullptr;
        spreadSl.onValueChange = nullptr; xfbSl.onValueChange = nullptr; fbPolSl.onValueChange = nullptr;
        eqFreqAtt.reset(); eqQAtt.reset(); eqGainAtt.reset(); tiltAtt.reset();
        swRateAtt.reset(); swDepthAtt.reset(); apRateAtt.reset(); apDepthAtt.reset();
        ratioAtt.reset(); spreadAtt.reset(); xfbAtt.reset(); fbPolAtt.reset();
        lDivAtt.reset(); rDivAtt.reset(); phaseAtt.reset();
        changedCallback = nullptr; proc = nullptr; setLookAndFeel (nullptr);
    }

    void paint (juce::Graphics& g) override { g.fillAll (juce::Colour (kBgSurface)); }

    void resized() override
    {
        auto r = getLocalBounds().reduced (8);
        auto top = r.removeFromTop (20);
        resetBtn.setBounds (top.removeFromRight (52));
        headerLabel.setBounds (top);
        r.removeFromTop (4);

        auto rowSl = [&] (juce::Label& l, juce::Slider& s)
        {
            auto line = r.removeFromTop (21);
            r.removeFromTop (2);
            l.setBounds (line.removeFromLeft (60));
            s.setBounds (line);
        };

        rowSl (eqFreqLbl, eqFreqSl);
        rowSl (eqQLbl, eqQSl);
        rowSl (eqGainLbl, eqGainSl);
        rowSl (tiltLbl, tiltSl);
        rowSl (swRateLbl, swRateSl);
        rowSl (swDepthLbl, swDepthSl);
        rowSl (apRateLbl, apRateSl);
        rowSl (apDepthLbl, apDepthSl);

        auto ratLine = r.removeFromTop (21);
        r.removeFromTop (2);
        ratioLbl.setBounds (ratLine.removeFromLeft (60));
        phiBtn.setBounds (ratLine.removeFromRight (56));
        ratLine.removeFromRight (4);
        ratioSl.setBounds (ratLine);

        rowSl (spreadLbl, spreadSl);
        rowSl (xfbLbl, xfbSl);
        rowSl (fbPolLbl, fbPolSl);

        auto divLine = r.removeFromTop (22);
        r.removeFromTop (3);
        lDivLbl.setBounds (divLine.removeFromLeft (38));
        lDivBox.setBounds (divLine.removeFromLeft (56));
        divLine.removeFromLeft (6);
        rDivLbl.setBounds (divLine.removeFromLeft (38));
        rDivBox.setBounds (divLine.removeFromLeft (56));
        divLine.removeFromLeft (6);
        phaseLbl.setBounds (divLine.removeFromLeft (38));
        phaseBox.setBounds (divLine);

        auto polLine = r.removeFromTop (22);
        polPatLbl.setBounds (polLine.removeFromLeft (60));
        const int bw = (polLine.getWidth() - 9) / 4;
        for (int k = 0; k < 4; ++k)
        {
            polBtns[static_cast<size_t> (k)].setBounds (polLine.removeFromLeft (bw));
            if (k < 3) polLine.removeFromLeft (3);
        }
    }

private:
    juce::WeakReference<MegaDelayProcessor> proc;
    std::function<void()> changedCallback;
    juce::Label headerLabel;
    juce::TextButton resetBtn { "Reset" }, phiBtn { "61.8%" };
    juce::Label eqFreqLbl { {}, "EQ FREQ" }, eqQLbl { {}, "EQ Q" }, eqGainLbl { {}, "EQ GAIN" },
                tiltLbl { {}, "TILT EQ" }, swRateLbl { {}, "SWP HZ" }, swDepthLbl { {}, "SWP %" },
                apRateLbl { {}, "PAN HZ" }, apDepthLbl { {}, "PAN %" }, ratioLbl { {}, "R/L RAT" },
                spreadLbl { {}, "SPREAD" }, xfbLbl { {}, "X-FB" }, fbPolLbl { {}, "FB POL" },
                lDivLbl { {}, "L CLK" }, rDivLbl { {}, "R CLK" }, phaseLbl { {}, "PHASE" }, polPatLbl { {}, "TAP POL" };
    juce::Slider eqFreqSl, eqQSl, eqGainSl, tiltSl, swRateSl, swDepthSl, apRateSl, apDepthSl, ratioSl, spreadSl, xfbSl, fbPolSl;
    juce::ComboBox lDivBox, rDivBox, phaseBox;
    std::array<juce::TextButton, 4> polBtns;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> eqFreqAtt, eqQAtt, eqGainAtt, tiltAtt, swRateAtt, swDepthAtt, apRateAtt, apDepthAtt, ratioAtt, spreadAtt, xfbAtt, fbPolAtt;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> lDivAtt, rDivAtt, phaseAtt;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ToneStereoCallout)
};

class TapeWearCallout : public EditorOwnedCallout
{
public:
    TapeWearCallout (MegaDelayProcessor& processor, std::function<void()> onChanged)
        : proc (&processor), changedCallback (std::move (onChanged))
    {
        auto& apvts = processor.getAPVTS();

        headerLabel.setText ("TAPE WEAR & DISTRESS", juce::dontSendNotification);
        configureSmallLabel (headerLabel, juce::Justification::centredLeft, 10.5f, juce::Colour (kTextSecond));
        addAndMakeVisible (headerLabel);

        configureActionButton (resetBtn);
        resetBtn.setTooltip ("Reset wear and degrade");
        resetBtn.onClick = [this]
        {
            if (proc == nullptr) return;
            auto& st = proc->getAPVTS();
            for (const char* pid : { "tapeAge", "driveNoise", "companderOn",
                                     "envWarpAmt", "envWarpThresh", "envWarpRunaway",
                                     "degradeAmt", "bitCrushBits", "vhsScrape",
                                     "burnTape", "revTremAmt", "spliceClick" })
            {
                if (auto* p = st.getParameter (pid))
                {
                    p->beginChangeGesture();
                    p->setValueNotifyingHost (p->getDefaultValue());
                    p->endChangeGesture();
                }
            }
            if (changedCallback != nullptr) changedCallback();
        };
        addAndMakeVisible (resetBtn);

        auto bindPct = [&] (juce::Label& l, juce::Slider& s, const char* id, const char* tip,
                            std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment>& att)
        {
            configureSmallLabel (l, juce::Justification::centredLeft, 10.0f, juce::Colour (kTextSecond));
            addAndMakeVisible (l);
            configureLinearSlider (s, juce::Slider::LinearHorizontal, 58, 18);
            s.setTooltip (tip);
            addAndMakeVisible (s);
            att = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (apvts, id, s);
            configurePercentSliderFormatting (s);
            s.updateText();
            s.onValueChange = [this] { if (changedCallback != nullptr) changedCallback(); };
        };

        bindPct (ageLbl, ageSl, "tapeAge", "Tape age and crinkle", ageAtt);
        bindPct (noiseLbl, noiseSl, "driveNoise", "Analog tape hiss floor", noiseAtt);
        bindPct (warpLbl, warpSl, "envWarpAmt", "Envelope tape warp depth", warpAtt);
        bindPct (threshLbl, threshSl, "envWarpThresh", "Envelope warp trigger level", threshAtt);
        bindPct (degLbl, degSl, "degradeAmt", "Pre delay downsample static", degAtt);

        configureSmallLabel (bitsLbl, juce::Justification::centredLeft, 10.0f, juce::Colour (kTextSecond));
        addAndMakeVisible (bitsLbl);
        configureLinearSlider (bitsSl, juce::Slider::LinearHorizontal, 58, 18);
        bitsSl.setTooltip ("Bit crush resolution");
        addAndMakeVisible (bitsSl);
        bitsAtt = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (apvts, "bitCrushBits", bitsSl);
        bitsSl.textFromValueFunction = [] (double v) { return v >= 23.5 ? juce::String ("Off") : (juce::String (v, 1) + "b"); };
        bitsSl.valueFromTextFunction = [] (const juce::String& t)
        {
            if (t.trim().equalsIgnoreCase ("off")) return 24.0;
            return juce::jlimit (4.0, 24.0, t.trimCharactersAtEnd ("bB ").getDoubleValue());
        };
        bitsSl.updateText();
        bitsSl.onValueChange = [this] { if (changedCallback != nullptr) changedCallback(); };

        bindPct (vhsLbl, vhsSl, "vhsScrape", "VHS extremity bandwidth scrape", vhsAtt);
        bindPct (burnLbl, burnSl, "burnTape", "Gated burned oxide crackle", burnAtt);
        bindPct (revTremLbl, revTremSl, "revTremAmt", "Reverse saw gain tremolo", revTremAtt);
        bindPct (spliceLbl, spliceSl, "spliceClick", "Loop revolution splice thump", spliceAtt);

        configureToggleTextButton (compBtn);
        compBtn.setTooltip ("Toggle vintage compander");
        addAndMakeVisible (compBtn);
        compAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (apvts, "companderOn", compBtn);
        compBtn.onClick = [this] { if (changedCallback != nullptr) changedCallback(); };

        configureToggleTextButton (runawayBtn, juce::Colour (kSoloAmber), juce::Colour (kAccentInk));
        runawayBtn.setTooltip ("Calm or runaway warp");
        addAndMakeVisible (runawayBtn);
        runawayAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (apvts, "envWarpRunaway", runawayBtn);
        runawayBtn.onClick = [this] { if (changedCallback != nullptr) changedCallback(); };

        configureActionButton (fsrBtn);
        fsrBtn.getProperties().set ("chickletHasLed", true);
        fsrBtn.getProperties().set ("chickletLedColour", static_cast<int> (kSoloAmber));
        fsrBtn.setTooltip ("Hold clock drop cutout");
        fsrBtn.onStateChange = [this]
        {
            if (proc == nullptr) return;
            const bool held = fsrBtn.isDown();
            proc->setMomentaryFsrDrop (held);
            fsrBtn.getProperties().set ("chickletLedOn", held);
            fsrBtn.repaint();
            if (changedCallback != nullptr) changedCallback();
        };
        addAndMakeVisible (fsrBtn);

        setSize (348, 304);
    }

    ~TapeWearCallout() override { detachFromProcessor(); }

    void detachFromProcessor() override
    {
        if (proc != nullptr)
            proc->setMomentaryFsrDrop (false);
        resetBtn.onClick = nullptr;
        ageSl.onValueChange = nullptr; noiseSl.onValueChange = nullptr;
        warpSl.onValueChange = nullptr; threshSl.onValueChange = nullptr;
        degSl.onValueChange = nullptr; bitsSl.onValueChange = nullptr;
        vhsSl.onValueChange = nullptr; burnSl.onValueChange = nullptr;
        revTremSl.onValueChange = nullptr; spliceSl.onValueChange = nullptr;
        compBtn.onClick = nullptr; runawayBtn.onClick = nullptr; fsrBtn.onStateChange = nullptr;
        ageAtt.reset(); noiseAtt.reset(); warpAtt.reset(); threshAtt.reset();
        degAtt.reset(); bitsAtt.reset(); vhsAtt.reset(); burnAtt.reset();
        revTremAtt.reset(); spliceAtt.reset(); compAtt.reset(); runawayAtt.reset();
        changedCallback = nullptr; proc = nullptr; setLookAndFeel (nullptr);
    }

    void paint (juce::Graphics& g) override { g.fillAll (juce::Colour (kBgSurface)); }

    void resized() override
    {
        auto r = getLocalBounds().reduced (8);
        auto top = r.removeFromTop (20);
        resetBtn.setBounds (top.removeFromRight (54));
        headerLabel.setBounds (top);
        r.removeFromTop (4);

        auto row = [&] (juce::Label& l, juce::Slider& s)
        {
            auto line = r.removeFromTop (21);
            r.removeFromTop (2);
            l.setBounds (line.removeFromLeft (56));
            s.setBounds (line);
        };

        row (ageLbl, ageSl);
        row (noiseLbl, noiseSl);
        row (warpLbl, warpSl);
        row (threshLbl, threshSl);
        row (degLbl, degSl);
        row (bitsLbl, bitsSl);
        row (vhsLbl, vhsSl);
        row (burnLbl, burnSl);
        row (revTremLbl, revTremSl);
        row (spliceLbl, spliceSl);

        r.removeFromTop (4);
        auto bot = r.removeFromTop (24);
        const int bw = (bot.getWidth() - 8) / 3;
        compBtn.setBounds (bot.removeFromLeft (bw));
        bot.removeFromLeft (4);
        runawayBtn.setBounds (bot.removeFromLeft (bw));
        bot.removeFromLeft (4);
        fsrBtn.setBounds (bot);
    }

private:
    juce::WeakReference<MegaDelayProcessor> proc;
    std::function<void()> changedCallback;
    juce::Label headerLabel;
    juce::TextButton resetBtn { "Reset" };
    juce::Label ageLbl { {}, "AGE" }, noiseLbl { {}, "HISS" },
                warpLbl { {}, "WARP" }, threshLbl { {}, "THRESH" },
                degLbl { {}, "DEGRD" }, bitsLbl { {}, "BITS" },
                vhsLbl { {}, "VHS" }, burnLbl { {}, "BURN" },
                revTremLbl { {}, "RVTRM" }, spliceLbl { {}, "SPLICE" };
    juce::Slider ageSl, noiseSl, warpSl, threshSl, degSl, bitsSl, vhsSl, burnSl, revTremSl, spliceSl;
    juce::TextButton compBtn { "Comp" }, runawayBtn { "Runaway" }, fsrBtn { "FSR Drop" };
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment>
        ageAtt, noiseAtt, warpAtt, threshAtt, degAtt, bitsAtt, vhsAtt, burnAtt, revTremAtt, spliceAtt;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> compAtt, runawayAtt;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (TapeWearCallout)
};

class ClockModCallout : public EditorOwnedCallout
{
public:
    ClockModCallout (MegaDelayProcessor& processor, std::function<void()> onChanged)
        : proc (&processor), changedCallback (std::move (onChanged))
    {
        auto& apvts = processor.getAPVTS();

        headerLabel.setText ("CLOCK MOD & CHAOS LAB", juce::dontSendNotification);
        configureSmallLabel (headerLabel, juce::Justification::centredLeft, 10.5f, juce::Colour (kTextSecond));
        addAndMakeVisible (headerLabel);

        configureActionButton (resetBtn);
        resetBtn.setTooltip ("Reset clock modulation");
        resetBtn.onClick = [this]
        {
            if (proc == nullptr) return;
            auto& st = proc->getAPVTS();
            for (const char* pid : { "clockModWave", "clockModRate", "clockModDepth",
                                     "clockModShape", "clockModRand", "clockModGlide",
                                     "clockModStereoPhase", "overModScale", "vcoFactor", "selfFmAmt" })
            {
                if (auto* p = st.getParameter (pid))
                {
                    p->beginChangeGesture();
                    p->setValueNotifyingHost (p->getDefaultValue());
                    p->endChangeGesture();
                }
            }
            if (changedCallback != nullptr) changedCallback();
        };
        addAndMakeVisible (resetBtn);

        configureSmallLabel (waveLbl, juce::Justification::centredLeft, 10.0f, juce::Colour (kTextSecond));
        addAndMakeVisible (waveLbl);
        configureVfdComboBox (waveBox, { "Off", "Morph", "RandWalk", "Chaos", "CrossLFO", "OilCan" }, "Clock modulation waveform");
        addAndMakeVisible (waveBox);
        waveAtt = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (apvts, "clockModWave", waveBox);
        waveBox.onChange = [this] { if (changedCallback != nullptr) changedCallback(); };

        configureSmallLabel (overLbl, juce::Justification::centredLeft, 10.0f, juce::Colour (kTextSecond));
        addAndMakeVisible (overLbl);
        configureVfdComboBox (overBox, { "1X", "4X", "8X", "16X", "32X" }, "OverMod depth multiplier");
        addAndMakeVisible (overBox);
        overAtt = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (apvts, "overModScale", overBox);
        overBox.onChange = [this] { if (changedCallback != nullptr) changedCallback(); };

        auto bindSl = [&] (juce::Label& l, juce::Slider& s, const char* id, const char* tip,
                           std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment>& att)
        {
            configureSmallLabel (l, juce::Justification::centredLeft, 10.0f, juce::Colour (kTextSecond));
            addAndMakeVisible (l);
            configureLinearSlider (s, juce::Slider::LinearHorizontal, 58, 18);
            s.setTooltip (tip);
            addAndMakeVisible (s);
            att = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (apvts, id, s);
            s.onValueChange = [this] { if (changedCallback != nullptr) changedCallback(); };
        };

        bindSl (rateLbl, rateSl, "clockModRate", "Clock modulation rate", rateAtt);
        rateSl.textFromValueFunction = [] (double v) { return juce::String (v, v >= 10.0 ? 1 : 2) + "Hz"; };
        rateSl.valueFromTextFunction = [] (const juce::String& t) { return juce::jlimit (0.05, 20.0, t.trimCharactersAtEnd ("Hzhz ").getDoubleValue()); };
        rateSl.updateText();

        bindSl (depthLbl, depthSl, "clockModDepth", "Clock modulation depth", depthAtt);
        configurePercentSliderFormatting (depthSl); depthSl.updateText();

        bindSl (shapeLbl, shapeSl, "clockModShape", "Wave shape or viscosity", shapeAtt);
        configurePercentSliderFormatting (shapeSl); shapeSl.updateText();

        bindSl (randLbl, randSl, "clockModRand", "Periodic to random blend", randAtt);
        configurePercentSliderFormatting (randSl); randSl.updateText();

        bindSl (glideLbl, glideSl, "clockModGlide", "Step edge slew glide", glideAtt);
        glideSl.textFromValueFunction = [] (double v) { return juce::String (juce::roundToInt (v)) + "ms"; };
        glideSl.valueFromTextFunction = [] (const juce::String& t) { return juce::jlimit (1.0, 400.0, t.trimCharactersAtEnd ("msMS ").getDoubleValue()); };
        glideSl.updateText();

        bindSl (vcoLbl, vcoSl, "vcoFactor", "VCO clock factor sweep", vcoAtt);
        vcoSl.textFromValueFunction = [] (double v) { return juce::String (v, 2) + "x"; };
        vcoSl.valueFromTextFunction = [] (const juce::String& t) { return juce::jlimit (0.25, 1.25, t.trimCharactersAtEnd ("xX ").getDoubleValue()); };
        vcoSl.updateText();

        bindSl (selfFmLbl, selfFmSl, "selfFmAmt", "Audio rate self FM", selfFmAtt);
        configurePercentSliderFormatting (selfFmSl); selfFmSl.updateText();

        bindSl (phaseLbl, phaseSl, "clockModStereoPhase", "L/R mod phase offset", phaseAtt);
        phaseSl.textFromValueFunction = [] (double v) { return juce::String (juce::roundToInt (v)) + " deg"; };
        phaseSl.valueFromTextFunction = [] (const juce::String& t) { return juce::jlimit (0.0, 180.0, t.trimCharactersAtEnd ("degDEG° ").getDoubleValue()); };
        phaseSl.updateText();

        setSize (364, 274);
    }

    ~ClockModCallout() override { detachFromProcessor(); }

    void detachFromProcessor() override
    {
        resetBtn.onClick = nullptr; waveBox.onChange = nullptr; overBox.onChange = nullptr;
        rateSl.onValueChange = nullptr; depthSl.onValueChange = nullptr; shapeSl.onValueChange = nullptr;
        randSl.onValueChange = nullptr; glideSl.onValueChange = nullptr; vcoSl.onValueChange = nullptr;
        selfFmSl.onValueChange = nullptr; phaseSl.onValueChange = nullptr;
        waveAtt.reset(); overAtt.reset(); rateAtt.reset(); depthAtt.reset();
        shapeAtt.reset(); randAtt.reset(); glideAtt.reset(); vcoAtt.reset(); selfFmAtt.reset(); phaseAtt.reset();
        changedCallback = nullptr; proc = nullptr; setLookAndFeel (nullptr);
    }

    void paint (juce::Graphics& g) override { g.fillAll (juce::Colour (kBgSurface)); }

    void resized() override
    {
        auto r = getLocalBounds().reduced (8);
        auto top = r.removeFromTop (20);
        resetBtn.setBounds (top.removeFromRight (54));
        headerLabel.setBounds (top);
        r.removeFromTop (5);

        auto modeRow = r.removeFromTop (22);
        r.removeFromTop (4);
        waveLbl.setBounds (modeRow.removeFromLeft (58));
        waveBox.setBounds (modeRow.removeFromLeft (112));
        modeRow.removeFromLeft (8);
        overLbl.setBounds (modeRow.removeFromLeft (46));
        overBox.setBounds (modeRow);

        auto row = [&] (juce::Label& l, juce::Slider& s)
        {
            auto line = r.removeFromTop (22);
            r.removeFromTop (3);
            l.setBounds (line.removeFromLeft (58));
            s.setBounds (line);
        };
        row (rateLbl, rateSl);
        row (depthLbl, depthSl);
        row (shapeLbl, shapeSl);
        row (randLbl, randSl);
        row (glideLbl, glideSl);
        row (vcoLbl, vcoSl);
        row (selfFmLbl, selfFmSl);
        row (phaseLbl, phaseSl);
    }

private:
    juce::WeakReference<MegaDelayProcessor> proc;
    std::function<void()> changedCallback;
    juce::Label headerLabel;
    juce::TextButton resetBtn { "Reset" };
    juce::Label waveLbl { {}, "WAVE" }, overLbl { {}, "OVER" },
                rateLbl { {}, "RATE" }, depthLbl { {}, "DEPTH" }, shapeLbl { {}, "SHAPE" },
                randLbl { {}, "RAND" }, glideLbl { {}, "GLIDE" }, vcoLbl { {}, "VCO" },
                selfFmLbl { {}, "SELF FM" }, phaseLbl { {}, "PHASE" };
    juce::ComboBox waveBox, overBox;
    juce::Slider rateSl, depthSl, shapeSl, randSl, glideSl, vcoSl, selfFmSl, phaseSl;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> waveAtt, overAtt;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment>
        rateAtt, depthAtt, shapeAtt, randAtt, glideAtt, vcoAtt, selfFmAtt, phaseAtt;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ClockModCallout)
};

class SpectralFxCallout : public EditorOwnedCallout
{
public:
    SpectralFxCallout (MegaDelayProcessor& processor, std::function<void()> onChanged)
        : proc (&processor), changedCallback (std::move (onChanged))
    {
        auto& apvts = processor.getAPVTS();

        headerLabel.setText ("FREQ SHIFT, GHOST & FLANGE", juce::dontSendNotification);
        configureSmallLabel (headerLabel, juce::Justification::centredLeft, 10.5f, juce::Colour (kTextSecond));
        addAndMakeVisible (headerLabel);

        configureActionButton (resetBtn);
        resetBtn.setTooltip ("Reset spectral effects");
        resetBtn.onClick = [this]
        {
            if (proc == nullptr) return;
            auto& st = proc->getAPVTS();
            for (const char* pid : { "freqShiftHz", "freqShiftMode", "freqShiftMix",
                                     "ghostAmt", "ghostDetuneHz", "spectralModMode",
                                     "spectralModRate", "spectralModDepth", "spectralModFb", "magicAmt" })
            {
                if (auto* p = st.getParameter (pid))
                {
                    p->beginChangeGesture();
                    p->setValueNotifyingHost (p->getDefaultValue());
                    p->endChangeGesture();
                }
            }
            if (changedCallback != nullptr) changedCallback();
        };
        addAndMakeVisible (resetBtn);

        auto bindSl = [&] (juce::Label& l, juce::Slider& s, const char* id, const char* tip, int boxW,
                           std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment>& att)
        {
            configureSmallLabel (l, juce::Justification::centredLeft, 10.0f, juce::Colour (kTextSecond));
            addAndMakeVisible (l);
            configureLinearSlider (s, juce::Slider::LinearHorizontal, boxW, 18);
            s.setTooltip (tip);
            addAndMakeVisible (s);
            att = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (apvts, id, s);
            s.onValueChange = [this] { if (changedCallback != nullptr) changedCallback(); };
        };

        bindSl (shiftLbl, shiftSl, "freqShiftHz", "Linear Hz frequency shift", 70, shiftAtt);
        shiftSl.textFromValueFunction = [] (double v)
        {
            const juce::String pfx = (v > 0.05) ? "+" : "";
            return pfx + juce::String (v, std::abs (v) >= 100.0 ? 0 : 1) + "Hz";
        };
        shiftSl.valueFromTextFunction = [] (const juce::String& t) { return juce::jlimit (-2000.0, 2000.0, t.trimCharactersAtEnd ("Hzhz ").getDoubleValue()); };
        shiftSl.updateText();

        configureSmallLabel (modeLbl, juce::Justification::centredLeft, 10.0f, juce::Colour (kTextSecond));
        addAndMakeVisible (modeLbl);
        configureVfdComboBox (modeBox, { "Once", "Spiral" }, "Once or spiral feedback");
        addAndMakeVisible (modeBox);
        modeAtt = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (apvts, "freqShiftMode", modeBox);
        modeBox.onChange = [this] { if (changedCallback != nullptr) changedCallback(); };

        bindSl (mixLbl, mixSl, "freqShiftMix", "Frequency shifter wet mix", 56, mixAtt);
        configurePercentSliderFormatting (mixSl); mixSl.updateText();

        bindSl (ghostLbl, ghostSl, "ghostAmt", "Ghost detuned diffusion mix", 58, ghostAtt);
        configurePercentSliderFormatting (ghostSl); ghostSl.updateText();

        bindSl (ghostHzLbl, ghostHzSl, "ghostDetuneHz", "Ghost stereo detune Hz", 58, ghostHzAtt);
        ghostHzSl.textFromValueFunction = [] (double v) { return juce::String (v, 1) + "Hz"; };
        ghostHzSl.valueFromTextFunction = [] (const juce::String& t) { return juce::jlimit (0.1, 40.0, t.trimCharactersAtEnd ("Hzhz ").getDoubleValue()); };
        ghostHzSl.updateText();

        configureSmallLabel (modModeLbl, juce::Justification::centredLeft, 10.0f, juce::Colour (kTextSecond));
        addAndMakeVisible (modModeLbl);
        configureVfdComboBox (modModeBox, { "Off", "Barber", "DynFlng", "TZFlng", "VrtBBD" }, "Phaser or flanger mode");
        addAndMakeVisible (modModeBox);
        modModeAtt = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (apvts, "spectralModMode", modModeBox);
        modModeBox.onChange = [this] { if (changedCallback != nullptr) changedCallback(); };

        bindSl (modRateLbl, modRateSl, "spectralModRate", "Signed sweep rate Hz", 62, modRateAtt);
        modRateSl.textFromValueFunction = [] (double v) { return (v > 0.005 ? "+" : "") + juce::String (v, 2) + "Hz"; };
        modRateSl.valueFromTextFunction = [] (const juce::String& t) { return juce::jlimit (-5.0, 5.0, t.trimCharactersAtEnd ("Hzhz ").getDoubleValue()); };
        modRateSl.updateText();

        bindSl (modDepthLbl, modDepthSl, "spectralModDepth", "Phaser or flanger depth", 58, modDepthAtt);
        configurePercentSliderFormatting (modDepthSl); modDepthSl.updateText();

        bindSl (modFbLbl, modFbSl, "spectralModFb", "Bipolar modulation feedback", 58, modFbAtt);
        configureSignedPercentSliderFormatting (modFbSl); modFbSl.updateText();

        bindSl (magicLbl, magicSl, "magicAmt", "Rainbow Magic shimmer halo", 58, magicAtt);
        configurePercentSliderFormatting (magicSl); magicSl.updateText();

        setSize (378, 276);
    }

    ~SpectralFxCallout() override { detachFromProcessor(); }

    void detachFromProcessor() override
    {
        resetBtn.onClick = nullptr; modeBox.onChange = nullptr; modModeBox.onChange = nullptr;
        shiftSl.onValueChange = nullptr; mixSl.onValueChange = nullptr;
        ghostSl.onValueChange = nullptr; ghostHzSl.onValueChange = nullptr;
        modRateSl.onValueChange = nullptr; modDepthSl.onValueChange = nullptr;
        modFbSl.onValueChange = nullptr; magicSl.onValueChange = nullptr;
        shiftAtt.reset(); modeAtt.reset(); mixAtt.reset(); ghostAtt.reset(); ghostHzAtt.reset();
        modModeAtt.reset(); modRateAtt.reset(); modDepthAtt.reset(); modFbAtt.reset(); magicAtt.reset();
        changedCallback = nullptr; proc = nullptr; setLookAndFeel (nullptr);
    }

    void paint (juce::Graphics& g) override { g.fillAll (juce::Colour (kBgSurface)); }

    void resized() override
    {
        auto r = getLocalBounds().reduced (8);
        auto top = r.removeFromTop (20);
        resetBtn.setBounds (top.removeFromRight (54));
        headerLabel.setBounds (top);
        r.removeFromTop (5);

        auto row = [&] (juce::Label& l, juce::Slider& s)
        {
            auto line = r.removeFromTop (22);
            r.removeFromTop (3);
            l.setBounds (line.removeFromLeft (60));
            s.setBounds (line);
        };

        row (shiftLbl, shiftSl);

        auto mRow = r.removeFromTop (22);
        r.removeFromTop (3);
        modeLbl.setBounds (mRow.removeFromLeft (60));
        modeBox.setBounds (mRow.removeFromLeft (86));
        mRow.removeFromLeft (8);
        mixLbl.setBounds (mRow.removeFromLeft (32));
        mixSl.setBounds (mRow);

        row (ghostLbl, ghostSl);
        row (ghostHzLbl, ghostHzSl);

        auto mmRow = r.removeFromTop (22);
        r.removeFromTop (3);
        modModeLbl.setBounds (mmRow.removeFromLeft (60));
        modModeBox.setBounds (mmRow.removeFromLeft (112));

        row (modRateLbl, modRateSl);
        row (modDepthLbl, modDepthSl);
        row (modFbLbl, modFbSl);
        row (magicLbl, magicSl);
    }

private:
    juce::WeakReference<MegaDelayProcessor> proc;
    std::function<void()> changedCallback;
    juce::Label headerLabel;
    juce::TextButton resetBtn { "Reset" };
    juce::Label shiftLbl { {}, "SHIFT" }, modeLbl { {}, "MODE" }, mixLbl { {}, "MIX" },
                ghostLbl { {}, "GHOST" }, ghostHzLbl { {}, "DETUNE" },
                modModeLbl { {}, "EFFECT" }, modRateLbl { {}, "RATE" },
                modDepthLbl { {}, "DEPTH" }, modFbLbl { {}, "FB" }, magicLbl { {}, "MAGIC" };
    juce::ComboBox modeBox, modModeBox;
    juce::Slider shiftSl, mixSl, ghostSl, ghostHzSl, modRateSl, modDepthSl, modFbSl, magicSl;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> modeAtt, modModeAtt;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment>
        shiftAtt, mixAtt, ghostAtt, ghostHzAtt, modRateAtt, modDepthAtt, modFbAtt, magicAtt;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SpectralFxCallout)
};

class ZoneCLabCallout : public EditorOwnedCallout
{
public:
    ZoneCLabCallout (MegaDelayProcessor& processor, std::function<void()> onChanged, int initialTab = 0)
        : proc (&processor), changedCallback (std::move (onChanged))
    {
        auto& apvts = processor.getAPVTS();

        headerLabel.setText ("ZONE C LABS", juce::dontSendNotification);
        configureSmallLabel (headerLabel, juce::Justification::centredLeft, 10.5f, juce::Colour (kTextSecond));
        addAndMakeVisible (headerLabel);

        configureActionButton (resetBtn);
        resetBtn.setTooltip ("Reset Zone C labs");
        resetBtn.onClick = [this]
        {
            if (proc == nullptr) return;
            auto& st = proc->getAPVTS();
            for (const char* pid : {
                     "playheadPitchMode", "cooperMode", "cooperMix", "adtEnable", "adtOffsetMs", "adtRateHz", "adtDepth", "steedEqAmt",
                     "satinIps", "satinAzimuthMs", "satinCrosstalk", "satinDolbyA",
                     "memScanEnable", "memScanPos", "memScanWander", "memScanMix", "loopEditWindow", "loopStartTrimMs", "loopEndTrimMs",
                     "midiPitchEnable", "midiPitchNote", "midiPitchRoot", "bufJumpMode", "bufJumpRate", "bufJumpProb",
                     "microLoopMs", "microLoopMix", "dropperProb", "trimmerAmt", "stretchWeaveAmt",
                     "slicerMode", "slicerDepth", "slicerRateHz", "tapScannerMode", "tapScannerRateHz",
                     "seqMode", "seqRateHz", "seqSmooth",
                     "robot0Target", "robot0Wave", "robot0Rate", "robot0Depth",
                     "robot1Target", "robot1Wave", "robot1Rate", "robot1Depth",
                     "netWarpAmt", "echorecSwellAmt", "brokenTapAmt", "masterFuzz",
                     "combEnable", "combMidiNote", "combDecay", "combColor", "combGlimmer", "combModalAmt",
                     "bbdStages", "bbdAaBypass", "bbdClockBleed", "springMode", "springAmt", "tubeEnsembleAmt",
                     "cdSkipAmt", "cdSkipRateHz", "cmosBendAmt", "reelSplices", "geneSize", "geneSlide", "sparScatter",
                     "ramMode", "ramScrub", "ramBend", "halfSpeedBlur", "overdubWear", "motorInertia", "dualPtChaos", "chromaAmt",
                     "tapPitchResMode", "tapPitchResMix",
                     "portal0Src", "portal0Dst", "portal0Lvl", "portal1Src", "portal1Dst", "portal1Lvl", "portal2Src", "portal2Dst", "portal2Lvl",
                     "fbGateThreshDb", "fbGateHoldMs", "fbGateRelMs", "fbReturnDelayMs", "fbReturnFeel", "tapeDropouts", "tapeDust" })
            {
                if (auto* p = st.getParameter (pid))
                {
                    p->beginChangeGesture();
                    p->setValueNotifyingHost (p->getDefaultValue());
                    p->endChangeGesture();
                }
            }
            if (changedCallback != nullptr) changedCallback();
        };
        addAndMakeVisible (resetBtn);

        static constexpr std::array<const char*, 5> kTabNames { "Phys", "Mem", "Micro", "Seq", "Comb" };
        static constexpr std::array<const char*, 5> kTabTips {
            "Physics and tape lab", "Memory and jump lab", "Micro-loops and circuit bend",
            "Sequencer robots and fuzz", "Comb BBD and portals"
        };
        for (int t = 0; t < 5; ++t)
        {
            auto& tb = tabBtns[static_cast<size_t> (t)];
            tb.setButtonText (kTabNames[static_cast<size_t> (t)]);
            configureToggleTextButton (tb);
            tb.setClickingTogglesState (false);
            tb.setTooltip (kTabTips[static_cast<size_t> (t)]);
            tb.onClick = [this, t] { selectTab (t); };
            addAndMakeVisible (tb);
            addChildComponent (pages[static_cast<size_t> (t)]);
        }

        // Helpers to add rows neatly into a 2-column grid on any tab page
        auto addSl = [&] (int tab, int col, int rowIdx, const char* lblText, const char* paramId,
                          const char* tip, std::function<juce::String (double)> fmt = {})
        {
            auto& page = pages[static_cast<size_t> (tab)];
            auto lbl = std::make_unique<juce::Label> (juce::String(), lblText);
            configureSmallLabel (*lbl, juce::Justification::centredLeft, 10.0f, juce::Colour (kTextSecond));
            page.addAndMakeVisible (*lbl);

            auto sl = std::make_unique<juce::Slider>();
            configureLinearSlider (*sl, juce::Slider::LinearHorizontal, 62, 18);
            sl->setTooltip (tip);
            page.addAndMakeVisible (*sl);
            auto att = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (apvts, paramId, *sl);
            if (fmt != nullptr)
                sl->textFromValueFunction = std::move (fmt);
            else
                configurePercentSliderFormatting (*sl);
            sl->updateText();
            sl->onValueChange = [this] { if (changedCallback != nullptr) changedCallback(); };

            entries.push_back ({ tab, col, rowIdx, EntryKind::Slider, lbl.get(), sl.get(), nullptr, nullptr });
            ownedLabels.push_back (std::move (lbl));
            ownedSliders.push_back (std::move (sl));
            sliderAtts.push_back (std::move (att));
        };

        auto addBox = [&] (int tab, int col, int rowIdx, const char* lblText, const char* paramId,
                           const juce::StringArray& items, const char* tip)
        {
            auto& page = pages[static_cast<size_t> (tab)];
            auto lbl = std::make_unique<juce::Label> (juce::String(), lblText);
            configureSmallLabel (*lbl, juce::Justification::centredLeft, 10.0f, juce::Colour (kTextSecond));
            page.addAndMakeVisible (*lbl);

            auto box = std::make_unique<juce::ComboBox>();
            configureVfdComboBox (*box, items, tip);
            page.addAndMakeVisible (*box);
            auto att = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (apvts, paramId, *box);
            box->onChange = [this] { if (changedCallback != nullptr) changedCallback(); };

            entries.push_back ({ tab, col, rowIdx, EntryKind::Combo, lbl.get(), nullptr, box.get(), nullptr });
            ownedLabels.push_back (std::move (lbl));
            ownedBoxes.push_back (std::move (box));
            boxAtts.push_back (std::move (att));
        };

        auto addTog = [&] (int tab, int col, int rowIdx, const char* lblText, const char* btnText,
                           const char* paramId, const char* tip)
        {
            auto& page = pages[static_cast<size_t> (tab)];
            auto lbl = std::make_unique<juce::Label> (juce::String(), lblText);
            configureSmallLabel (*lbl, juce::Justification::centredLeft, 10.0f, juce::Colour (kTextSecond));
            page.addAndMakeVisible (*lbl);

            auto btn = std::make_unique<juce::TextButton> (btnText);
            configureToggleTextButton (*btn);
            btn->setTooltip (tip);
            page.addAndMakeVisible (*btn);
            auto att = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (apvts, paramId, *btn);
            btn->onClick = [this]
            {
                if (proc != nullptr && proc->isMemoryScanEnabled() && ! proc->isMemoryScanAllocated())
                    proc->ensureMemoryScanReady();
                if (changedCallback != nullptr) changedCallback();
            };

            entries.push_back ({ tab, col, rowIdx, EntryKind::Toggle, lbl.get(), nullptr, nullptr, btn.get() });
            ownedLabels.push_back (std::move (lbl));
            ownedBtns.push_back (std::move (btn));
            btnAtts.push_back (std::move (att));
        };

        auto fmtMs1   = [] (double v) { return juce::String (v, 1) + "ms"; };
        auto fmtMsInt = [] (double v) { return juce::String (juce::roundToInt (v)) + "ms"; };
        auto fmtSignMs= [] (double v) { return (v > 0.05 ? "+" : "") + juce::String (v, 1) + "ms"; };
        auto fmtHz    = [] (double v) { return juce::String (v, 2) + "Hz"; };
        auto fmtInt   = [] (double v) { return juce::String (juce::roundToInt (v)); };
        auto fmtTap1  = [] (double v) { return "T" + juce::String (juce::roundToInt (v) + 1); };
        auto fmtSignP = [] (double v) { const int p = juce::roundToInt (v * 100.0); return (p > 0 ? "+" : "") + juce::String (p) + "%"; };
        auto fmtDb    = [] (double v) { return (v <= -71.5) ? juce::String ("Off") : (juce::String (juce::roundToInt (v)) + "dB"); };
        auto fmtNote  = [] (double v)
        {
            static constexpr const char* kNames[12] { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
            const int n = juce::jlimit (24, 96, juce::roundToInt (v));
            return juce::String (kNames[n % 12]) + juce::String ((n / 12) - 1);
        };

        // Tab 0: Phys (#4 Experimental Physics Lab)
        addBox (0, 0, 0, "PITCH MD", "playheadPitchMode", { "Grain", "Eltro", "Xing" }, "Playhead pitch algorithm");
        addBox (0, 0, 1, "COOPER",   "cooperMode",        { "Off", "14ms", "16ms", "30ms", "Dual" }, "Cooper waveguide length");
        addSl  (0, 0, 2, "TUBE MIX", "cooperMix",         "Cooper waveguide wet mix");
        addTog (0, 0, 3, "ADT PDC",  "ADT On",            "adtEnable", "Abbey Road negative ADT");
        addSl  (0, 0, 4, "ADT OFF",  "adtOffsetMs",       "ADT delay offset ms", fmtSignMs);
        addSl  (0, 0, 5, "ADT RATE", "adtRateHz",         "ADT varispeed rate Hz", fmtHz);
        addSl  (0, 1, 0, "ADT DEP",  "adtDepth",          "ADT varispeed depth");
        addSl  (0, 1, 1, "STEED EQ", "steedEqAmt",        "EMI RS127 presence EQ");
        addBox (0, 1, 2, "TAPE IPS", "satinIps",          { "Off", "30", "15", "7.5", "3.75", "1.875" }, "Tape speed IPS");
        addSl  (0, 1, 3, "AZIMUTH",  "satinAzimuthMs",    "Tape head azimuth ms", fmtSignMs);
        addSl  (0, 1, 4, "XTALK",    "satinCrosstalk",    "Stereo tape crosstalk");
        addTog (0, 1, 5, "DOLBY A",  "Exciter",           "satinDolbyA", "Dolby A HF exciter");

        // Tab 1: Mem (#5 Memory & Buffer Lab)
        addTog (1, 0, 0, "3M SCAN",  "Mem Scan",          "memScanEnable", "3-minute rolling memory");
        addSl  (1, 0, 1, "SCAN POS", "memScanPos",        "Past memory scan position");
        addSl  (1, 0, 2, "WANDER",   "memScanWander",     "Autonomous memory wander");
        addSl  (1, 0, 3, "SCAN MIX", "memScanMix",        "Scanned memory blend");
        addTog (1, 0, 4, "EDIT 300", "300ms Win",         "loopEditWindow", "Audition 300ms loop splice");
        addSl  (1, 0, 5, "START MS", "loopStartTrimMs",   "Trim loop start ms", fmtMsInt);
        addSl  (1, 1, 0, "END MS",   "loopEndTrimMs",     "Trim loop end ms", fmtMsInt);
        addTog (1, 1, 1, "1V/OCT",   "MIDI Pitch",        "midiPitchEnable", "MIDI 1V/Oct loop pitch");
        addSl  (1, 1, 2, "NOTE",     "midiPitchNote",     "MIDI pitch target note", fmtNote);
        addSl  (1, 1, 3, "ROOT",     "midiPitchRoot",     "MIDI pitch root note", fmtNote);
        addBox (1, 1, 4, "JMP MODE", "bufJumpMode",       { "Off", "Quant", "Rand", "RevJmp" }, "Click-free buffer jumps");
        addSl  (1, 1, 5, "JMP RATE", "bufJumpRate",       "Buffer jump rate Hz", fmtHz);
        addSl  (1, 1, 6, "JMP PROB", "bufJumpProb",       "Buffer jump probability");

        // Tab 2: Micro (#9 Micro-Loops/Slicer & #28 Circuit-Bent/Reel/RAM)
        addSl  (2, 0, 0, "MICRO MS", "microLoopMs",       "Micro-loop grain size ms", fmtMs1);
        addSl  (2, 0, 1, "MICRO MX", "microLoopMix",      "Micro-loop stutter mix");
        addSl  (2, 0, 2, "DROPPER",  "dropperProb",       "Stochastic grain dropout");
        addSl  (2, 0, 3, "TRIMMER",  "trimmerAmt",        "Echo tail envelope trim");
        addSl  (2, 0, 4, "WEAVE",    "stretchWeaveAmt",   "Cross-tap stretch weaving");
        addBox (2, 0, 5, "SLICER",   "slicerMode",        { "Off", "Pulse", "Trance", "Syncop", "Triplet", "Altern", "Ramp", "Random" }, "16-step gated slicer");
        addSl  (2, 0, 6, "SLICE DP", "slicerDepth",       "16-step slicer depth");
        addSl  (2, 0, 7, "SLICE HZ", "slicerRateHz",      "16-step slicer rate Hz", fmtHz);
        addBox (2, 0, 8, "SCANNER",  "tapScannerMode",    { "Off", "Fwd", "Pend", "Rand" }, "Sequential tap scanner");
        addSl  (2, 0, 9, "SCAN HZ",  "tapScannerRateHz",  "Tap scanner rate Hz", fmtHz);

        addSl  (2, 1, 0, "CD SKIP",  "cdSkipAmt",         "Clocked CD skip stutter");
        addSl  (2, 1, 1, "CMOS BND", "cmosBendAmt",       "CMOS circuit bend hash");
        addSl  (2, 1, 2, "SPLICES",  "reelSplices",       "Reel splice marker count", fmtInt);
        addSl  (2, 1, 3, "GENE SZ",  "geneSize",          "Reel microsound gene size");
        addSl  (2, 1, 4, "SLIDE",    "geneSlide",         "Reel splice slide position");
        addSl  (2, 1, 5, "SPAR",     "sparScatter",       "Bidirectional grain scatter");
        addBox (2, 1, 6, "RAM MODE", "ramMode",           { "Off", "8-Bit", "A-Law" }, "Companded RAM quantizer");
        addSl  (2, 1, 7, "RAM BEND", "ramBend",           "RAM bit-flip corruption");
        addSl  (2, 1, 8, "2X BLUR",  "halfSpeedBlur",     "Unfiltered half-speed blur");
        addSl  (2, 1, 9, "WEAR/PT",  "dualPtChaos",       "Dual-PT2399 feedback chaos");
        addSl  (2, 0, 10, "OD WEAR", "overdubWear",       "Progressive overdub wear");
        addSl  (2, 1, 10, "CHROMA",  "chromaAmt",         "Feedback wavefold chroma");
        addSl  (2, 0, 11, "INERTIA", "motorInertia",      "Reel motor stall inertia");
        addSl  (2, 1, 11, "SCRUB",   "ramScrub",          "RAM address scrub offset");

        // Tab 3: Seq (#10 8-Snapshot Sequencer, 2 Per-Knob Robots, Warp, Swell, Broken Tap & Fuzz)
        addBox (3, 0, 0, "SEQ MODE", "seqMode",           { "Off", "Fwd", "Pend", "Rand" }, "8-snapshot sequencer mode");
        addSl  (3, 0, 1, "SEQ RATE", "seqRateHz",         "Snapshot step rate Hz", fmtHz);
        addSl  (3, 0, 2, "GLIDE",    "seqSmooth",         "Snapshot step glide");
        const juce::StringArray robotTargets { "Off", "Time", "Feedback", "Mix", "Drive", "Density", "Width", "ModDepth", "FreqShft", "Fuzz", "Tap1Cut", "NetWarp" };
        const juce::StringArray robotWaves   { "LFO", "Env", "RevEnv", "Ramp" };
        addBox (3, 0, 4, "ROBOT 1",  "robot0Target",      robotTargets, "Robot 1 target knob");
        addBox (3, 0, 5, "R1 WAVE",  "robot0Wave",        robotWaves,   "Robot 1 modulator wave");
        addSl  (3, 0, 6, "R1 RATE",  "robot0Rate",        "Robot 1 rate Hz", fmtHz);
        addSl  (3, 0, 7, "R1 DEPTH", "robot0Depth",       "Robot 1 modulation depth", fmtSignP);

        addBox (3, 1, 0, "ROBOT 2",  "robot1Target",      robotTargets, "Robot 2 target knob");
        addBox (3, 1, 1, "R2 WAVE",  "robot1Wave",        robotWaves,   "Robot 2 modulator wave");
        addSl  (3, 1, 2, "R2 RATE",  "robot1Rate",        "Robot 2 rate Hz", fmtHz);
        addSl  (3, 1, 3, "R2 DEPTH", "robot1Depth",       "Robot 2 modulation depth", fmtSignP);
        addSl  (3, 1, 4, "NET WARP", "netWarpAmt",        "Supermassive network warp");
        addSl  (3, 1, 5, "SWELL BS", "echorecSwellAmt",   "Echorec multi-head swell");
        addSl  (3, 1, 6, "BRK TAP",  "brokenTapAmt",      "SST-282 broken tap aging");
        addSl  (3, 1, 7, "FUZZ",     "masterFuzz",        "Post-sum master fuzz");

        // 8 Snapshot capture/recall buttons on Seq tab (Row 3 left column + full bottom row)
        auto& seqPage = pages[3];
        for (int s = 0; s < MegaDelayProcessor::kNumSeqSlots; ++s)
        {
            auto& sb = seqSlotBtns[static_cast<size_t> (s)];
            sb.setButtonText ("S" + juce::String (s + 1));
            configureActionButton (sb);
            sb.getProperties().set ("chickletHasLed", true);
            sb.getProperties().set ("chickletLedColour", static_cast<int> (kAccentGreen));
            sb.setTooltip ("Click recall shift save");
            sb.onClick = [this, s]
            {
                if (proc == nullptr) return;
                if (juce::ModifierKeys::currentModifiers.isShiftDown() || ! proc->hasSeqSnapshot (s))
                    proc->captureSeqSnapshot (s);
                else
                    proc->recallSeqSnapshot (s);
                refreshSeqSlotLeds();
                if (changedCallback != nullptr) changedCallback();
            };
            seqPage.addAndMakeVisible (sb);
        }
        configureActionButton (seqFillBtn);
        seqFillBtn.setTooltip ("Fill 8 default snapshots");
        seqFillBtn.onClick = [this]
        {
            if (proc == nullptr) return;
            proc->populateDefaultSeqSnapshots();
            refreshSeqSlotLeds();
            if (changedCallback != nullptr) changedCallback();
        };
        seqPage.addAndMakeVisible (seqFillBtn);

        // Tab 4: Comb (#27 Karplus/BBD/Spring/Ensemble & #29 Taps & Portals)
        addTog (4, 0, 0, "KARPLUS",  "Comb On",           "combEnable", "1V/Oct Karplus comb");
        addSl  (4, 0, 1, "COMB NT",  "combMidiNote",      "Karplus MIDI pitch note", fmtNote);
        addSl  (4, 0, 2, "DECAY",    "combDecay",         "Karplus comb decay");
        addSl  (4, 0, 3, "COLOR",    "combColor",         "Karplus string damping");
        addSl  (4, 0, 4, "GLIMMER",  "combGlimmer",       "Octave harmonic glimmer");
        addSl  (4, 0, 5, "MODAL",    "combModalAmt",      "16-tap modal comb bank");
        addBox (4, 0, 6, "BBD STG",  "bbdStages",         { "Off", "128", "256", "512", "1024", "2048", "4096" }, "Raw BBD bucket stages");
        addTog (4, 0, 7, "BBD AA",   "Bypass AA",         "bbdAaBypass", "Bypass BBD anti-alias");
        addSl  (4, 0, 8, "CLK BLD",  "bbdClockBleed",     "BBD clock whine bleed");
        addBox (4, 0, 9, "SPRING",   "springMode",        { "Off", "Pre", "Post" }, "Spring tank routing");
        addSl  (4, 0, 10, "SPR MIX", "springAmt",         "Spring tank dispersion");
        addSl  (4, 0, 11, "TUBE EN", "tubeEnsembleAmt",   "Tube sub-osc ensemble");

        addBox (4, 1, 0, "TAP RES",  "tapPitchResMode",   { "Off", "WideBPF", "NarrowBPF", "Comb", "FreqShft", "ToneGen" }, "Per-tap pitch bank");
        addSl  (4, 1, 1, "RES MIX",  "tapPitchResMix",    "Per-tap pitch bank mix");
        addSl  (4, 1, 2, "P1 SRC",   "portal0Src",        "Portal 1 source tap", fmtTap1);
        addSl  (4, 1, 3, "P1 DST",   "portal0Dst",        "Portal 1 dest tap", fmtTap1);
        addSl  (4, 1, 4, "P1 LVL",   "portal0Lvl",        "Portal 1 feedback level");
        addSl  (4, 1, 5, "P2 LVL",   "portal1Lvl",        "Portal 2 feedback level");
        addSl  (4, 1, 6, "P3 LVL",   "portal2Lvl",        "Portal 3 feedback level");
        addSl  (4, 1, 7, "FB GATE",  "fbGateThreshDb",    "Feedback loop noise gate", fmtDb);
        addSl  (4, 1, 8, "RET MS",   "fbReturnDelayMs",   "Return path delay ms", fmtMsInt);
        addSl  (4, 1, 9, "RET FL",   "fbReturnFeel",      "Return delay pocket feel", fmtSignP);
        addSl  (4, 1, 10, "DROPOUT", "tapeDropouts",      "Continuous tape dropouts");
        addSl  (4, 1, 11, "DUST",    "tapeDust",          "Continuous tape dust");

        refreshSeqSlotLeds();
        selectTab (juce::jlimit (0, 4, initialTab));
        setSize (552, 408);
    }

    ~ZoneCLabCallout() override { detachFromProcessor(); }

    void detachFromProcessor() override
    {
        resetBtn.onClick = nullptr;
        seqFillBtn.onClick = nullptr;
        for (auto& tb : tabBtns) tb.onClick = nullptr;
        for (auto& sb : seqSlotBtns) sb.onClick = nullptr;
        for (auto& s : ownedSliders) s->onValueChange = nullptr;
        for (auto& b : ownedBoxes) b->onChange = nullptr;
        for (auto& btn : ownedBtns) btn->onClick = nullptr;
        sliderAtts.clear();
        boxAtts.clear();
        btnAtts.clear();
        changedCallback = nullptr;
        proc = nullptr;
        setLookAndFeel (nullptr);
    }

    void selectTab (int tabIndex)
    {
        activeTab = juce::jlimit (0, 4, tabIndex);
        for (int t = 0; t < 5; ++t)
        {
            tabBtns[static_cast<size_t> (t)].setToggleState (t == activeTab, juce::dontSendNotification);
            pages[static_cast<size_t> (t)].setVisible (t == activeTab);
        }
        resized();
        repaint();
    }

    void paint (juce::Graphics& g) override { g.fillAll (juce::Colour (kBgSurface)); }

    void resized() override
    {
        auto r = getLocalBounds().reduced (8);
        auto top = r.removeFromTop (20);
        resetBtn.setBounds (top.removeFromRight (56));
        headerLabel.setBounds (top);
        r.removeFromTop (5);

        auto tabBar = r.removeFromTop (24);
        const int tw = (tabBar.getWidth() - 16) / 5;
        for (int t = 0; t < 5; ++t)
        {
            tabBtns[static_cast<size_t> (t)].setBounds (tabBar.removeFromLeft (t == 4 ? tabBar.getWidth() : tw));
            if (t < 4) tabBar.removeFromLeft (4);
        }
        r.removeFromTop (6);

        for (int t = 0; t < 5; ++t)
            pages[static_cast<size_t> (t)].setBounds (r);

        const int colGap = 12;
        const int colW = (r.getWidth() - colGap) / 2;
        constexpr int kLblW = 72;
        constexpr int kRowH = 22;
        constexpr int kRowStep = 27;

        for (const auto& e : entries)
        {
            const int x0 = (e.col == 0) ? 0 : (colW + colGap);
            const int y0 = e.row * kRowStep;
            juce::Rectangle<int> cell (x0, y0, colW, kRowH);
            if (e.lbl != nullptr)
                e.lbl->setBounds (cell.removeFromLeft (kLblW));
            if (e.kind == EntryKind::Slider && e.sl != nullptr)
                e.sl->setBounds (cell);
            else if (e.kind == EntryKind::Combo && e.box != nullptr)
                e.box->setBounds (cell);
            else if (e.kind == EntryKind::Toggle && e.btn != nullptr)
                e.btn->setBounds (cell);
        }

        // Seq tab: 8 snapshot buttons + Fill button on bottom row (y = 9 * kRowStep)
        juce::Rectangle<int> snapRow (0, 9 * kRowStep, r.getWidth(), 24);
        seqFillBtn.setBounds (snapRow.removeFromRight (54));
        snapRow.removeFromRight (6);
        const int sw = (snapRow.getWidth() - 21) / MegaDelayProcessor::kNumSeqSlots;
        for (int s = 0; s < MegaDelayProcessor::kNumSeqSlots; ++s)
        {
            seqSlotBtns[static_cast<size_t> (s)].setBounds (snapRow.removeFromLeft (s == MegaDelayProcessor::kNumSeqSlots - 1 ? snapRow.getWidth() : sw));
            if (s < MegaDelayProcessor::kNumSeqSlots - 1) snapRow.removeFromLeft (3);
        }
    }

private:
    enum class EntryKind { Slider, Combo, Toggle };
    struct Entry
    {
        int tab = 0, col = 0, row = 0;
        EntryKind kind = EntryKind::Slider;
        juce::Label* lbl = nullptr;
        juce::Slider* sl = nullptr;
        juce::ComboBox* box = nullptr;
        juce::TextButton* btn = nullptr;
    };

    void refreshSeqSlotLeds()
    {
        if (proc == nullptr) return;
        for (int s = 0; s < MegaDelayProcessor::kNumSeqSlots; ++s)
        {
            auto& sb = seqSlotBtns[static_cast<size_t> (s)];
            sb.getProperties().set ("chickletLedOn", proc->hasSeqSnapshot (s));
            sb.repaint();
        }
    }

    juce::WeakReference<MegaDelayProcessor> proc;
    std::function<void()> changedCallback;
    int activeTab = 0;
    juce::Label headerLabel;
    juce::TextButton resetBtn { "Reset" };
    std::array<juce::TextButton, 5> tabBtns;
    std::array<juce::Component, 5> pages;
    std::array<juce::TextButton, MegaDelayProcessor::kNumSeqSlots> seqSlotBtns;
    juce::TextButton seqFillBtn { "Fill 8" };
    std::vector<Entry> entries;
    std::vector<std::unique_ptr<juce::Label>> ownedLabels;
    std::vector<std::unique_ptr<juce::Slider>> ownedSliders;
    std::vector<std::unique_ptr<juce::ComboBox>> ownedBoxes;
    std::vector<std::unique_ptr<juce::TextButton>> ownedBtns;
    std::vector<std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment>> sliderAtts;
    std::vector<std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment>> boxAtts;
    std::vector<std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment>> btnAtts;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ZoneCLabCallout)
};

class HarmonyModCallout : public EditorOwnedCallout
{
public:
    HarmonyModCallout (MegaDelayProcessor& processor, std::function<void()> onChanged)
        : proc (&processor), changedCallback (std::move (onChanged))
    {
        auto& apvts = processor.getAPVTS();

        headerLabel.setText ("HARMONY, DIFFUSION & META-SCAN", juce::dontSendNotification);
        configureSmallLabel (headerLabel, juce::Justification::centredLeft, 10.5f, juce::Colour (kTextSecond));
        addAndMakeVisible (headerLabel);

        configureSmallLabel (scaleLbl, juce::Justification::centredLeft, 10.0f, juce::Colour (kTextSecond));
        addAndMakeVisible (scaleLbl);
        configureVfdComboBox (scaleBox, { "Chrom", "Major", "Minor", "Dorian", "Phryg", "Lydian", "Mixolyd", "PentaM", "Pentam" }, "Diatonic harmony scale");
        addAndMakeVisible (scaleBox);
        scaleAtt = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (apvts, "scaleMode", scaleBox);
        scaleBox.onChange = [this] { if (changedCallback != nullptr) changedCallback(); };

        configureSmallLabel (rootLbl, juce::Justification::centredLeft, 10.0f, juce::Colour (kTextSecond));
        addAndMakeVisible (rootLbl);
        configureVfdComboBox (rootBox, { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" }, "Harmony root key");
        addAndMakeVisible (rootBox);
        rootAtt = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (apvts, "scaleRoot", rootBox);

        auto bindSl = [&] (juce::Label& l, juce::Slider& s, const char* id, const char* tip, bool signedPct,
                           std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment>& att)
        {
            configureSmallLabel (l, juce::Justification::centredLeft, 10.0f, juce::Colour (kTextSecond));
            addAndMakeVisible (l);
            configureLinearSlider (s, juce::Slider::LinearHorizontal, 56, 18);
            s.setTooltip (tip);
            addAndMakeVisible (s);
            att = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (apvts, id, s);
            if (signedPct) configureSignedPercentSliderFormatting (s);
            else           configurePercentSliderFormatting (s);
            s.updateText();
            s.onValueChange = [this] { if (changedCallback != nullptr) changedCallback(); };
        };

        bindSl (octSubLbl, octSubSl, "octSubMix", "Minus one octave blend", false, octSubAtt);
        bindSl (octUp1Lbl, octUp1Sl, "octUp1Mix", "Plus one octave shimmer", false, octUp1Att);
        bindSl (octUp2Lbl, octUp2Sl, "octUp2Mix", "Plus two octave shimmer", false, octUp2Att);

        bindSl (dSzLbl, dSzSl, "diffSize", "EchoVerb diffusion size", false, dSzAtt);
        dSzSl.textFromValueFunction = [] (double v) { return juce::String (juce::roundToInt (v * 100.0)) + "%"; };
        dSzSl.valueFromTextFunction = [] (const juce::String& t) { return juce::jlimit (0.25, 2.0, t.trimCharactersAtEnd ("% ").getDoubleValue() * 0.01); };
        dSzSl.updateText();

        bindSl (dRateLbl, dRateSl, "diffModRate", "Diffusion modulation rate", false, dRateAtt);
        dRateSl.textFromValueFunction = [] (double v) { return juce::String (v, 2) + "Hz"; };
        dRateSl.valueFromTextFunction = [] (const juce::String& t) { return juce::jlimit (0.05, 5.0, t.trimCharactersAtEnd ("Hzhz ").getDoubleValue()); };
        dRateSl.updateText();

        bindSl (dDepthLbl, dDepthSl, "diffModDepth", "Diffusion modulation depth", false, dDepthAtt);
        bindSl (slurmLbl, slurmSl, "slurmAmt", "Multi-tap chorus smear", false, slurmAtt);
        bindSl (recPanLbl, recPanSl, "recPanAmt", "Recursive feedback pan", true, recPanAtt);

        configureSmallLabel (envLbl, juce::Justification::centredLeft, 10.0f, juce::Colour (kTextSecond));
        addAndMakeVisible (envLbl);
        configureVfdComboBox (envBox, { "Off", "Filter", "Pan", "FbSend", "Macro" }, "Envelope follower target");
        addAndMakeVisible (envBox);
        envTargetAtt = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (apvts, "envFollowTarget", envBox);
        envBox.onChange = [this] { if (changedCallback != nullptr) changedCallback(); };

        bindSl (envDepthLbl, envDepthSl, "envFollowDepth", "Envelope follower depth", true, envDepthAtt);

        configureSmallLabel (metaLbl, juce::Justification::centredLeft, 10.0f, juce::Colour (kTextSecond));
        addAndMakeVisible (metaLbl);
        for (int s = 0; s < MegaDelayProcessor::kNumMetaSlots; ++s)
        {
            auto& b = metaBtns[static_cast<size_t> (s)];
            b.setButtonText ("M" + juce::String (s + 1));
            configureActionButton (b);
            b.getProperties().set ("chickletHasLed", true);
            b.getProperties().set ("chickletLedColour", static_cast<int> (kAccentGreen));
            b.setTooltip ("Capture meta slot");
            b.onClick = [this, s]
            {
                if (proc == nullptr) return;
                proc->captureMetaSnapshot (s);
                refreshMetaLeds();
                if (changedCallback != nullptr) changedCallback();
            };
            addAndMakeVisible (b);
        }

        configureActionButton (metaInitBtn);
        metaInitBtn.setTooltip ("Fill default scan slots");
        metaInitBtn.onClick = [this]
        {
            if (proc == nullptr) return;
            proc->populateDefaultMetaSnapshots();
            refreshMetaLeds();
            if (changedCallback != nullptr) changedCallback();
        };
        addAndMakeVisible (metaInitBtn);

        bindSl (scanLbl, scanSl, "metaScan", "Scan meta preset slots", false, scanAtt);
        scanSl.onValueChange = [this]
        {
            if (proc != nullptr)
                proc->applyMetaScanPosition (static_cast<float> (scanSl.getValue()));
            if (changedCallback != nullptr) changedCallback();
        };

        refreshMetaLeds();
        setSize (372, 336);
    }

    ~HarmonyModCallout() override { detachFromProcessor(); }

    void detachFromProcessor() override
    {
        scaleBox.onChange = nullptr; envBox.onChange = nullptr; metaInitBtn.onClick = nullptr;
        for (auto& b : metaBtns) b.onClick = nullptr;
        octSubSl.onValueChange = nullptr; octUp1Sl.onValueChange = nullptr; octUp2Sl.onValueChange = nullptr;
        dSzSl.onValueChange = nullptr; dRateSl.onValueChange = nullptr; dDepthSl.onValueChange = nullptr;
        slurmSl.onValueChange = nullptr; recPanSl.onValueChange = nullptr;
        envDepthSl.onValueChange = nullptr; scanSl.onValueChange = nullptr;
        scaleAtt.reset(); rootAtt.reset(); envTargetAtt.reset();
        octSubAtt.reset(); octUp1Att.reset(); octUp2Att.reset();
        dSzAtt.reset(); dRateAtt.reset(); dDepthAtt.reset(); slurmAtt.reset(); recPanAtt.reset();
        envDepthAtt.reset(); scanAtt.reset();
        changedCallback = nullptr; proc = nullptr; setLookAndFeel (nullptr);
    }

    void paint (juce::Graphics& g) override { g.fillAll (juce::Colour (kBgSurface)); }

    void resized() override
    {
        auto r = getLocalBounds().reduced (8);
        headerLabel.setBounds (r.removeFromTop (18));
        r.removeFromTop (4);

        auto scRow = r.removeFromTop (22);
        r.removeFromTop (3);
        scaleLbl.setBounds (scRow.removeFromLeft (58));
        scaleBox.setBounds (scRow.removeFromLeft (112));
        scRow.removeFromLeft (8);
        rootLbl.setBounds (scRow.removeFromLeft (38));
        rootBox.setBounds (scRow);

        auto placeSl = [&] (juce::Label& l, juce::Slider& s)
        {
            auto line = r.removeFromTop (21);
            r.removeFromTop (2);
            l.setBounds (line.removeFromLeft (58));
            s.setBounds (line);
        };

        placeSl (octSubLbl, octSubSl);
        placeSl (octUp1Lbl, octUp1Sl);
        placeSl (octUp2Lbl, octUp2Sl);
        placeSl (dSzLbl, dSzSl);
        placeSl (dRateLbl, dRateSl);
        placeSl (dDepthLbl, dDepthSl);
        placeSl (slurmLbl, slurmSl);
        placeSl (recPanLbl, recPanSl);

        auto envRow = r.removeFromTop (22);
        r.removeFromTop (3);
        envLbl.setBounds (envRow.removeFromLeft (58));
        envBox.setBounds (envRow.removeFromLeft (80));
        envRow.removeFromLeft (6);
        envDepthLbl.setBounds (envRow.removeFromLeft (32));
        envDepthSl.setBounds (envRow);

        auto mRow = r.removeFromTop (22);
        r.removeFromTop (3);
        metaLbl.setBounds (mRow.removeFromLeft (58));
        metaInitBtn.setBounds (mRow.removeFromRight (46));
        mRow.removeFromRight (4);
        const int bw = (mRow.getWidth() - 9) / 4;
        for (int s = 0; s < MegaDelayProcessor::kNumMetaSlots; ++s)
        {
            metaBtns[static_cast<size_t> (s)].setBounds (mRow.removeFromLeft (bw));
            if (s < 3) mRow.removeFromLeft (3);
        }

        placeSl (scanLbl, scanSl);
    }

private:
    void refreshMetaLeds()
    {
        if (proc == nullptr) return;
        for (int s = 0; s < MegaDelayProcessor::kNumMetaSlots; ++s)
        {
            auto& b = metaBtns[static_cast<size_t> (s)];
            b.getProperties().set ("chickletLedOn", proc->hasMetaSnapshot (s));
            b.repaint();
        }
    }

    juce::WeakReference<MegaDelayProcessor> proc;
    std::function<void()> changedCallback;
    juce::Label headerLabel;
    juce::Label scaleLbl { {}, "SCALE" }, rootLbl { {}, "ROOT" },
                octSubLbl { {}, "-1 OCT" }, octUp1Lbl { {}, "+1 OCT" }, octUp2Lbl { {}, "+2 OCT" },
                dSzLbl { {}, "DIF SZ" }, dRateLbl { {}, "DIF HZ" }, dDepthLbl { {}, "DIF %" },
                slurmLbl { {}, "SLURM" }, recPanLbl { {}, "RECPAN" },
                envLbl { {}, "ENV FLW" }, envDepthLbl { {}, "AMT" },
                metaLbl { {}, "META" }, scanLbl { {}, "SCAN" };
    juce::ComboBox scaleBox, rootBox, envBox;
    juce::Slider octSubSl, octUp1Sl, octUp2Sl, dSzSl, dRateSl, dDepthSl, slurmSl, recPanSl, envDepthSl, scanSl;
    std::array<juce::TextButton, MegaDelayProcessor::kNumMetaSlots> metaBtns;
    juce::TextButton metaInitBtn { "Init" };
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> scaleAtt, rootAtt, envTargetAtt;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> octSubAtt, octUp1Att, octUp2Att, dSzAtt, dRateAtt, dDepthAtt, slurmAtt, recPanAtt, envDepthAtt, scanAtt;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (HarmonyModCallout)
};

class TapVoiceCallout : public EditorOwnedCallout
{
public:
    TapVoiceCallout (MegaDelayProcessor& processor, int tapIndex, std::function<void()> onChanged)
        : proc (&processor), changedCallback (std::move (onChanged))
    {
        auto& apvts = processor.getAPVTS();
        const auto pfx = "tap" + juce::String (tapIndex);

        headerLabel.setText ("TAP " + juce::String (tapIndex + 1).paddedLeft ('0', 2) + " PITCH & CLOCK", juce::dontSendNotification);
        configureSmallLabel (headerLabel, juce::Justification::centredLeft, 10.5f, juce::Colour (kTextSecond));
        addAndMakeVisible (headerLabel);

        configureActionButton (resetBtn);
        resetBtn.setTooltip ("Reset tap voice");
        resetBtn.onClick = [this, pfx]
        {
            if (proc == nullptr) return;
            auto rst = [this] (const juce::String& id, float v)
            {
                if (auto* p = proc->getAPVTS().getParameter (id))
                {
                    p->beginChangeGesture();
                    p->setValueNotifyingHost (p->convertTo0to1 (v));
                    p->endChangeGesture();
                }
            };
            rst (pfx + "scaleDeg", 0.0f);
            rst (pfx + "detune", 0.0f);
            rst (pfx + "clkRate", 3.0f);
            rst (pfx + "transRev", 0.0f);
            if (changedCallback != nullptr) changedCallback();
        };
        addAndMakeVisible (resetBtn);

        configureSmallLabel (degLbl, juce::Justification::centredLeft, 10.0f, juce::Colour (kTextSecond));
        addAndMakeVisible (degLbl);
        configureLinearSlider (degSl, juce::Slider::LinearHorizontal, 44, 18);
        degSl.setTooltip ("Diatonic scale degree");
        addAndMakeVisible (degSl);
        degAtt = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (apvts, pfx + "scaleDeg", degSl);
        degSl.textFromValueFunction = [] (double v)
        {
            const int d = juce::roundToInt (v);
            return (d > 0 ? "+" : "") + juce::String (d);
        };
        degSl.valueFromTextFunction = [] (const juce::String& t) { return juce::jlimit (-7.0, 7.0, std::round (t.trim().getDoubleValue())); };
        degSl.updateText();
        degSl.onValueChange = [this] { if (changedCallback != nullptr) changedCallback(); };

        configureSmallLabel (detLbl, juce::Justification::centredLeft, 10.0f, juce::Colour (kTextSecond));
        addAndMakeVisible (detLbl);
        configureLinearSlider (detSl, juce::Slider::LinearHorizontal, 56, 18);
        detSl.setTooltip ("Stereo micro pitch detune");
        addAndMakeVisible (detSl);
        detAtt = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (apvts, pfx + "detune", detSl);
        detSl.textFromValueFunction = [] (double v) { return (v > 0.05 ? "+" : "") + juce::String (v, 1) + "ct"; };
        detSl.valueFromTextFunction = [] (const juce::String& t) { return juce::jlimit (-50.0, 50.0, t.trimCharactersAtEnd ("ctCT ").getDoubleValue()); };
        detSl.updateText();
        detSl.onValueChange = [this] { if (changedCallback != nullptr) changedCallback(); };

        configureSmallLabel (clkLbl, juce::Justification::centredLeft, 10.0f, juce::Colour (kTextSecond));
        addAndMakeVisible (clkLbl);
        juce::StringArray rates;
        for (const auto& entry : kTapClockRateTable) rates.add (entry.label);
        configureVfdComboBox (clkBox, rates, "Per-tap clock rate");
        addAndMakeVisible (clkBox);
        clkAtt = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (apvts, pfx + "clkRate", clkBox);
        clkBox.onChange = [this] { if (changedCallback != nullptr) changedCallback(); };

        configureToggleTextButton (transRevBtn);
        transRevBtn.setTooltip ("Onset triggered reverse");
        addAndMakeVisible (transRevBtn);
        transRevAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (apvts, pfx + "transRev", transRevBtn);
        transRevBtn.onClick = [this] { if (changedCallback != nullptr) changedCallback(); };

        setSize (296, 152);
    }

    ~TapVoiceCallout() override { detachFromProcessor(); }

    void detachFromProcessor() override
    {
        resetBtn.onClick = nullptr; degSl.onValueChange = nullptr; detSl.onValueChange = nullptr;
        clkBox.onChange = nullptr; transRevBtn.onClick = nullptr;
        degAtt.reset(); detAtt.reset(); clkAtt.reset(); transRevAtt.reset();
        changedCallback = nullptr; proc = nullptr; setLookAndFeel (nullptr);
    }

    void paint (juce::Graphics& g) override { g.fillAll (juce::Colour (kBgSurface)); }

    void resized() override
    {
        auto r = getLocalBounds().reduced (8);
        auto top = r.removeFromTop (20);
        resetBtn.setBounds (top.removeFromRight (52));
        headerLabel.setBounds (top);
        r.removeFromTop (5);

        auto r1 = r.removeFromTop (24);
        degLbl.setBounds (r1.removeFromLeft (56));
        degSl.setBounds (r1);
        r.removeFromTop (4);

        auto r2 = r.removeFromTop (24);
        detLbl.setBounds (r2.removeFromLeft (56));
        detSl.setBounds (r2);
        r.removeFromTop (4);

        auto r3 = r.removeFromTop (22);
        clkLbl.setBounds (r3.removeFromLeft (56));
        clkBox.setBounds (r3);
        r.removeFromTop (6);

        transRevBtn.setBounds (r.removeFromTop (24));
    }

private:
    juce::WeakReference<MegaDelayProcessor> proc;
    std::function<void()> changedCallback;
    juce::Label headerLabel, degLbl { {}, "DEGREE" }, detLbl { {}, "DETUNE" }, clkLbl { {}, "CLK RT" };
    juce::TextButton resetBtn { "Reset" }, transRevBtn { "Transient Reverse" };
    juce::Slider degSl, detSl;
    juce::ComboBox clkBox;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> degAtt, detAtt;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> clkAtt;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> transRevAtt;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (TapVoiceCallout)
};

void applyCalloutLabelMetrics (juce::Component& root)
{
    for (int i = 0; i < root.getNumChildComponents(); ++i)
    {
        auto* c = root.getChildComponent (i);
        if (c == nullptr)
            continue;

        if (auto* s = dynamic_cast<juce::Slider*> (c))
        {
            for (int j = 0; j < s->getNumChildComponents(); ++j)
            {
                if (auto* l = dynamic_cast<juce::Label*> (s->getChildComponent (j)))
                {
                    l->setFont (juce::FontOptions ("Google Sans", 11.0f, juce::Font::plain));
                    l->setMinimumHorizontalScale (1.0f);
                    l->setBorderSize (juce::BorderSize<int> (0, 2, 0, 2));
                }
            }
        }
        else if (auto* cb = dynamic_cast<juce::ComboBox*> (c))
        {
            for (int j = 0; j < cb->getNumChildComponents(); ++j)
                if (auto* l = dynamic_cast<juce::Label*> (cb->getChildComponent (j)))
                    l->setMinimumHorizontalScale (1.0f);
        }
        else if (auto* l = dynamic_cast<juce::Label*> (c))
        {
            l->setMinimumHorizontalScale (1.0f);
        }

        applyCalloutLabelMetrics (*c);
    }
}

juce::CallOutBox& launchStyledCallout (juce::Component& parent,
                                       juce::LookAndFeel& lf,
                                       std::unique_ptr<EditorOwnedCallout> content,
                                       juce::Rectangle<int> targetInParent)
{
    auto* rawContent = content.get();
    rawContent->setLookAndFeel (&lf);
    applyCalloutLabelMetrics (*rawContent);
    auto& box = juce::CallOutBox::launchAsynchronously (std::move (content), targetInParent, &parent);
    box.setLookAndFeel (&lf);
    box.setDismissalMouseClicksAreAlwaysConsumed (true);
    applyCalloutLabelMetrics (*rawContent);
    return box;
}
} // namespace

void MegaDelayEditor::ZoneBDrawer::showTapShapeCallout()
{
    juce::Component::SafePointer<MegaDelayEditor> safeEd (&editor);
    auto shaper = std::make_unique<TapShapeCallout> (proc, [safeEd]
    {
        if (safeEd != nullptr)
        {
            safeEd->voiceDrawer.refreshMacroMapState();
            safeEd->timeline.refresh();
            safeEd->routingDiagram.refresh();
        }
    });

    const auto targetInEditor = shapeBtn.isShowing()
                                    ? editor.getLocalArea (&shapeBtn, shapeBtn.getLocalBounds())
                                    : juce::Rectangle<int> (editor.getWidth() / 4, 80, 8, 8);
    launchStyledCallout (editor, editor.lookAndFeel, std::move (shaper), targetInEditor);
}

void MegaDelayEditor::ZoneBDrawer::showLooperCallout()
{
    juce::Component::SafePointer<MegaDelayEditor> safeEd (&editor);
    auto looper = std::make_unique<LooperCallout> (proc, [safeEd]
    {
        if (safeEd != nullptr)
            safeEd->voiceDrawer.refreshMacroMapState();
    });

    const auto targetInEditor = loopBtn.isShowing()
                                    ? editor.getLocalArea (&loopBtn, loopBtn.getLocalBounds())
                                    : juce::Rectangle<int> (editor.getWidth() / 3, 100, 8, 8);
    launchStyledCallout (editor, editor.lookAndFeel, std::move (looper), targetInEditor);
}

void MegaDelayEditor::ZoneBDrawer::showTempoSyncCallout()
{
    juce::Component::SafePointer<MegaDelayEditor> safeEd (&editor);
    auto content = std::make_unique<TempoSyncCallout> (proc, [safeEd]
    {
        if (safeEd != nullptr)
        {
            safeEd->voiceDrawer.refreshMacroMapState();
            safeEd->timeline.refresh();
            safeEd->routingDiagram.refresh();
        }
    });

    const auto targetInEditor = timeBtn.isShowing()
                                    ? editor.getLocalArea (&timeBtn, timeBtn.getLocalBounds())
                                    : juce::Rectangle<int> (editor.getWidth() * 3 / 4, 140, 8, 8);
    launchStyledCallout (editor, editor.lookAndFeel, std::move (content), targetInEditor);
}

void MegaDelayEditor::ZoneBDrawer::showToneStereoCallout()
{
    juce::Component::SafePointer<MegaDelayEditor> safeEd (&editor);
    auto content = std::make_unique<ToneStereoCallout> (proc, [safeEd]
    {
        if (safeEd != nullptr)
            safeEd->voiceDrawer.refreshMacroMapState();
    });

    const auto targetInEditor = toneBtn.isShowing()
                                    ? editor.getLocalArea (&toneBtn, toneBtn.getLocalBounds())
                                    : juce::Rectangle<int> (editor.getWidth() * 3 / 4, 140, 8, 8);
    launchStyledCallout (editor, editor.lookAndFeel, std::move (content), targetInEditor);
}

void MegaDelayEditor::ZoneBDrawer::showTapeWearCallout()
{
    juce::Component::SafePointer<MegaDelayEditor> safeEd (&editor);
    auto content = std::make_unique<TapeWearCallout> (proc, [safeEd]
    {
        if (safeEd != nullptr)
            safeEd->voiceDrawer.refreshMacroMapState();
    });

    const auto targetInEditor = wearBtn.isShowing()
                                    ? editor.getLocalArea (&wearBtn, wearBtn.getLocalBounds())
                                    : juce::Rectangle<int> (editor.getWidth() * 3 / 4, 175, 8, 8);
    launchStyledCallout (editor, editor.lookAndFeel, std::move (content), targetInEditor);
}

void MegaDelayEditor::ZoneBDrawer::showHarmonyModCallout()
{
    juce::Component::SafePointer<MegaDelayEditor> safeEd (&editor);
    auto content = std::make_unique<HarmonyModCallout> (proc, [safeEd]
    {
        if (safeEd != nullptr)
        {
            safeEd->voiceDrawer.refreshMacroMapState();
            safeEd->timeline.refresh();
            safeEd->routingDiagram.refresh();
        }
    });

    const auto targetInEditor = harmBtn.isShowing()
                                    ? editor.getLocalArea (&harmBtn, harmBtn.getLocalBounds())
                                    : juce::Rectangle<int> (editor.getWidth() * 3 / 4, 175, 8, 8);
    launchStyledCallout (editor, editor.lookAndFeel, std::move (content), targetInEditor);
}

void MegaDelayEditor::ZoneBDrawer::showClockModCallout()
{
    juce::Component::SafePointer<MegaDelayEditor> safeEd (&editor);
    auto content = std::make_unique<ClockModCallout> (proc, [safeEd]
    {
        if (safeEd != nullptr)
            safeEd->voiceDrawer.refreshMacroMapState();
    });

    const auto targetInEditor = modBtn.isShowing()
                                    ? editor.getLocalArea (&modBtn, modBtn.getLocalBounds())
                                    : juce::Rectangle<int> (editor.getWidth() - 40, 140, 8, 8);
    launchStyledCallout (editor, editor.lookAndFeel, std::move (content), targetInEditor);
}

void MegaDelayEditor::ZoneBDrawer::showSpectralFxCallout()
{
    juce::Component::SafePointer<MegaDelayEditor> safeEd (&editor);
    auto content = std::make_unique<SpectralFxCallout> (proc, [safeEd]
    {
        if (safeEd != nullptr)
            safeEd->voiceDrawer.refreshMacroMapState();
    });

    const auto targetInEditor = shiftBtn.isShowing()
                                    ? editor.getLocalArea (&shiftBtn, shiftBtn.getLocalBounds())
                                    : juce::Rectangle<int> (editor.getWidth() - 40, 175, 8, 8);
    launchStyledCallout (editor, editor.lookAndFeel, std::move (content), targetInEditor);
}

void MegaDelayEditor::ZoneBDrawer::showZoneCLabCallout (int initialTab)
{
    juce::Component::SafePointer<MegaDelayEditor> safeEd (&editor);
    auto content = std::make_unique<ZoneCLabCallout> (proc, [safeEd]
    {
        if (safeEd != nullptr)
            safeEd->voiceDrawer.refreshMacroMapState();
    }, initialTab);

    const auto targetInEditor = labBtn.isShowing()
                                    ? editor.getLocalArea (&labBtn, labBtn.getLocalBounds())
                                    : juce::Rectangle<int> (editor.getWidth() - 40, 95, 8, 8);
    launchStyledCallout (editor, editor.lookAndFeel, std::move (content), targetInEditor);
}

std::unique_ptr<juce::Component> MegaDelayEditor::createZoneCLabCalloutForTest (int initialTab)
{
    auto content = std::make_unique<ZoneCLabCallout> (proc, nullptr, initialTab);
    content->setLookAndFeel (&lookAndFeel);
    applyCalloutLabelMetrics (*content);
    return content;
}

void MegaDelayEditor::ZoneBDrawer::showGlobalMacroMap()
{
    juce::Component::SafePointer<MegaDelayEditor> safeEd (&editor);
    auto mapper = std::make_unique<GlobalMacroMapCallout> (proc, [safeEd]
    {
        if (safeEd != nullptr)
            safeEd->voiceDrawer.refreshMacroMapState();
    });

    const auto targetInEditor = macroMapBtn.isShowing()
                                    ? editor.getLocalArea (&macroMapBtn, macroMapBtn.getLocalBounds())
                                    : juce::Rectangle<int> (editor.getWidth() / 2 - 4, 80, 8, 8);
    launchStyledCallout (editor, editor.lookAndFeel, std::move (mapper), targetInEditor);
}

void MegaDelayEditor::TapStrip::showTapVoiceCallout()
{
    const int tapIdx = index;
    juce::Component::SafePointer<MegaDelayEditor> safeEd (&editor);
    juce::Component::SafePointer<TapStrip> safeStrip (this);

    auto content = std::make_unique<TapVoiceCallout> (proc, tapIdx, [safeEd, safeStrip, tapIdx]
    {
        if (safeEd != nullptr)
        {
            safeEd->timeline.refresh();
            safeEd->routingDiagram.refresh();
            if (safeStrip != nullptr)
                safeStrip->refreshDynamicState (safeEd->hostWindows[static_cast<size_t> (tapIdx)] != nullptr);
        }
    });

    const auto targetInEditor = tapModBtn.isShowing()
                                    ? editor.getLocalArea (&tapModBtn, tapModBtn.getLocalBounds())
                                    : juce::Rectangle<int> (editor.getWidth() / 2 - 4, editor.getHeight() / 2 - 4, 8, 8);
    launchStyledCallout (editor, editor.lookAndFeel, std::move (content), targetInEditor);
}

void MegaDelayEditor::TapStrip::showMacroPicker()
{
    const int tapIdx = index;
    juce::Component::SafePointer<MegaDelayEditor> safeEd (&editor);
    juce::Component::SafePointer<TapStrip> safeStrip (this);

    auto picker = std::make_unique<TapMacroPickerCallout> (proc, tapIdx, [safeEd, safeStrip, tapIdx]
    {
        if (safeEd != nullptr)
        {
            safeEd->voiceDrawer.refreshMacroMapState();
            if (safeStrip != nullptr)
                safeStrip->refreshDynamicState (safeEd->hostWindows[static_cast<size_t> (tapIdx)] != nullptr);
        }
    });

    const auto targetInEditor = macBtn.isShowing()
                                    ? editor.getLocalArea (&macBtn, macBtn.getLocalBounds())
                                    : juce::Rectangle<int> (editor.getWidth() / 2 - 4, editor.getHeight() / 2 - 4, 8, 8);
    auto& box = juce::CallOutBox::launchAsynchronously (std::move (picker), targetInEditor, &editor);
    box.setDismissalMouseClicksAreAlwaysConsumed (true);
}

void MegaDelayEditor::TapStrip::showLoadMenu()
{
    if (editor.onShowLoadMenuForTest != nullptr)
    {
        editor.onShowLoadMenuForTest (index);
        return;
    }

    if (proc.getSlot (index).hasInstance())
        return;

    const int tapIdx = index;
    juce::Component::SafePointer<MegaDelayEditor> safeEd (&editor);

    auto loader = std::make_unique<PluginQuickLoader> (
        proc,
        [safeEd, tapIdx] (const juce::PluginDescription& chosen)
        {
            if (safeEd != nullptr)
            {
                safeEd->closeHostWindow (tapIdx);
                safeEd->proc.loadPluginOnTap (tapIdx, chosen);
            }
        },
        [safeEd]
        {
            if (safeEd != nullptr)
                safeEd->openScannerDialog();
        },
        [safeEd, tapIdx]
        {
            if (safeEd != nullptr)
                safeEd->launchFileChooserForTap (tapIdx);
        });

    juce::Rectangle<int> targetInEditor;
    if (pluginActionBtn.isShowing())
        targetInEditor = editor.getLocalArea (&pluginActionBtn, pluginActionBtn.getLocalBounds());
    else if (isShowing() && ! badgeBounds.isEmpty())
        targetInEditor = editor.getLocalArea (this, badgeBounds.toNearestInt().expanded (2));
    else
        targetInEditor = { editor.getWidth() / 2 - 4, editor.getHeight() / 2 - 4, 8, 8 };

    auto& box = juce::CallOutBox::launchAsynchronously (std::move (loader), targetInEditor, &editor);
    box.setDismissalMouseClicksAreAlwaysConsumed (true);
}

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
// MegaDelayEditor
//==============================================================================
MegaDelayEditor::MegaDelayEditor (MegaDelayProcessor& ownerProcessor)
    : AudioProcessorEditor (ownerProcessor),
      proc (ownerProcessor),
      voiceDrawer (*this, ownerProcessor),
      timeline (ownerProcessor),
      routingDiagram (ownerProcessor),
      rigFaceplate (*this, ownerProcessor)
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
    setWantsKeyboardFocus (true);

    auto& apvts = proc.getAPVTS();

    brandBadge.setTooltip ("routing");
    brandBadge.onClick = [this] { toggleRoutingView(); };
    addAndMakeVisible (brandBadge);

    configureSmallLabel (timeLabel, juce::Justification::centredLeft, 11.5f, juce::Colour (kTextSecond));
    addAndMakeVisible (timeLabel);
    configureLinearSlider (timeSlider, juce::Slider::LinearHorizontal, 62, 20);
    timeSlider.setTooltip ("Base Delay Time");
    addAndMakeVisible (timeSlider);
    timeAtt = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (apvts, "timeMs", timeSlider);
    timeSlider.textFromValueFunction = [] (double val) { return juce::String (val, 1) + " MS"; };
    timeSlider.valueFromTextFunction = [] (const juce::String& t) { return t.toUpperCase().trimCharactersAtEnd ("MS ").getDoubleValue(); };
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
    addAndMakeVisible (feedbackSlider);
    feedbackAtt = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (apvts, "feedback", feedbackSlider);
    feedbackSlider.textFromValueFunction = [] (double val) { return juce::String (juce::roundToInt (val * 100.0)) + "%"; };
    feedbackSlider.valueFromTextFunction = [] (const juce::String& t) { return t.trimCharactersAtEnd ("%").getDoubleValue() * 0.01; };
    feedbackSlider.onValueChange = [this]
    {
        timeline.refresh();
        routingDiagram.refresh();
    };
    feedbackSlider.updateText();

    configureSmallLabel (mixLabel, juce::Justification::centredLeft, 11.5f, juce::Colour (kTextSecond));
    addAndMakeVisible (mixLabel);
    configureLinearSlider (mixSlider, juce::Slider::LinearHorizontal, 42, 20);
    mixSlider.setTooltip ("Wet Mix Percent");
    addAndMakeVisible (mixSlider);
    mixAtt = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (apvts, "mix", mixSlider);
    mixSlider.textFromValueFunction = [] (double val) { return juce::String (juce::roundToInt (val * 100.0)) + "%"; };
    mixSlider.valueFromTextFunction = [] (const juce::String& t) { return t.trimCharactersAtEnd ("%").getDoubleValue() * 0.01; };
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

    configureActionButton (voiceDrawerBtn);
    voiceDrawerBtn.getProperties().set ("chickletHasLed", true);
    voiceDrawerBtn.getProperties().set ("chickletLedColour", static_cast<int> (kAccentGreen));
    voiceDrawerBtn.getProperties().set ("chickletLedOn", false);
    voiceDrawerBtn.setColour (juce::TextButton::textColourOffId, juce::Colour (kTextSecond));
    voiceDrawerBtn.setTooltip ("Voicing and performance");
    voiceDrawerBtn.onClick = [this] { toggleVoiceDrawer(); };
    addAndMakeVisible (voiceDrawerBtn);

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

    configureActionButton (panicBtn);
    panicBtn.setColour (juce::TextButton::textColourOffId, juce::Colour (kTextPrimary));
    panicBtn.setTooltip ("Clear delay buffers");
    panicBtn.onClick = [this] { proc.panic(); };
    addAndMakeVisible (panicBtn);

    addChildComponent (voiceDrawer);

    timeline.onOpenTapGui = [this] (int idx) { openTapGuiOrLoadMenu (idx); };
    addAndMakeVisible (timeline);

    routingDiagram.onOpenTapGui = [this] (int idx) { openTapGuiOrLoadMenu (idx); };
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

    {
        juce::Component::SafePointer<MegaDelayEditor> safeEd (this);
        for (int i = 0; i < kNumTaps; ++i)
            proc.getSlot (i).onPluginReplaced = [safeEd, i]
            {
                if (safeEd != nullptr)
                    safeEd->closeHostWindow (i);
            };
    }

    sendLookAndFeelChange();
    rigFaceplate.enforceLabelMetrics();

    constructing = false;
    setResizable (true, true);
    applyDynamicWindowLimits (true);
    startTimerHz (30);
    timerCallback();
}

MegaDelayEditor::~MegaDelayEditor()
{
    stopTimer();
    for (int i = 0; i < kNumTaps; ++i)
        proc.getSlot (i).onPluginReplaced = nullptr;
    voiceDrawer.releaseMomentarySwitches();
    rigFaceplate.releaseMomentarySwitches();
    activeFileChooser.reset();
    closeScannerDialog();
    closeAllHostWindows();

    for (int i = getNumChildComponents() - 1; i >= 0; --i)
    {
        if (auto* callout = dynamic_cast<juce::CallOutBox*> (getChildComponent (i)))
        {
            for (int c = 0; c < callout->getNumChildComponents(); ++c)
                if (auto* owned = dynamic_cast<EditorOwnedCallout*> (callout->getChildComponent (c)))
                    owned->detachFromProcessor();

            callout->setLookAndFeel (nullptr);
            callout->exitModalState (0);
            callout->setVisible (false);
            removeChildComponent (callout);
        }
    }

    setLookAndFeel (nullptr);
}

void MegaDelayEditor::toggleRoutingView()
{
    if (rigViewOpen)
    {
        rigViewOpen = false;
        rigFaceplate.releaseMomentarySwitches();
        rigFaceplate.setVisible (false);
    }

    routingViewOpen = ! routingViewOpen;
    if (routingViewOpen)
    {
        voiceDrawer.releaseMomentarySwitches();
    }
    else
    {
        const int activeTaps = proc.getActiveTapCount();
        for (int i = 0; i < activeTaps; ++i)
            if (auto* strip = tapStrips[static_cast<size_t> (i)].get())
                strip->refreshDynamicState (hostWindows[static_cast<size_t> (i)] != nullptr);
    }
    routingDiagram.setCircularMode (routingCircularMode);
    routingDiagram.setVisible (routingViewOpen);
    voiceDrawer.setVisible (voiceDrawerOpen && ! routingViewOpen);
    timeline.setVisible (! routingViewOpen);
    tapViewport.setVisible (! routingViewOpen);

    layoutToggleBtn.setRoutingMode (routingViewOpen, routingCircularMode);
    layoutToggleBtn.setTooltip (routingViewOpen ? "Schematic or tape loop" : "Row or column layout");

    applyDynamicWindowLimits (true);
    resized();
    repaint();
}

void MegaDelayEditor::setRigViewVisible (bool visible)
{
    if (visible && ! proc.hasActiveRig())
        proc.loadPedalRig (0);

    if (rigViewOpen == visible)
    {
        if (rigViewOpen)
            rigFaceplate.syncFromProcessor();
        return;
    }

    rigViewOpen = visible;
    if (rigViewOpen)
    {
        routingViewOpen = false;
        routingDiagram.setVisible (false);
        voiceDrawer.releaseMomentarySwitches();
        voiceDrawer.setVisible (false);
        timeline.setVisible (false);
        tapViewport.setVisible (false);
        rigFaceplate.syncFromProcessor();
        rigFaceplate.setVisible (true);
        layoutToggleBtn.setRoutingMode (false, routingCircularMode);
        layoutToggleBtn.setTooltip ("Row or column layout");
    }
    else
    {
        rigFaceplate.releaseMomentarySwitches();
        rigFaceplate.setVisible (false);
        voiceDrawer.setVisible (voiceDrawerOpen);
        timeline.setVisible (true);
        tapViewport.setVisible (true);
        const int activeTaps = proc.getActiveTapCount();
        for (int i = 0; i < activeTaps; ++i)
            if (auto* strip = tapStrips[static_cast<size_t> (i)].get())
                strip->refreshDynamicState (hostWindows[static_cast<size_t> (i)] != nullptr);
    }

    applyDynamicWindowLimits (true);
    resized();
    if (! rigViewOpen)
        layoutTaps();
    repaint();
}

void MegaDelayEditor::toggleRigView()
{
    setRigViewVisible (! rigViewOpen);
}

void MegaDelayEditor::toggleVoiceDrawer()
{
    if (rigViewOpen)
    {
        rigViewOpen = false;
        rigFaceplate.releaseMomentarySwitches();
        rigFaceplate.setVisible (false);
        timeline.setVisible (true);
        tapViewport.setVisible (true);
        voiceDrawerOpen = true;
    }
    else if (routingViewOpen)
    {
        routingViewOpen = false;
        routingDiagram.setVisible (false);
        timeline.setVisible (true);
        tapViewport.setVisible (true);
        layoutToggleBtn.setRoutingMode (false, routingCircularMode);
        layoutToggleBtn.setTooltip ("Row or column layout");
        voiceDrawerOpen = true;
    }
    else
    {
        voiceDrawerOpen = ! voiceDrawerOpen;
    }

    if (voiceDrawerOpen)
        voiceDrawer.refreshMacroMapState();
    else
        voiceDrawer.releaseMomentarySwitches();

    voiceDrawer.setVisible (voiceDrawerOpen && ! routingViewOpen);
    voiceDrawerBtn.getProperties().set ("chickletLedOn", voiceDrawerOpen || proc.hasActiveGlobalZoneBEffects());
    voiceDrawerBtn.repaint();

    applyDynamicWindowLimits (true);
    resized();
    layoutTaps();
    repaint();
}

int MegaDelayEditor::getTopBarHeight() const noexcept
{
    return (getWidth() > 0 && getWidth() < 1050) ? 104 : 76;
}

int MegaDelayEditor::getVoiceDrawerHeight() const noexcept
{
    return (getWidth() > 0 && getWidth() < 924) ? 180 : 146;
}

void MegaDelayEditor::onTapFxExpansionChanged()
{
    applyDynamicWindowLimits (true);
    resized();
    layoutTaps();
}

void MegaDelayEditor::applyDynamicWindowLimits (bool snapToIdealSize)
{
    if (updatingWindowLimits)
        return;

    const juce::ScopedValueSetter<bool> guard (updatingWindowLimits, true);
    const int activeTaps = proc.getActiveTapCount();
    lastDisplayedTaps = activeTaps;

    const int prevW = getWidth();
    const int prevH = getHeight();

    if (rigViewOpen)
    {
        const int minW = 940;
        const int maxW = 1480;
        const int minH = 420;
        const int maxH = 540;

        setResizeLimits (minW, minH, maxW, maxH);

        const int targetW = juce::jlimit (minW, maxW, prevW >= minW ? juce::jmin (prevW, 1180) : 1080);
        const int idealH = 446;
        const int targetH = snapToIdealSize ? idealH : juce::jlimit (minH, maxH, prevH >= minH ? prevH : idealH);
        setSize (targetW, targetH);
        return;
    }

    if (routingViewOpen)
    {
        const int minW = 980;
        const int maxW = 1920;
        const int minH = 520;
        const int maxH = 1100;

        setResizeLimits (minW, minH, maxW, maxH);

        const int targetW = juce::jlimit (minW, maxW, prevW >= minW ? prevW : 1240);
        const int idealH = juce::jlimit (minH, 760, 560 + juce::jmax (0, activeTaps - 6) * 14);
        const int targetH = snapToIdealSize ? juce::jmax (prevH, idealH)
                                            : juce::jlimit (minH, maxH, prevH >= minH ? prevH : idealH);
        setSize (targetW, targetH);
        return;
    }

    constexpr int gap = 4;
    const int drawerExtraH = voiceDrawerOpen ? (getVoiceDrawerHeight() + 8) : 0;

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

        const int minW = 1064;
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

        panicBtn.setBounds (row1.removeFromRight (46).withSizeKeepingCentre (46, 28));
        row1.removeFromRight (3);
        limiterLed.setBounds (row1.removeFromRight (35).withSizeKeepingCentre (35, 28));
        row1.removeFromRight (8);

        row1.removeFromLeft (4);
        auto brandCol = row1.removeFromLeft (132);
        brandBadge.setBounds (brandCol);
        row1.removeFromLeft (20);

        const int sliderW = juce::jmax (74, (row1.getWidth() - 12) / 3);
        auto timeCol = row1.removeFromLeft (sliderW);
        timeLabel.setBounds (timeCol.removeFromTop (15));
        timeSlider.setBounds (timeCol.removeFromTop (24));
        row1.removeFromLeft (6);

        auto fbCol = row1.removeFromLeft (sliderW);
        feedbackLabel.setBounds (fbCol.removeFromTop (15));
        feedbackSlider.setBounds (fbCol.removeFromTop (24));
        row1.removeFromLeft (6);

        auto mixCol = row1;
        mixLabel.setBounds (mixCol.removeFromTop (15));
        mixSlider.setBounds (mixCol.removeFromTop (24));

        scanBtn.setBounds (row2.removeFromRight (54).withSizeKeepingCentre (54, 28));
        row2.removeFromRight (4);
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
        voiceDrawerBtn.setBounds (row2.removeFromLeft (42).withSizeKeepingCentre (42, 28));
        row2.removeFromLeft (3);
        layoutToggleBtn.setBounds (row2.removeFromLeft (28).withSizeKeepingCentre (28, 28));
    }
    else
    {
        panicBtn.setBounds (topBar.removeFromRight (46).withSizeKeepingCentre (46, 30));
        topBar.removeFromRight (4);
        limiterLed.setBounds (topBar.removeFromRight (35).withSizeKeepingCentre (35, 30));
        topBar.removeFromRight (4);
        scanBtn.setBounds (topBar.removeFromRight (54).withSizeKeepingCentre (54, 30));
        topBar.removeFromRight (4);
        presetBtn.setBounds (topBar.removeFromRight (46).withSizeKeepingCentre (46, 30));
        topBar.removeFromRight (5);

        topBar.removeFromLeft (4);
        auto brandCol = topBar.removeFromLeft (134);
        brandBadge.setBounds (brandCol);
        topBar.removeFromLeft (24);

        // Exact sum of fixed buttons & gaps after sliders = 424 px (leaves 240 px across 3 sliders at minW=1064, 416 px at 1240)
        constexpr int kFixedButtonsW = 6 + 6 + 6 + 54 + 3 + 50 + 3 + 42 + 4 + 42 + 2 + 34 + 6 + (21 + 44 + 21) + 4 + 42 + 4 + 28 + 2;
        const int flexAvail = juce::jmax (236, topBar.getWidth() - kFixedButtonsW);
        const int timeW = juce::jlimit (88, 184, (flexAvail * 38) / 100);
        const int fbW   = juce::jlimit (74, 160, (flexAvail * 31) / 100);
        const int mixW  = juce::jlimit (74, 154, flexAvail - timeW - fbW);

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
        serialModeBtn.setBounds (topBar.removeFromLeft (54).withSizeKeepingCentre (54, 30));
        topBar.removeFromLeft (3);
        killDryBtn.setBounds (topBar.removeFromLeft (50).withSizeKeepingCentre (50, 30));
        topBar.removeFromLeft (3);
        trailsBtn.setBounds (topBar.removeFromLeft (42).withSizeKeepingCentre (42, 30));
        topBar.removeFromLeft (4);
        fbTapLabel.setBounds (topBar.removeFromLeft (42).withSizeKeepingCentre (42, 26));
        topBar.removeFromLeft (2);
        fbSourceBtn.setBounds (topBar.removeFromLeft (34).withSizeKeepingCentre (34, 30));

        topBar.removeFromLeft (6);
        removeTapBtn.setBounds (topBar.removeFromLeft (21).withSizeKeepingCentre (21, 28));
        tapCountLabel.setBounds (topBar.removeFromLeft (44).withSizeKeepingCentre (44, 28));
        addTapBtn.setBounds (topBar.removeFromLeft (21).withSizeKeepingCentre (21, 28));

        topBar.removeFromLeft (4);
        voiceDrawerBtn.setBounds (topBar.removeFromLeft (42).withSizeKeepingCentre (42, 30));
        topBar.removeFromLeft (4);
        layoutToggleBtn.setBounds (topBar.removeFromLeft (28).withSizeKeepingCentre (28, 30));
    }

    area.removeFromTop (8);
    if (rigViewOpen)
    {
        voiceDrawer.setVisible (false);
        routingDiagram.setVisible (false);
        timeline.setVisible (false);
        tapViewport.setVisible (false);
        rigFaceplate.setVisible (true);
        rigFaceplate.setBounds (area);
        return;
    }

    rigFaceplate.setVisible (false);
    if (routingViewOpen)
    {
        voiceDrawer.setVisible (false);
        routingDiagram.setBounds (area);
        return;
    }

    if (voiceDrawerOpen)
    {
        voiceDrawer.setVisible (true);
        voiceDrawer.setBounds (area.removeFromTop (getVoiceDrawerHeight()));
        area.removeFromTop (8);
    }
    else
    {
        voiceDrawer.setVisible (false);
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
        const int minContentH = numFxExpanded > 0 ? 492 : 356;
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
    const bool allSerial = proc.areAllActiveTapsSerial();
    const bool prevLed = static_cast<bool> (serialModeBtn.getProperties()["chickletLedOn"]);
    serialModeBtn.setButtonText (allSerial ? "Serial" : "Parallel");
    if (prevLed != allSerial)
    {
        serialModeBtn.getProperties().set ("chickletLedOn", allSerial);
        serialModeBtn.repaint();
    }

    const bool fbAll = proc.isFeedbackAllTaps();
    const bool prevFbLed = static_cast<bool> (fbSourceBtn.getProperties()["chickletLedOn"]);
    fbSourceBtn.setButtonText (fbAll ? "All" : "Last");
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

    if (voiceDrawerOpen)
        voiceDrawer.refreshMacroMapState();

    const bool voiceLit = voiceDrawerOpen || proc.hasActiveGlobalZoneBEffects();
    if (static_cast<bool> (voiceDrawerBtn.getProperties()["chickletLedOn"]) != voiceLit)
    {
        voiceDrawerBtn.getProperties().set ("chickletLedOn", voiceLit);
        voiceDrawerBtn.repaint();
    }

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
    tapCountLabel.setText (juce::String (activeTaps) + " Taps", juce::dontSendNotification);
    removeTapBtn.setEnabled (activeTaps > kMinTaps);
    addTapBtn.setEnabled (activeTaps < kMaxTaps);
    scanBtn.setButtonText (proc.isAutoScanning() ? "Plugins..." : "Plugins");

    if (activeTaps != lastDisplayedTaps)
    {
        for (int i = activeTaps; i < kNumTaps; ++i)
            closeHostWindow (i);
        applyDynamicWindowLimits (true);
        layoutTaps();
    }

    limiterLed.updateGainReduction (proc.consumeGainReductionDb());
    if (rigViewOpen)
    {
        rigFaceplate.tickAnimation();
    }
    else if (routingViewOpen)
    {
        const bool animating = routingDiagram.advancePlayhead (1.0f / 30.0f);
        routingDiagram.refreshIfNeeded (animating);
    }
    else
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

void MegaDelayEditor::refreshAfterPresetLoaded()
{
    presetBtn.getProperties().set ("chickletLedOn", proc.getCurrentProgram() > 0 || proc.isUserPresetActive() || proc.hasActiveRig());
    presetBtn.repaint();
    if (voiceDrawerOpen)
        voiceDrawer.refreshMacroMapState();
    rigFaceplate.syncFromProcessor();
    applyDynamicWindowLimits (true);
    resized();
    layoutTaps();
    timeline.refresh();
    routingDiagram.refresh();
    repaint();
}

void MegaDelayEditor::showSavePresetCallout()
{
    juce::Component::SafePointer<MegaDelayEditor> safeEd (this);
    auto saver = std::make_unique<PresetSaveCallout> (proc, [safeEd]
    {
        if (safeEd != nullptr)
            safeEd->refreshAfterPresetLoaded();
    });

    const auto target = presetBtn.isShowing()
                            ? getLocalArea (&presetBtn, presetBtn.getLocalBounds())
                            : juce::Rectangle<int> (getWidth() - 120, 24, 46, 28);
    auto& box = juce::CallOutBox::launchAsynchronously (std::move (saver), target, this);
    box.setDismissalMouseClicksAreAlwaysConsumed (true);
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
    const int activeRig = proc.getActiveRigIndex();
    const bool userActive = proc.isUserPresetActive();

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
    menu.addItem (3500, "Rig View (Stompbox)", true, rigViewOpen);
    menu.addItem (3501, "Lock Time / Mix / Taps", true, proc.isPresetLockCoreEnabled());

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

    juce::Component::SafePointer<MegaDelayEditor> safeEd (this);
    auto opts = juce::PopupMenu::Options().withTargetComponent (&presetBtn);
    menu.showMenuAsync (opts, [safeEd, count, userFiles, activeUserFile] (int chosenId)
    {
        if (safeEd == nullptr || chosenId <= 0)
            return;

        if (chosenId >= 3000 && chosenId < 3000 + safeEd->proc.getNumPedalRigs())
        {
            safeEd->closeAllHostWindows();
            safeEd->proc.loadPedalRig (chosenId - 3000);
            safeEd->refreshAfterPresetLoaded();
            return;
        }

        if (chosenId == 3500)
        {
            safeEd->toggleRigView();
            return;
        }

        if (chosenId == 3501)
        {
            safeEd->proc.setPresetLockCore (! safeEd->proc.isPresetLockCoreEnabled());
            safeEd->rigFaceplate.syncFromProcessor();
            return;
        }

        if (chosenId >= 1 && chosenId <= count)
        {
            safeEd->closeAllHostWindows();
            safeEd->proc.setCurrentProgram (chosenId - 1);
            if (safeEd->rigViewOpen)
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
        }
    });
}

namespace
{
class PluginManagerComponent : public juce::Component,
                               private juce::ListBoxModel,
                               private juce::ChangeListener,
                               private juce::Timer
{
public:
    explicit PluginManagerComponent (MegaDelayProcessor& processor)
        : proc (processor)
    {
        filterBox.setMultiLine (false);
        filterBox.setReturnKeyStartsNewLine (false);
        filterBox.setScrollbarsShown (false);
        filterBox.setWantsKeyboardFocus (true);
        filterBox.setFont (juce::FontOptions ("Google Sans", 12.0f, juce::Font::plain));
        filterBox.setIndents (6, 5);
        filterBox.setBorder (juce::BorderSize<int> (1));
        filterBox.setColour (juce::TextEditor::backgroundColourId, juce::Colour (kBgVfdScreen));
        filterBox.setColour (juce::TextEditor::textColourId, juce::Colour (kAccentGreen));
        filterBox.setColour (juce::TextEditor::highlightColourId, juce::Colour (0x4474c69d));
        filterBox.setColour (juce::TextEditor::highlightedTextColourId, juce::Colour (0xffffffff));
        filterBox.setColour (juce::TextEditor::outlineColourId, juce::Colour (kVfdBezel));
        filterBox.setColour (juce::TextEditor::focusedOutlineColourId, juce::Colour (kAccentGreen));
        filterBox.setTextToShowWhenEmpty ("Type to filter scanned plugins...", juce::Colour (kTextMuted));
        filterBox.setTooltip ("Filter scanned plugins");
        filterBox.onTextChange = [this] { refreshList(); };
        filterBox.onNavigationKey = [this] (const juce::KeyPress& key) -> bool
        {
            if (key == juce::KeyPress::downKey)
            {
                if (! rows.isEmpty())
                    listBox.selectRow (juce::jlimit (0, rows.size() - 1, listBox.getSelectedRow() + 1));
                return true;
            }
            if (key == juce::KeyPress::upKey)
            {
                if (! rows.isEmpty())
                    listBox.selectRow (juce::jlimit (0, rows.size() - 1, listBox.getSelectedRow() - 1));
                return true;
            }
            return false;
        };
        addAndMakeVisible (filterBox);

        configureActionButton (checkAllBtn);
        checkAllBtn.setTooltip ("Enable shown plugins");
        checkAllBtn.onClick = [this]
        {
            for (const auto& d : rows)
                proc.setPluginEnabledForLoad (d, true);
            updateStatusText();
            listBox.repaint();
        };
        addAndMakeVisible (checkAllBtn);

        configureActionButton (uncheckAllBtn);
        uncheckAllBtn.setTooltip ("Disable shown plugins");
        uncheckAllBtn.onClick = [this]
        {
            for (const auto& d : rows)
                proc.setPluginEnabledForLoad (d, false);
            updateStatusText();
            listBox.repaint();
        };
        addAndMakeVisible (uncheckAllBtn);

        configureActionButton (scanFoldersBtn);
        scanFoldersBtn.setTooltip ("Scan standard folders");
        scanFoldersBtn.onClick = [this]
        {
            if (activeScanner != nullptr)
                stopManualScan ("Scan stopped");
            else
                startManualScan();
        };
        addAndMakeVisible (scanFoldersBtn);

        configureActionButton (addFileBtn);
        addFileBtn.setTooltip ("Add plugin file");
        addFileBtn.onClick = [this] { browseAndAddPluginFile(); };
        addAndMakeVisible (addFileBtn);

        listBox.setModel (this);
        listBox.setRowHeight (28);
        listBox.setColour (juce::ListBox::backgroundColourId, juce::Colour (kBgVfdScreen));
        listBox.setColour (juce::ListBox::outlineColourId, juce::Colour (kBorderHair));
        listBox.setOutlineThickness (1);
        addAndMakeVisible (listBox);

        configureSmallLabel (statusLabel, juce::Justification::centredLeft, 11.0f, juce::Colour (kTextSecond));
        addAndMakeVisible (statusLabel);

        proc.getKnownPlugins().addChangeListener (this);
        setSize (740, 500);
        refreshList();

        juce::Component::SafePointer<juce::TextEditor> safeFilter (&filterBox);
        juce::MessageManager::callAsync ([safeFilter]
        {
            if (safeFilter != nullptr && safeFilter->isShowing())
                safeFilter->grabKeyboardFocus();
        });
    }

    ~PluginManagerComponent() override
    {
        stopTimer();
        activeScanner.reset();
        proc.getKnownPlugins().removeChangeListener (this);
        listBox.setModel (nullptr);
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (juce::Colour (kBgSurface));

        // Column header bar above listBox
        const auto lb = listBox.getBounds();
        const juce::Rectangle<int> header (lb.getX(), lb.getY() - 22, lb.getWidth(), 20);
        g.setColour (juce::Colour (kBgControl));
        g.fillRoundedRectangle (header.toFloat(), 1.5f);
        g.setFont (juce::FontOptions ("Google Sans", 10.5f, juce::Font::bold));
        g.setColour (juce::Colour (kTextSecond));

        const int w = header.getWidth();
        const int nameW = (w - 134) * 52 / 100;
        const int mfgW = (w - 134) * 32 / 100;
        g.drawText ("ON", header.getX() + 6, header.getY(), 28, header.getHeight(), juce::Justification::centred, false);
        g.drawText ("PLUGIN", header.getX() + 38, header.getY(), nameW, header.getHeight(), juce::Justification::centredLeft, false);
        g.drawText ("MANUFACTURER", header.getX() + 38 + nameW, header.getY(), mfgW, header.getHeight(), juce::Justification::centredLeft, false);
        g.drawText ("CATEGORY", header.getX() + 38 + nameW + mfgW, header.getY(), w - 134 - nameW - mfgW, header.getHeight(), juce::Justification::centredLeft, false);
        g.drawText ("FORMAT", header.getRight() - 88, header.getY(), 80, header.getHeight(), juce::Justification::centredRight, false);
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (12);
        auto top = r.removeFromTop (30);

        addFileBtn.setBounds (top.removeFromRight (84));
        top.removeFromRight (6);
        scanFoldersBtn.setBounds (top.removeFromRight (104));
        top.removeFromRight (6);
        uncheckAllBtn.setBounds (top.removeFromRight (52));
        top.removeFromRight (4);
        checkAllBtn.setBounds (top.removeFromRight (46));
        top.removeFromRight (8);
        filterBox.setBounds (top);

        auto bottom = r.removeFromBottom (20);
        statusLabel.setBounds (bottom);

        r.removeFromTop (28); // leaves space for painted column header
        r.removeFromBottom (6);
        listBox.setBounds (r);
    }

    int getNumRows() override
    {
        return rows.size();
    }

    void paintListBoxItem (int rowNumber, juce::Graphics& g, int width, int height, bool rowIsSelected) override
    {
        if (! juce::isPositiveAndBelow (rowNumber, rows.size()))
            return;

        const auto& desc = rows.getReference (rowNumber);
        const bool enabled = proc.isPluginEnabledForLoad (desc);

        if (rowIsSelected)
        {
            g.setColour (juce::Colour (0x2474c69d));
            g.fillRect (0, 0, width, height);
        }
        else if (rowNumber % 2 == 1)
        {
            g.setColour (juce::Colour (0x10ffffff));
            g.fillRect (0, 0, width, height);
        }

        // Hardware check toggle box (left 34 px zone)
        const juce::Rectangle<float> cb (11.0f, static_cast<float> (height) * 0.5f - 7.5f, 15.0f, 15.0f);
        g.setColour (enabled ? juce::Colour (kAccentGreen) : juce::Colour (kBgControl));
        g.fillRoundedRectangle (cb, 2.0f);
        g.setColour (enabled ? juce::Colour (kAccentGreen) : juce::Colour (kVfdBezel));
        g.drawRoundedRectangle (cb.reduced (0.5f), 2.0f, 1.0f);

        if (enabled)
        {
            juce::Path tick;
            tick.startNewSubPath (cb.getX() + 3.4f, cb.getCentreY() + 0.3f);
            tick.lineTo (cb.getX() + 6.4f, cb.getBottom() - 3.6f);
            tick.lineTo (cb.getRight() - 3.0f, cb.getY() + 3.6f);
            g.setColour (juce::Colour (kAccentInk));
            g.strokePath (tick, juce::PathStrokeType (2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }

        const float alpha = enabled ? 1.0f : 0.52f;
        const int nameW = (width - 134) * 52 / 100;
        const int mfgW = (width - 134) * 32 / 100;

        g.setFont (juce::FontOptions ("Google Sans", 11.5f, juce::Font::bold));
        g.setColour (juce::Colour (kTextPrimary).withAlpha (alpha));
        g.drawFittedText (desc.name, 38, 0, nameW - 6, height, juce::Justification::centredLeft, 1, 1.0f);

        g.setFont (juce::FontOptions ("Google Sans", 11.0f, juce::Font::plain));
        g.setColour (juce::Colour (kTextSecond).withAlpha (alpha));
        g.drawFittedText (desc.manufacturerName, 38 + nameW, 0, mfgW - 6, height, juce::Justification::centredLeft, 1, 1.0f);

        g.setColour (juce::Colour (kTextMuted).withAlpha (alpha));
        g.drawFittedText (desc.category, 38 + nameW + mfgW, 0, width - 134 - nameW - mfgW, height, juce::Justification::centredLeft, 1, 1.0f);

        const auto fmtShort = desc.pluginFormatName.containsIgnoreCase ("AudioUnit") ? juce::String ("AU")
                                                                                     : desc.pluginFormatName;
        g.setFont (juce::FontOptions ("Google Sans", 10.5f, juce::Font::bold));
        g.setColour (juce::Colour (kAccentGreen).withAlpha (alpha));
        g.drawText (fmtShort, width - 88, 0, 78, height, juce::Justification::centredRight, false);
    }

    void listBoxItemClicked (int row, const juce::MouseEvent& e) override
    {
        if (! juce::isPositiveAndBelow (row, rows.size()))
            return;

        // Clicking anywhere on the checkbox column (x < 40) or double-clicking toggles enabled state
        if (e.x <= 40 || e.getNumberOfClicks() >= 2)
        {
            const auto& desc = rows.getReference (row);
            proc.setPluginEnabledForLoad (desc, ! proc.isPluginEnabledForLoad (desc));
            updateStatusText();
            listBox.repaintRow (row);
        }
    }

    void returnKeyPressed (int lastRowSelected) override
    {
        if (juce::isPositiveAndBelow (lastRowSelected, rows.size()))
        {
            const auto& desc = rows.getReference (lastRowSelected);
            proc.setPluginEnabledForLoad (desc, ! proc.isPluginEnabledForLoad (desc));
            updateStatusText();
            listBox.repaintRow (lastRowSelected);
        }
    }

private:
    void changeListenerCallback (juce::ChangeBroadcaster*) override
    {
        refreshList();
    }

    void refreshList()
    {
        const int prevSelected = listBox.getSelectedRow();
        rows = proc.getFilteredKnownPlugins (filterBox.getText(), false);
        listBox.updateContent();
        if (! rows.isEmpty())
            listBox.selectRow (juce::jlimit (0, rows.size() - 1, prevSelected >= 0 ? prevSelected : 0));
        updateStatusText();
        listBox.repaint();
    }

    void updateStatusText()
    {
        if (activeScanner != nullptr)
            return;

        const auto all = proc.getFilteredKnownPlugins ({}, false);
        int enabledTotal = 0;
        for (const auto& d : all)
            if (proc.isPluginEnabledForLoad (d))
                ++enabledTotal;

        statusLabel.setText (juce::String (rows.size()) + " shown  |  "
                             + juce::String (enabledTotal) + " of " + juce::String (all.size()) + " enabled in Load menu",
                             juce::dontSendNotification);
    }

    void startManualScan()
    {
        formatsToScan.clear();
        formatScanIdx = 0;
        for (int i = 0; i < proc.getFormatManager().getNumFormats(); ++i)
            if (auto* fmt = proc.getFormatManager().getFormat (i))
                if (fmt->canScanForPlugins())
                    formatsToScan.push_back (fmt);

        advanceManualScanFormat();
        if (activeScanner != nullptr)
        {
            scanFoldersBtn.setButtonText ("Stop Scan");
            startTimer (15);
        }
    }

    void advanceManualScanFormat()
    {
        activeScanner.reset();
        while (formatScanIdx < formatsToScan.size())
        {
            auto* fmt = formatsToScan[formatScanIdx++];
            auto paths = fmt->getDefaultLocationsToSearch();
            if (paths.getNumPaths() > 0)
            {
                activeScanner = std::make_unique<juce::PluginDirectoryScanner> (
                    proc.getKnownPlugins(), *fmt, paths, true, proc.getDeadMansPedalFile(), false);
                return;
            }
        }
    }

    void stopManualScan (const juce::String& finalMsg)
    {
        stopTimer();
        activeScanner.reset();
        scanFoldersBtn.setButtonText ("Scan Folders");
        proc.saveKnownPluginsCache();
        refreshList();
        if (finalMsg.isNotEmpty())
            statusLabel.setText (finalMsg + "  |  " + statusLabel.getText(), juce::dontSendNotification);
    }

    void timerCallback() override
    {
        if (activeScanner == nullptr)
        {
            stopManualScan ("Scan complete");
            return;
        }

        const auto nextFile = activeScanner->getNextPluginFileThatWillBeScanned();
        if (nextFile.containsIgnoreCase ("MegaDelay"))
        {
            activeScanner->skipNextFile();
            return;
        }

        statusLabel.setText ("Scanning (" + juce::String (juce::roundToInt (activeScanner->getProgress() * 100.0f)) + "%): "
                             + juce::File (nextFile).getFileName(),
                             juce::dontSendNotification);

        juce::String scannedName;
        if (! activeScanner->scanNextFile (true, scannedName))
        {
            advanceManualScanFormat();
            if (activeScanner == nullptr)
                stopManualScan ("Scan complete");
        }
    }

    void browseAndAddPluginFile()
    {
        fileChooser = std::make_unique<juce::FileChooser> (
            "Select VST3 or AudioUnit Plugin",
            juce::File(),
            "*.vst3;*.component");

        juce::Component::SafePointer<PluginManagerComponent> safeThis (this);
        fileChooser->launchAsync (juce::FileBrowserComponent::openMode
                                  | juce::FileBrowserComponent::canSelectFiles
                                  | juce::FileBrowserComponent::canSelectDirectories,
                                  [safeThis] (const juce::FileChooser& chooser)
        {
            if (safeThis == nullptr)
                return;

            const auto f = chooser.getResult();
            safeThis->fileChooser.reset();
            if (! f.exists())
                return;

            juce::OwnedArray<juce::PluginDescription> found;
            safeThis->proc.getKnownPlugins().scanAndAddDragAndDroppedFiles (
                safeThis->proc.getFormatManager(),
                juce::StringArray { f.getFullPathName() },
                found);
            for (auto* d : found)
                if (d != nullptr)
                    safeThis->proc.setPluginEnabledForLoad (*d, true);

            safeThis->proc.saveKnownPluginsCache();
            safeThis->refreshList();
        });
    }

    MegaDelayProcessor& proc;
    QuickFilterSearchBox filterBox { "ScannerFilterBox" };
    juce::TextButton checkAllBtn { "All" };
    juce::TextButton uncheckAllBtn { "None" };
    juce::TextButton scanFoldersBtn { "Scan Folders" };
    juce::TextButton addFileBtn { "Add File..." };
    juce::ListBox listBox { "ScannerPluginList" };
    juce::Label statusLabel { {}, "" };
    juce::Array<juce::PluginDescription> rows;

    std::vector<juce::AudioPluginFormat*> formatsToScan;
    size_t formatScanIdx = 0;
    std::unique_ptr<juce::PluginDirectoryScanner> activeScanner;
    std::unique_ptr<juce::FileChooser> fileChooser;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PluginManagerComponent)
};
} // namespace

void MegaDelayEditor::openScannerDialog()
{
    if (scannerWindow != nullptr)
    {
        scannerWindow->toFront (true);
        return;
    }

    auto managerComp = std::make_unique<PluginManagerComponent> (proc);
    managerComp->setLookAndFeel (&lookAndFeel);

    juce::DialogWindow::LaunchOptions opts;
    opts.dialogTitle = "Plugins (VST3 / AU)";
    opts.dialogBackgroundColour = juce::Colour (kBgSurface);
    opts.content.setOwned (managerComp.release());
    opts.componentToCentreAround = this;
    opts.associatedComponent = this;
    opts.escapeKeyTriggersCloseButton = true;
    opts.useNativeTitleBar = true;
    opts.resizable = true;

    scannerWindow = opts.launchAsync();
    if (scannerWindow != nullptr)
        scannerWindow->setResizeLimits (480, 320, 2000, 1400);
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
