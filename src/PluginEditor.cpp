#include "PluginEditor.h"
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
    const float fontSize = juce::jmin (11.5f, static_cast<float> (availH) * 0.58f);
    g.setFont (juce::FontOptions ("Google Sans", fontSize, juce::Font::plain));

    const auto textCol = button.findColour (ledOn ? juce::TextButton::textColourOnId
                                                  : juce::TextButton::textColourOffId)
                             .withMultipliedAlpha (button.isEnabled() ? 1.0f : 0.45f);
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
    const auto b = getLocalBounds().toFloat();
    if (b.isEmpty())
        return;

    const float scale = juce::jmin (b.getWidth() / 340.0f, b.getHeight() / 80.5f);
    const float renderedH = 80.5f * scale;
    const float topY = (b.getHeight() - renderedH) * 0.5f;
    const int labelBottom = juce::roundToInt (topY + renderedH) + 1;
    const int labelW = juce::jmax (56, juce::roundToInt (226.0f * scale));
    buildTimeLabel.setBounds (0, labelBottom - 13, labelW, 13);
}

void MegaDelayEditor::BrandBadge::mouseUp (const juce::MouseEvent& e)
{
    if (getLocalBounds().toFloat().contains (e.position) && onClick != nullptr)
        onClick();
}

void MegaDelayEditor::BrandBadge::paint (juce::Graphics& g)
{
    if (badgeSvg != nullptr)
        badgeSvg->drawWithin (g, getLocalBounds().toFloat(), juce::RectanglePlacement::xLeft | juce::RectanglePlacement::yMid, 1.0f);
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
juce::String formatStripRam (size_t bytes, bool compact)
{
    if (bytes < 102400u)
    {
        const int kb = juce::jmax (1, static_cast<int> ((bytes + 512u) / 1024u));
        return juce::String (kb) + (compact ? "K" : " KB");
    }

    const double mb = static_cast<double> (bytes) / (1024.0 * 1024.0);
    const int dec = (mb < 10.0 && ! compact) ? 2 : 1;
    return juce::String (mb, dec) + (compact ? "M" : " MB");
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

void MegaDelayEditor::TapResourceMeter::updateMetrics (int tapIndex, float newCpuPct, size_t newRamBytes)
{
    const float clampedCpu = juce::jlimit (0.0f, 999.0f, newCpuPct);
    const bool changed = (std::abs (clampedCpu - cpuPct) >= 0.05f) || (newRamBytes != ramUsed);
    cpuPct = clampedCpu;
    ramUsed = newRamBytes;

    setTooltip ("Tap " + juce::String (tapIndex + 1).paddedLeft ('0', 2)
                + " - CPU: " + juce::String (cpuPct, 1) + "%, RAM: " + formatStripRam (ramUsed, false));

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
    g.setColour (juce::Colour (kVfdBezel));
    g.drawRoundedRectangle (b.reduced (0.5f), 1.5f, 1.0f);

    const bool showTags = b.getWidth() >= 70.0f;
    const bool wide = b.getWidth() >= 96.0f;
    auto inner = b.reduced (3.0f, 2.0f);
    auto topRow = inner.removeFromTop (inner.getHeight() * 0.5f);
    auto botRow = inner;

    auto drawMeterRow = [&] (juce::Rectangle<float> row, const char* tag, float normFill, const juce::String& valText, bool warnHigh)
    {
        if (showTags)
        {
            const auto tagRect = row.removeFromLeft (wide ? 22.0f : 18.0f);
            g.setFont (juce::FontOptions ("Google Sans", wide ? 7.5f : 7.0f, juce::Font::bold));
            g.setColour (juce::Colour (kTextMuted));
            g.drawText (tag, tagRect, juce::Justification::centredLeft, false);
        }

        const int segs = wide ? 5 : 3;
        const float barAreaW = wide ? 24.0f : 12.0f;
        auto barArea = row.removeFromLeft (barAreaW).reduced (0.0f, 1.8f);
        const float gap = 1.2f;
        const float segW = juce::jmax (2.0f, (barArea.getWidth() - gap * static_cast<float> (segs - 1)) / static_cast<float> (segs));
        const int litCount = juce::roundToInt (juce::jlimit (0.0f, 1.0f, normFill) * static_cast<float> (segs));

        for (int s = 0; s < segs; ++s)
        {
            const float sx = barArea.getX() + static_cast<float> (s) * (segW + gap);
            const bool lit = s < litCount;
            const auto col = (warnHigh && s == segs - 1) ? juce::Colour (kSoloAmber) : juce::Colour (kAccentGreen);
            g.setColour (lit ? col : juce::Colour (0xff121916));
            g.fillRect (sx, barArea.getY(), segW, juce::jmax (2.5f, barArea.getHeight()));
        }

        row.removeFromLeft (2.0f);
        g.setFont (juce::FontOptions ("Google Sans", 8.0f, juce::Font::bold));
        g.setColour (juce::Colour (0xffffffff));
        g.drawFittedText (valText, row.toNearestInt(), juce::Justification::centredRight, 1, 1.0f);
    };

    const float cpuNorm = juce::jlimit (0.0f, 1.0f, cpuPct / 10.0f);
    const double ramMb = static_cast<double> (ramUsed) / (1024.0 * 1024.0);
    const float ramNorm = (ramUsed > 0)
                              ? juce::jlimit (0.08f, 1.0f, static_cast<float> (std::log10 (juce::jmax (0.02, ramMb * 16.0)) / 3.0))
                              : 0.0f;

    drawMeterRow (topRow, "CPU", cpuNorm, juce::String (cpuPct, 1) + "%", cpuPct >= 7.5f);
    drawMeterRow (botRow, "RAM", ramNorm, formatStripRam (ramUsed, ! wide), false);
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

    resourceMeter.updateMetrics (index, 0.0f, proc.getTapMemoryBytes (index));
    addAndMakeVisible (resourceMeter);

    configureToggleTextButton (sleepBtn);
    sleepBtn.setTooltip ("AutoSleep: suspends hosted plugin processing after 500 ms below -80 dB");
    addAndMakeVisible (sleepBtn);
    sleepAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (apvts, paramId ("autoSleep"), sleepBtn);

    if (index == 0)
    {
        configureActionButton (sourceBtn);
        sourceBtn.setButtonText ("IN");
        sourceBtn.setEnabled (false);
        sourceBtn.setTooltip ("Tap 1 reads directly from the input delay buffer");
    }
    else
    {
        configureToggleTextButton (sourceBtn);
        sourceBtn.setTooltip ("Tap routing: Parallel (P) from dry clock or Serial (S) from Tap " + juce::String (index));
        sourceBtn.onClick = [this]
        {
            const bool makeSerial = sourceBtn.getToggleState();
            proc.setTapSerialBlendParam (index, makeSerial ? 1.0f : 0.0f);
            sourceBtn.setButtonText (makeSerial ? "S" : "P");
        };
    }
    addAndMakeVisible (sourceBtn);

    for (int i = 0; i < kNumSubdivs; ++i)
        subdivBox.addItem (kSubdivTable[static_cast<size_t> (i)].label, i + 1);
    subdivBox.setColour (juce::ComboBox::backgroundColourId, juce::Colour (kBgVfdScreen));
    subdivBox.setColour (juce::ComboBox::textColourId, juce::Colour (kAccentGreen));
    subdivBox.setColour (juce::ComboBox::outlineColourId, juce::Colour (kVfdBezel));
    subdivBox.setTooltip ("Tap delay multiplier relative to Base Delay Time");
    addAndMakeVisible (subdivBox);
    subdivAtt = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (apvts, paramId ("subdiv"), subdivBox);

    configureVfdLabel (delayReadoutLabel, juce::Justification::centredRight, 11.0f);
    addAndMakeVisible (delayReadoutLabel);

    configureSmallLabel (pluginNameLabel, juce::Justification::centred, 11.0f, juce::Colour (kTextMuted));
    pluginNameLabel.setVisible (false);

    configureActionButton (loadBtn);
    loadBtn.setTooltip ("Load a VST3 or AudioUnit plugin on Tap " + juce::String (index + 1));
    loadBtn.onClick = [this] { showLoadMenu(); };
    addAndMakeVisible (loadBtn);

    configureActionButton (clearBtn);
    clearBtn.setTooltip ("Unload the hosted plugin from Tap " + juce::String (index + 1));
    clearBtn.onClick = [this]
    {
        editor.closeHostWindow (index);
        proc.clearPluginOnTap (index);
        refreshDynamicState (false);
    };
    addAndMakeVisible (clearBtn);

    configureToggleTextButton (guiBtn);
    guiBtn.setClickingTogglesState (false);
    guiBtn.setTooltip ("Show or hide the hosted plugin editor window");
    guiBtn.onClick = [this]
    {
        if (editor.hostWindows[static_cast<size_t> (index)] != nullptr)
            editor.closeHostWindow (index);
        else
            editor.openHostWindow (index);
    };
    addAndMakeVisible (guiBtn);

    configureToggleTextButton (bypassBtn, juce::Colour (kSoloAmber), juce::Colour (kAccentInk));
    bypassBtn.setTooltip ("Click-free bypass of the hosted plugin on Tap " + juce::String (index + 1));
    addAndMakeVisible (bypassBtn);
    bypassAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (apvts, paramId ("bypass"), bypassBtn);

    configureToggleTextButton (phaseBtn);
    phaseBtn.setTooltip ("Invert polarity (180 degrees) on Tap " + juce::String (index + 1));
    addAndMakeVisible (phaseBtn);
    phaseAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (apvts, paramId ("phase"), phaseBtn);

    configureToggleTextButton (muteBtn, juce::Colour (kDangerRed), juce::Colour (kTextPrimary));
    muteBtn.setTooltip ("Mute Tap " + juce::String (index + 1));
    addAndMakeVisible (muteBtn);
    muteAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (apvts, paramId ("mute"), muteBtn);

    configureToggleTextButton (soloBtn, juce::Colour (kSoloAmber), juce::Colour (kAccentInk));
    soloBtn.setTooltip ("Solo Tap " + juce::String (index + 1));
    addAndMakeVisible (soloBtn);
    soloAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (apvts, paramId ("solo"), soloBtn);

    configureSmallLabel (lpLabel, juce::Justification::centredLeft, 11.0f, juce::Colour (kTextSecond));
    addAndMakeVisible (lpLabel);
    configureLinearSlider (lpSlider, juce::Slider::LinearHorizontal, 44, 18);
    lpSlider.setTooltip ("Low-pass filter cutoff (20 Hz to 20 kHz)");
    addAndMakeVisible (lpSlider);
    lpAtt = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (apvts, paramId ("hiCut"), lpSlider);
    configureFreqSliderFormatting (lpSlider);
    lpSlider.updateText();

    configureSmallLabel (hpLabel, juce::Justification::centredLeft, 11.0f, juce::Colour (kTextSecond));
    addAndMakeVisible (hpLabel);
    configureLinearSlider (hpSlider, juce::Slider::LinearHorizontal, 44, 18);
    hpSlider.setTooltip ("High-pass filter cutoff (20 Hz to 20 kHz)");
    addAndMakeVisible (hpSlider);
    hpAtt = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (apvts, paramId ("loCut"), hpSlider);
    configureFreqSliderFormatting (hpSlider);
    hpSlider.updateText();

    configureSmallLabel (pnLabel, juce::Justification::centredLeft, 11.0f, juce::Colour (kTextSecond));
    addAndMakeVisible (pnLabel);
    configureLinearSlider (pnSlider, juce::Slider::LinearHorizontal, 44, 18);
    pnSlider.setTooltip ("Stereo pan (-1.0 Left to +1.0 Right)");
    addAndMakeVisible (pnSlider);
    pnAtt = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (apvts, paramId ("pan"), pnSlider);
    configurePanSliderFormatting (pnSlider);
    pnSlider.updateText();

    configureSmallLabel (gainLabel, juce::Justification::centredLeft, 11.0f, juce::Colour (kTextSecond));
    addAndMakeVisible (gainLabel);
    configureLinearSlider (gainSlider, juce::Slider::LinearHorizontal, 46, 18);
    gainSlider.setTooltip ("Tap output level in DB (-INF to +6.0 DB)");
    addAndMakeVisible (gainSlider);
    gainAtt = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (apvts, paramId ("gain"), gainSlider);
    configureDbGainSliderFormatting (gainSlider);
    gainSlider.updateText();

    setRowMode (true);
}

MegaDelayEditor::TapStrip::~TapStrip()
{
    cancelNameEdit();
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

void MegaDelayEditor::TapStrip::mouseDown (const juce::MouseEvent&)
{
    if (nameEditor != nullptr)
        commitNameEdit();
}

void MegaDelayEditor::TapStrip::mouseUp (const juce::MouseEvent& e)
{
    if (! e.mouseWasDraggedSinceMouseDown() && e.getNumberOfClicks() == 1)
    {
        const auto titleHit = titleLabel.getBounds().expanded (2).toFloat();
        if (titleHit.contains (e.position) || badgeBounds.expanded (2.0f).contains (e.position))
            beginNameEdit();
    }
}

void MegaDelayEditor::TapStrip::mouseDoubleClick (const juce::MouseEvent&)
{
    cancelNameEdit();
    editor.openTapGuiOrLoadMenu (index);
}

void MegaDelayEditor::TapStrip::setRowMode (bool isRowMode)
{
    rowMode = isRowMode;
    pluginNameLabel.setVisible (false);

    if (rowMode)
    {
        titleLabel.setJustificationType (juce::Justification::centredLeft);
        lpLabel.setJustificationType (juce::Justification::centredLeft);
        hpLabel.setJustificationType (juce::Justification::centredLeft);
        pnLabel.setJustificationType (juce::Justification::centredLeft);
        gainLabel.setJustificationType (juce::Justification::centredLeft);

        lpSlider.setSliderStyle (juce::Slider::LinearHorizontal);
        lpSlider.setTextBoxStyle (juce::Slider::TextBoxRight, false, 44, 18);
        hpSlider.setSliderStyle (juce::Slider::LinearHorizontal);
        hpSlider.setTextBoxStyle (juce::Slider::TextBoxRight, false, 44, 18);
        pnSlider.setSliderStyle (juce::Slider::LinearHorizontal);
        pnSlider.setTextBoxStyle (juce::Slider::TextBoxRight, false, 44, 18);
        gainSlider.setSliderStyle (juce::Slider::LinearHorizontal);
        gainSlider.setTextBoxStyle (juce::Slider::TextBoxRight, false, 46, 18);
        delayReadoutLabel.setJustificationType (juce::Justification::centredRight);
    }
    else
    {
        titleLabel.setJustificationType (juce::Justification::centredLeft);
        lpLabel.setJustificationType (juce::Justification::centred);
        hpLabel.setJustificationType (juce::Justification::centred);
        pnLabel.setJustificationType (juce::Justification::centred);
        gainLabel.setJustificationType (juce::Justification::centred);

        lpSlider.setSliderStyle (juce::Slider::LinearVertical);
        lpSlider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 48, 15);
        hpSlider.setSliderStyle (juce::Slider::LinearVertical);
        hpSlider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 48, 15);
        pnSlider.setSliderStyle (juce::Slider::LinearVertical);
        pnSlider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 48, 15);
        gainSlider.setSliderStyle (juce::Slider::LinearVertical);
        gainSlider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 48, 15);
        delayReadoutLabel.setJustificationType (juce::Justification::centred);
    }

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

    // Hardware 3mm status LED in dark recessed collar
    const bool activeLed = ! sleepingState && ! mutedState;
    drawHardwareLed (g, ledCentre, 4.6f, activeLed, juce::Colour (kAccentGreen), juce::Colour (0xff19231f));

    // Inverted silkscreen numbered block badge ("01" .. "16")
    const auto badgeCol = activeLed ? juce::Colour (kAccentGreen) : juce::Colour (kTextMuted);
    g.setColour (badgeCol);
    g.fillRoundedRectangle (badgeBounds, 1.5f);
    g.setFont (juce::FontOptions ("Google Sans", 10.5f, juce::Font::bold));
    g.setColour (juce::Colour (kAccentInk));
    g.drawText (juce::String (index + 1).paddedLeft ('0', 2), badgeBounds, juce::Justification::centred, false);

    // Silkscreened stage divider lines and signal-flow arrows ("▸" / "▾")
    if (rowMode)
    {
        const float cy = bounds.getCentreY();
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
    if (rowMode)
    {
        auto r = getLocalBounds().reduced (8, 5);
        const int extraFlex = juce::jmax (0, r.getWidth() - 1024);
        const float cy = static_cast<float> (getHeight()) * 0.5f;

        const auto ledSlot = r.removeFromLeft (10);
        ledCentre = { static_cast<float> (ledSlot.getCentreX()), cy };
        r.removeFromLeft (3);

        const auto badgeSlot = r.removeFromLeft (20);
        badgeBounds = badgeSlot.toFloat().withSizeKeepingCentre (20.0f, 16.0f);
        r.removeFromLeft (4);

        const int btnH = juce::jmin (24, r.getHeight());
        auto placeV = [btnH] (juce::Rectangle<int> slot) { return slot.withSizeKeepingCentre (slot.getWidth(), btnH); };

        const int titleW = 80 + juce::jmin (42, extraFlex / 4);
        titleLabel.setBounds (r.removeFromLeft (titleW));
        r.removeFromLeft (3);
        sleepBtn.setBounds (placeV (r.removeFromLeft (62)));
        r.removeFromLeft (3);
        sourceBtn.setBounds (placeV (r.removeFromLeft (22)));

        stageArrowPos[0] = static_cast<float> (r.removeFromLeft (6).getCentreX());

        subdivBox.setBounds (placeV (r.removeFromLeft (50)));
        r.removeFromLeft (3);
        delayReadoutLabel.setBounds (placeV (r.removeFromLeft (58)).withSizeKeepingCentre (58, 18));

        stageArrowPos[1] = static_cast<float> (r.removeFromLeft (6).getCentreX());

        loadBtn.setBounds (placeV (r.removeFromLeft (36)));
        r.removeFromLeft (2);
        clearBtn.setBounds (placeV (r.removeFromLeft (31)));
        r.removeFromLeft (2);
        guiBtn.setBounds (placeV (r.removeFromLeft (29)));
        r.removeFromLeft (2);
        bypassBtn.setBounds (placeV (r.removeFromLeft (30)));
        r.removeFromLeft (3);

        const int meterW = 72 + juce::jmin (14, extraFlex / 12);
        const int meterH = juce::jmin (26, r.getHeight());
        resourceMeter.setBounds (r.removeFromLeft (meterW).withSizeKeepingCentre (meterW, meterH));

        stageArrowPos[2] = static_cast<float> (r.removeFromLeft (6).getCentreX());

        phaseBtn.setBounds (placeV (r.removeFromLeft (22)));
        r.removeFromLeft (2);
        muteBtn.setBounds (placeV (r.removeFromLeft (21)));
        r.removeFromLeft (2);
        soloBtn.setBounds (placeV (r.removeFromLeft (21)));

        stageArrowPos[3] = static_cast<float> (r.removeFromLeft (6).getCentreX());

        // Split remaining horizontal width evenly across LPF, HPF, PAN, and DB linear faders
        constexpr int kLabelsAndGaps = 26 + 26 + 28 + 22 + 18;
        const int sliderTotal = juce::jmax (272, r.getWidth() - kLabelsAndGaps);
        const int sW = sliderTotal / 4;

        lpLabel.setBounds (r.removeFromLeft (26));
        lpSlider.setBounds (r.removeFromLeft (sW));
        r.removeFromLeft (6);

        hpLabel.setBounds (r.removeFromLeft (26));
        hpSlider.setBounds (r.removeFromLeft (sW));
        r.removeFromLeft (6);

        pnLabel.setBounds (r.removeFromLeft (28));
        pnSlider.setBounds (r.removeFromLeft (sW));
        r.removeFromLeft (6);

        gainLabel.setBounds (r.removeFromLeft (22));
        gainSlider.setBounds (r);

        updateNameEditorBounds();
        return;
    }

    auto r = getLocalBounds().reduced (8);

    auto header = r.removeFromTop (20);
    sleepBtn.setBounds (header.removeFromRight (60));
    const auto badgeSlot = header.removeFromLeft (22);
    badgeBounds = badgeSlot.toFloat().withSizeKeepingCentre (22.0f, 16.0f);
    header.removeFromLeft (4);
    const auto ledSlot = header.removeFromLeft (12);
    ledCentre = { static_cast<float> (ledSlot.getCentreX()), static_cast<float> (ledSlot.getCentreY()) };

    r.removeFromTop (3);
    titleLabel.setBounds (r.removeFromTop (16));

    stageArrowPos[0] = static_cast<float> (r.removeFromTop (7).getCentreY());

    auto subdivRow = r.removeFromTop (21);
    sourceBtn.setBounds (subdivRow.removeFromLeft (26));
    subdivRow.removeFromLeft (4);
    subdivBox.setBounds (subdivRow);

    r.removeFromTop (2);
    delayReadoutLabel.setBounds (r.removeFromTop (17));

    stageArrowPos[1] = static_cast<float> (r.removeFromTop (7).getCentreY());

    const int halfW = (r.getWidth() - 4) / 2;
    auto vstRow1 = r.removeFromTop (21);
    loadBtn.setBounds (vstRow1.removeFromLeft (halfW));
    vstRow1.removeFromLeft (4);
    clearBtn.setBounds (vstRow1);

    r.removeFromTop (2);
    auto vstRow2 = r.removeFromTop (21);
    guiBtn.setBounds (vstRow2.removeFromLeft (halfW));
    vstRow2.removeFromLeft (4);
    bypassBtn.setBounds (vstRow2);

    r.removeFromTop (3);
    resourceMeter.setBounds (r.removeFromTop (22));

    stageArrowPos[2] = static_cast<float> (r.removeFromTop (7).getCentreY());

    auto pmsRow = r.removeFromTop (21);
    const int thirdW = (pmsRow.getWidth() - 6) / 3;
    phaseBtn.setBounds (pmsRow.removeFromLeft (thirdW));
    pmsRow.removeFromLeft (3);
    muteBtn.setBounds (pmsRow.removeFromLeft (thirdW));
    pmsRow.removeFromLeft (3);
    soloBtn.setBounds (pmsRow);

    stageArrowPos[3] = static_cast<float> (r.removeFromTop (6).getCentreY());

    const int faderBankH = juce::jmax (104, r.getHeight());
    const int topBankH = (faderBankH - 6) / 2;

    auto bank1 = r.removeFromTop (topBankH);
    auto bank1Labels = bank1.removeFromTop (14);
    lpLabel.setBounds (bank1Labels.removeFromLeft (halfW));
    bank1Labels.removeFromLeft (4);
    hpLabel.setBounds (bank1Labels);
    lpSlider.setBounds (bank1.removeFromLeft (halfW));
    bank1.removeFromLeft (4);
    hpSlider.setBounds (bank1);

    r.removeFromTop (6);
    auto bank2Labels = r.removeFromTop (14);
    pnLabel.setBounds (bank2Labels.removeFromLeft (halfW));
    bank2Labels.removeFromLeft (4);
    gainLabel.setBounds (bank2Labels);
    pnSlider.setBounds (r.removeFromLeft (halfW));
    r.removeFromLeft (4);
    gainSlider.setBounds (r);

    updateNameEditorBounds();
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
        titleLabel.setTooltip ("Tap " + juce::String (index + 1).paddedLeft ('0', 2) + ": " + display + " (click to rename, double-click empty to Load)");
    }

    guiBtn.setEnabled (hasPlugin);
    guiBtn.setToggleState (guiWindowOpen, juce::dontSendNotification);
    clearBtn.setEnabled (hasPlugin);
    bypassBtn.setEnabled (hasPlugin);

    if (index > 0)
    {
        const bool isSerial = proc.getTapSerialBlend (index) >= 0.5f;
        sourceBtn.setToggleState (isSerial, juce::dontSendNotification);
        sourceBtn.setButtonText (isSerial ? "S" : "P");
    }
}

