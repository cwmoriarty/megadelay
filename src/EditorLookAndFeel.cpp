#include "PluginEditor.h"
#include "EditorUiHelpers.h"
#if __has_include("MegaDelayBuildStamp.h")
 #include "MegaDelayBuildStamp.h"
#endif
#ifndef MEGADELAY_BUILD_TIME
 #define MEGADELAY_BUILD_TIME "dev"
#endif
#include <atomic>
#include <cmath>

namespace
{
constexpr UiThemePalette kDarkPalette
{
    0xff121315, // bgWindow
    0xff1a1c1f, // bgSurface
    0xff0a0e0c, // bgVfdScreen
    0xff2b332f, // vfdBezel
    0xff25282c, // bgControl
    0xff2f3339, // bgControlHi
    0x24e6e8eb, // borderHair
    0x38e6e8eb, // silkPinstripe
    0xff0a0b0d, // chassisSeam
    0xff090a0c, // ledCollar
    0xffe6e8eb, // textPrimary
    0xff9aa0a6, // textSecond
    0xff686e75, // textMuted
    0xff74c69d, // accentGreen (milkweed dark)
    0xff8fd4b2, // accentHover
    0xff0c1f17, // accentInk
    0xffde4f4f, // dangerRed
    0xffe5a93c, // soloAmber
    0xff74c69d, // vfdAccent
    0xffe6e8eb, // vfdText
    0xff9aa0a6, // vfdTextSecond
    0xff687b70, // vfdTextMuted
    0xff07090a, // slotWell
    0xff262b30, // slotRim
    0xff2d3239, // capFill
    0xff414852, // capRim
    0xff262a2f, // ledUnlit
    0xff2b2f35, // ledCollarRim
    0x18ffffff, // topHighlight
    0xff191e1c  // chickletLedOff
};

constexpr UiThemePalette kLightPalette
{
    0xffd8dbd5, // bgWindow (Braun matte aluminum surround)
    0xffedeee9, // bgSurface (anodized faceplate)
    0xff0c130f, // bgVfdScreen (dark recessed phosphor glass)
    0xff8a928d, // vfdBezel
    0xffd7dad4, // bgControl (light chicklet cap)
    0xffc7cbc4, // bgControlHi
    0x281c2220, // borderHair
    0x441c2220, // silkPinstripe
    0xffadb2aa, // chassisSeam
    0xff49504c, // ledCollar
    0xff171c19, // textPrimary (Braun charcoal ink)
    0xff46504b, // textSecond
    0xff4f5954, // textMuted (WCAG AA contrast on aluminum)
    0xff2d6a4f, // accentGreen (milkweed light)
    0xff23533d, // accentHover
    0xffffffff, // accentInk
    0xffc43838, // dangerRed
    0xffbd7c11, // soloAmber
    0xff74c69d, // vfdAccent (phosphor green inside dark VFD)
    0xffe6e8eb, // vfdText
    0xff9aa0a6, // vfdTextSecond
    0xff6c8276, // vfdTextMuted
    0xff262c29, // slotWell
    0xff9ca39d, // slotRim
    0xffe6e8e2, // capFill
    0xff979e98, // capRim
    0xffadb4ae, // ledUnlit
    0xff7d8580, // ledCollarRim
    0x88ffffff, // topHighlight
    0xff8c948e  // chickletLedOff
};

std::atomic<bool> gUiLightTheme { false };

juce::uint32 remapTokenColour (juce::uint32 argb) noexcept
{
    const auto& dst = getUiPalette();
    if (argb == kDarkPalette.textPrimary || argb == kLightPalette.textPrimary) return dst.textPrimary;
    if (argb == kDarkPalette.textSecond  || argb == kLightPalette.textSecond)  return dst.textSecond;
    if (argb == kDarkPalette.textMuted   || argb == kLightPalette.textMuted)   return dst.textMuted;
    if (argb == kDarkPalette.accentGreen || argb == kLightPalette.accentGreen) return dst.accentGreen;
    if (argb == kDarkPalette.dangerRed   || argb == kLightPalette.dangerRed)   return dst.dangerRed;
    if (argb == kDarkPalette.soloAmber   || argb == kLightPalette.soloAmber)   return dst.soloAmber;
    return argb;
}
} // namespace

const UiThemePalette& getUiPalette() noexcept
{
    return gUiLightTheme.load (std::memory_order_acquire) ? kLightPalette : kDarkPalette;
}

bool isUiLightTheme() noexcept
{
    return gUiLightTheme.load (std::memory_order_acquire);
}

void setUiLightTheme (bool light) noexcept
{
    gUiLightTheme.store (light, std::memory_order_release);
}

