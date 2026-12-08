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

// Counter-clockwise Watkins Copicat endless tape path (C^1 continuous stadium loop with a subtle
// raised-cosine crown over the top-center spring tensioner roller and a flat bottom head run).
juce::Point<float> copicatLoopPoint (float leftCx, float rightCx, float cy, float endR, float u) noexcept
{
    float ph = u - std::floor (u);
    if (ph < 0.0f)
        ph += 1.0f;

    const float straight = juce::jmax (20.0f, rightCx - leftCx);
    const float arc = juce::MathConstants<float>::pi * endR;
    const float perim = 2.0f * straight + 2.0f * arc;
    const float dist = ph * perim;

    if (dist < straight) // 1. Bottom head-block run: left -> right
        return { leftCx + dist, cy + endR };

    if (dist < straight + arc) // 2. Right drive-capstan semicircle: bottom -> top
    {
        const float th = ((dist - straight) / juce::jmax (1.0f, arc)) * juce::MathConstants<float>::pi;
        return { rightCx + std::sin (th) * endR, cy + std::cos (th) * endR };
    }

    if (dist < 2.0f * straight + arc) // 3. Top return span over spring tensioner: right -> left
    {
        const float t = (dist - (straight + arc)) / straight; // 0 .. 1
        const float crown = 9.0f * 0.5f * (1.0f - std::cos (juce::MathConstants<float>::twoPi * t));
        return { rightCx - t * straight, (cy - endR) - crown };
    }

    // 4. Left guide-roller semicircle: top -> bottom
    const float th = ((dist - (2.0f * straight + arc)) / juce::jmax (1.0f, arc)) * juce::MathConstants<float>::pi;
    return { leftCx - std::sin (th) * endR, cy - std::cos (th) * endR };
}

void bottomHeadPointAndNormal (float rightCx, float cy, float endR, float x,
                               juce::Point<float>& outPt, juce::Point<float>& outNormal) noexcept
{
    if (x <= rightCx)
    {
        outPt = { x, cy + endR };
        outNormal = { 0.0f, 1.0f };
        return;
    }

    const float dx = juce::jlimit (0.0f, endR * 0.92f, x - rightCx);
    const float dy = std::sqrt (juce::jmax (0.0f, endR * endR - dx * dx));
    outPt = { rightCx + dx, cy + dy };
    juce::Point<float> n (dx, dy);
    const float len = n.getDistanceFromOrigin();
    outNormal = len > 1.0e-5f ? (n / len) : juce::Point<float> (0.0f, 1.0f);
}