void MegaDelayEditor::TapStrip::showLoadMenu()
{
    if (editor.onShowLoadMenuForTest != nullptr)
    {
        editor.onShowLoadMenuForTest (index);
        return;
    }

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

    juce::PopupMenu::Options menuOpts;
    if (loadBtn.isShowing())
    {
        menuOpts = menuOpts.withTargetComponent (&loadBtn);
    }
    else
    {
        const auto pt = juce::Desktop::getInstance().getMainMouseSource().getScreenPosition().roundToInt();
        menuOpts = menuOpts.withTargetScreenArea (juce::Rectangle<int> (pt.x, pt.y, 2, 2));
    }

    menu.showMenuAsync (menuOpts,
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
    : AudioProcessorEditor (ownerProcessor),
      proc (ownerProcessor),
      timeline (ownerProcessor),
      routingDiagram (ownerProcessor)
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
    configureLinearSlider (timeSlider, juce::Slider::LinearHorizontal, 68, 20);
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
    serialModeBtn.setTooltip ("Toggle all active taps between Parallel (dry feed) and Serial cascade (Tap N-1 -> Tap N)");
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
    configureLinearSlider (feedbackSlider, juce::Slider::LinearHorizontal, 48, 20);
    feedbackSlider.setTooltip ("Feedback Percent");
    addAndMakeVisible (feedbackSlider);
    feedbackAtt = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (apvts, "feedback", feedbackSlider);
    feedbackSlider.textFromValueFunction = [] (double val) { return juce::String (juce::roundToInt (val * 100.0)) + "%"; };
    feedbackSlider.valueFromTextFunction = [] (const juce::String& t) { return t.trimCharactersAtEnd ("%").getDoubleValue() * 0.01; };
    feedbackSlider.updateText();

    configureSmallLabel (mixLabel, juce::Justification::centredLeft, 11.5f, juce::Colour (kTextSecond));
    addAndMakeVisible (mixLabel);
    configureLinearSlider (mixSlider, juce::Slider::LinearHorizontal, 48, 20);
    mixSlider.setTooltip ("Wet Mix Percent");
    addAndMakeVisible (mixSlider);
    mixAtt = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (apvts, "mix", mixSlider);
    mixSlider.textFromValueFunction = [] (double val) { return juce::String (juce::roundToInt (val * 100.0)) + "%"; };
    mixSlider.valueFromTextFunction = [] (const juce::String& t) { return t.trimCharactersAtEnd ("%").getDoubleValue() * 0.01; };
    mixSlider.updateText();

    configureToggleTextButton (killDryBtn);
    killDryBtn.setTooltip ("Mute dry signal for parallel aux send buses");
    addAndMakeVisible (killDryBtn);
    killDryAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (apvts, "killDry", killDryBtn);

    configureToggleTextButton (trailsBtn);
    trailsBtn.setTooltip ("Allow delay tails to ring out naturally when bypassed");
    addAndMakeVisible (trailsBtn);
    trailsAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (apvts, "trails", trailsBtn);

    configureActionButton (removeTapBtn);
    removeTapBtn.setTooltip ("Remove a delay tap (minimum 2 taps)");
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
    addTapBtn.setTooltip ("Add a delay tap (maximum 16 taps)");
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
    layoutToggleBtn.setTooltip ("Switch between stacked horizontal rows and side-by-side vertical columns");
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

    configureActionButton (scanBtn);
    scanBtn.setTooltip ("Open VST3 / AudioUnit plugin scanner");
    scanBtn.onClick = [this] { openScannerDialog(); };
    addAndMakeVisible (scanBtn);

    limiterLed.setTooltip ("LIM: lights up when the -0.3 dBFS safety limiter engages");
    addAndMakeVisible (limiterLed);

    configureActionButton (panicBtn);
    panicBtn.setColour (juce::TextButton::textColourOffId, juce::Colour (kTextPrimary));
    panicBtn.setTooltip ("Immediately clear all delay and feedback buffers");
    panicBtn.onClick = [this] { proc.panic(); };
    addAndMakeVisible (panicBtn);

    timeline.onOpenTapGui = [this] (int idx) { openTapGuiOrLoadMenu (idx); };
    addAndMakeVisible (timeline);

    routingDiagram.onOpenTapGui = [this] (int idx) { openTapGuiOrLoadMenu (idx); };
    addChildComponent (routingDiagram);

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

    setResizable (true, true);
    applyDynamicWindowLimits (true);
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

void MegaDelayEditor::toggleRoutingView()
{
    routingViewOpen = ! routingViewOpen;
    routingDiagram.setCircularMode (routingCircularMode);
    routingDiagram.setVisible (routingViewOpen);
    timeline.setVisible (! routingViewOpen);
    tapViewport.setVisible (! routingViewOpen);

    layoutToggleBtn.setRoutingMode (routingViewOpen, routingCircularMode);
    layoutToggleBtn.setTooltip (routingViewOpen
        ? "Switch routing graphic between Schematic and Circular Tape Loop"
        : "Switch between stacked horizontal rows and side-by-side vertical columns");

    applyDynamicWindowLimits (true);
    resized();
    repaint();
}

int MegaDelayEditor::getTopBarHeight() const noexcept
{
    return (getWidth() > 0 && getWidth() < 940) ? 104 : 76;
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

    if (stackVertical)
    {
        constexpr int kChromeH = 12 + 76 + 8 + 104 + 8 + 12; // 220 px
        constexpr int kMinRowH = 44;
        constexpr int kIdealRowH = 50;
        constexpr int kMaxRowH = 56;

        const int visibleCap = juce::jmin (activeTaps, 8);
        const int minRowsH = visibleCap * kMinRowH + (visibleCap - 1) * gap;
        const int idealRowsH = activeTaps * kIdealRowH + (activeTaps - 1) * gap;
        const int maxRowsH = activeTaps * kMaxRowH + (activeTaps - 1) * gap;

        const int minW = 1064;
        const int maxW = 1920;
        const int minH = juce::jlimit (312, 560, kChromeH + minRowsH);
        const int maxH = juce::jlimit (minH, 1100, kChromeH + maxRowsH);

        setResizeLimits (minW, minH, maxW, maxH);

        const int targetW = juce::jlimit (minW, maxW, prevW >= minW ? prevW : 1240);
        const int idealH = juce::jlimit (minH, juce::jmin (maxH, 860), kChromeH + idealRowsH);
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

        const int minW = juce::jlimit (580, 960, 24 + minColsW);
        const int maxW = juce::jlimit (minW, 1920, 24 + maxColsW);
        const int minH = 620;
        const int maxH = 1000;

        setResizeLimits (minW, minH, maxW, maxH);

        const int idealW = juce::jlimit (minW, juce::jmin (maxW, 1560), 24 + idealColsW);
        const int targetW = snapToIdealSize ? idealW : juce::jlimit (minW, maxW, prevW > 0 ? prevW : idealW);
        const int targetH = juce::jlimit (minH, maxH, prevH >= minH ? prevH : 680);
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

        if (brandBadge.getRight() > 0)
            g.drawVerticalLine (brandBadge.getRight() + 5, divTop, divBot);
        if (mixSlider.getRight() > 0 && serialModeBtn.getX() > mixSlider.getRight())
            g.drawVerticalLine ((mixSlider.getRight() + serialModeBtn.getX()) / 2, divTop, divBot);
        if (layoutToggleBtn.getRight() > 0 && scanBtn.getX() > layoutToggleBtn.getRight())
            g.drawVerticalLine ((layoutToggleBtn.getRight() + scanBtn.getX()) / 2, divTop, divBot);
    }
    else
    {
        const float midY = face.getY() + 51.0f;
        g.setColour (juce::Colour (kBorderHair));
        g.drawHorizontalLine (juce::roundToInt (midY), face.getX() + 8.0f, face.getRight() - 8.0f);
    }
}

void MegaDelayEditor::resized()
{
    auto area = getLocalBounds().reduced (12);
    const int topH = getTopBarHeight();
    auto topBar = area.removeFromTop (topH).reduced (12, 8);

    if (topH > 80)
    {
        // Compact 2-row Top Bar for narrow Column-mode windows (down to 580 px)
        auto row1 = topBar.removeFromTop (48);
        topBar.removeFromTop (6);
        auto row2 = topBar;

        auto brandCol = row1.removeFromLeft (148);
        brandBadge.setBounds (brandCol);
        row1.removeFromLeft (8);

        const int sliderW = juce::jmax (96, (row1.getWidth() - 16) / 3);
        auto timeCol = row1.removeFromLeft (sliderW);
        timeLabel.setBounds (timeCol.removeFromTop (15));
        timeSlider.setBounds (timeCol.removeFromTop (24));
        row1.removeFromLeft (8);

        auto fbCol = row1.removeFromLeft (sliderW);
        feedbackLabel.setBounds (fbCol.removeFromTop (15));
        feedbackSlider.setBounds (fbCol.removeFromTop (24));
        row1.removeFromLeft (8);

        auto mixCol = row1;
        mixLabel.setBounds (mixCol.removeFromTop (15));
        mixSlider.setBounds (mixCol.removeFromTop (24));

        panicBtn.setBounds (row2.removeFromRight (50).withSizeKeepingCentre (50, 28));
        row2.removeFromRight (6);
        limiterLed.setBounds (row2.removeFromRight (38).withSizeKeepingCentre (38, 28));
        row2.removeFromRight (6);
        scanBtn.setBounds (row2.removeFromRight (50).withSizeKeepingCentre (50, 28));

        serialModeBtn.setBounds (row2.removeFromLeft (68).withSizeKeepingCentre (68, 28));
        row2.removeFromLeft (6);
        killDryBtn.setBounds (row2.removeFromLeft (62).withSizeKeepingCentre (62, 28));
        row2.removeFromLeft (6);
        trailsBtn.setBounds (row2.removeFromLeft (50).withSizeKeepingCentre (50, 28));
        row2.removeFromLeft (8);
        removeTapBtn.setBounds (row2.removeFromLeft (24).withSizeKeepingCentre (24, 26));
        tapCountLabel.setBounds (row2.removeFromLeft (46).withSizeKeepingCentre (46, 26));
        addTapBtn.setBounds (row2.removeFromLeft (24).withSizeKeepingCentre (24, 26));
        row2.removeFromLeft (6);
        layoutToggleBtn.setBounds (row2.removeFromLeft (30).withSizeKeepingCentre (30, 28));
    }
    else
    {
        panicBtn.setBounds (topBar.removeFromRight (52).withSizeKeepingCentre (52, 30));
        topBar.removeFromRight (6);
        limiterLed.setBounds (topBar.removeFromRight (38).withSizeKeepingCentre (38, 30));
        topBar.removeFromRight (6);
        scanBtn.setBounds (topBar.removeFromRight (52).withSizeKeepingCentre (52, 30));
        topBar.removeFromRight (8);

        auto brandCol = topBar.removeFromLeft (148);
        brandBadge.setBounds (brandCol);
        topBar.removeFromLeft (10);

        // Exact sum of fixed buttons & gaps after sliders = 364 px
        constexpr int kFixedButtonsW = 8 + 8 + 12 + 68 + 6 + 62 + 6 + 50 + 8 + (24 + 48 + 24) + 6 + 32 + 2;
        const int flexAvail = juce::jmax (280, topBar.getWidth() - kFixedButtonsW);
        const int timeW = juce::jlimit (96, 184, (flexAvail * 38) / 100);
        const int fbW   = juce::jlimit (92, 162, (flexAvail * 32) / 100);
        const int mixW  = juce::jlimit (90, 154, flexAvail - timeW - fbW);

        auto timeCol = topBar.removeFromLeft (timeW);
        timeLabel.setBounds (timeCol.removeFromTop (16));
        timeSlider.setBounds (timeCol);

        topBar.removeFromLeft (8);
        auto fbCol = topBar.removeFromLeft (fbW);
        feedbackLabel.setBounds (fbCol.removeFromTop (16));
        feedbackSlider.setBounds (fbCol);

        topBar.removeFromLeft (8);
        auto mixCol = topBar.removeFromLeft (mixW);
        mixLabel.setBounds (mixCol.removeFromTop (16));
        mixSlider.setBounds (mixCol);

        topBar.removeFromLeft (12);
        serialModeBtn.setBounds (topBar.removeFromLeft (68).withSizeKeepingCentre (68, 30));
        topBar.removeFromLeft (6);
        killDryBtn.setBounds (topBar.removeFromLeft (62).withSizeKeepingCentre (62, 30));
        topBar.removeFromLeft (6);
        trailsBtn.setBounds (topBar.removeFromLeft (50).withSizeKeepingCentre (50, 30));

        topBar.removeFromLeft (8);
        removeTapBtn.setBounds (topBar.removeFromLeft (24).withSizeKeepingCentre (24, 28));
        tapCountLabel.setBounds (topBar.removeFromLeft (48).withSizeKeepingCentre (48, 28));
        addTapBtn.setBounds (topBar.removeFromLeft (24).withSizeKeepingCentre (24, 28));

        topBar.removeFromLeft (6);
        layoutToggleBtn.setBounds (topBar.removeFromLeft (32).withSizeKeepingCentre (32, 30));
    }

    area.removeFromTop (8);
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
    const int activeTaps = proc.getActiveTapCount();
    const auto vpBounds = tapViewport.getLocalBounds();
    if (vpBounds.getWidth() <= 0 || vpBounds.getHeight() <= 0)
        return;

    constexpr int gap = 4;
    if (stackVertical)
    {
        constexpr int kMinRowH = 44;
        constexpr int kMaxRowH = 56;
        const int availH = vpBounds.getHeight();
        const int naturalRowH = (availH - gap * (activeTaps - 1)) / activeTaps;
        const int rowH = juce::jlimit (kMinRowH, kMaxRowH, naturalRowH);
        const int totalH = activeTaps * rowH + gap * (activeTaps - 1);
        const int scrollW = totalH > availH ? tapViewport.getScrollBarThickness() : 0;
        const int contentW = juce::jmax (1040, vpBounds.getWidth() - scrollW);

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
        constexpr int kMinColW = 132;
        constexpr int kMaxColW = 280;
        const int availW = vpBounds.getWidth();
        const int naturalColW = (availW - gap * (activeTaps - 1)) / activeTaps;
        const int colW = juce::jlimit (kMinColW, kMaxColW, naturalColW);
        const int totalW = activeTaps * colW + gap * (activeTaps - 1);
        const int scrollH = totalW > availW ? tapViewport.getScrollBarThickness() : 0;
        const int contentH = juce::jmax (356, vpBounds.getHeight() - scrollH);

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
    scanBtn.setButtonText (proc.isAutoScanning() ? "Scan..." : "Scan");

    if (activeTaps != lastDisplayedTaps)
    {
        for (int i = activeTaps; i < kNumTaps; ++i)
            closeHostWindow (i);
        applyDynamicWindowLimits (true);
        layoutTaps();
    }

    (void) proc.consumeOutputPeakLinear();
    limiterLed.updateGainReduction (proc.consumeGainReductionDb());
    if (routingViewOpen)
    {
        routingDiagram.advancePlayhead (1.0f / 30.0f);
        routingDiagram.refresh();
    }
    else
    {
        timeline.refresh();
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