void refreshThemeColoursRecursive (juce::Component& root)
{
    for (int i = 0; i < root.getNumChildComponents(); ++i)
    {
        auto* c = root.getChildComponent (i);
        if (c == nullptr)
            continue;

        if (auto* tb = dynamic_cast<juce::TextButton*> (c))
        {
            const bool hasLed = static_cast<bool> (tb->getProperties()["chickletHasLed"]);
            tb->setColour (juce::TextButton::buttonColourId, juce::Colour (kBgControl));
            tb->setColour (juce::TextButton::buttonOnColourId, juce::Colour (hasLed ? kBgControl : kBgControlHi));
            tb->setColour (juce::TextButton::textColourOffId,
                           juce::Colour (remapTokenColour (tb->findColour (juce::TextButton::textColourOffId).getARGB())));
            tb->setColour (juce::TextButton::textColourOnId, juce::Colour (kTextPrimary));
            if (tb->getProperties().contains ("chickletLedColour"))
            {
                const auto oldLed = static_cast<juce::uint32> (static_cast<int> (tb->getProperties()["chickletLedColour"]));
                tb->getProperties().set ("chickletLedColour", static_cast<int> (remapTokenColour (oldLed)));
            }
        }
        else if (auto* s = dynamic_cast<juce::Slider*> (c))
        {
            s->setColour (juce::Slider::trackColourId, juce::Colour (kAccentGreen));
            s->setColour (juce::Slider::backgroundColourId, juce::Colour (kBgVfdScreen));
            s->setColour (juce::Slider::thumbColourId, juce::Colour (kTextPrimary));
            s->setColour (juce::Slider::textBoxTextColourId, juce::Colour (kVfdAccent));
            s->setColour (juce::Slider::textBoxBackgroundColourId, juce::Colour (kBgVfdScreen));
            s->setColour (juce::Slider::textBoxOutlineColourId, juce::Colour (kVfdBezel));
        }
        else if (auto* cb = dynamic_cast<juce::ComboBox*> (c))
        {
            cb->setColour (juce::ComboBox::backgroundColourId, juce::Colour (kBgVfdScreen));
            cb->setColour (juce::ComboBox::textColourId, juce::Colour (kVfdAccent));
            cb->setColour (juce::ComboBox::outlineColourId, juce::Colour (kVfdBezel));
        }
        else if (auto* l = dynamic_cast<juce::Label*> (c))
        {
            const auto bg = l->findColour (juce::Label::backgroundColourId);
            if (! bg.isTransparent())
            {
                l->setColour (juce::Label::backgroundColourId, juce::Colour (kBgVfdScreen));
                l->setColour (juce::Label::outlineColourId, juce::Colour (kVfdBezel));
                l->setColour (juce::Label::textColourId, juce::Colour (kVfdAccent));
            }
            else
            {
                const auto cur = l->findColour (juce::Label::textColourId).getARGB();
                l->setColour (juce::Label::textColourId, juce::Colour (remapTokenColour (cur)));
            }
        }

        refreshThemeColoursRecursive (*c);
    }
}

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
    g.setColour (juce::Colour (kLedCollarRim));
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

void configureToggleTextButton (juce::TextButton& btn,
                                juce::Colour ledCol,
                                juce::Colour)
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
    s.setScrollWheelEnabled (false);
    s.setTextBoxStyle (style == juce::Slider::LinearVertical ? juce::Slider::TextBoxBelow : juce::Slider::TextBoxRight,
                       false, tbWidth, tbHeight);
    s.setColour (juce::Slider::trackColourId, juce::Colour (kAccentGreen));
    s.setColour (juce::Slider::backgroundColourId, juce::Colour (kBgVfdScreen));
    s.setColour (juce::Slider::thumbColourId, juce::Colour (kTextPrimary));
    s.setColour (juce::Slider::textBoxTextColourId, juce::Colour (kVfdAccent));
    s.setColour (juce::Slider::textBoxBackgroundColourId, juce::Colour (kBgVfdScreen));
    s.setColour (juce::Slider::textBoxOutlineColourId, juce::Colour (kVfdBezel));
}

void configureVfdLabel (juce::Label& l, juce::Justification just, float height)
{
    l.setJustificationType (just);
    l.setFont (juce::FontOptions (juce::Font::getDefaultSansSerifFontName(), height, juce::Font::plain));
    l.setMinimumHorizontalScale (1.0f);
    l.setBorderSize (juce::BorderSize<int> (0, 2, 0, 2));
    l.setColour (juce::Label::backgroundColourId, juce::Colour (kBgVfdScreen));
    l.setColour (juce::Label::outlineColourId, juce::Colour (kVfdBezel));
    l.setColour (juce::Label::textColourId, juce::Colour (kVfdAccent));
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
    l.setFont (juce::FontOptions (juce::Font::getDefaultSansSerifFontName(), height, juce::Font::plain));
    l.setMinimumHorizontalScale (1.0f);
    l.setBorderSize (juce::BorderSize<int> (0, 2, 0, 2));
    l.setColour (juce::Label::textColourId, col);
}