void drawBraunPlatter (juce::Graphics& g, float rcx, float rcy, float reelR, float phase, bool isDriveFlywheel)
{
    const float twoPi = juce::MathConstants<float>::twoPi;

    // Outer anodized platter disk
    g.setColour (juce::Colour (0xff0e1411));
    g.fillEllipse (rcx - reelR, rcy - reelR, reelR * 2.0f, reelR * 2.0f);
    g.setColour (juce::Colour (0xff2c3833));
    g.drawEllipse (rcx - reelR, rcy - reelR, reelR * 2.0f, reelR * 2.0f, 1.25f);

    // Dieter Rams concentric step ring / strobe dots on flywheel
    if (isDriveFlywheel)
    {
        constexpr int kStrobeDots = 24;
        const float strobeR = reelR - 4.2f;
        g.setColour (juce::Colour (kRdAccentGreen).withAlpha (0.28f));
        for (int d = 0; d < kStrobeDots; ++d)
        {
            const float a = phase * twoPi + (static_cast<float> (d) / static_cast<float> (kStrobeDots)) * twoPi;
            g.fillEllipse (rcx + std::cos (a) * strobeR - 0.85f,
                           rcy + std::sin (a) * strobeR - 0.85f, 1.7f, 1.7f);
        }
    }

    const float midR = reelR * 0.62f;
    g.setColour (juce::Colour (0xff232d28));
    g.drawEllipse (rcx - midR, rcy - midR, midR * 2.0f, midR * 2.0f, 0.9f);

    // Three Braun TG-1000 radial cutout slots
    for (int spoke = 0; spoke < 3; ++spoke)
    {
        const float sa = phase * twoPi + static_cast<float> (spoke) * (twoPi / 3.0f) - juce::MathConstants<float>::halfPi;
        const float r0 = 7.5f;
        const float r1 = reelR - (isDriveFlywheel ? 8.0f : 5.5f);
        g.setColour (juce::Colour (0xff090d0b));
        g.drawLine (rcx + std::cos (sa) * r0, rcy + std::sin (sa) * r0,
                    rcx + std::cos (sa) * r1, rcy + std::sin (sa) * r1, 4.2f);
        g.setColour (juce::Colour (kRdAccentGreen).withAlpha (0.36f));
        g.drawLine (rcx + std::cos (sa) * r0, rcy + std::sin (sa) * r0,
                    rcx + std::cos (sa) * r1, rcy + std::sin (sa) * r1, 1.2f);
    }

    // Center machined aluminum hub collar & spindle pin
    g.setColour (juce::Colour (0xff17201c));
    g.fillEllipse (rcx - 6.0f, rcy - 6.0f, 12.0f, 12.0f);
    g.setColour (juce::Colour (kRdTextSecond).withAlpha (0.75f));
    g.drawEllipse (rcx - 6.0f, rcy - 6.0f, 12.0f, 12.0f, 1.0f);
    g.setColour (juce::Colour (kRdTextPrimary));
    g.fillEllipse (rcx - 2.0f, rcy - 2.0f, 4.0f, 4.0f);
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

void drawMagneticTapeHead (juce::Graphics& g,
                           juce::Point<float> tapePt,
                           juce::Point<float> outwardNormal,
                           float pulse,
                           bool isRecordHead,
                           bool audible,
                           bool hovered,
                           int headNumber = 0)
{
    const float ang = std::atan2 (outwardNormal.y, outwardNormal.x);
    const float scale = 1.0f + pulse * 0.09f;

    // Local coordinates: x = 0 is the tape surface, +x points outward onto the head rail
    juce::Path housing;
    housing.startNewSubPath (0.4f, -5.0f * scale);
    housing.lineTo (2.8f * scale, -7.8f * scale);
    housing.lineTo (16.2f * scale, -7.8f * scale);
    housing.lineTo (16.2f * scale, 7.8f * scale);
    housing.lineTo (2.8f * scale, 7.8f * scale);
    housing.lineTo (0.4f, 5.0f * scale);
    housing.closeSubPath();

    const auto xf = juce::AffineTransform::rotation (ang).translated (tapePt.x, tapePt.y);
    housing.applyTransform (xf);

    if (pulse > 0.02f)
    {
        g.setColour (juce::Colour (kRdAccentGreen).withAlpha (0.28f * pulse));
        g.fillEllipse (tapePt.x - 9.5f, tapePt.y - 9.5f, 19.0f, 19.0f);
    }

    g.setColour (juce::Colour (hovered ? 0xff26352e : 0xff161d1a));
    g.fillPath (housing);

    const auto rimCol = isRecordHead
                            ? juce::Colour (kRdTextPrimary)
                            : (audible ? juce::Colour (kRdAccentGreen).interpolatedWith (juce::Colour (kRdTextWhite), pulse * 0.45f)
                                       : juce::Colour (kRdWireDim));
    g.setColour (hovered ? juce::Colour (kRdTextWhite) : rimCol);
    g.strokePath (housing, juce::PathStrokeType (hovered || pulse > 0.15f ? 1.5f : 1.1f));

    // Pole-piece magnetic gap slit at tape contact
    juce::Point<float> gapB (3.4f * scale, 0.0f);
    gapB.applyTransform (xf);
    g.setColour (pulse > 0.05f ? juce::Colour (kRdTextWhite) : rimCol);
    g.drawLine (tapePt.x, tapePt.y, gapB.x, gapB.y, 1.8f);

    if (isRecordHead)
    {
        // Braun coral-red record tally dot
        juce::Point<float> dotPt (9.6f * scale, 0.0f);
        dotPt.applyTransform (xf);
        g.setColour (juce::Colour (0xffe05a47));
        g.fillEllipse (dotPt.x - 2.3f, dotPt.y - 2.3f, 4.6f, 4.6f);
    }
    else if (headNumber > 0)
    {
        // Crisp Dieter Rams head-index numeral on the sliding mu-metal block
        juce::Point<float> lblPt (9.8f * scale, 0.0f);
        lblPt.applyTransform (xf);
        g.setFont (juce::FontOptions ("Google Sans", 7.8f, juce::Font::bold));
        g.setColour (hovered ? juce::Colour (kRdTextWhite) : rimCol.withAlpha (audible ? 0.92f : 0.55f));
        g.drawText (juce::String (headNumber),
                    juce::Rectangle<float> (lblPt.x - 7.0f, lblPt.y - 5.5f, 14.0f, 11.0f),
                    juce::Justification::centred, false);
    }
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
    if (activeSubdivGestureParam != nullptr)
    {
        activeSubdivGestureParam->endChangeGesture();
        activeSubdivGestureParam = nullptr;
    }
    if (activeFreeRatioGestureParam != nullptr)
    {
        activeFreeRatioGestureParam->endChangeGesture();
        activeFreeRatioGestureParam = nullptr;
    }
    if (activeFreeFlagGestureParam != nullptr)
    {
        activeFreeFlagGestureParam->endChangeGesture();
        activeFreeFlagGestureParam = nullptr;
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
        endActiveGesture();
        circularMode = circular;
        hoveredTap = -1;
        hoveredHead = -1;
        hoveredPill = -1;
        draggingHeadTap = -1;
        dragLockedLoopMaxMs = 0.0f;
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

    if (! (animating || changed || draggingHeadTap >= 0))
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

juce::Point<float> RoutingDiagram::getTapHeadPosition (int tapIndex) const noexcept
{
    if (tapIndex < 0 || tapIndex >= proc.getActiveTapCount())
        return {};

    std::array<TapLayoutInfo, kNumTaps> layout {};
    int active = 0, chains = 0;
    float maxMs = 500.0f;
    computeLayout (layout, active, chains, maxMs);
    return layout[static_cast<size_t> (tapIndex)].headTapePt;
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
    }
    return -1;
}

int RoutingDiagram::hitTestTapeHead (juce::Point<float> pt) const noexcept
{
    if (! circularMode)
        return -1;

    std::array<TapLayoutInfo, kNumTaps> layout {};
    int active = 0, chains = 0;
    float maxMs = 500.0f;
    computeLayout (layout, active, chains, maxMs);

    int bestTap = -1;
    float bestDistSq = 324.0f; // 18 px radius around head center
    for (int i = 0; i < active; ++i)
    {
        const auto& info = layout[static_cast<size_t> (i)];
        const auto headCenter = info.headTapePt + info.headNormal * 7.5f;
        const float dSq = juce::jmin (info.headTapePt.getDistanceSquaredFrom (pt),
                                      headCenter.getDistanceSquaredFrom (pt));
        if (dSq <= bestDistSq)
        {
            bestDistSq = dSq;
            bestTap = i;
        }
    }
    return bestTap;
}

void RoutingDiagram::updateHeadDragTime (juce::Point<float> pt, bool quantizeToSubdiv)
{
    if (draggingHeadTap < 0 || draggingHeadTap >= proc.getActiveTapCount())
        return;

    std::array<TapLayoutInfo, kNumTaps> layout {};
    int active = 0, chains = 0;
    float maxMs = 500.0f;
    TapeLoopMetrics loop {};
    computeLayout (layout, active, chains, maxMs, nullptr, &loop);

    const float railSpan = juce::jmax (24.0f, loop.headRailEndX - loop.headRailStartX);
    float frac = (pt.x - loop.headRailStartX) / railSpan;

    // Swinging the head up around the right capstan wheel smoothly extends delay beyond 1.0x
    if (pt.x > loop.rightCx - 8.0f && pt.y < loop.tapeBotY - 12.0f)
    {
        const float upFrac = juce::jlimit (0.0f, 1.6f, (loop.tapeBotY - pt.y) / juce::jmax (24.0f, loop.endR * 2.0f));
        frac = juce::jmax (frac, 1.0f + upFrac);
    }

    const float axisMs = dragLockedLoopMaxMs > 1.0f ? dragLockedLoopMaxMs : loop.axisMaxMs;
    const float targetMs = juce::jlimit (1.0f, static_cast<float> (kMaxDelaySec * 1000.0), juce::jmax (0.004f, frac) * axisMs);

    auto& apvts = proc.getAPVTS();
    if (quantizeToSubdiv)
    {
        float baseMs = 500.0f;
        if (const auto* timeRaw = apvts.getRawParameterValue ("timeMs"))
            baseMs = juce::jmax (1.0f, timeRaw->load (std::memory_order_relaxed));

        int bestIdx = 0;
        double bestDiff = 1.0e9;
        for (int s = 0; s < kNumSubdivs; ++s)
        {
            const double candidateMs = static_cast<double> (baseMs) * static_cast<double> (kSubdivTable[static_cast<size_t> (s)].multiplier);
            const double diff = std::abs (candidateMs - static_cast<double> (targetMs));
            if (diff < bestDiff)
            {
                bestDiff = diff;
                bestIdx = s;
            }
        }

        proc.clearTapFreeTime (draggingHeadTap);
        if (auto* subdivParam = apvts.getParameter (rdTapParamId (draggingHeadTap, "subdiv")))
            subdivParam->setValueNotifyingHost (subdivParam->convertTo0to1 (static_cast<float> (bestIdx)));
    }
    else
    {
        proc.setTapFreeDelayMs (draggingHeadTap, targetMs);
    }
}

juce::String RoutingDiagram::getTooltip()
{
    if (draggingHeadTap >= 0 || hoveredHead >= 0)
        return "Drag: time. Shift: snap";

    if (hoveredPill >= 0 && activeTap < 0)
        return "Click: edit. Shift: quantize";

    const int idx = activeTap >= 0 ? activeTap : hoveredTap;
    if (idx >= 0 && idx < proc.getActiveTapCount())
        return "Click to rename";

    return circularMode ? "Drag heads for time" : "Drag taps for level";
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

    // Watkins Copicat × Dieter Rams endless tape-loop transport with all playback heads on the bottom sliding rail
    float baseTimeMs = 500.0f;
    if (const auto* tPtr = proc.getAPVTS().getRawParameterValue ("timeMs"))
        baseTimeMs = juce::jmax (1.0f, tPtr->load (std::memory_order_relaxed));

    const float autoAxisMs = juce::jmax (20.0f, maxTapMs * 1.06f, baseTimeMs * 1.05f);
    outMaxDelayMs = autoAxisMs;
    const float axisMaxMs = (draggingHeadTap >= 0 && dragLockedLoopMaxMs > 1.0f) ? dragLockedLoopMaxMs : autoAxisMs;

    const int cardRows = (outActiveCount <= 5) ? 1 : ((outActiveCount <= 10) ? 2 : 3);
    const float estCardH = (cardRows == 1) ? 27.0f : ((cardRows == 2) ? 25.0f : 21.0f);
    const float estWireGap = (cardRows == 1) ? 24.0f : ((cardRows == 2) ? 36.0f : 26.0f);
    const float estCardsBlockH = 40.0f + static_cast<float> (cardRows) * (estCardH + estWireGap);

    const float cx = W * 0.422f;
    const float rx = juce::jlimit (170.0f, 328.0f, W * 0.268f);
    const float loopH = juce::jlimit (108.0f, 168.0f, (H - estCardsBlockH - 36.0f) * 0.76f);
    const float totalAssemblyH = loopH + estCardsBlockH;
    const float tapeTopY = juce::jlimit (22.0f, 76.0f, (H - totalAssemblyH) * 0.44f + 8.0f);
    const float tapeBotY = tapeTopY + loopH;
    const float endR     = loopH * 0.5f;
    const float cy       = tapeTopY + endR;
    const float leftCx   = cx - rx + endR;
    const float rightCx  = cx + rx - endR;
    const float ersX     = leftCx + 6.0f;
    const float recX     = leftCx + 28.0f;
    const float headRailStartX = recX + 28.0f;
    const float headRailEndX   = rightCx + endR * 0.20f;

    // Order chains by ascending root delay, keeping each chain's serial stages contiguous left-to-right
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
        outLoop->ry = endR;
        outLoop->tapeTopY = tapeTopY;
        outLoop->tapeBotY = tapeBotY;
        outLoop->endR = endR;
        outLoop->leftCx = leftCx;
        outLoop->rightCx = rightCx;
        outLoop->ersX = ersX;
        outLoop->recX = recX;
        outLoop->headRailStartX = headRailStartX;
        outLoop->headRailEndX = headRailEndX;
        outLoop->axisMaxMs = axisMaxMs;
        outLoop->cardRows = cardRows;
        for (size_t k = 0; k < headOrder.size(); ++k)
            outLoop->order[k] = headOrder[k];
    }

    // Position all playback heads along the bottom sliding track proportional to their delay time
    const float railSpan = juce::jmax (40.0f, headRailEndX - headRailStartX);
    const float minHeadGap = juce::jmin (18.5f, railSpan / static_cast<float> (juce::jmax (2, outActiveCount) + 1));
    std::vector<float> headXs (headOrder.size(), headRailStartX);

    for (size_t rank = 0; rank < headOrder.size(); ++rank)
    {
        const int tapIdx = headOrder[rank];
        const float tNorm = juce::jlimit (0.0f, 1.0f, outLayout[static_cast<size_t> (tapIdx)].delayMs / juce::jmax (1.0f, axisMaxMs));
        headXs[rank] = headRailStartX + tNorm * railSpan;
    }

    for (size_t rank = 1; rank < headXs.size(); ++rank)
        headXs[rank] = juce::jmax (headXs[rank], headXs[rank - 1] + minHeadGap);

    if (! headXs.empty() && headXs.back() > headRailEndX)
    {
        headXs.back() = headRailEndX;
        for (int r = static_cast<int> (headXs.size()) - 2; r >= 0; --r)
            headXs[static_cast<size_t> (r)] = juce::jmin (headXs[static_cast<size_t> (r)],
                                                          headXs[static_cast<size_t> (r + 1)] - minHeadGap);
        if (headXs.front() < headRailStartX)
        {
            headXs.front() = headRailStartX;
            for (size_t rank = 1; rank < headXs.size(); ++rank)
                headXs[rank] = juce::jmax (headXs[rank], headXs[rank - 1] + minHeadGap * 0.85f);
        }
    }

    float prevParallelDelay = 0.0f;
    for (size_t rank = 0; rank < headOrder.size(); ++rank)
    {
        const int tapIdx = headOrder[rank];
        auto& info = outLayout[static_cast<size_t> (tapIdx)];
        info.loopRank = static_cast<int> (rank);
        info.cardRow = static_cast<int> (rank) % cardRows;
        info.headAngle = headXs[rank]; // stores horizontal coordinate along the bottom head rail
        bottomHeadPointAndNormal (rightCx, cy, endR, headXs[rank], info.headTapePt, info.headNormal);

        if (info.isSerial)
        {
            info.segmentBaseMs = 0.0f;
            info.segmentMs = info.delayMs;
        }
        else
        {
            info.segmentBaseMs = (rank == 0) ? 0.0f : prevParallelDelay;
            info.segmentMs = (rank == 0) ? info.delayMs : juce::jmax (0.0f, info.delayMs - prevParallelDelay);
            prevParallelDelay = info.delayMs;
        }
    }

    // Place tap strip cards in clean non-overlapping Dieter Rams tiers directly beneath the bottom head block
    const float cardsTopY = tapeBotY + 36.0f;
    const float cardsBotLimit = H - 8.0f;
    const float cardsLeftMin = 16.0f;
    const float cardsRightMax = juce::jmax (cardsLeftMin + 240.0f, W - 224.0f);
    const float availCardsW = cardsRightMax - cardsLeftMin;
    const int maxColsInRow = (outActiveCount + cardRows - 1) / cardRows;
    constexpr float kColGap = 10.0f;

    const float rawCardW = (availCardsW - static_cast<float> (juce::jmax (0, maxColsInRow - 1)) * kColGap)
                         / static_cast<float> (juce::jmax (1, maxColsInRow));
    const float cardW = juce::jlimit (94.0f, 144.0f, rawCardW);

    const float availCardsH = juce::jmax (46.0f, cardsBotLimit - cardsTopY);
    const float rowWireGap = (cardRows == 1) ? 24.0f : ((cardRows == 2) ? 36.0f : 26.0f);
    const float cardH = juce::jlimit (18.0f, 26.0f, (availCardsH - static_cast<float> (cardRows) * rowWireGap) / static_cast<float> (cardRows));

    for (int row = 0; row < cardRows; ++row)
    {
        std::vector<int> rowTaps;
        for (size_t rank = 0; rank < headOrder.size(); ++rank)
            if (static_cast<int> (rank) % cardRows == row)
                rowTaps.push_back (headOrder[rank]);

        const int m = static_cast<int> (rowTaps.size());
        if (m == 0)
            continue;

        std::vector<float> xs (static_cast<size_t> (m), cardsLeftMin);
        for (int k = 0; k < m; ++k)
        {
            const float headX = outLayout[static_cast<size_t> (rowTaps[static_cast<size_t> (k)])].headTapePt.x;
            const float minFeasible = cardsLeftMin + static_cast<float> (k) * (cardW + kColGap);
            const float maxFeasible = cardsRightMax - static_cast<float> (m - k) * cardW - static_cast<float> (m - 1 - k) * kColGap;
            xs[static_cast<size_t> (k)] = juce::jlimit (minFeasible, juce::jmax (minFeasible, maxFeasible), headX - cardW * 0.5f);
        }

        for (int k = 1; k < m; ++k)
            xs[static_cast<size_t> (k)] = juce::jmax (xs[static_cast<size_t> (k)], xs[static_cast<size_t> (k - 1)] + cardW + kColGap);
        for (int k = m - 2; k >= 0; --k)
            xs[static_cast<size_t> (k)] = juce::jmin (xs[static_cast<size_t> (k)], xs[static_cast<size_t> (k + 1)] - (cardW + kColGap));

        const float rowY = cardsTopY + static_cast<float> (row) * (cardH + rowWireGap);
        for (int k = 0; k < m; ++k)
            outLayout[static_cast<size_t> (rowTaps[static_cast<size_t> (k)])].box = { xs[static_cast<size_t> (k)], rowY, cardW, cardH };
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
                                    float /*maxDelayMs*/,
                                    const TapeLoopMetrics& loop) const
{
    const auto b = getLocalBounds().toFloat();
    const float W = b.getWidth();
    const float H = b.getHeight();
    const float cx = loop.cx;
    const float cy = loop.cy;
    const float rx = loop.rx;
    const float endR = loop.endR;
    const float leftCx = loop.leftCx;
    const float rightCx = loop.rightCx;
    const float tapeTopY = loop.tapeTopY;
    const float tapeBotY = loop.tapeBotY;

    float feedbackPct = 35.0f;
    if (const auto* fbRaw = proc.getAPVTS().getRawParameterValue ("feedback"))
        feedbackPct = fbRaw->load (std::memory_order_relaxed) * 100.0f;

    // 1. Dieter Rams anodized deck plate framing the Watkins Copicat endless-loop mechanism
    const juce::Rectangle<float> deckPlate (cx - rx - 18.0f,
                                            juce::jmax (10.0f, tapeTopY - 20.0f),
                                            (rx + 18.0f) * 2.0f,
                                            (tapeBotY - juce::jmax (10.0f, tapeTopY - 20.0f)) + 32.0f);
    g.setColour (juce::Colour (0xff0d1210));
    g.fillRoundedRectangle (deckPlate, 4.0f);
    g.setColour (juce::Colour (0xff232d28));
    g.drawRoundedRectangle (deckPlate.reduced (0.5f), 4.0f, 1.0f);

    // Subtle precision corner fasteners on the Braun deck plate
    g.setColour (juce::Colour (0xff2c3833));
    for (float fx : { deckPlate.getX() + 7.0f, deckPlate.getRight() - 7.0f })
        for (float fy : { deckPlate.getY() + 7.0f, deckPlate.getBottom() - 7.0f })
            g.drawEllipse (fx - 1.8f, fy - 1.8f, 3.6f, 3.6f, 0.9f);

    // 2. Bold Braun TG-60 / Copicat machined platters inside the loop (supply turntable left, strobe flywheel right)
    const float leftPlatterR  = juce::jlimit (28.0f, 54.0f, endR * 0.60f);
    const float rightPlatterR = juce::jlimit (32.0f, 62.0f, endR * 0.68f);
    drawBraunPlatter (g, leftCx + endR * 0.42f,  cy + 1.0f, leftPlatterR,  -playheadPhase, false);
    drawBraunPlatter (g, rightCx - endR * 0.36f, cy + 1.0f, rightPlatterR, -playheadPhase, true);

    // Watkins Copicat pivoted spring-loaded tensioner arm & upper idler roller
    {
        const juce::Point<float> pivotPt (cx - 58.0f, tapeTopY + 20.0f);
        const juce::Point<float> rollerPt (cx, tapeTopY - 1.0f);

        // Tension spring anchor line
        g.setColour (juce::Colour (0xff2b3731));
        g.drawLine (pivotPt.x - 18.0f, pivotPt.y + 4.0f, (pivotPt.x + rollerPt.x) * 0.5f, (pivotPt.y + rollerPt.y) * 0.5f, 1.0f);

        // Machined aluminum tensioner arm
        g.setColour (juce::Colour (0xff36453e));
        g.drawLine (pivotPt.x, pivotPt.y, rollerPt.x, rollerPt.y, 3.2f);
        g.setColour (juce::Colour (kRdAccentGreen).withAlpha (0.35f));
        g.drawLine (pivotPt.x, pivotPt.y, rollerPt.x, rollerPt.y, 1.0f);

        g.setColour (juce::Colour (0xff151d19));
        g.fillEllipse (pivotPt.x - 4.5f, pivotPt.y - 4.5f, 9.0f, 9.0f);
        g.setColour (juce::Colour (0xff3c4c44));
        g.drawEllipse (pivotPt.x - 4.5f, pivotPt.y - 4.5f, 9.0f, 9.0f, 1.0f);

        g.setColour (juce::Colour (0xff16201b));
        g.fillEllipse (rollerPt.x - 7.0f, rollerPt.y - 7.0f, 14.0f, 14.0f);
        g.setColour (juce::Colour (kRdAccentGreen).withAlpha (0.55f));
        g.drawEllipse (rollerPt.x - 7.0f, rollerPt.y - 7.0f, 14.0f, 14.0f, 1.15f);
        g.fillEllipse (rollerPt.x - 1.8f, rollerPt.y - 1.8f, 3.6f, 3.6f);
    }

    // Precision corner guide posts (left entry + right capstan shaft) + external Copicat rubber pinch roller
    for (juce::Point<float> gp : { juce::Point<float> (leftCx - endR + 11.0f, cy),
                                   juce::Point<float> (leftCx - 4.0f, tapeBotY - 11.0f),
                                   juce::Point<float> (rightCx + endR - 11.0f, cy + 8.0f) })
    {
        g.setColour (juce::Colour (0xff121a16));
        g.fillEllipse (gp.x - 5.0f, gp.y - 5.0f, 10.0f, 10.0f);
        g.setColour (juce::Colour (kRdAccentGreen).withAlpha (0.45f));
        g.drawEllipse (gp.x - 5.0f, gp.y - 5.0f, 10.0f, 10.0f, 1.05f);
        g.fillEllipse (gp.x - 1.5f, gp.y - 1.5f, 3.0f, 3.0f);
    }
    {
        // External matte-rubber pinch roller pressing against the lower-right capstan exit
        const float pinchAng = 0.52f;
        const juce::Point<float> pinchPt (rightCx + std::cos (pinchAng) * (endR + 10.5f),
                                          cy + std::sin (pinchAng) * (endR + 10.5f));
        g.setColour (juce::Colour (0xff151a18));
        g.fillEllipse (pinchPt.x - 7.5f, pinchPt.y - 7.5f, 15.0f, 15.0f);
        g.setColour (juce::Colour (0xff3c4a43));
        g.drawEllipse (pinchPt.x - 7.5f, pinchPt.y - 7.5f, 15.0f, 15.0f, 1.2f);
        g.setColour (juce::Colour (kRdTextSecond));
        g.fillEllipse (pinchPt.x - 2.0f, pinchPt.y - 2.0f, 4.0f, 4.0f);
    }

    // Center loop-span readout inside the clean middle bay between the two Braun platters
    g.setFont (juce::FontOptions ("Google Sans", 9.0f, juce::Font::bold));
    g.setColour (juce::Colour (kRdTextMuted));
    g.drawText (formatMsShort (loop.axisMaxMs),
                juce::Rectangle<float> (cx - 46.0f, cy - 4.0f, 92.0f, 14.0f),
                juce::Justification::centred, false);

    // 3. Recessed Dieter Rams calibrated sliding head-block rail along the bottom tape run
    const float railLeft  = loop.ersX - 10.0f;
    const float railRight = loop.headRailEndX + 10.0f;
    const juce::Rectangle<float> headRail (railLeft, tapeBotY + 1.5f, railRight - railLeft, 19.0f);
    g.setColour (juce::Colour (0xff0a0e0c));
    g.fillRoundedRectangle (headRail, 2.0f);
    g.setColour (juce::Colour (0xff26332c));
    g.drawRoundedRectangle (headRail.reduced (0.5f), 2.0f, 1.0f);

    // Precision Braun graduation ticks along the playback head track (0 .. 100% of axisMaxMs)
    const float trackW = juce::jmax (24.0f, loop.headRailEndX - loop.headRailStartX);
    constexpr int kGradTicks = 40;
    for (int t = 0; t <= kGradTicks; ++t)
    {
        const float tx = loop.headRailStartX + (static_cast<float> (t) / static_cast<float> (kGradTicks)) * trackW;
        if (tx > rightCx + 4.0f)
            break;
        const bool major = (t % 10 == 0);
        const bool mid   = (t % 5 == 0);
        const float tickH = major ? 5.2f : (mid ? 3.5f : 2.0f);
        g.setColour (juce::Colour (kRdAccentGreen).withAlpha (major ? 0.42f : (mid ? 0.26f : 0.15f)));
        g.drawVerticalLine (juce::roundToInt (tx), headRail.getBottom() - tickH - 1.0f, headRail.getBottom() - 1.0f);
    }

    // 4. Endless magnetic tape ribbon + counter-clockwise oxide motion marks
    juce::Path tapePath;
    constexpr int kTapeSteps = 180;
    for (int k = 0; k <= kTapeSteps; ++k)
    {
        const auto pt = copicatLoopPoint (leftCx, rightCx, cy, endR, static_cast<float> (k) / static_cast<float> (kTapeSteps));
        if (k == 0)
            tapePath.startNewSubPath (pt);
        else
            tapePath.lineTo (pt);
    }
    tapePath.closeSubPath();
    g.setColour (juce::Colour (0xff09100d));
    g.strokePath (tapePath, juce::PathStrokeType (5.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    g.setColour (juce::Colour (kRdAccentGreen).withAlpha (0.78f));
    g.strokePath (tapePath, juce::PathStrokeType (2.2f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    constexpr int kTapeMarks = 36;
    for (int m = 0; m < kTapeMarks; ++m)
    {
        const float u0 = static_cast<float> (m) / static_cast<float> (kTapeMarks) + playheadPhase;
        const auto m0 = copicatLoopPoint (leftCx, rightCx, cy, endR - 2.6f, u0);
        const auto m1 = copicatLoopPoint (leftCx, rightCx, cy, endR - 2.6f, u0 + 0.008f);
        g.setColour (juce::Colour (kRdAccentGreen).withAlpha (0.36f));
        g.drawLine (m0.x, m0.y, m1.x, m1.y, 1.25f);
    }

    // Feedback return pill & return chevron on the upper return span
    {
        const juce::Point<float> fbPt (cx + rx * 0.34f, tapeTopY - 4.0f);
        drawArrowHead (g, { cx - rx * 0.34f, tapeTopY - 4.0f }, juce::MathConstants<float>::pi, 5.4f, 3.1f,
                       juce::Colour (kRdAccentGreen).withAlpha (feedbackPct > 0.5f ? 0.78f : 0.32f));
        const juce::String fbPrefix = proc.isFeedbackAllTaps() ? "FB ALL " : "FB LAST ";
        drawTimePillOnConnector (g, fbPt, fbPrefix + juce::String (juce::roundToInt (feedbackPct)) + "%", feedbackPct > 0.5f);
    }

    // 5. Fixed bottom-left Erase (ERS) + Record (REC) heads & left-side "INPUT ->" feed
    {
        const juce::Rectangle<float> ersBlock (loop.ersX - 4.5f, tapeBotY + 1.0f, 9.0f, 11.5f);
        g.setColour (juce::Colour (0xff151b18));
        g.fillRoundedRectangle (ersBlock, 1.2f);
        g.setColour (juce::Colour (0xff44524b));
        g.drawRoundedRectangle (ersBlock, 1.2f, 1.0f);
        g.setColour (juce::Colour (kRdSoloAmber).withAlpha (0.75f));
        g.drawLine (loop.ersX, tapeBotY, loop.ersX, tapeBotY + 3.0f, 1.5f);

        const juce::Point<float> recTapePt (loop.recX, tapeBotY);
        const juce::Point<float> recNorm (0.0f, 1.0f);
        drawMagneticTapeHead (g, recTapePt, recNorm, 0.0f, true, true, false);

        // Route INPUT -> cleanly underneath the head-block rail and up into the rear of REC (never crossing ERS)
        const float inTipX = juce::jmax (74.0f, deckPlate.getX() - 22.0f);
        const float inY = headRail.getBottom() + 7.5f;
        drawLs2InputTerminal (g, inTipX, inY);

        juce::Path inWire;
        inWire.startNewSubPath (inTipX + 2.0f, inY);
        inWire.lineTo (loop.recX, inY);
        inWire.lineTo (loop.recX, tapeBotY + 16.5f);
        g.setColour (juce::Colour (kRdTextPrimary).withAlpha (0.82f));
        g.strokePath (inWire.createPathWithRoundedCorners (5.0f),
                      juce::PathStrokeType (1.7f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        g.setFont (juce::FontOptions ("Google Sans", 7.8f, juce::Font::bold));
        g.setColour (juce::Colour (kRdTextPrimary));
        g.drawText ("REC", juce::Rectangle<float> (loop.recX - 13.0f, tapeBotY - 13.5f, 26.0f, 10.0f),
                    juce::Justification::centred, false);
    }

    // 6. Right-side summing node (+) + "-> OUTPUT" with rounded, non-crossing inter-row traces (zero wires behind cards)
    float maxTagRight = cx + rx;
    float minCardY = tapeBotY + 40.0f;
    float maxCardY = tapeBotY + 68.0f;
    for (int i = 0; i < activeCount; ++i)
    {
        const auto& bx = layout[static_cast<size_t> (i)].box;
        maxTagRight = juce::jmax (maxTagRight, bx.getRight());
        if (i == 0)
        {
            minCardY = bx.getY();
            maxCardY = bx.getBottom();
        }
        else
        {
            minCardY = juce::jmin (minCardY, bx.getY());
            maxCardY = juce::jmax (maxCardY, bx.getBottom());
        }
    }

    const float outCollectX = juce::jmin (W - 92.0f, juce::jmax (deckPlate.getRight() + 44.0f, maxTagRight + 132.0f));
    const float outCollectY = juce::jlimit (minCardY + 12.0f, H - 24.0f, 0.5f * (minCardY + maxCardY) + 6.0f);
    const float sumRadius = 11.0f;
    const float outArrowTailX = outCollectX + 18.0f;
    const juce::Point<float> outCollectPt (outCollectX, outCollectY);

    {
        struct OutCable
        {
            int tap = 0;
            int row = 0;
            bool rightmostInRow = false;
            float startX = 0.0f;
            float startY = 0.0f;
            float chanY = 0.0f;
        };

        std::array<int, 4> rowRightmostTap { -1, -1, -1, -1 };
        std::array<float, 4> rowMaxRight { -1.0f, -1.0f, -1.0f, -1.0f };
        std::array<float, 4> rowTop { H, H, H, H };
        std::array<float, 4> rowBottom {};
        std::array<int, 4> rowUnderCount {};

        for (int i = 0; i < activeCount; ++i)
        {
            const auto& bx = layout[static_cast<size_t> (i)].box;
            const int r = juce::jlimit (0, 3, layout[static_cast<size_t> (i)].cardRow);
            rowTop[static_cast<size_t> (r)] = juce::jmin (rowTop[static_cast<size_t> (r)], bx.getY());
            rowBottom[static_cast<size_t> (r)] = juce::jmax (rowBottom[static_cast<size_t> (r)], bx.getBottom());
            if (bx.getRight() > rowMaxRight[static_cast<size_t> (r)])
            {
                rowMaxRight[static_cast<size_t> (r)] = bx.getRight();
                rowRightmostTap[static_cast<size_t> (r)] = i;
            }
        }

        // Count under-row cables per row so we can space them generously across the inter-row channel
        std::array<int, 4> rowUnderTotal {};
        std::vector<int> audibleEnds;
        for (int rank = activeCount - 1; rank >= 0; --rank)
        {
            const int tapIdx = loop.order[static_cast<size_t> (rank)];
            const bool isChainEnd = (tapIdx == activeCount - 1) || ! layout[static_cast<size_t> (tapIdx + 1)].isSerial;
            if (isChainEnd && layout[static_cast<size_t> (tapIdx)].audible)
            {
                audibleEnds.push_back (tapIdx);
                const int r = juce::jlimit (0, 3, layout[static_cast<size_t> (tapIdx)].cardRow);
                if (rowRightmostTap[static_cast<size_t> (r)] != tapIdx)
                    rowUnderTotal[static_cast<size_t> (r)]++;
            }
        }

        std::vector<OutCable> cables;
        cables.reserve (audibleEnds.size());

        for (int tapIdx : audibleEnds)
        {
            const auto& bx = layout[static_cast<size_t> (tapIdx)].box;
            const int r = juce::jlimit (0, 3, layout[static_cast<size_t> (tapIdx)].cardRow);
            if (rowRightmostTap[static_cast<size_t> (r)] == tapIdx)
            {
                cables.push_back ({ tapIdx, r, true, bx.getRight(), bx.getCentreY(), bx.getCentreY() });
            }
            else
            {
                const int idx = rowUnderCount[static_cast<size_t> (r)]++;
                const int tot = juce::jmax (1, rowUnderTotal[static_cast<size_t> (r)]);
                const float nextRowTop = (r + 1 < loop.cardRows) ? rowTop[static_cast<size_t> (r + 1)] : (H - 4.0f);
                const float gapAvail = juce::jmax (14.0f, (nextRowTop - rowBottom[static_cast<size_t> (r)]) - 7.0f);
                const float step = juce::jlimit (5.2f, 8.8f, gapAvail / static_cast<float> (tot));
                const float chanY = rowBottom[static_cast<size_t> (r)] + 5.5f + static_cast<float> (idx) * step;
                cables.push_back ({ tapIdx, r, false, bx.getCentreX() + bx.getWidth() * 0.24f, bx.getBottom(), chanY });
            }
        }

        // Order top-to-bottom by chanY so fanned arrival points around (+) never cross
        std::stable_sort (cables.begin(), cables.end(), [] (const OutCable& lhs, const OutCable& rhs)
        {
            return lhs.chanY < rhs.chanY;
        });

        const size_t nCab = cables.size();
        const float bayLeft = maxTagRight + 10.0f;
        const float baySpan = juce::jmax (52.0f, (outCollectPt.x - sumRadius) - bayLeft);

        for (size_t k = 0; k < nCab; ++k)
        {
            const auto& cb = cables[k];
            const float normK = (nCab > 1) ? (static_cast<float> (k) / static_cast<float> (nCab - 1) - 0.5f) : 0.0f;

            // Fan arrival angles across a wide 156-degree arc of the (+) summing ring (-78 deg .. +78 deg)
            const float fanAng = normK * 2.72f;
            const juce::Point<float> endPt (outCollectPt.x - std::cos (fanAng) * sumRadius,
                                            outCollectPt.y + std::sin (fanAng) * sumRadius);
            // Approach handle points radially outward from the (+) ring so every cable curves naturally into its pin
            const float leadLen = juce::jlimit (22.0f, 54.0f, baySpan * (0.26f + 0.16f * std::abs (normK)));
            const juce::Point<float> arrivalCtrl (endPt.x - std::cos (fanAng) * leadLen,
                                                  endPt.y + std::sin (fanAng) * leadLen);

            // Spread departure handles across the open bay so neighboring patch cords breathe apart instead of bundling
            const float distFromMid = std::abs (normK) * 2.0f;
            const float departT = juce::jlimit (0.30f, 0.72f, 0.66f - distFromMid * 0.30f);

            juce::Path wire;
            if (cb.rightmostInRow)
            {
                const float c1x = cb.startX + (outCollectPt.x - cb.startX) * departT;
                const float naturalSag = (normK >= 0.0f ? 5.5f : -4.0f) + normK * 9.0f;
                wire.startNewSubPath (cb.startX, cb.startY);
                wire.cubicTo (c1x, cb.startY + naturalSag,
                              arrivalCtrl.x, arrivalCtrl.y,
                              endPt.x, endPt.y);
            }
            else
            {
                const float dropSpan = juce::jmax (6.0f, cb.chanY - cb.startY);
                // Long, lazy patch-cord drape from under the card across into the open right-hand bay
                const float sweepSpan = juce::jmax (44.0f, dropSpan * 2.8f);
                const float sweepEndX = juce::jmin (bayLeft + baySpan * 0.14f, cb.startX + sweepSpan);

                wire.startNewSubPath (cb.startX, cb.startY);
                wire.cubicTo (cb.startX + 4.0f, cb.startY + dropSpan * 0.86f,
                              cb.startX + (sweepEndX - cb.startX) * 0.42f, cb.chanY + 1.5f,
                              sweepEndX, cb.chanY);

                // Single continuous low-curvature arc from sweepEndX through the open bay into (+) — zero rigid straight segments
                const float c1x = juce::jmax (sweepEndX + 18.0f, bayLeft + baySpan * departT);
                const float gentleSway = (cb.chanY > outCollectPt.y) ? 4.5f : -3.0f;
                wire.cubicTo (c1x, cb.chanY + gentleSway,
                              arrivalCtrl.x, arrivalCtrl.y,
                              endPt.x, endPt.y);
            }

            const bool hot = (hoveredTap == cb.tap || activeTap == cb.tap || hoveredHead == cb.tap || draggingHeadTap == cb.tap);
            g.setColour (juce::Colour (kRdAccentGreen).withAlpha (hot ? 0.84f : 0.46f));
            g.strokePath (wire, juce::PathStrokeType (hot ? 1.6f : 1.3f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }
    }

    g.setColour (juce::Colour (kRdNodeBg));
    g.fillEllipse (outCollectPt.x - sumRadius, outCollectPt.y - sumRadius, sumRadius * 2.0f, sumRadius * 2.0f);
    g.setColour (juce::Colour (kRdAccentGreen));
    g.drawEllipse (outCollectPt.x - sumRadius, outCollectPt.y - sumRadius, sumRadius * 2.0f, sumRadius * 2.0f, 1.3f);
    g.setFont (juce::FontOptions ("Google Sans", 10.0f, juce::Font::bold));
    g.drawText ("+", juce::Rectangle<float> (outCollectPt.x - sumRadius, outCollectPt.y - sumRadius - 0.5f, sumRadius * 2.0f, sumRadius * 2.0f), juce::Justification::centred, false);
    g.drawLine (outCollectPt.x + sumRadius, outCollectPt.y, outArrowTailX - 2.0f, outCollectPt.y, 1.8f);
    drawLs2OutputTerminal (g, outArrowTailX, outCollectPt.y);

    // 7. Rounded head-to-card stems, bottom sliding magnetic playback heads, and clickable MS time pills
    for (int rank = 0; rank < activeCount; ++rank)
    {
        const int tapIdx = loop.order[static_cast<size_t> (rank)];
        const auto& info = layout[static_cast<size_t> (tapIdx)];

        // Stem from rear of magnetic head on the bottom rail down to top of its tap card
        const auto headRear = info.headTapePt + info.headNormal * 15.0f;
        const float cardAnchorX = juce::jlimit (info.box.getX() + 10.0f, info.box.getRight() - 10.0f, headRear.x);
        const float bendY = headRear.y + 8.0f + static_cast<float> (info.cardRow) * 2.5f;

        juce::Path stem;
        stem.startNewSubPath (headRear);
        if (std::abs (cardAnchorX - headRear.x) > 1.5f)
        {
            stem.lineTo (headRear.x, bendY);
            stem.lineTo (cardAnchorX, bendY);
        }
        stem.lineTo (cardAnchorX, info.box.getY());

        const bool headHot = (hoveredHead == tapIdx || draggingHeadTap == tapIdx || hoveredTap == tapIdx || activeTap == tapIdx);
        g.setColour ((info.audible ? juce::Colour (kRdAccentGreen) : juce::Colour (kRdWireDim)).withAlpha (headHot ? 0.85f : 0.48f));
        g.strokePath (stem.createPathWithRoundedCorners (5.0f),
                      juce::PathStrokeType (headHot ? 1.5f : 1.15f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    auto findFreePillCentre = [&] (juce::Point<float> preferred, const juce::String& labelText) -> juce::Point<float>
    {
        g.setFont (juce::FontOptions ("Google Sans", 9.0f, juce::Font::bold));
        const float pw = juce::jmax (38.0f, std::ceil (juce::GlyphArrangement::getStringWidth (g.getCurrentFont(), labelText)) + 8.0f);
        auto pt = preferred;
        for (int tier = 0; tier < 4; ++tier)
        {
            const juce::Rectangle<float> cand (pt.x - pw * 0.5f - 2.0f, pt.y - 8.0f, pw + 4.0f, 16.0f);
            bool clash = false;
            for (int p = 0; p < numPillHits; ++p)
            {
                if (pillHits[static_cast<size_t> (p)].rect.intersects (cand))
                {
                    clash = true;
                    break;
                }
            }
            if (! clash)
                break;
            pt.y -= 15.5f;
        }
        return pt;
    };

    for (int rank = 0; rank < activeCount; ++rank)
    {
        const int tapIdx = loop.order[static_cast<size_t> (rank)];
        const auto& info = layout[static_cast<size_t> (tapIdx)];
        const float prevX = (rank == 0) ? loop.recX
                                        : layout[static_cast<size_t> (loop.order[static_cast<size_t> (rank - 1)])].headTapePt.x;
        const float currX = info.headTapePt.x;

        // Tape direction chevron entering heads along the bottom run
        if (currX - prevX > 26.0f && info.headTapePt.x <= rightCx)
            drawArrowHead (g, { currX - 8.5f, tapeBotY }, 0.0f, 4.8f, 2.8f,
                           info.audible ? juce::Colour (kRdAccentGreen) : juce::Colour (kRdWireDim));

        const bool headHighlight = (hoveredHead == tapIdx || draggingHeadTap == tapIdx || hoveredTap == tapIdx || activeTap == tapIdx);
        drawMagneticTapeHead (g, info.headTapePt, info.headNormal, info.pulse, false, info.audible, headHighlight, tapIdx + 1);

        if (info.isSerial && rank > 0)
        {
            // Curved serial cascade jumper arching above the bottom tape line inside the clean lower bay
            const auto& prevInfo = layout[static_cast<size_t> (loop.order[static_cast<size_t> (rank - 1)])];
            const juce::Point<float> p0 = prevInfo.headTapePt;
            const juce::Point<float> p2 = info.headTapePt;
            const juce::Point<float> rawMid (0.5f * (p0.x + p2.x), tapeBotY - 19.0f);
            const auto labelStr = formatMsShort (info.segmentMs);
            const auto pillPt = findFreePillCentre (rawMid, labelStr);
            const juce::Point<float> ctrl (pillPt.x, 2.0f * pillPt.y - 0.5f * (p0.y + p2.y));

            juce::Path serialArc;
            serialArc.startNewSubPath (p0);
            serialArc.quadraticTo (ctrl, p2);

            const auto sCol = info.audible ? juce::Colour (kRdAccentGreen) : juce::Colour (kRdWireDim);
            g.setColour (sCol.withAlpha (info.audible ? 0.90f : 0.45f));
            g.strokePath (serialArc, juce::PathStrokeType (1.65f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

            addPill (drawTimePillOnConnector (g, pillPt, labelStr, info.audible), tapIdx, 0.0f, info.segmentMs);
        }
        else
        {
            // Parallel head MS pill placed cleanly above the bottom tape segment (auto-tiered if crowded)
            const float segMidX = 0.5f * (prevX + currX);
            const juce::String msLabel = (rank == 0)
                                             ? formatMsShort (info.segmentMs)
                                             : ("+" + formatMsShort (info.segmentMs));
            const auto pillPt = findFreePillCentre ({ segMidX, tapeBotY - 13.0f }, msLabel);
            if (tapeBotY - pillPt.y > 16.0f)
            {
                g.setColour (juce::Colour (kRdAccentGreen).withAlpha (0.28f));
                g.drawLine (segMidX, pillPt.y + 7.0f, segMidX, tapeBotY - 2.0f, 0.9f);
            }
            addPill (drawTimePillOnConnector (g, pillPt, msLabel, info.audible), tapIdx, info.segmentBaseMs, info.segmentMs);
        }
    }

    // 8. Tap strip cards in clean Dieter Rams rows below the bottom head block
    for (int i = 0; i < activeCount; ++i)
    {
        const auto& info = layout[static_cast<size_t> (i)];
        const auto custom = proc.getTapCustomName (i);
        const auto plug = proc.getSlot (i).getPluginName();
        const auto title = custom.isNotEmpty() ? custom : (plug.isNotEmpty() ? plug : ("Tap " + juce::String (i + 1).paddedLeft ('0', 2)));

        drawTapBlockCard (g, info.box, i, title, info.gainLinear,
                          info.cpuPercent, info.ramBytes, info.pulse, true,
                          info.isSerial, info.audible, info.muted, info.soloed, info.hasPlugin,
                          (hoveredTap == i || activeTap == i || hoveredHead == i || draggingHeadTap == i));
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
    const int head = pill >= 0 ? -1 : hitTestTapeHead (e.position);
    const int hit  = (pill >= 0 || head >= 0) ? -1 : hitTestTapNode (e.position);
    setMouseCursor ((pill >= 0 || head >= 0) ? juce::MouseCursor::PointingHandCursor
                                             : juce::MouseCursor::NormalCursor);

    if (hit != hoveredTap || pill != hoveredPill || head != hoveredHead)
    {
        hoveredTap = hit;
        hoveredPill = pill;
        hoveredHead = head;
        repaint();
    }
}

void RoutingDiagram::mouseExit (const juce::MouseEvent&)
{
    setMouseCursor (juce::MouseCursor::NormalCursor);
    if (hoveredTap != -1 || hoveredPill != -1 || hoveredHead != -1)
    {
        hoveredTap = -1;
        hoveredPill = -1;
        hoveredHead = -1;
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
        draggingHeadTap = -1;
        dragThresholdMet = false;
        return;
    }

    const int hitHead = hitTestTapeHead (e.position);
    if (hitHead >= 0)
    {
        dragLockedLoopMaxMs = 0.0f;
        std::array<TapLayoutInfo, kNumTaps> layout {};
        int active = 0, chains = 0;
        float maxMs = 500.0f;
        computeLayout (layout, active, chains, maxMs);
        dragLockedLoopMaxMs = juce::jmax (20.0f, maxMs);

        draggingHeadTap = hitHead;
        hoveredHead = hitHead;
        activeTap = -1;
        hoveredTap = -1;
        dragThresholdMet = false;
        mouseDownPos = e.position;
        repaint();
        return;
    }

    activeTap = hitTestTapNode (e.position);
    hoveredTap = activeTap;
    draggingHeadTap = -1;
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
    if (draggingHeadTap >= 0 && draggingHeadTap < proc.getActiveTapCount())
    {
        if (! dragThresholdMet)
        {
            if (e.position.getDistanceSquaredFrom (mouseDownPos) < 9.0f)
                return;

            dragThresholdMet = true;
            auto& apvts = proc.getAPVTS();
            activeSubdivGestureParam    = apvts.getParameter (rdTapParamId (draggingHeadTap, "subdiv"));
            activeFreeRatioGestureParam = apvts.getParameter (rdTapParamId (draggingHeadTap, "freeRatio"));
            activeFreeFlagGestureParam  = apvts.getParameter (rdTapParamId (draggingHeadTap, "freeTime"));
            if (activeSubdivGestureParam != nullptr)    activeSubdivGestureParam->beginChangeGesture();
            if (activeFreeRatioGestureParam != nullptr) activeFreeRatioGestureParam->beginChangeGesture();
            if (activeFreeFlagGestureParam != nullptr)  activeFreeFlagGestureParam->beginChangeGesture();
            setMouseCursor (juce::MouseCursor::DraggingHandCursor);
        }

        updateHeadDragTime (e.position, e.mods.isShiftDown());
        repaint();
        return;
    }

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

    if (draggingHeadTap >= 0)
    {
        const bool wasDragged = dragThresholdMet;
        const int releasedHead = draggingHeadTap;
        endActiveGesture();
        draggingHeadTap = -1;
        dragThresholdMet = false;
        dragLockedLoopMaxMs = 0.0f;
        setMouseCursor (hitTestTapeHead (e.position) >= 0 ? juce::MouseCursor::PointingHandCursor
                                                          : juce::MouseCursor::NormalCursor);

        if (! wasDragged && e.getNumberOfClicks() == 1 && releasedHead >= 0 && releasedHead < proc.getActiveTapCount())
        {
            if (hitTestTapeHead (e.position) == releasedHead)
            {
                if (e.mods.isShiftDown())
                {
                    quantizeTapDelay (releasedHead);
                }
                else
                {
                    for (int p = 0; p < numPillHits; ++p)
                    {
                        if (pillHits[static_cast<size_t> (p)].tap == releasedHead)
                        {
                            beginTimeEdit (p);
                            return;
                        }
                    }
                }
            }
        }
        repaint();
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

    cancelTimeEdit();
    cancelNameEdit();
    const int headHit = hitTestTapeHead (e.position);
    const int hit = headHit >= 0 ? headHit : hitTestTapNode (e.position);
    if (hit >= 0 && onOpenTapGui != nullptr)
        onOpenTapGui (hit);
}
