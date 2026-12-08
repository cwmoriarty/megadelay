#include "RoutingDiagram.h"
#include <algorithm>
#include <cmath>
#include <numeric>
#include <vector>

namespace
{
constexpr juce::uint32 kRdChassisSeam = 0xff0a0b0d;
constexpr juce::uint32 kRdBezel       = 0xff1a1c1f;
constexpr juce::uint32 kRdScreen      = 0xff080c0a;
constexpr juce::uint32 kRdRim         = 0xff2b332f;
constexpr juce::uint32 kRdNodeBg      = 0xff151b18;
constexpr juce::uint32 kRdNodeBgHover = 0xff1e2723;
constexpr juce::uint32 kRdSilkRule    = 0x34e6e8eb;
constexpr juce::uint32 kRdWireDim     = 0xff3b5248;
constexpr juce::uint32 kRdTextPrimary = 0xffe6e8eb;
constexpr juce::uint32 kRdTextWhite   = 0xffffffff;
constexpr juce::uint32 kRdTextSecond  = 0xff9aa0a6;
constexpr juce::uint32 kRdTextMuted   = 0xff5e786b;
constexpr juce::uint32 kRdAccentGreen = 0xff74c69d;
constexpr juce::uint32 kRdAccentInk   = 0xff0c1f17;
constexpr juce::uint32 kRdDangerRed   = 0xffde4f4f;
constexpr juce::uint32 kRdSoloAmber   = 0xffe5a93c;

juce::String rdTapParamId (int tapIndex, const char* suffix)
{
    return "tap" + juce::String (tapIndex) + suffix;
}

juce::String formatMsShort (float ms)
{
    if (ms >= 1000.0f)
        return juce::String (ms, 0) + " MS";
    return juce::String (ms, 1) + " MS";
}

juce::String formatDbShort (float gainLinear)
{
    if (gainLinear <= 0.001f)
        return "-INF";
    const float db = juce::Decibels::gainToDecibels (gainLinear);
    return (db > 0.05f ? "+" : "") + juce::String (db, 1) + " DB";
}

juce::String formatRamShort (size_t bytes, bool)
{
    const int mb = juce::jmax (0, juce::roundToInt (static_cast<double> (bytes) / (1024.0 * 1024.0)));
    return juce::String (mb) + "MB";
}

void drawArrowHead (juce::Graphics& g, juce::Point<float> tip, float angleRadians, float length, float halfWidth, juce::Colour col)
{
    juce::Path p;
    p.addTriangle ({ 0.0f, 0.0f }, { -length, -halfWidth }, { -length, halfWidth });
    p.applyTransform (juce::AffineTransform::rotation (angleRadians).translated (tip.x, tip.y));
    g.setColour (col);
    g.fillPath (p);
}

// Thick rounded-cap, rounded-join LS-2 style pedal faceplate arrow pointing right (x0 -> x1 at y)
void drawLs2ArrowRight (juce::Graphics& g, float x0, float x1, float y, juce::Colour col)
{
    const float armDx = 5.6f;
    const float armDy = 5.0f;

    juce::Path shaft;
    shaft.startNewSubPath (x0, y);
    shaft.lineTo (x1 - 0.8f, y);

    juce::Path head;
    head.startNewSubPath (x1 - armDx, y - armDy);
    head.lineTo (x1, y);
    head.lineTo (x1 - armDx, y + armDy);

    const juce::PathStrokeType stroke (2.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded);
    g.setColour (col);
    g.strokePath (shaft, stroke);
    g.strokePath (head, stroke);
}

// LS-2 style silkscreen "INPUT ->" terminal (bold geometric sans text directly on panel + chunky rounded arrow)
void drawLs2InputTerminal (juce::Graphics& g, float arrowTipX, float cy)
{
    const auto ink = juce::Colour (kRdTextPrimary);
    const float arrowStart = arrowTipX - 15.5f;
    drawLs2ArrowRight (g, arrowStart, arrowTipX, cy, ink);

    g.setFont (juce::FontOptions ("Google Sans", 13.0f, juce::Font::bold));
    g.setColour (ink);
    g.drawText ("INPUT",
                juce::Rectangle<float> (arrowStart - 54.0f, cy - 9.0f, 48.0f, 18.0f),
                juce::Justification::centredRight,
                false);
}

// LS-2 style silkscreen "-> OUTPUT" terminal
void drawLs2OutputTerminal (juce::Graphics& g, float arrowTailX, float cy)
{
    const auto ink = juce::Colour (kRdTextPrimary);
    const float arrowTip = arrowTailX + 15.5f;
    drawLs2ArrowRight (g, arrowTailX, arrowTip, cy, ink);

    g.setFont (juce::FontOptions ("Google Sans", 13.0f, juce::Font::bold));
    g.setColour (ink);
    g.drawText ("OUTPUT",
                juce::Rectangle<float> (arrowTip + 6.0f, cy - 9.0f, 64.0f, 18.0f),
                juce::Justification::centredLeft,
                false);
}

// The tape loop is a rounded rectangle (a superellipse), like a tape path around two reels
constexpr float kLoopExp = 3.0f;

juce::Point<float> loopPoint (float cx, float cy, float rx, float ry, float ang) noexcept
{
    const float c = std::cos (ang);
    const float s = std::sin (ang);
    const float e = 2.0f / kLoopExp;
    return { cx + std::copysign (std::pow (std::abs (c), e), c) * rx,
             cy + std::copysign (std::pow (std::abs (s), e), s) * ry };
}

juce::Point<float> loopNormal (float cx, float cy, float rx, float ry, float ang) noexcept
{
    const auto p = loopPoint (cx, cy, rx, ry, ang);
    const float dx = (p.x - cx) / rx;
    const float dy = (p.y - cy) / ry;
    juce::Point<float> n (std::copysign (std::pow (std::abs (dx), kLoopExp - 1.0f), dx) / rx,
                          std::copysign (std::pow (std::abs (dy), kLoopExp - 1.0f), dy) / ry);
    const float len = n.getDistanceFromOrigin();
    return len > 1.0e-5f ? n / len : juce::Point<float> (0.0f, -1.0f);
}

juce::Rectangle<float> drawTimePillOnConnector (juce::Graphics& g, juce::Point<float> centre, const juce::String& text, bool bright)
{
    g.setFont (juce::FontOptions ("Google Sans", 9.0f, juce::Font::bold));
    const float w = juce::jmax (38.0f, std::ceil (juce::GlyphArrangement::getStringWidth (g.getCurrentFont(), text)) + 8.0f);
    const juce::Rectangle<float> pill (centre.x - w * 0.5f, centre.y - 7.0f, w, 14.0f);

    g.setColour (juce::Colour (kRdScreen));
    g.fillRoundedRectangle (pill, 1.5f);
    g.setColour (bright ? juce::Colour (kRdAccentGreen).withAlpha (0.65f) : juce::Colour (kRdRim));
    g.drawRoundedRectangle (pill.reduced (0.5f), 1.5f, 1.0f);

    g.setColour (bright ? juce::Colour (kRdAccentGreen) : juce::Colour (kRdTextSecond));
    g.drawText (text, pill, juce::Justification::centred, false);
    return pill;
}

// Physical chamfered magnetic tape head mounted against the tape ribbon at `tapePt` along `outwardNormal`
void drawMagneticTapeHead (juce::Graphics& g,
                           juce::Point<float> tapePt,
                           juce::Point<float> outwardNormal,
                           float pulse,
                           bool isRecordHead,
                           bool audible,
                           bool hovered)
{
    const float ang = std::atan2 (outwardNormal.y, outwardNormal.x);
    const float scale = 1.0f + pulse * 0.11f;

    // Local coordinates: x = 0 is the tape surface, +x points radially outward from the tape
    juce::Path housing;
    housing.startNewSubPath (0.5f, -4.8f * scale);
    housing.lineTo (3.5f * scale, -7.8f * scale);
    housing.lineTo (13.5f * scale, -8.4f * scale);
    housing.lineTo (13.5f * scale, 8.4f * scale);
    housing.lineTo (3.5f * scale, 7.8f * scale);
    housing.lineTo (0.5f, 4.8f * scale);
    housing.closeSubPath();

    const auto xf = juce::AffineTransform::rotation (ang).translated (tapePt.x, tapePt.y);
    housing.applyTransform (xf);

    if (pulse > 0.02f)
    {
        g.setColour (juce::Colour (kRdAccentGreen).withAlpha (0.28f * pulse));
        g.fillEllipse (tapePt.x - 9.0f, tapePt.y - 9.0f, 18.0f, 18.0f);
    }

    g.setColour (juce::Colour (hovered ? 0xff222d28 : 0xff161e1a));
    g.fillPath (housing);

    const auto rimCol = isRecordHead
                            ? juce::Colour (kRdTextPrimary)
                            : (audible ? juce::Colour (kRdAccentGreen).interpolatedWith (juce::Colour (kRdTextWhite), pulse * 0.45f)
                                       : juce::Colour (kRdWireDim));
    g.setColour (rimCol);
    g.strokePath (housing, juce::PathStrokeType (hovered || pulse > 0.15f ? 1.5f : 1.15f));

    // Internal mu-metal core window
    juce::Path core;
    core.addRoundedRectangle (4.8f * scale, -4.2f * scale, 5.8f * scale, 8.4f * scale, 1.0f);
    core.applyTransform (xf);
    g.setColour (rimCol.withAlpha (0.45f));
    g.strokePath (core, juce::PathStrokeType (0.9f));

    // Pole-piece magnetic gap slit right at tape contact
    juce::Point<float> gapA (0.0f, -2.2f * scale);
    juce::Point<float> gapB (2.8f * scale, 0.0f);
    gapA.applyTransform (xf);
    gapB.applyTransform (xf);
    g.setColour (pulse > 0.05f ? juce::Colour (kRdTextWhite) : rimCol);
    g.drawLine (tapePt.x, tapePt.y, gapB.x, gapB.y, 1.8f);
}

void drawTapBlockCard (juce::Graphics& g,
                       const juce::Rectangle<float>& baseBox,
                       int tapIndex,
                       const juce::String& tapTitle,
                       float gainLinear,
                       float cpuPercent,
                       size_t ramBytes,
                       float pulse,
                       bool showCpuRam,
                       bool isSerial,
                       bool audible,
                       bool muted,
                       bool soloed,
                       bool hasPlugin,
                       bool hovered)
{
    const auto box = (pulse > 0.01f)
                         ? baseBox.expanded (pulse * 2.2f, pulse * 1.4f)
                         : baseBox;

    if (pulse > 0.02f)
    {
        g.setColour (juce::Colour (kRdAccentGreen).withAlpha (pulse * 0.22f));
        g.fillRoundedRectangle (box.expanded (1.8f), 3.0f);
    }

    const auto bgCol = juce::Colour (hovered ? kRdNodeBgHover : kRdNodeBg)
                           .interpolatedWith (juce::Colour (0xff21332a), pulse * 0.35f);
    g.setColour (bgCol);
    g.fillRoundedRectangle (box, 2.0f);

    auto borderCol = soloed ? juce::Colour (kRdSoloAmber)
                   : (muted ? juce::Colour (kRdDangerRed).withAlpha (0.75f)
                   : (audible ? juce::Colour (kRdAccentGreen).withAlpha (hovered ? 0.95f : 0.68f)
                              : juce::Colour (kRdRim)));
    if (pulse > 0.02f && audible)
        borderCol = borderCol.interpolatedWith (juce::Colour (kRdTextWhite), pulse * 0.42f);

    g.setColour (borderCol);
    g.drawRoundedRectangle (box.reduced (0.5f), 2.0f, (hovered || pulse > 0.12f) ? 1.45f : 1.0f);

    const bool twoLine = box.getHeight() >= 25.0f;
    auto inner = box.reduced (4.0f, twoLine ? 3.0f : 2.0f);
    const juce::String numStr = juce::String (tapIndex + 1).paddedLeft ('0', 2);
    const juce::String modeTag = (tapIndex == 0) ? "IN" : (isSerial ? "S" : "P");

    if (twoLine)
    {
        auto topRow = inner.removeFromTop (juce::jmin (14.0f, inner.getHeight() * 0.54f));
        inner.removeFromTop (2.0f);
        auto botRow = inner;

        // Inverted tap number badge ("01".."16")
        const auto badgeRect = topRow.removeFromLeft (18.0f).withSizeKeepingCentre (18.0f, 12.5f);
        g.setColour (audible ? juce::Colour (kRdAccentGreen) : juce::Colour (kRdTextMuted));
        g.fillRoundedRectangle (badgeRect, 1.2f);
        g.setFont (juce::FontOptions ("Google Sans", 9.0f, juce::Font::bold));
        g.setColour (juce::Colour (kRdAccentInk));
        g.drawText (numStr, badgeRect, juce::Justification::centred, false);

        // Routing tag pill on far right ("IN" / "P" / "S")
        const auto routeRect = topRow.removeFromRight (16.0f).withSizeKeepingCentre (15.0f, 12.0f);
        g.setColour (isSerial ? juce::Colour (kRdAccentGreen).withAlpha (0.22f) : juce::Colour (0xff101512));
        g.fillRoundedRectangle (routeRect, 1.2f);
        g.setFont (juce::FontOptions ("Google Sans", 8.5f, juce::Font::bold));
        g.setColour (isSerial ? juce::Colour (kRdAccentGreen) : juce::Colour (kRdTextMuted));
        g.drawText (modeTag, routeRect, juce::Justification::centred, false);

        if (hasPlugin)
        {
            const auto dotArea = topRow.removeFromRight (7.0f);
            g.setColour (juce::Colour (kRdTextPrimary));
            g.fillEllipse (dotArea.getCentreX() - 2.0f, dotArea.getCentreY() - 2.0f, 4.0f, 4.0f);
        }

        topRow.removeFromLeft (4.0f);
        g.setFont (juce::FontOptions ("Google Sans", 10.0f, juce::Font::bold));
        g.setColour (audible ? juce::Colour (kRdTextPrimary) : juce::Colour (kRdTextSecond));
        g.drawFittedText (tapTitle, topRow.toNearestInt(), juce::Justification::centredLeft, 1, 1.0f);

        // Bottom row: Segmented VFD level meter + white CPU/RAM (in Schematic) + DB readout
        const float dbW = showCpuRam ? 42.0f : 44.0f;
        const auto dbRect = botRow.removeFromRight (dbW);
        g.setFont (juce::FontOptions ("Google Sans", 8.5f, juce::Font::plain));
        g.setColour (audible ? juce::Colour (kRdAccentGreen) : juce::Colour (kRdTextMuted));
        g.drawText (formatDbShort (gainLinear), dbRect, juce::Justification::centredRight, false);

        if (showCpuRam)
        {
            const bool compactStats = botRow.getWidth() < 118.0f;
            const bool mediumStats  = botRow.getWidth() < 160.0f;
            const juce::String cpuStr = juce::String (juce::jlimit (0, 999, juce::roundToInt (cpuPercent))) + "%";
            const juce::String ramStr = formatRamShort (ramBytes, compactStats);
            const juce::String statsText = compactStats
                                               ? (cpuStr + " " + ramStr)
                                               : ("CPU " + cpuStr + (mediumStats ? " RAM " : "  RAM ") + ramStr);

            const float meterW = mediumStats ? 30.0f : 48.0f;
            auto meterArea = botRow.removeFromLeft (meterW).reduced (0.0f, 1.0f);
            const int kSegments = mediumStats ? 5 : 8;
            const float gap = 1.4f;
            const float segW = juce::jmax (2.0f, (meterArea.getWidth() - gap * static_cast<float> (kSegments - 1)) / static_cast<float> (kSegments));
            const float normLevel = juce::jlimit (0.0f, 1.0f, gainLinear * 0.5f);
            const int litCount = juce::roundToInt (normLevel * static_cast<float> (kSegments));

            for (int s = 0; s < kSegments; ++s)
            {
                const float sx = meterArea.getX() + static_cast<float> (s) * (segW + gap);
                const bool lit = (s < litCount) && ! muted;
                const bool overUnity = s >= (kSegments / 2);
                const auto litCol = audible
                                        ? (overUnity ? juce::Colour (0xff9be3bd) : juce::Colour (kRdAccentGreen))
                                        : juce::Colour (kRdTextMuted);
                g.setColour (lit ? litCol : juce::Colour (0xff0e1411));
                g.fillRect (sx, meterArea.getY() + 1.0f, segW, juce::jmax (3.0f, meterArea.getHeight() - 2.0f));
            }

            botRow.removeFromLeft (4.0f);
            botRow.removeFromRight (3.0f);
            g.setFont (juce::FontOptions ("Google Sans", 8.5f, juce::Font::bold));
            g.setColour (juce::Colour (kRdTextWhite));
            g.drawFittedText (statsText, botRow.toNearestInt(), juce::Justification::centred, 1, 1.0f);
        }
        else
        {
            botRow.removeFromRight (4.0f);
            const int kSegments = 8;
            const float gap = 1.5f;
            const float segW = juce::jmax (2.0f, (botRow.getWidth() - gap * static_cast<float> (kSegments - 1)) / static_cast<float> (kSegments));
            const float normLevel = juce::jlimit (0.0f, 1.0f, gainLinear * 0.5f);
            const int litCount = juce::roundToInt (normLevel * static_cast<float> (kSegments));

            for (int s = 0; s < kSegments; ++s)
            {
                const float sx = botRow.getX() + static_cast<float> (s) * (segW + gap);
                const bool lit = (s < litCount) && ! muted;
                const bool overUnity = s >= (kSegments / 2);
                const auto litCol = audible
                                        ? (overUnity ? juce::Colour (0xff9be3bd) : juce::Colour (kRdAccentGreen))
                                        : juce::Colour (kRdTextMuted);
                g.setColour (lit ? litCol : juce::Colour (0xff0e1411));
                g.fillRect (sx, botRow.getY() + 1.5f, segW, juce::jmax (3.0f, botRow.getHeight() - 3.0f));
            }

            const float unityX = botRow.getX() + static_cast<float> (kSegments / 2) * (segW + gap) - gap * 0.5f;
            g.setColour (juce::Colour (kRdSilkRule));
            g.drawVerticalLine (juce::roundToInt (unityX), botRow.getY(), botRow.getBottom());
        }
    }
    else
    {
        // Compact single-line layout (for 13-16 parallel rows in short windows)
        const auto badgeRect = inner.removeFromLeft (17.0f).withSizeKeepingCentre (17.0f, juce::jmin (12.0f, inner.getHeight()));
        g.setColour (audible ? juce::Colour (kRdAccentGreen) : juce::Colour (kRdTextMuted));
        g.fillRoundedRectangle (badgeRect, 1.2f);
        g.setFont (juce::FontOptions ("Google Sans", 8.5f, juce::Font::bold));
        g.setColour (juce::Colour (kRdAccentInk));
        g.drawText (numStr, badgeRect, juce::Justification::centred, false);

        const auto routeRect = inner.removeFromRight (14.0f);
        g.setFont (juce::FontOptions ("Google Sans", 8.0f, juce::Font::bold));
        g.setColour (isSerial ? juce::Colour (kRdAccentGreen) : juce::Colour (kRdTextMuted));
        g.drawText (modeTag, routeRect, juce::Justification::centred, false);

        if (showCpuRam)
        {
            const juce::String statsText = juce::String (juce::jlimit (0, 999, juce::roundToInt (cpuPercent))) + "% " + formatRamShort (ramBytes, true);
            const auto statsRect = inner.removeFromRight (66.0f);
            g.setFont (juce::FontOptions ("Google Sans", 8.0f, juce::Font::bold));
            g.setColour (juce::Colour (kRdTextWhite));
            g.drawFittedText (statsText, statsRect.toNearestInt(), juce::Justification::centredRight, 1, 1.0f);
            inner.removeFromRight (3.0f);
        }

        auto meterRect = inner.removeFromRight (28.0f).reduced (1.0f, 3.0f);
        g.setColour (juce::Colour (0xff0e1411));
        g.fillRect (meterRect);
        const float fillW = meterRect.getWidth() * juce::jlimit (0.0f, 1.0f, gainLinear * 0.5f);
        g.setColour (audible ? juce::Colour (kRdAccentGreen) : juce::Colour (kRdTextMuted));
        g.fillRect (meterRect.withWidth (fillW));

        inner.removeFromLeft (3.0f);
        inner.removeFromRight (3.0f);
        g.setFont (juce::FontOptions ("Google Sans", 9.0f, juce::Font::bold));
        g.setColour (audible ? juce::Colour (kRdTextPrimary) : juce::Colour (kRdTextSecond));
        g.drawFittedText (tapTitle, inner.toNearestInt(), juce::Justification::centredLeft, 1, 1.0f);
    }
}
class PlayheadInlineEditor : public juce::TextEditor
{
public:
    PlayheadInlineEditor() : juce::TextEditor ("TapNameEditor") {}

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

RoutingDiagram::RoutingDiagram (MegaDelayProcessor& processor)
    : proc (processor)
{
    setOpaque (false);
}

RoutingDiagram::~RoutingDiagram()
{
    cancelTimeEdit();
    cancelNameEdit();
    endActiveGesture();
}

void RoutingDiagram::endActiveGesture() noexcept
{
    if (activeGainGestureParam != nullptr)
    {
        activeGainGestureParam->endChangeGesture();
        activeGainGestureParam = nullptr;
    }
}

void RoutingDiagram::updateNameEditorBounds()
{
    if (nameEditor == nullptr || editingTap < 0 || editingTap >= proc.getActiveTapCount())
        return;

    const auto box = getTapNodeBounds (editingTap);
    if (box.isEmpty())
        return;

    const bool twoLine = box.getHeight() >= 25.0f;
    const int x = juce::roundToInt (box.getX() + 24.0f);
    const int y = juce::roundToInt (twoLine ? (box.getY() + 2.0f) : (box.getCentreY() - 8.5f));
    const int w = juce::jmax (72, juce::roundToInt (box.getWidth() - 44.0f));
    const int h = twoLine ? 16 : 17;

    const auto safeArea = getLocalBounds().reduced (6);
    nameEditor->setBounds (juce::Rectangle<int> (x, y, w, h).constrainedWithin (safeArea));
}

void RoutingDiagram::beginNameEdit (int tapIndex)
{
    if (tapIndex < 0 || tapIndex >= proc.getActiveTapCount())
        return;

    commitNameEdit();
    editingTap = tapIndex;
    editingOriginalName = proc.getTapCustomName (tapIndex);
    editingStartMs = juce::Time::getMillisecondCounter();

    auto ed = std::make_unique<PlayheadInlineEditor>();
    ed->openedMs = editingStartMs;
    ed->setMultiLine (false);
    ed->setReturnKeyStartsNewLine (false);
    ed->setScrollbarsShown (false);
    ed->setPopupMenuEnabled (true);
    ed->setWantsKeyboardFocus (true);
    ed->setInputRestrictions (32);
    ed->setFont (juce::FontOptions ("Google Sans", 10.0f, juce::Font::bold));
    ed->setIndents (4, 1);
    ed->setBorder (juce::BorderSize<int> (1));
    ed->setColour (juce::TextEditor::backgroundColourId, juce::Colour (0xff0a0e0c));
    ed->setColour (juce::TextEditor::textColourId, juce::Colour (kRdAccentGreen));
    ed->setColour (juce::TextEditor::highlightColourId, juce::Colour (0x4474c69d));
    ed->setColour (juce::TextEditor::highlightedTextColourId, juce::Colour (kRdTextWhite));
    ed->setColour (juce::TextEditor::outlineColourId, juce::Colour (kRdAccentGreen));
    ed->setColour (juce::TextEditor::focusedOutlineColourId, juce::Colour (0xff8fd4b2));
    ed->setTextToShowWhenEmpty ("Tap " + juce::String (tapIndex + 1).paddedLeft ('0', 2),
                                juce::Colour (kRdTextMuted));
    ed->setText (editingOriginalName, false);
    ed->selectAll();

    juce::Component::SafePointer<RoutingDiagram> safeThis (this);
    ed->onTextChange = [safeThis]
    {
        if (safeThis != nullptr && safeThis->nameEditor != nullptr && safeThis->editingTap >= 0)
            safeThis->proc.setTapCustomName (safeThis->editingTap, safeThis->nameEditor->getText());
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
    ed->onQuickDoubleClick = [safeThis, tapIndex]
    {
        if (safeThis != nullptr)
        {
            safeThis->cancelNameEdit();
            if (safeThis->onOpenTapGui != nullptr)
                safeThis->onOpenTapGui (tapIndex);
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

void RoutingDiagram::commitNameEdit()
{
    if (nameEditor == nullptr)
        return;

    const int targetTap = editingTap;
    editingTap = -1;

    auto ed = std::move (nameEditor);
    ed->onTextChange = nullptr;
    ed->onReturnKey = nullptr;
    ed->onEscapeKey = nullptr;
    ed->onFocusLost = nullptr;

    if (targetTap >= 0 && targetTap < kNumTaps)
        proc.setTapCustomName (targetTap, ed->getText());

    removeChildComponent (ed.get());
    repaint();
}

void RoutingDiagram::cancelNameEdit()
{
    if (nameEditor == nullptr)
        return;

    const int targetTap = editingTap;
    const auto origName = editingOriginalName;
    editingTap = -1;

    auto ed = std::move (nameEditor);
    ed->onTextChange = nullptr;
    ed->onReturnKey = nullptr;
    ed->onEscapeKey = nullptr;
    ed->onFocusLost = nullptr;

    if (targetTap >= 0 && targetTap < kNumTaps)
        proc.setTapCustomName (targetTap, origName);

    removeChildComponent (ed.get());
    repaint();
}

void RoutingDiagram::addPill (juce::Rectangle<float> rect, int tap, float baseMs, float valueMs) const
{
    if (numPillHits < kNumTaps)
        pillHits[static_cast<size_t> (numPillHits++)] = { rect, tap, baseMs, valueMs };
}

int RoutingDiagram::hitTestTimePill (juce::Point<float> pt) const noexcept
{
    for (int i = 0; i < numPillHits; ++i)
        if (pillHits[static_cast<size_t> (i)].rect.expanded (2.0f).contains (pt))
            return i;
    return -1;
}

void RoutingDiagram::beginTimeEdit (int pillIndex)
{
    if (pillIndex < 0 || pillIndex >= numPillHits)
        return;

    const auto pill = pillHits[static_cast<size_t> (pillIndex)];
    if (pill.tap < 0 || pill.tap >= proc.getActiveTapCount())
        return;

    commitNameEdit();
    cancelTimeEdit();

    editingTimeTap = pill.tap;
    editingTimeBaseMs = pill.baseMs;
    editingTimeStartMs = juce::Time::getMillisecondCounter();

    auto ed = std::make_unique<juce::TextEditor> ("TimeEditor");
    ed->setMultiLine (false);
    ed->setReturnKeyStartsNewLine (false);
    ed->setScrollbarsShown (false);
    ed->setWantsKeyboardFocus (true);
    ed->setInputRestrictions (8, "0123456789.");
    ed->setJustification (juce::Justification::centred);
    ed->setFont (juce::FontOptions ("Google Sans", 10.0f, juce::Font::bold));
    ed->setIndents (2, 1);
    ed->setBorder (juce::BorderSize<int> (1));
    ed->setColour (juce::TextEditor::backgroundColourId, juce::Colour (0xff0a0e0c));
    ed->setColour (juce::TextEditor::textColourId, juce::Colour (kRdAccentGreen));
    ed->setColour (juce::TextEditor::highlightColourId, juce::Colour (0x4474c69d));
    ed->setColour (juce::TextEditor::highlightedTextColourId, juce::Colour (kRdTextWhite));
    ed->setColour (juce::TextEditor::outlineColourId, juce::Colour (kRdAccentGreen));
    ed->setColour (juce::TextEditor::focusedOutlineColourId, juce::Colour (0xff8fd4b2));
    ed->setText (juce::String (pill.valueMs, 1), false);
    ed->selectAll();

    const auto area = pill.rect.withSizeKeepingCentre (juce::jmax (64.0f, pill.rect.getWidth()), 16.0f)
                          .toNearestInt().constrainedWithin (getLocalBounds().reduced (4));
    ed->setBounds (area);

    juce::Component::SafePointer<RoutingDiagram> safeThis (this);
    ed->onReturnKey = [safeThis] { if (safeThis != nullptr) safeThis->commitTimeEdit(); };
    ed->onEscapeKey = [safeThis] { if (safeThis != nullptr) safeThis->cancelTimeEdit(); };
    ed->onFocusLost = [safeThis]
    {
        if (safeThis == nullptr || safeThis->timeEditor == nullptr)
            return;

        if ((juce::Time::getMillisecondCounter() - safeThis->editingTimeStartMs) < 180u)
        {
            safeThis->timeEditor->grabKeyboardFocus();
            return;
        }
        safeThis->commitTimeEdit();
    };

    timeEditor = std::move (ed);
    addAndMakeVisible (*timeEditor);
    timeEditor->toFront (true);

    juce::Component::SafePointer<juce::TextEditor> safeEd (timeEditor.get());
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

void RoutingDiagram::commitTimeEdit()
{
    if (timeEditor == nullptr)
        return;

    const int tap = editingTimeTap;
    const float baseMs = editingTimeBaseMs;
    editingTimeTap = -1;

    auto ed = std::move (timeEditor);
    ed->onReturnKey = nullptr;
    ed->onEscapeKey = nullptr;
    ed->onFocusLost = nullptr;

    const auto text = ed->getText().trim();
    removeChildComponent (ed.get());

    if (tap >= 0 && tap < proc.getActiveTapCount() && text.containsAnyOf ("0123456789"))
    {
        const float typed = static_cast<float> (text.getDoubleValue());
        if (std::isfinite (typed) && typed > 0.0f)
        {
            auto& apvts = proc.getAPVTS();
            auto* ft = apvts.getParameter (rdTapParamId (tap, "freeTime"));
            auto* fr = apvts.getParameter (rdTapParamId (tap, "freeRatio"));
            if (ft != nullptr) ft->beginChangeGesture();
            if (fr != nullptr) fr->beginChangeGesture();
            proc.setTapFreeDelayMs (tap, baseMs + typed);
            if (fr != nullptr) fr->endChangeGesture();
            if (ft != nullptr) ft->endChangeGesture();
        }
    }
    repaint();
}

void RoutingDiagram::cancelTimeEdit()
{
    if (timeEditor == nullptr)
        return;

    editingTimeTap = -1;
    auto ed = std::move (timeEditor);
    ed->onReturnKey = nullptr;
    ed->onEscapeKey = nullptr;
    ed->onFocusLost = nullptr;
    removeChildComponent (ed.get());
    repaint();
}

void RoutingDiagram::quantizeTapDelay (int tapIndex)
{
    if (tapIndex < 0 || tapIndex >= proc.getActiveTapCount())
        return;

    auto& apvts = proc.getAPVTS();
    const float currentMs = proc.getTapEffectiveDelayMs (tapIndex);

    float baseMs = 500.0f;
    if (const auto* timeRaw = apvts.getRawParameterValue ("timeMs"))
        baseMs = juce::jmax (1.0f, timeRaw->load (std::memory_order_relaxed));

    int bestIdx = 0;
    double bestDiff = 1.0e9;
    for (int s = 0; s < kNumSubdivs; ++s)
    {
        const double candidateMs = static_cast<double> (baseMs) * static_cast<double> (kSubdivTable[static_cast<size_t> (s)].multiplier);
        const double diff = std::abs (candidateMs - static_cast<double> (currentMs));
        if (diff < bestDiff)
        {
            bestDiff = diff;
            bestIdx = s;
        }
    }

    proc.clearTapFreeTime (tapIndex);
    if (auto* subdivParam = apvts.getParameter (rdTapParamId (tapIndex, "subdiv")))
    {
        subdivParam->beginChangeGesture();
        subdivParam->setValueNotifyingHost (subdivParam->convertTo0to1 (static_cast<float> (bestIdx)));
        subdivParam->endChangeGesture();
    }
    repaint();
}

void RoutingDiagram::setCircularMode (bool circular) noexcept
{
    if (circularMode != circular)
    {
        commitNameEdit();
        cancelTimeEdit();
        circularMode = circular;
        hoveredTap = -1;
        repaint();
    }
}

bool RoutingDiagram::advancePlayhead (float deltaSeconds) noexcept
{
    std::array<TapLayoutInfo, kNumTaps> layout {};
    int active = 0, chains = 0;
    float maxMs = 500.0f;
    computeLayout (layout, active, chains, maxMs);

    const float loopSec = juce::jmax (0.25f, maxMs * 0.001f);

    // Update lock-free real-time per-tap playback pulse envelope (~110 ms smooth release)
    const float releaseDecay = std::exp (-juce::jmax (0.001f, deltaSeconds) * 9.0f);
    bool anyLit = false;
    for (int i = 0; i < kNumTaps; ++i)
    {
        const float peak = proc.getTap (i).consumeOutputPeak();
        float targetPulse = 0.0f;
        if (i < active && layout[static_cast<size_t> (i)].audible && peak > 0.004f)
        {
            const float db = juce::Decibels::gainToDecibels (peak, -48.0f);
            targetPulse = juce::jlimit (0.0f, 1.0f, (db + 48.0f) / 42.0f);
        }

        auto& env = tapPulseEnv[static_cast<size_t> (i)];
        env = juce::jmax (targetPulse, env * releaseDecay);
        if (env < 0.005f)
            env = 0.0f;

        anyLit = anyLit || env > 0.0f;
    }

    // The playhead only moves while audio is flowing, so a silent diagram stays still.
    if (anyLit)
    {
        playheadPhase = std::fmod (playheadPhase + (deltaSeconds / loopSec), 1.0f);
        if (playheadPhase < 0.0f)
            playheadPhase += 1.0f;
    }

    return anyLit;
}

void RoutingDiagram::refresh()
{
    repaint();
}

bool RoutingDiagram::refreshIfNeeded (bool animating)
{
    const auto hash = proc.getVisualStateHash (true);
    const bool changed = hash != lastVisualHash;
    lastVisualHash = hash;

    if (! (animating || changed))
        return false;

    repaint();
    return true;
}

juce::Rectangle<float> RoutingDiagram::getTapNodeBounds (int tapIndex) const noexcept
{
    if (tapIndex < 0 || tapIndex >= proc.getActiveTapCount())
        return {};

    std::array<TapLayoutInfo, kNumTaps> layout {};
    int active = 0, chains = 0;
    float maxMs = 500.0f;
    computeLayout (layout, active, chains, maxMs);
    return layout[static_cast<size_t> (tapIndex)].box;
}

int RoutingDiagram::hitTestTapNode (juce::Point<float> pt) const noexcept
{
    std::array<TapLayoutInfo, kNumTaps> layout {};
    int active = 0, chains = 0;
    float maxMs = 500.0f;
    computeLayout (layout, active, chains, maxMs);

    for (int i = active - 1; i >= 0; --i)
    {
        const auto& info = layout[static_cast<size_t> (i)];
        if (info.box.expanded (2.0f).contains (pt))
            return i;
        if (circularMode && info.headTapePt.getDistanceSquaredFrom (pt) <= 196.0f)
            return i;
    }
    return -1;
}

juce::String RoutingDiagram::getTooltip()
{
    if (hoveredPill >= 0 && activeTap < 0)
        return "Click: edit. Shift: quantize";

    const int idx = activeTap >= 0 ? activeTap : hoveredTap;
    if (idx >= 0 && idx < proc.getActiveTapCount())
        return "Click to rename";

    return circularMode ? "Drag heads for level" : "Drag taps for level";
}

void RoutingDiagram::computeLayout (std::array<TapLayoutInfo, kNumTaps>& outLayout,
                                    int& outActiveCount,
                                    int& outChainCount,
                                    float& outMaxDelayMs,
                                    SchematicMetrics* outSchem,
                                    TapeLoopMetrics* outLoop) const noexcept
{
    outActiveCount = proc.getActiveTapCount();
    const auto bounds = getLocalBounds().toFloat();
    const float W = juce::jmax (320.0f, bounds.getWidth());
    const float H = juce::jmax (220.0f, bounds.getHeight());

    bool anySolo = false;
    for (int i = 0; i < outActiveCount; ++i)
    {
        if (const auto* sPtr = proc.getAPVTS().getRawParameterValue (rdTapParamId (i, "solo")))
            if (sPtr->load (std::memory_order_relaxed) > 0.5f)
                anySolo = true;
    }

    float maxTapMs = 0.0f;
    std::vector<std::vector<int>> chains;

    for (int i = 0; i < outActiveCount; ++i)
    {
        auto& info = outLayout[static_cast<size_t> (i)];
        info.delayMs = proc.getTapEffectiveDelayMs (i);
        info.cpuPercent = proc.getTapCpuPercent (i);
        info.ramBytes = proc.getTapMemoryBytes (i);
        info.pulse = tapPulseEnv[static_cast<size_t> (i)];
        maxTapMs = juce::jmax (maxTapMs, info.delayMs);

        info.gainLinear = proc.getTapTaperedGain (i);
        if (const auto* mPtr = proc.getAPVTS().getRawParameterValue (rdTapParamId (i, "mute")))
            info.muted = mPtr->load (std::memory_order_relaxed) > 0.5f;
        if (const auto* sPtr = proc.getAPVTS().getRawParameterValue (rdTapParamId (i, "solo")))
            info.soloed = sPtr->load (std::memory_order_relaxed) > 0.5f;

        info.sleeping = proc.getTap (i).isSleeping();
        info.audible = ! info.muted && (! anySolo || info.soloed) && ! info.sleeping;
        info.hasPlugin = proc.getSlot (i).hasInstance();
        info.isSerial = (i > 0) && (proc.getTapSerialBlend (i) >= 0.5f);

        if (i == 0 || ! info.isSerial || chains.empty())
            chains.push_back ({ i });
        else
            chains.back().push_back (i);

        info.chainIndex = static_cast<int> (chains.size()) - 1;
        info.indexInChain = static_cast<int> (chains.back().size()) - 1;
    }

    outChainCount = static_cast<int> (chains.size());
    outMaxDelayMs = juce::jmax (1.0f, maxTapMs * 1.05f);

    if (! circularMode)
    {
        struct SubRow
        {
            int chainIdx = 0;
            int startStage = 0;
            std::vector<int> taps;
        };
        std::vector<SubRow> subRows;
        constexpr int kMaxStagesPerRow = 4;

        for (size_t c = 0; c < chains.size(); ++c)
        {
            const auto& ch = chains[c];
            for (size_t offset = 0; offset < ch.size(); offset += kMaxStagesPerRow)
            {
                SubRow sr;
                sr.chainIdx = static_cast<int> (c);
                sr.startStage = static_cast<int> (offset);
                const size_t end = juce::jmin (ch.size(), offset + static_cast<size_t> (kMaxStagesPerRow));
                for (size_t k = offset; k < end; ++k)
                    sr.taps.push_back (ch[k]);
                subRows.push_back (std::move (sr));
            }
        }

        const int totalRows = juce::jmax (1, static_cast<int> (subRows.size()));
        int maxCols = 1;
        for (const auto& sr : subRows)
            maxCols = juce::jmax (maxCols, static_cast<int> (sr.taps.size()));

        // Balanced horizontal & vertical proportions with generous inter-row breathing space
        const float inTermW  = 86.0f;  // "INPUT ->" + short lead into busInX
        const float outTermW = 118.0f; // busOutX -> (+) -> "-> OUTPUT"
        const float maxCoreW = juce::jmax (220.0f, W - 36.0f - inTermW - outTermW);

        float connW = (maxCols == 1) ? 92.0f : 78.0f;
        float nodeW = (maxCols == 1) ? 276.0f : ((maxCols == 2) ? 244.0f : ((maxCols == 3) ? 208.0f : 184.0f));
        const float tailWireW = 32.0f;

        if (static_cast<float> (maxCols) * (connW + nodeW) + tailWireW > maxCoreW)
        {
            const float slotBudget = (maxCoreW - tailWireW) / static_cast<float> (maxCols);
            connW = juce::jlimit (54.0f, connW, slotBudget * 0.30f);
            nodeW = juce::jmax (96.0f, slotBudget - connW);
        }

        const float coreW = static_cast<float> (maxCols) * (connW + nodeW) + tailWireW;
        const float totalSchemW = inTermW + coreW + outTermW;
        const float schemLeft = (W - totalSchemW) * 0.5f;
        const float busInX = schemLeft + inTermW;
        const float busOutX = busInX + coreW;

        const float busRailGap = juce::jlimit (22.0f, 38.0f, H * 0.075f);
        const float availH = juce::jmax (96.0f, H - (busRailGap * 2.0f + 44.0f));

        float boxH = 44.0f;
        float rowGap = 0.0f;
        if (totalRows == 1)
        {
            boxH = juce::jlimit (36.0f, 52.0f, availH * 0.18f);
        }
        else
        {
            const float targetFill = (totalRows == 2) ? 0.58f
                                   : ((totalRows <= 4) ? 0.74f
                                   : ((totalRows <= 8) ? 0.90f : 0.98f));
            const float spanBudget = availH * targetFill;
            const float rawPitch = spanBudget / static_cast<float> (totalRows);
            boxH = juce::jlimit (17.0f, 48.0f, rawPitch * (totalRows <= 4 ? 0.52f : 0.66f));
            rowGap = juce::jlimit (6.0f, 88.0f, (spanBudget - static_cast<float> (totalRows) * boxH) / static_cast<float> (totalRows - 1));

            const float checkTotal = static_cast<float> (totalRows) * boxH + static_cast<float> (totalRows - 1) * rowGap;
            if (checkTotal > availH)
            {
                const float fitPitch = availH / static_cast<float> (totalRows);
                boxH = juce::jmax (15.5f, fitPitch - juce::jmin (8.0f, fitPitch * 0.28f));
                rowGap = juce::jmax (4.0f, (availH - static_cast<float> (totalRows) * boxH) / static_cast<float> (totalRows - 1));
            }
        }

        const float rowsTotalH = static_cast<float> (totalRows) * boxH + static_cast<float> (juce::jmax (0, totalRows - 1)) * rowGap;
        const float midY = H * 0.5f;
        const float workTop = midY - rowsTotalH * 0.5f;

        if (outSchem != nullptr)
        {
            outSchem->busInX = busInX;
            outSchem->busOutX = busOutX;
            outSchem->midY = midY;
            outSchem->dryY = juce::jmax (16.0f, workTop - busRailGap);
            outSchem->fbY  = juce::jmin (H - 16.0f, workTop + rowsTotalH + busRailGap);
        }

        const float stageStride = connW + nodeW;
        for (size_t r = 0; r < subRows.size(); ++r)
        {
            const auto& sr = subRows[r];
            const float cy = workTop + static_cast<float> (r) * (boxH + rowGap) + boxH * 0.5f;

            for (size_t col = 0; col < sr.taps.size(); ++col)
            {
                const int tapIdx = sr.taps[col];
                auto& info = outLayout[static_cast<size_t> (tapIdx)];

                const float slotX = busInX + static_cast<float> (col) * stageStride;
                const float bx = slotX + connW;
                info.box = juce::Rectangle<float> (bx, cy - boxH * 0.5f, nodeW, boxH);

                if (sr.startStage == 0 && col == 0)
                    info.connStart = { busInX, cy };
                else if (col > 0)
                    info.connStart = { outLayout[static_cast<size_t> (sr.taps[col - 1])].box.getRight(), cy };
                else
                    info.connStart = { busInX + 12.0f, cy };

                info.connEnd = { info.box.getX(), cy };
            }
        }
        return;
    }

    // Circular Tape-Loop layout with physical heads mounted around the tape perimeter
    const float cx = W * 0.475f;
    const float cy = H * 0.50f;
    const float rx = juce::jlimit (132.0f, 280.0f, W * 0.235f);
    const float ry = juce::jlimit (94.0f, 168.0f, H * 0.285f);
    const float recAngle = -2.38f; // ~10:30 top-left record head

    // Order chains by ascending root delay, keeping each chain's serial stages contiguous clockwise
    std::vector<size_t> chainOrder (chains.size());
    std::iota (chainOrder.begin(), chainOrder.end(), 0);
    std::stable_sort (chainOrder.begin(), chainOrder.end(), [&] (size_t a, size_t b)
    {
        const float dA = outLayout[static_cast<size_t> (chains[a].front())].delayMs;
        const float dB = outLayout[static_cast<size_t> (chains[b].front())].delayMs;
        if (std::abs (dA - dB) > 0.01f)
            return dA < dB;
        return chains[a].front() < chains[b].front();
    });

    std::vector<int> headOrder;
    headOrder.reserve (static_cast<size_t> (outActiveCount));
    for (size_t ci : chainOrder)
        for (int tapIdx : chains[ci])
            headOrder.push_back (tapIdx);

    if (outLoop != nullptr)
    {
        outLoop->cx = cx;
        outLoop->cy = cy;
        outLoop->rx = rx;
        outLoop->ry = ry;
        outLoop->recAngle = recAngle;
        for (size_t k = 0; k < headOrder.size(); ++k)
            outLoop->order[k] = headOrder[k];
    }

    const float startAng = -0.95f; // ~1:30, heads sit on the right and bottom of the loop
    const float endAng   =  2.10f; // ~6:45
    const float cardW = (outActiveCount > 10) ? 116.0f : 148.0f;
    const float cardH = (outActiveCount > 10) ? 23.0f : 28.0f;
    const juce::Rectangle<float> safeZone (14.0f, 14.0f, juce::jmax (cardW + 16.0f, W - 126.0f), juce::jmax (cardH + 16.0f, H - 28.0f));

    float prevParallelDelay = 0.0f;
    for (size_t rank = 0; rank < headOrder.size(); ++rank)
    {
        const int tapIdx = headOrder[rank];
        auto& info = outLayout[static_cast<size_t> (tapIdx)];
        info.loopRank = static_cast<int> (rank);

        const float frac = (static_cast<float> (rank) + 0.35f) / (static_cast<float> (outActiveCount) + 0.2f);
        const float ang = startAng + frac * (endAng - startAng);
        info.headAngle = ang;
        info.headTapePt = loopPoint (cx, cy, rx, ry, ang);
        info.headNormal = loopNormal (cx, cy, rx, ry, ang);

        if (info.isSerial)
        {
            info.segmentMs = info.delayMs;
        }
        else
        {
            info.segmentBaseMs = (rank == 0) ? 0.0f : prevParallelDelay;
            info.segmentMs = (rank == 0) ? info.delayMs : juce::jmax (0.0f, info.delayMs - prevParallelDelay);
            prevParallelDelay = info.delayMs;
        }

        const float radialOut = (outActiveCount >= 12 && (rank % 2 == 1)) ? 54.0f : 36.0f;
        const float tagCx = info.headTapePt.x + info.headNormal.x * (radialOut + cardW * 0.34f);
        const float tagCy = info.headTapePt.y + info.headNormal.y * (radialOut + cardH * 0.42f);

        info.box = juce::Rectangle<float> (tagCx - cardW * 0.5f, tagCy - cardH * 0.5f, cardW, cardH)
                       .constrainedWithin (safeZone);
    }

    // Keep all head label tags outside the tape + head ring and pairwise non-overlapping
    const float keepOutRx = rx + 24.0f;
    const float keepOutRy = ry + 22.0f;
    for (int iter = 0; iter < 28; ++iter)
    {
        for (int i = 0; i < outActiveCount; ++i)
        {
            auto& bi = outLayout[static_cast<size_t> (i)].box;
            const auto c = bi.getCentre();
            const float ex = (c.x - cx) / (keepOutRx + bi.getWidth() * 0.46f);
            const float ey = (c.y - cy) / (keepOutRy + bi.getHeight() * 0.46f);
            const float eDist = std::pow (std::abs (ex), kLoopExp) + std::pow (std::abs (ey), kLoopExp);
            if (eDist < 1.0f)
            {
                const float len = std::pow (juce::jmax (1.0e-4f, eDist), 1.0f / kLoopExp);
                const float pushScale = (1.0f / len) - 1.0f;
                bi = bi.translated ((c.x - cx) * pushScale * 0.65f, (c.y - cy) * pushScale * 0.65f)
                       .constrainedWithin (safeZone);
            }

            for (int j = i + 1; j < outActiveCount; ++j)
            {
                auto& bj = outLayout[static_cast<size_t> (j)].box;
                const auto expI = bi.expanded (5.0f);
                const auto expJ = bj.expanded (5.0f);
                if (expI.intersects (expJ))
                {
                    const float overlapX = juce::jmin (expI.getRight(), expJ.getRight()) - juce::jmax (expI.getX(), expJ.getX());
                    const float overlapY = juce::jmin (expI.getBottom(), expJ.getBottom()) - juce::jmax (expI.getY(), expJ.getY());
                    if (overlapY <= overlapX)
                    {
                        const float sign = (bi.getCentreY() <= bj.getCentreY()) ? -1.0f : 1.0f;
                        const float push = overlapY * 0.55f + 0.5f;
                        bi = bi.translated (0.0f, sign * push).constrainedWithin (safeZone);
                        bj = bj.translated (0.0f, -sign * push).constrainedWithin (safeZone);
                    }
                    else
                    {
                        const float sign = (bi.getCentreX() <= bj.getCentreX()) ? -1.0f : 1.0f;
                        const float push = overlapX * 0.55f + 0.5f;
                        bi = bi.translated (sign * push, 0.0f).constrainedWithin (safeZone);
                        bj = bj.translated (-sign * push, 0.0f).constrainedWithin (safeZone);
                    }
                }
            }
        }
    }
}

void RoutingDiagram::paint (juce::Graphics& g)
{
    const auto bounds = getLocalBounds().toFloat();
    if (bounds.isEmpty())
        return;

    // Recessed VFD / schematic screen bezel (unlabeled)
    g.setColour (juce::Colour (kRdChassisSeam));
    g.fillRoundedRectangle (bounds, 2.0f);
    g.setColour (juce::Colour (kRdBezel));
    g.fillRoundedRectangle (bounds.reduced (1.0f), 1.5f);

    const auto glass = bounds.reduced (3.0f);
    g.setColour (juce::Colour (kRdScreen));
    g.fillRoundedRectangle (glass, 1.5f);
    g.setColour (juce::Colour (kRdRim));
    g.drawRoundedRectangle (glass.reduced (0.5f), 1.5f, 1.0f);

    // Subtle vertical graticule lines
    g.setColour (juce::Colour (0x0e74c69d));
    for (float gx = glass.getX() + 28.0f; gx < glass.getRight() - 16.0f; gx += 36.0f)
        g.drawVerticalLine (juce::roundToInt (gx), glass.getY() + 10.0f, glass.getBottom() - 10.0f);

    numPillHits = 0;

    std::array<TapLayoutInfo, kNumTaps> layout {};
    int activeCount = 0;
    int chainCount = 0;
    float maxDelayMs = 500.0f;
    SchematicMetrics schem {};
    TapeLoopMetrics loop {};
    computeLayout (layout, activeCount, chainCount, maxDelayMs, &schem, &loop);

    if (circularMode)
        paintCircular (g, layout, activeCount, maxDelayMs, loop);
    else
        paintSchematic (g, layout, activeCount, schem);
}

void RoutingDiagram::paintSchematic (juce::Graphics& g,
                                     const std::array<TapLayoutInfo, kNumTaps>& layout,
                                     int activeCount,
                                     const SchematicMetrics& schem) const
{
    const float busInX  = schem.busInX;
    const float busOutX = schem.busOutX;
    const float midY    = schem.midY;
    const float dryY    = schem.dryY;
    const float fbY     = schem.fbY;
    const float coreMidX = (busInX + busOutX) * 0.5f;

    float feedbackPct = 35.0f;
    if (const auto* fbRaw = proc.getAPVTS().getRawParameterValue ("feedback"))
        feedbackPct = fbRaw->load (std::memory_order_relaxed) * 100.0f;
    float mixPct = 50.0f;
    if (const auto* mixRaw = proc.getAPVTS().getRawParameterValue ("mix"))
        mixPct = mixRaw->load (std::memory_order_relaxed) * 100.0f;
    bool killDry = false;
    if (const auto* kdRaw = proc.getAPVTS().getRawParameterValue ("killDry"))
        killDry = kdRaw->load (std::memory_order_relaxed) > 0.5f;

    // 1. LS-2 style INPUT -> and (+) -> OUTPUT terminals tightly framing the centered schematic
    const float inArrowTipX = busInX - 10.0f;
    drawLs2InputTerminal (g, inArrowTipX, midY);
    g.setColour (juce::Colour (kRdAccentGreen));
    g.drawLine (inArrowTipX + 2.0f, midY, busInX, midY, 2.0f);

    const juce::Point<float> sumPt (busOutX + 18.0f, midY);
    g.drawLine (busOutX, midY, sumPt.x - 9.0f, midY, 2.0f);
    g.setColour (juce::Colour (kRdNodeBg));
    g.fillEllipse (sumPt.x - 9.0f, sumPt.y - 9.0f, 18.0f, 18.0f);
    g.setColour (juce::Colour (kRdAccentGreen));
    g.drawEllipse (sumPt.x - 9.0f, sumPt.y - 9.0f, 18.0f, 18.0f, 1.4f);
    g.setFont (juce::FontOptions ("Google Sans", 10.5f, juce::Font::bold));
    g.drawText ("+", juce::Rectangle<float> (sumPt.x - 9.0f, sumPt.y - 9.5f, 18.0f, 18.0f), juce::Justification::centred, false);

    const float outArrowTailX = sumPt.x + 13.0f;
    g.drawLine (sumPt.x + 9.0f, midY, outArrowTailX - 2.0f, midY, 2.0f);
    drawLs2OutputTerminal (g, outArrowTailX, midY);

    // 2. Top DRY path (tightly spanning busInX .. sumPt.x)
    const auto dryCol = killDry ? juce::Colour (kRdTextMuted).withAlpha (0.35f) : juce::Colour (kRdSilkRule);
    g.setColour (dryCol);
    g.drawLine (busInX - 6.0f, midY, busInX - 6.0f, dryY, 1.2f);
    for (float dx = busInX - 6.0f; dx < sumPt.x - 2.0f; dx += 8.0f)
        g.fillRect (dx, dryY - 0.5f, 4.5f, 1.2f);
    g.drawLine (sumPt.x, dryY, sumPt.x, sumPt.y - 9.5f, 1.2f);
    drawArrowHead (g, { sumPt.x, sumPt.y - 9.0f }, juce::MathConstants<float>::halfPi, 5.0f, 3.0f, dryCol);
    drawTimePillOnConnector (g, { coreMidX, dryY }, killDry ? "DRY MUTED" : ("DRY / MIX " + juce::String (juce::roundToInt (mixPct)) + "%"), false);

    // 3. Bottom FEEDBACK return loop (tightly spanning busOutX -> busInX)
    const bool fbAll = proc.isFeedbackAllTaps();
    const bool fbActive = feedbackPct > 0.5f;
    const auto fbCol = fbActive ? juce::Colour (kRdAccentGreen).withAlpha (0.5f) : juce::Colour (kRdTextMuted).withAlpha (0.3f);
    g.setColour (fbCol);
    g.drawLine (busOutX, midY, busOutX, fbY, 1.3f);
    g.drawLine (busOutX, fbY, busInX, fbY, 1.3f);
    g.drawLine (busInX, fbY, busInX, midY + 4.0f, 1.3f);
    drawArrowHead (g, { busInX + (busOutX - busInX) * 0.28f, fbY }, juce::MathConstants<float>::pi, 6.0f, 3.5f, fbCol);
    drawTimePillOnConnector (g, { coreMidX, fbY },
                             (fbAll ? "FB ALL " : "FB LAST ") + juce::String (juce::roundToInt (feedbackPct)) + "%",
                             fbActive);

    // 4. Vertical split bus (busInX) & vertical wet sum bus (busOutX)
    float minInY = midY, maxInY = midY;
    float minOutY = midY, maxOutY = midY;

    for (int i = 0; i < activeCount; ++i)
    {
        const auto& info = layout[static_cast<size_t> (i)];
        const bool isChainStart = (i == 0) || ! info.isSerial;
        const bool isChainEnd   = (i == activeCount - 1) || ! layout[static_cast<size_t> (i + 1)].isSerial;

        if (isChainStart)
        {
            minInY = juce::jmin (minInY, info.connStart.y);
            maxInY = juce::jmax (maxInY, info.connStart.y);
        }
        if (isChainEnd)
        {
            minOutY = juce::jmin (minOutY, info.box.getCentreY());
            maxOutY = juce::jmax (maxOutY, info.box.getCentreY());
        }
    }

    g.setColour (juce::Colour (kRdAccentGreen).withAlpha (0.78f));
    g.drawLine (busInX, minInY, busInX, maxInY, 2.0f);
    g.drawLine (busOutX, minOutY, busOutX, maxOutY, 2.0f);

    // 5. Connectors + MS labels + playhead cards (with white CPU/RAM + pulse)
    for (int i = 0; i < activeCount; ++i)
    {
        const auto& info = layout[static_cast<size_t> (i)];
        const auto wireCol = info.audible ? juce::Colour (kRdAccentGreen) : juce::Colour (kRdWireDim);

        if (info.isSerial && i > 0 && std::abs (layout[static_cast<size_t> (i - 1)].box.getCentreY() - info.box.getCentreY()) > 4.0f)
        {
            const auto& prev = layout[static_cast<size_t> (i - 1)];
            const float midWrapY = (prev.box.getBottom() + info.box.getY()) * 0.5f;
            const float wrapRightX = juce::jmin (busOutX - 8.0f, prev.box.getRight() + 16.0f);
            g.setColour (wireCol.withAlpha (0.75f));
            g.drawLine (prev.box.getRight(), prev.box.getCentreY(), wrapRightX, prev.box.getCentreY(), 1.6f);
            g.drawLine (wrapRightX, prev.box.getCentreY(), wrapRightX, midWrapY, 1.6f);
            g.drawLine (wrapRightX, midWrapY, info.connStart.x, midWrapY, 1.6f);
            g.drawLine (info.connStart.x, midWrapY, info.connStart.x, info.connStart.y, 1.6f);
            drawArrowHead (g, { (wrapRightX + info.connStart.x) * 0.5f, midWrapY }, juce::MathConstants<float>::pi, 5.6f, 3.2f, wireCol.withAlpha (0.8f));
        }

        g.setColour (wireCol.withAlpha (info.audible ? 0.9f : 0.45f));
        g.drawLine (info.connStart.x, info.connStart.y, info.connEnd.x - 3.0f, info.connEnd.y, info.isSerial ? 2.0f : 1.6f);
        drawArrowHead (g, info.connEnd, 0.0f, 5.8f, 3.4f, wireCol);

        if (! info.isSerial)
            g.fillEllipse (busInX - 2.5f, info.connStart.y - 2.5f, 5.0f, 5.0f);

        const auto connMid = (info.connStart + info.connEnd) * 0.5f;
        addPill (drawTimePillOnConnector (g, connMid, formatMsShort (info.delayMs), info.audible), i, 0.0f, info.delayMs);

        const bool isChainEnd = (i == activeCount - 1) || ! layout[static_cast<size_t> (i + 1)].isSerial;
        if (isChainEnd)
        {
            const float cy = info.box.getCentreY();
            g.setColour (wireCol.withAlpha (info.audible ? 0.8f : 0.35f));
            g.drawLine (info.box.getRight(), cy, busOutX - 3.0f, cy, 1.6f);
            drawArrowHead (g, { busOutX, cy }, 0.0f, 5.5f, 3.2f, wireCol);
            g.fillEllipse (busOutX - 2.5f, cy - 2.5f, 5.0f, 5.0f);
        }

        const auto custom = proc.getTapCustomName (i);
        const auto plug = proc.getSlot (i).getPluginName();
        const auto title = custom.isNotEmpty() ? custom : (plug.isNotEmpty() ? plug : ("Tap " + juce::String (i + 1).paddedLeft ('0', 2)));

        drawTapBlockCard (g, info.box, i, title, info.gainLinear,
                          info.cpuPercent, info.ramBytes, info.pulse, true,
                          info.isSerial, info.audible, info.muted, info.soloed, info.hasPlugin,
                          (hoveredTap == i || activeTap == i));
    }
}

void RoutingDiagram::paintCircular (juce::Graphics& g,
                                    const std::array<TapLayoutInfo, kNumTaps>& layout,
                                    int activeCount,
                                    float maxDelayMs,
                                    const TapeLoopMetrics& loop) const
{
    const auto b = getLocalBounds().toFloat();
    const float W = b.getWidth();
    const float cx = loop.cx;
    const float cy = loop.cy;
    const float rx = loop.rx;
    const float ry = loop.ry;
    const float twoPi = juce::MathConstants<float>::twoPi;

    float feedbackPct = 35.0f;
    if (const auto* fbRaw = proc.getAPVTS().getRawParameterValue ("feedback"))
        feedbackPct = fbRaw->load (std::memory_order_relaxed) * 100.0f;

    // 1. Interior tape transport reels & guide rollers so the loop reads as a physical endless tape transport
    const float reelOffset = rx * 0.42f;
    const float reelR = juce::jlimit (26.0f, 46.0f, juce::jmin (rx, ry) * 0.34f);
    for (float side : { -1.0f, 1.0f })
    {
        const float rcx = cx + side * reelOffset;
        g.setColour (juce::Colour (0xff0d1411));
        g.fillEllipse (rcx - reelR, cy - reelR, reelR * 2.0f, reelR * 2.0f);
        g.setColour (juce::Colour (kRdRim));
        g.drawEllipse (rcx - reelR, cy - reelR, reelR * 2.0f, reelR * 2.0f, 1.2f);
        g.drawEllipse (rcx - reelR * 0.55f, cy - reelR * 0.55f, reelR * 1.1f, reelR * 1.1f, 0.9f);

        for (int spoke = 0; spoke < 3; ++spoke)
        {
            const float sa = playheadPhase * twoPi + static_cast<float> (spoke) * (twoPi / 3.0f);
            g.setColour (juce::Colour (kRdAccentGreen).withAlpha (0.35f));
            g.drawLine (rcx + std::cos (sa) * 4.5f, cy + std::sin (sa) * 4.5f,
                        rcx + std::cos (sa) * (reelR - 4.0f), cy + std::sin (sa) * (reelR - 4.0f), 1.6f);
        }
        g.setColour (juce::Colour (kRdTextSecond));
        g.fillEllipse (rcx - 3.0f, cy - 3.0f, 6.0f, 6.0f);
    }

    // Precision tape guide rollers inside the loop corners
    for (float ga : { -2.65f, -0.50f, 0.65f })
    {
        const auto gp = loopPoint (cx, cy, rx - 12.0f, ry - 12.0f, ga);
        g.setColour (juce::Colour (0xff121a16));
        g.fillEllipse (gp.x - 5.5f, gp.y - 5.5f, 11.0f, 11.0f);
        g.setColour (juce::Colour (kRdAccentGreen).withAlpha (0.45f));
        g.drawEllipse (gp.x - 5.5f, gp.y - 5.5f, 11.0f, 11.0f, 1.1f);
        g.fillEllipse (gp.x - 1.6f, gp.y - 1.6f, 3.2f, 3.2f);
    }

    // Center loop length readout
    g.setFont (juce::FontOptions ("Google Sans", 9.0f, juce::Font::bold));
    g.setColour (juce::Colour (kRdTextMuted));
    g.drawText (formatMsShort (maxDelayMs),
                juce::Rectangle<float> (cx - 42.0f, cy - 7.0f, 84.0f, 14.0f),
                juce::Justification::centred, false);

    // 2. Continuous magnetic tape ribbon + animated moving tape-oxide dashes
    juce::Path tapePath;
    constexpr int kTapeSteps = 160;
    for (int k = 0; k <= kTapeSteps; ++k)
    {
        const auto pt = loopPoint (cx, cy, rx, ry, twoPi * static_cast<float> (k) / static_cast<float> (kTapeSteps));
        if (k == 0)
            tapePath.startNewSubPath (pt);
        else
            tapePath.lineTo (pt);
    }
    tapePath.closeSubPath();
    g.setColour (juce::Colour (0xff0b120f));
    g.strokePath (tapePath, juce::PathStrokeType (5.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    g.setColour (juce::Colour (kRdAccentGreen).withAlpha (0.72f));
    g.strokePath (tapePath, juce::PathStrokeType (2.2f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    constexpr int kTapeMarks = 36;
    for (int m = 0; m < kTapeMarks; ++m)
    {
        const float a0 = (static_cast<float> (m) / static_cast<float> (kTapeMarks) + playheadPhase) * twoPi;
        const float a1 = a0 + 0.045f;
        g.setColour (juce::Colour (kRdAccentGreen).withAlpha (0.38f));
        const auto m0 = loopPoint (cx, cy, rx - 3.0f, ry - 3.0f, a0);
        const auto m1 = loopPoint (cx, cy, rx - 3.0f, ry - 3.0f, a1);
        g.drawLine (m0.x, m0.y, m1.x, m1.y, 1.3f);
    }

    // 3. Record Head (REC) + LS-2 "INPUT ->" terminal at top-left of tape loop
    const auto recTapePt = loopPoint (cx, cy, rx, ry, loop.recAngle);
    const auto recNorm = loopNormal (cx, cy, rx, ry, loop.recAngle);
    const auto recOuterPt = recTapePt + recNorm * 14.0f;

    const float inTipX = juce::jmax (74.0f, recOuterPt.x - 28.0f);
    const float inY = juce::jmax (28.0f, recOuterPt.y - 6.0f);
    drawLs2InputTerminal (g, inTipX, inY);
    g.setColour (juce::Colour (kRdTextPrimary).withAlpha (0.8f));
    g.drawLine (inTipX + 2.0f, inY, recOuterPt.x, recOuterPt.y, 1.8f);
    drawMagneticTapeHead (g, recTapePt, recNorm, 0.0f, true, true, false);

    g.setFont (juce::FontOptions ("Google Sans", 8.0f, juce::Font::bold));
    g.setColour (juce::Colour (kRdTextPrimary));
    g.drawText ("REC",
                juce::Rectangle<float> (recOuterPt.x - 14.0f, recOuterPt.y - 18.0f, 28.0f, 11.0f),
                juce::Justification::centred, false);

    // 4. Right-side summing node (+) + LS-2 "-> OUTPUT" terminal positioned snugly beside the tape loop
    float maxTagRight = cx + rx + 40.0f;
    for (int i = 0; i < activeCount; ++i)
        maxTagRight = juce::jmax (maxTagRight, layout[static_cast<size_t> (i)].box.getRight());

    const float outCollectX = juce::jmin (W - 104.0f, maxTagRight + 34.0f);
    const float outArrowTailX = outCollectX + 14.0f;
    const juce::Point<float> outCollectPt (outCollectX, cy);

    // Output wires: each card leaves to the right, runs down its own vertical lane, and joins the
    // output node on one shared line. Cards farther from the node's height use lanes closer to the
    // node, so wires never cross. Corners are rounded.
    {
        std::vector<int> wired;
        for (int i = 0; i < activeCount; ++i)
        {
            const bool isChainEnd = (i == activeCount - 1) || ! layout[static_cast<size_t> (i + 1)].isSerial;
            if (isChainEnd && layout[static_cast<size_t> (i)].audible)
                wired.push_back (i);
        }

        std::stable_sort (wired.begin(), wired.end(), [&] (int a, int b)
        {
            return std::abs (layout[static_cast<size_t> (a)].box.getCentreY() - cy)
                 < std::abs (layout[static_cast<size_t> (b)].box.getCentreY() - cy);
        });

        const float laneMin = maxTagRight + 10.0f;
        const float laneMax = outCollectX - 16.0f;
        const float laneStep = wired.size() > 1
                                   ? juce::jlimit (2.0f, 6.0f, (laneMax - laneMin) / static_cast<float> (wired.size() - 1))
                                   : 0.0f;

        for (size_t k = 0; k < wired.size(); ++k)
        {
            const auto& box = layout[static_cast<size_t> (wired[k])].box;
            const float yc = box.getCentreY();
            const float laneX = juce::jmin (laneMin + static_cast<float> (k) * laneStep, laneMax);

            juce::Path wire;
            wire.startNewSubPath (box.getRight(), yc);
            if (std::abs (yc - cy) > 1.0f)
            {
                wire.lineTo (laneX, yc);
                wire.lineTo (laneX, cy);
            }
            wire.lineTo (outCollectPt.x - 8.0f, cy);

            g.setColour (juce::Colour (kRdAccentGreen).withAlpha (0.4f));
            g.strokePath (wire.createPathWithRoundedCorners (8.0f),
                          juce::PathStrokeType (1.3f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }
    }

    g.setColour (juce::Colour (kRdNodeBg));
    g.fillEllipse (outCollectPt.x - 8.0f, outCollectPt.y - 8.0f, 16.0f, 16.0f);
    g.setColour (juce::Colour (kRdAccentGreen));
    g.drawEllipse (outCollectPt.x - 8.0f, outCollectPt.y - 8.0f, 16.0f, 16.0f, 1.3f);
    g.setFont (juce::FontOptions ("Google Sans", 10.0f, juce::Font::bold));
    g.drawText ("+", juce::Rectangle<float> (outCollectPt.x - 8.0f, outCollectPt.y - 8.5f, 16.0f, 16.0f), juce::Justification::centred, false);
    g.drawLine (outCollectPt.x + 8.0f, outCollectPt.y, outArrowTailX - 2.0f, cy, 1.8f);
    drawLs2OutputTerminal (g, outArrowTailX, cy);

    // 5. MS labels on the tape/serial lines BETWEEN consecutive heads + head-to-tag stems + physical playback heads
    for (int rank = 0; rank < activeCount; ++rank)
    {
        const int tapIdx = loop.order[static_cast<size_t> (rank)];
        const auto& info = layout[static_cast<size_t> (tapIdx)];
        const float prevAng = (rank == 0) ? loop.recAngle
                                          : layout[static_cast<size_t> (loop.order[static_cast<size_t> (rank - 1)])].headAngle;
        const float currAng = info.headAngle;
        const float midAng = 0.5f * (prevAng + currAng);

        // Directional chevron on the tape entering this head
        const float enterAng = currAng - 0.07f;
        const auto enterPt = loopPoint (cx, cy, rx, ry, enterAng);
        const auto enterNext = loopPoint (cx, cy, rx, ry, enterAng + 0.02f);
        const float tangentAng = std::atan2 (enterNext.y - enterPt.y, enterNext.x - enterPt.x);
        drawArrowHead (g, enterPt, tangentAng, 5.2f, 3.0f,
                       info.audible ? juce::Colour (kRdAccentGreen) : juce::Colour (kRdWireDim));

        if (info.isSerial && rank > 0)
        {
            // Smooth curved serial head-to-head cascade jumper inside the tape rim with MS written on the line between heads
            const auto& prevInfo = layout[static_cast<size_t> (loop.order[static_cast<size_t> (rank - 1)])];
            const juce::Point<float> p0 = prevInfo.headTapePt;
            const juce::Point<float> p2 = info.headTapePt;
            const auto ctrl = loopPoint (cx, cy, rx * 0.66f, ry * 0.64f, midAng);

            juce::Path serialArc;
            serialArc.startNewSubPath (p0);
            serialArc.quadraticTo (ctrl, p2);

            const auto sCol = info.audible ? juce::Colour (kRdAccentGreen) : juce::Colour (kRdWireDim);
            g.setColour (sCol.withAlpha (info.audible ? 0.92f : 0.45f));
            g.strokePath (serialArc, juce::PathStrokeType (1.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

            const juce::Point<float> midSerialPt = (p0 + ctrl * 2.0f + p2) * 0.25f;
            addPill (drawTimePillOnConnector (g, midSerialPt, formatMsShort (info.segmentMs), info.audible), tapIdx, 0.0f, info.segmentMs);
        }
        else
        {
            // Parallel head: MS written directly on the tape line segment between the previous head and this head
            const auto midTapePt = loopPoint (cx, cy, rx, ry, midAng);
            const juce::String msLabel = (rank == 0)
                                             ? formatMsShort (info.segmentMs)
                                             : ("+" + formatMsShort (info.segmentMs));
            addPill (drawTimePillOnConnector (g, midTapePt, msLabel, info.audible), tapIdx, info.segmentBaseMs, info.segmentMs);
        }

        // Short lead wire from the rear of the magnetic head to its label/level tag
        const auto headRear = info.headTapePt + info.headNormal * 13.5f;
        const auto tagAnchor = info.box.getConstrainedPoint (headRear);
        g.setColour ((info.audible ? juce::Colour (kRdAccentGreen) : juce::Colour (kRdWireDim)).withAlpha (0.65f));
        g.drawLine (headRear.x, headRear.y, tagAnchor.x, tagAnchor.y, 1.3f);

        // Physical magnetic playback head (pulses when playing)
        drawMagneticTapeHead (g, info.headTapePt, info.headNormal, info.pulse, false,
                              info.audible, (hoveredTap == tapIdx || activeTap == tapIdx));
    }

    // Feedback return label on the left return tape arc (from last head back into REC)
    if (activeCount > 0)
    {
        const float lastAng = layout[static_cast<size_t> (loop.order[static_cast<size_t> (activeCount - 1)])].headAngle;
        const float returnMidAng = 0.5f * (lastAng + (loop.recAngle + twoPi));
        const auto fbTapePt = loopPoint (cx, cy, rx, ry, returnMidAng);
        const juce::String fbPrefix = proc.isFeedbackAllTaps() ? "FB ALL " : "FB LAST ";
        drawTimePillOnConnector (g, fbTapePt, fbPrefix + juce::String (juce::roundToInt (feedbackPct)) + "%", feedbackPct > 0.5f);
    }

    // 6. Head label/level tags (pulse in sync with their magnetic heads)
    for (int i = 0; i < activeCount; ++i)
    {
        const auto& info = layout[static_cast<size_t> (i)];
        const auto custom = proc.getTapCustomName (i);
        const auto plug = proc.getSlot (i).getPluginName();
        const auto title = custom.isNotEmpty() ? custom : (plug.isNotEmpty() ? plug : ("Tap " + juce::String (i + 1).paddedLeft ('0', 2)));

        drawTapBlockCard (g, info.box, i, title, info.gainLinear,
                          info.cpuPercent, info.ramBytes, info.pulse, true,
                          info.isSerial, info.audible, info.muted, info.soloed, info.hasPlugin,
                          (hoveredTap == i || activeTap == i));
    }
}

void RoutingDiagram::resized()
{
    updateNameEditorBounds();
    repaint();
}

void RoutingDiagram::mouseMove (const juce::MouseEvent& e)
{
    const int pill = hitTestTimePill (e.position);
    const int hit = pill >= 0 ? -1 : hitTestTapNode (e.position);
    if (hit != hoveredTap || pill != hoveredPill)
    {
        hoveredTap = hit;
        hoveredPill = pill;
        repaint();
    }
}

void RoutingDiagram::mouseExit (const juce::MouseEvent&)
{
    if (hoveredTap != -1 || hoveredPill != -1)
    {
        hoveredTap = -1;
        hoveredPill = -1;
        repaint();
    }
}

void RoutingDiagram::mouseDown (const juce::MouseEvent& e)
{
    commitNameEdit();
    commitTimeEdit();
    endActiveGesture();

    pressedPill = hitTestTimePill (e.position);
    if (pressedPill >= 0)
    {
        activeTap = -1;
        hoveredTap = -1;
        dragThresholdMet = false;
        return;
    }

    activeTap = hitTestTapNode (e.position);
    hoveredTap = activeTap;
    dragThresholdMet = false;
    mouseDownPos = e.position;

    if (activeTap >= 0)
    {
        if (const auto* gRaw = proc.getAPVTS().getRawParameterValue (rdTapParamId (activeTap, "gain")))
            dragStartGain = gRaw->load (std::memory_order_relaxed);
    }
    repaint();
}

void RoutingDiagram::mouseDrag (const juce::MouseEvent& e)
{
    if (activeTap < 0 || activeTap >= proc.getActiveTapCount())
        return;

    if (! dragThresholdMet)
    {
        if (e.position.getDistanceSquaredFrom (mouseDownPos) < 16.0f)
            return;

        dragThresholdMet = true;
        activeGainGestureParam = proc.getAPVTS().getParameter (rdTapParamId (activeTap, "gain"));
        if (activeGainGestureParam != nullptr)
            activeGainGestureParam->beginChangeGesture();
    }

    const float deltaY = mouseDownPos.y - e.position.y;
    const float nextGain = juce::jlimit (0.0f, 2.0f, dragStartGain + deltaY * 0.012f);
    if (auto* gainParam = proc.getAPVTS().getParameter (rdTapParamId (activeTap, "gain")))
        gainParam->setValueNotifyingHost (gainParam->convertTo0to1 (nextGain));

    repaint();
}

void RoutingDiagram::mouseUp (const juce::MouseEvent& e)
{
    if (pressedPill >= 0)
    {
        const int pill = pressedPill;
        pressedPill = -1;
        if (pill < numPillHits && hitTestTimePill (e.position) == pill && ! e.mouseWasDraggedSinceMouseDown())
        {
            if (e.mods.isShiftDown())
                quantizeTapDelay (pillHits[static_cast<size_t> (pill)].tap);
            else
                beginTimeEdit (pill);
        }
        return;
    }

    const bool wasDragged = dragThresholdMet;
    const int releasedTap = activeTap;

    endActiveGesture();
    activeTap = -1;
    dragThresholdMet = false;

    if (! wasDragged && e.getNumberOfClicks() == 1 && releasedTap >= 0 && releasedTap < proc.getActiveTapCount())
    {
        if (hitTestTapNode (e.position) == releasedTap)
        {
            const auto box = getTapNodeBounds (releasedTap);
            const bool clickedRouteBadge = (releasedTap > 0)
                                        && box.contains (e.position)
                                        && (e.position.x >= box.getRight() - 22.0f)
                                        && (box.getHeight() < 25.0f || e.position.y <= box.getY() + 18.0f);

            if (clickedRouteBadge)
            {
                const bool currentlySerial = proc.getTapSerialBlend (releasedTap) >= 0.5f;
                proc.setTapSerialBlendParam (releasedTap, currentlySerial ? 0.0f : 1.0f);
            }
            else
            {
                beginNameEdit (releasedTap);
                return;
            }
        }
    }

    repaint();
}

void RoutingDiagram::mouseDoubleClick (const juce::MouseEvent& e)
{
    if (hitTestTimePill (e.position) >= 0)
        return;

    cancelNameEdit();
    const int hit = hitTestTapNode (e.position);
    if (hit >= 0 && onOpenTapGui != nullptr)
        onOpenTapGui (hit);
}