void configureVfdComboBox (juce::ComboBox& box, const juce::StringArray& items, const juce::String& tooltip)
{
    for (int i = 0; i < items.size(); ++i)
        box.addItem (items[i], i + 1);
    box.setColour (juce::ComboBox::backgroundColourId, juce::Colour (kBgVfdScreen));
    box.setColour (juce::ComboBox::textColourId, juce::Colour (kVfdAccent));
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

    g.setColour (juce::Colour (kTopHighlight));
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
            g.setColour (juce::Colour (kChickletLedOff));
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
            // Cached crescent moon sleep icon with clearance below top chicklet LED
            static const juce::Path kUnitMoon = []
            {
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
                moon.applyTransform (juce::AffineTransform::rotation (-0.55f));
                return moon;
            }();
            g.setColour (ledOn ? juce::Colour (kAccentGreen) : textCol);
            g.fillPath (kUnitMoon, juce::AffineTransform::translation (cx - 0.2f, cy + 1.2f));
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
    g.setFont (juce::FontOptions (juce::Font::getDefaultSansSerifFontName(), fontSize, juce::Font::plain));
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
        g.setColour (juce::Colour (kSlotWell));
        g.fillRoundedRectangle (slot, 1.0f);
        g.setColour (juce::Colour (kSlotRim));
        g.drawRoundedRectangle (slot, 1.0f, 1.0f);

        const float cy = juce::jlimit (topY, botY, sliderPos);
        MegaDelayProcessor::ParamVisualIndication ind;
        if (procPtr != nullptr && procPtr->hasAnyClapVisualState() && slider.getProperties().contains ("clapParamId"))
            ind = procPtr->getParamVisualIndication (slider.getProperties()["clapParamId"].toString());
        if (std::abs (ind.modOffsetNorm) > 0.002f)
        {
            const float baseFrac = juce::jlimit (0.0f, 1.0f, (botY - cy) / len);
            const float modFrac = juce::jlimit (0.0f, 1.0f, baseFrac + ind.modOffsetNorm);
            const float modY = botY - modFrac * len;
            const auto modCol = (ind.hasMapping && ind.mappingColourArgb != 0u)
                                    ? juce::Colour (ind.mappingColourArgb)
                                    : juce::Colour (kVfdAccent);
            g.setColour (modCol.withAlpha (0.78f));
            g.fillRoundedRectangle (cx - 2.2f, juce::jmin (cy, modY), 4.4f, juce::jmax (2.0f, std::abs (modY - cy)), 1.0f);
        }

        const bool lightTheme = isUiLightTheme();
        const juce::Rectangle<float> cap (cx - 8.5f, cy - 5.5f, 17.0f, 11.0f);
        // Directional drop shadow cast onto faceplate
        g.setColour (juce::Colour (lightTheme ? 0x30000000 : 0x66000000));
        g.fillRoundedRectangle (cap.translated (0.0f, 1.4f).expanded (0.5f), 1.8f);
        g.setColour (juce::Colour (kChassisSeam));
        g.fillRoundedRectangle (cap.expanded (0.9f), 1.8f);
        const juce::Colour capTop = lightTheme ? juce::Colour (0xfff4f5f0) : juce::Colour (0xff3c424b);
        const juce::Colour capBot = lightTheme ? juce::Colour (0xffc2c7c0) : juce::Colour (0xff1d2127);
        g.setGradientFill (juce::ColourGradient (capTop, cap.getX(), cap.getY(), capBot, cap.getX(), cap.getBottom(), false));
        g.fillRoundedRectangle (cap, 1.4f);
        // Machined concave grip flutes & specular edge
        g.setColour (juce::Colour (lightTheme ? 0x80ffffff : 0x26ffffff));
        g.drawHorizontalLine (juce::roundToInt (cap.getY() + 0.8f), cap.getX() + 1.2f, cap.getRight() - 1.2f);
        g.setColour (juce::Colour (lightTheme ? 0x26171c19 : 0x45000000));
        g.drawHorizontalLine (juce::roundToInt (cy - 2.6f), cap.getX() + 2.0f, cap.getRight() - 2.0f);
        g.drawHorizontalLine (juce::roundToInt (cy + 2.6f), cap.getX() + 2.0f, cap.getRight() - 2.0f);
        g.setColour (juce::Colour (kCapRim));
        g.drawRoundedRectangle (cap.reduced (0.35f), 1.4f, 0.85f);

        g.setColour (juce::Colour (kAccentGreen));
        g.fillRect (cap.getX() + 1.5f, cy - 0.9f, cap.getWidth() - 3.0f, 1.8f);
        if (ind.automationState > 0u || ind.hasMapping)
        {
            const juce::Colour dotCol = (ind.automationState > 0u && ind.automationColourArgb != 0u)
                                            ? juce::Colour (ind.automationColourArgb)
                                            : (ind.hasMapping && ind.mappingColourArgb != 0u)
                                                  ? juce::Colour (ind.mappingColourArgb)
                                                  : (ind.automationState == 3u ? juce::Colour (kDangerRed)
                                                     : (ind.automationState == 4u ? juce::Colour (kSoloAmber)
                                                                                  : juce::Colour (kAccentGreen)));
            g.setColour (dotCol);
            g.fillEllipse (static_cast<float> (x + width) - 5.0f, static_cast<float> (y) + 1.0f, 4.0f, 4.0f);
        }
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
    g.setColour (juce::Colour (kSlotWell));
    g.fillRoundedRectangle (slot, 1.0f);
    g.setColour (juce::Colour (kSlotRim));
    g.drawRoundedRectangle (slot, 1.0f, 1.0f);

    const float cx = juce::jlimit (leftX, rightX, sliderPos);
    MegaDelayProcessor::ParamVisualIndication ind;
    if (procPtr != nullptr && procPtr->hasAnyClapVisualState() && slider.getProperties().contains ("clapParamId"))
        ind = procPtr->getParamVisualIndication (slider.getProperties()["clapParamId"].toString());
    if (std::abs (ind.modOffsetNorm) > 0.002f)
    {
        const float baseFrac = juce::jlimit (0.0f, 1.0f, (cx - leftX) / len);
        const float modFrac = juce::jlimit (0.0f, 1.0f, baseFrac + ind.modOffsetNorm);
        const float modX = leftX + modFrac * len;
        const auto modCol = (ind.hasMapping && ind.mappingColourArgb != 0u)
                                ? juce::Colour (ind.mappingColourArgb)
                                : juce::Colour (kVfdAccent);
        g.setColour (modCol.withAlpha (0.78f));
        g.fillRoundedRectangle (juce::jmin (cx, modX), cy - 2.2f, juce::jmax (2.0f, std::abs (modX - cx)), 4.4f, 1.0f);
    }

    const bool lightTheme = isUiLightTheme();
    const juce::Rectangle<float> cap (cx - 5.2f, cy - 7.8f, 10.4f, 15.6f);
    // Directional drop shadow cast onto faceplate
    g.setColour (juce::Colour (lightTheme ? 0x30000000 : 0x66000000));
    g.fillRoundedRectangle (cap.translated (0.6f, 1.3f).expanded (0.4f), 1.8f);
    g.setColour (juce::Colour (kChassisSeam));
    g.fillRoundedRectangle (cap.expanded (0.9f), 1.8f);
    const juce::Colour capTop = lightTheme ? juce::Colour (0xfff4f5f0) : juce::Colour (0xff3c424b);
    const juce::Colour capBot = lightTheme ? juce::Colour (0xffc2c7c0) : juce::Colour (0xff1d2127);
    g.setGradientFill (juce::ColourGradient (capTop, cap.getX(), cap.getY(), capBot, cap.getRight(), cap.getBottom(), false));
    g.fillRoundedRectangle (cap, 1.4f);
    // Machined top specular & grip grooves flanking phosphor hairline
    g.setColour (juce::Colour (lightTheme ? 0x80ffffff : 0x26ffffff));
    g.drawHorizontalLine (juce::roundToInt (cap.getY() + 0.8f), cap.getX() + 1.2f, cap.getRight() - 1.2f);
    g.setColour (juce::Colour (lightTheme ? 0x26171c19 : 0x45000000));
    g.drawVerticalLine (juce::roundToInt (cx - 2.6f), cap.getY() + 2.0f, cap.getBottom() - 2.0f);
    g.drawVerticalLine (juce::roundToInt (cx + 2.6f), cap.getY() + 2.0f, cap.getBottom() - 2.0f);
    g.setColour (juce::Colour (kCapRim));
    g.drawRoundedRectangle (cap.reduced (0.35f), 1.4f, 0.85f);

    g.setColour (juce::Colour (kAccentGreen));
    g.fillRect (cx - 0.9f, cap.getY() + 1.5f, 1.8f, cap.getHeight() - 3.0f);
    if (ind.automationState > 0u || ind.hasMapping)
    {
        const juce::Colour dotCol = (ind.automationState > 0u && ind.automationColourArgb != 0u)
                                        ? juce::Colour (ind.automationColourArgb)
                                        : (ind.hasMapping && ind.mappingColourArgb != 0u)
                                              ? juce::Colour (ind.mappingColourArgb)
                                              : (ind.automationState == 3u ? juce::Colour (kDangerRed)
                                                 : (ind.automationState == 4u ? juce::Colour (kSoloAmber)
                                                                              : juce::Colour (kAccentGreen)));
        g.setColour (dotCol);
        g.fillEllipse (rightX - 4.5f, static_cast<float> (y) + 1.0f, 4.0f, 4.0f);
    }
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

    // Outer engraved silkscreen graduation ticks (11 ticks on large faceplate knobs, 5 on compact knobs)
    const int tickCount = (radius >= 20.0f) ? 11 : 5;
    for (int i = 0; i < tickCount; ++i)
    {
        const float frac = static_cast<float> (i) / static_cast<float> (tickCount - 1);
        const float ta = rotaryStartAngle + frac * (rotaryEndAngle - rotaryStartAngle) - juce::MathConstants<float>::halfPi;
        const bool isCenter = (i == (tickCount - 1) / 2);
        const bool isMajor = (i == 0 || i == tickCount - 1 || isCenter);
        const float r0 = radius + 1.4f;
        const float r1 = radius + (isCenter ? 4.4f : (isMajor ? 3.5f : 2.5f));
        g.setColour (isCenter ? juce::Colour (kAccentGreen).withAlpha (0.85f)
                              : juce::Colour (kSilkPinstripe).withAlpha (isMajor ? 0.72f : 0.42f));
        g.drawLine (cx + std::cos (ta) * r0, cy + std::sin (ta) * r0,
                    cx + std::cos (ta) * r1, cy + std::sin (ta) * r1, isMajor ? 1.2f : 0.85f);
    }

    // Active phosphor arc
    juce::Path trackArc;
    trackArc.addCentredArc (cx, cy, radius + 0.5f, radius + 0.5f, 0.0f, rotaryStartAngle, rotaryEndAngle, true);
    g.setColour (juce::Colour (kSlotWell).withAlpha (isUiLightTheme() ? 0.35f : 1.0f));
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

    MegaDelayProcessor::ParamVisualIndication ind;
    if (procPtr != nullptr && procPtr->hasAnyClapVisualState() && slider.getProperties().contains ("clapParamId"))
        ind = procPtr->getParamVisualIndication (slider.getProperties()["clapParamId"].toString());
    if (std::abs (ind.modOffsetNorm) > 0.002f)
    {
        const float modPos = juce::jlimit (0.0f, 1.0f, sliderPos + ind.modOffsetNorm);
        const float modAng = rotaryStartAngle + modPos * (rotaryEndAngle - rotaryStartAngle);
        if (std::abs (modAng - angle) > 0.01f)
        {
            const auto modCol = (ind.hasMapping && ind.mappingColourArgb != 0u)
                                    ? juce::Colour (ind.mappingColourArgb)
                                    : juce::Colour (kVfdAccent);
            juce::Path modArc;
            modArc.addCentredArc (cx, cy, radius + 2.4f, radius + 2.4f, 0.0f,
                                  juce::jmin (angle, modAng), juce::jmax (angle, modAng), true);
            g.setColour (modCol.withAlpha (0.86f));
            g.strokePath (modArc, juce::PathStrokeType (2.2f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

            const float ma = modAng - juce::MathConstants<float>::halfPi;
            g.fillEllipse (cx + std::cos (ma) * (radius + 2.4f) - 1.8f,
                           cy + std::sin (ma) * (radius + 2.4f) - 1.8f, 3.6f, 3.6f);
        }
    }

    // Tactile Dieter Rams / Braun machined-aluminum rotary knob with cast shadow, beveled skirt & brushed top cap
    const bool lightTheme = isUiLightTheme();
    const float capR = juce::jmax (6.0f, radius - 2.2f);
    const float shadowOff = (capR >= 16.0f) ? 2.2f : 1.2f;

    // 1. Soft directional drop shadow cast onto faceplate
    g.setColour (juce::Colour (lightTheme ? 0x36000000 : 0x70000000));
    g.fillEllipse (cx - capR - 0.8f, cy - capR + shadowOff - 0.4f, (capR + 0.8f) * 2.0f, (capR + 0.8f) * 2.0f);

    // 2. Recessed mounting well & chamfered metallic skirt
    g.setColour (juce::Colour (kChassisSeam));
    g.fillEllipse (cx - capR - 1.2f, cy - capR - 1.2f, (capR + 1.2f) * 2.0f, (capR + 1.2f) * 2.0f);

    const juce::Colour skirtTop = lightTheme ? juce::Colour (0xfff6f7f2) : juce::Colour (0xff3f464f);
    const juce::Colour skirtBot = lightTheme ? juce::Colour (0xffb8beb7) : juce::Colour (0xff1c2025);
    juce::ColourGradient skirtGrad (skirtTop, cx - capR * 0.4f, cy - capR,
                                    skirtBot, cx + capR * 0.4f, cy + capR, false);
    g.setGradientFill (skirtGrad);
    g.fillEllipse (cx - capR, cy - capR, capR * 2.0f, capR * 2.0f);

    // Subtle machined grip flutes around outer skirt on medium/large knobs
    if (capR >= 14.0f)
    {
        constexpr int kFlutes = 18;
        const float rIn = capR * 0.82f;
        const float rOut = capR - 0.8f;
        g.setColour (juce::Colour (lightTheme ? 0x24171c19 : 0x30000000));
        for (int f = 0; f < kFlutes; ++f)
        {
            const float fa = angle + static_cast<float> (f) * (juce::MathConstants<float>::twoPi / static_cast<float> (kFlutes));
            g.drawLine (cx + std::cos (fa) * rIn, cy + std::sin (fa) * rIn,
                        cx + std::cos (fa) * rOut, cy + std::sin (fa) * rOut, 0.9f);
        }
    }

    // 3. Recessed brushed-aluminum top cap with machined inner chamfer
    const float dishR = capR * 0.78f;
    const juce::Colour dishTop = lightTheme ? juce::Colour (0xffe8ebe4) : juce::Colour (0xff2b3037);
    const juce::Colour dishBot = lightTheme ? juce::Colour (0xffd2d6cf) : juce::Colour (0xff202429);
    juce::ColourGradient dishGrad (dishTop, cx - dishR * 0.5f, cy - dishR * 0.7f,
                                   dishBot, cx + dishR * 0.5f, cy + dishR * 0.7f, false);
    g.setGradientFill (dishGrad);
    g.fillEllipse (cx - dishR, cy - dishR, dishR * 2.0f, dishR * 2.0f);

    g.setColour (juce::Colour (lightTheme ? 0x80ffffff : 0x22ffffff));
    g.drawEllipse (cx - dishR + 0.4f, cy - dishR + 0.4f, (dishR - 0.4f) * 2.0f, (dishR - 0.4f) * 2.0f, 0.85f);
    g.setColour (juce::Colour (kCapRim));
    g.drawEllipse (cx - capR + 0.5f, cy - capR + 0.5f, (capR - 0.5f) * 2.0f, (capR - 0.5f) * 2.0f, 0.95f);

    // 4. Crisp machined pointer groove with subtle glow accent
    const float pa = angle - juce::MathConstants<float>::halfPi;
    const float pIn = capR * 0.22f;
    const float pOut = capR - 1.4f;
    g.setColour (juce::Colour (0x55000000));
    g.drawLine (cx + std::cos (pa) * pIn, cy + std::sin (pa) * pIn + 0.8f,
                cx + std::cos (pa) * pOut, cy + std::sin (pa) * pOut + 0.8f, 2.4f);
    g.setColour (juce::Colour (kAccentGreen));
    g.drawLine (cx + std::cos (pa) * pIn, cy + std::sin (pa) * pIn,
                cx + std::cos (pa) * pOut, cy + std::sin (pa) * pOut, 2.1f);

    if (ind.automationState > 0u || ind.hasMapping)
    {
        const juce::Colour dotCol = (ind.automationState > 0u && ind.automationColourArgb != 0u)
                                        ? juce::Colour (ind.automationColourArgb)
                                        : (ind.hasMapping && ind.mappingColourArgb != 0u)
                                              ? juce::Colour (ind.mappingColourArgb)
                                              : (ind.automationState == 3u ? juce::Colour (kDangerRed)
                                                 : (ind.automationState == 4u ? juce::Colour (kSoloAmber)
                                                                              : juce::Colour (kAccentGreen)));
        g.setColour (dotCol);
        g.fillEllipse (static_cast<float> (x + width) - 6.0f, static_cast<float> (y) + 1.5f, 4.5f, 4.5f);
    }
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

    g.setColour (juce::Colour (kVfdAccent).withAlpha (box.isEnabled() ? 0.9f : 0.4f));
    g.strokePath (caret, juce::PathStrokeType (1.25f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

void MegaDelayEditor::MegaDelayLookAndFeel::positionComboBoxText (juce::ComboBox& box, juce::Label& label)
{
    label.setBounds (4, 1, juce::jmax (8, box.getWidth() - 16), juce::jmax (8, box.getHeight() - 2));
    label.setFont (juce::FontOptions (juce::Font::getDefaultSansSerifFontName(), 11.5f, juce::Font::plain));
    label.setMinimumHorizontalScale (1.0f);
}

juce::Label* MegaDelayEditor::MegaDelayLookAndFeel::createSliderTextBox (juce::Slider& slider)
{
    auto* l = juce::LookAndFeel_V4::createSliderTextBox (slider);
    l->setFont (juce::FontOptions (juce::Font::getDefaultSansSerifFontName(), 11.0f, juce::Font::plain));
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

    const auto lightXml = juce::String (kBadgeSvgXml)
                              .replace ("#74c69d", "#2d6a4f")
                              .replace ("#e6e8eb", "#171c19");
    lightBadgeSvg = juce::Drawable::createFromImageData (lightXml.toRawUTF8(), static_cast<size_t> (lightXml.getNumBytesAsUTF8()));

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
    if (e.mods.isPopupMenu() || e.mods.isRightButtonDown())
        return;
    if (getLocalBounds().toFloat().contains (e.position) && onClick != nullptr)
        onClick();
}

void MegaDelayEditor::BrandBadge::paint (juce::Graphics& g)
{
    auto* svg = isUiLightTheme() ? lightBadgeSvg.get() : badgeSvg.get();
    if (svg != nullptr)
        svg->drawWithin (g, getLocalBounds().toFloat().reduced (4.0f, 3.0f), juce::RectanglePlacement::xLeft | juce::RectanglePlacement::yMid, 1.0f);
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
    g.setColour (juce::Colour (kTopHighlight));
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
    drawHardwareLed (g, ledPos, 5.2f, engaged, litCol, isUiLightTheme() ? juce::Colour (0xff9b7d7f) : juce::Colour (0xff2a1416));

    g.setFont (juce::FontOptions (juce::Font::getDefaultSansSerifFontName(), 10.5f, juce::Font::bold));
    g.setColour (engaged ? juce::Colour (kTextPrimary) : juce::Colour (kTextSecond));
    g.drawText ("LIM",
                juce::Rectangle<float> (ledPos.x + 7.5f, 0.0f, juce::jmax (16.0f, b.getWidth() - 15.0f), b.getHeight()),
                juce::Justification::centredLeft,
                false);
}

//==============================================================================
// MegaDelayEditor::IoPeakMeter (Recessed VFD Stereo IN / OUT Bargraph)
//==============================================================================
void MegaDelayEditor::IoPeakMeter::updatePeaks (float inL, float inR, float outL, float outR) noexcept
{
    const std::array<float, 4> peaks { inL, inR, outL, outR };
    bool changed = false;
    for (size_t i = 0; i < 4; ++i)
    {
        const float pk = std::isfinite (peaks[i]) ? peaks[i] : 0.0f;
        const float db = (pk > 1.0e-5f) ? juce::Decibels::gainToDecibels (pk, -54.0f) : -54.0f;
        const float norm = juce::jlimit (0.0f, 1.0f, (db + 54.0f) / 54.0f);
        float nextEnv = juce::jmax (norm, envNorm[i] * 0.80f);
        if (nextEnv < 0.008f)
            nextEnv = 0.0f;
        if (std::abs (nextEnv - envNorm[i]) > 0.006f)
        {
            envNorm[i] = nextEnv;
            changed = true;
        }
        if (norm >= holdNorm[i] && norm > 0.01f)
        {
            if (std::abs (norm - holdNorm[i]) > 0.006f)
                changed = true;
            holdNorm[i] = norm;
            holdTicks[i] = 24;
        }
        else if (holdTicks[i] > 0)
        {
            --holdTicks[i];
        }
        else if (holdNorm[i] > 0.0f)
        {
            holdNorm[i] = juce::jmax (0.0f, holdNorm[i] - 0.035f);
            changed = true;
        }

        if (pk >= 0.96f)
        {
            if (clipTicks[i] == 0 || ! clipLatched[i])
                changed = true;
            clipTicks[i] = 36;
            clipLatched[i] = true;
        }
        else if (clipTicks[i] > 0)
        {
            if (--clipTicks[i] == 0)
                changed = true;
        }
    }
    if (changed)
        repaint();
}

void MegaDelayEditor::IoPeakMeter::mouseDown (const juce::MouseEvent&)
{
    clipLatched.fill (false);
    clipTicks.fill (0);
    holdNorm.fill (0.0f);
    holdTicks.fill (0);
    repaint();
}

void MegaDelayEditor::IoPeakMeter::paint (juce::Graphics& g)
{
    const auto b = getLocalBounds().toFloat();
    if (b.isEmpty())
        return;

    g.setColour (juce::Colour (kChassisSeam));
    g.fillRoundedRectangle (b, 2.0f);
    const auto glass = b.reduced (1.0f);
    g.setColour (juce::Colour (kBgVfdScreen));
    g.fillRoundedRectangle (glass, 1.5f);
    g.setColour (juce::Colour (0x55000000));
    g.drawHorizontalLine (juce::roundToInt (glass.getY() + 1.0f), glass.getX() + 1.0f, glass.getRight() - 1.0f);
    g.setColour (juce::Colour (kVfdBezel));
    g.drawRoundedRectangle (glass.reduced (0.5f), 1.5f, 1.0f);

    const bool compact = (b.getHeight() < 36.0f);
    const float labelH = compact ? 0.0f : 10.0f;
    const auto inner = glass.reduced (compact ? 2.0f : 3.0f, compact ? 2.0f : 3.0f);
    const float barTop = inner.getY();
    const float barH = juce::jmax (10.0f, inner.getHeight() - (compact ? 0.0f : (labelH + 1.0f)));
    const float midX = inner.getCentreX();

    // Subtle divider between IN and OUT stereo pairs
    g.setColour (juce::Colour (0x20ffffff));
    g.drawVerticalLine (juce::roundToInt (midX), barTop, barTop + barH);

    const float pairW = (inner.getWidth() - 3.0f) * 0.5f;
    const float barW = juce::jmax (2.0f, (pairW - 1.5f) * 0.5f);
    const std::array<float, 4> xs {
        inner.getX(),
        inner.getX() + barW + 1.5f,
        midX + 1.5f,
        midX + 1.5f + barW + 1.5f
    };

    const int numSegs = compact ? 6 : 10;
    const float segGap = 1.2f;
    const float segH = juce::jmax (1.5f, (barH - segGap * static_cast<float> (numSegs - 1)) / static_cast<float> (numSegs));

    for (size_t ch = 0; ch < 4; ++ch)
    {
        const float bx = xs[ch];
        const float lv = envNorm[ch];
        const float hd = holdNorm[ch];
        const int litSegs = juce::jlimit (0, numSegs, static_cast<int> (std::ceil (lv * static_cast<float> (numSegs))));
        const int holdSeg = (hd > 0.02f) ? juce::jlimit (0, numSegs - 1, static_cast<int> (std::floor (hd * static_cast<float> (numSegs) - 0.01f))) : -1;

        for (int s = 0; s < numSegs; ++s)
        {
            const float sy = barTop + barH - static_cast<float> (s + 1) * segH - static_cast<float> (s) * segGap;
            const bool isTop = (s == numSegs - 1);
            const bool isHot = (s >= numSegs - (compact ? 2 : 3) && ! isTop);
            const bool on = (s < litSegs) || (s == holdSeg) || (isTop && (clipTicks[ch] > 0 || clipLatched[ch]));
            if (on)
            {
                const juce::Colour c = isTop ? juce::Colour (kDangerRed)
                                             : (isHot ? juce::Colour (kSoloAmber) : juce::Colour (kVfdAccent));
                g.setColour (c.withAlpha (s < litSegs || (isTop && (clipTicks[ch] > 0 || clipLatched[ch])) ? 0.95f : 0.72f));
            }
            else
            {
                g.setColour (juce::Colour (0x1c74c69d));
            }
            g.fillRoundedRectangle (bx, sy, barW, segH, 0.6f);
        }
    }

    if (! compact)
    {
        g.setFont (juce::FontOptions (juce::Font::getDefaultSansSerifFontName(), 7.0f, juce::Font::bold));
        g.setColour (juce::Colour (kVfdTextMuted));
        const float halfGlassW = (glass.getWidth() - 2.0f) * 0.5f;
        const int labelY = juce::roundToInt (barTop + barH + 1.0f);
        const int labelHi = juce::roundToInt (labelH);
        g.drawFittedText ("IN",  juce::Rectangle<int> (juce::roundToInt (glass.getX() + 1.0f), labelY, juce::roundToInt (halfGlassW), labelHi), juce::Justification::centred, 1, 0.75f);
        g.drawFittedText ("OUT", juce::Rectangle<int> (juce::roundToInt (midX + 0.5f),          labelY, juce::roundToInt (halfGlassW), labelHi), juce::Justification::centred, 1, 0.72f);
    }
}

//==============================================================================
// MegaDelayEditor::TapResourceMeter
//==============================================================================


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

    if (changed || getTooltip().isEmpty())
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

    g.setFont (juce::FontOptions (juce::Font::getDefaultSansSerifFontName(), 8.5f, juce::Font::bold));
    g.setColour (cpuWhole >= 25 ? juce::Colour (kSoloAmber) : juce::Colour (0xffffffff));
    g.drawFittedText (cpuText, topHalf.toNearestInt(), juce::Justification::centred, 1, 1.0f);

    g.setFont (juce::FontOptions (juce::Font::getDefaultSansSerifFontName(), 8.0f, juce::Font::bold));
    g.setColour (juce::Colour (kVfdText));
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
    // Ignore right-clicks / popup menu triggers so MIDI Learn context menu never sticks WARP/Rubber/Brake ON.
    if (e.mods.isPopupMenu() || ! e.mods.isLeftButtonDown())
        return;

    juce::TextButton::mouseDown (e);
    if (isEnabled())
        setHeld (true);
}

void MegaDelayEditor::MomentaryChickletButton::mouseUp (const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu())
    {
        setHeld (false);
        return;
    }

    juce::TextButton::mouseUp (e);
    setHeld (false);
}

void MegaDelayEditor::MomentaryChickletButton::visibilityChanged()
{
    if (! isShowing())
        setHeld (false);
}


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
                    l->setFont (juce::FontOptions (juce::Font::getDefaultSansSerifFontName(), 11.0f, juce::Font::plain));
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
    auto& box = juce::CallOutBox::launchAsynchronously (std::move (content), targetInParent, &parent);
    box.setLookAndFeel (&lf);
    box.setDismissalMouseClicksAreAlwaysConsumed (true);
    applyCalloutLabelMetrics (*rawContent);
    return box;
}
