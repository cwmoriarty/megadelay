#include "RoutingDiagram.h"
#include "EditorUiHelpers.h"
#include <algorithm>
#include <cmath>
#include <numeric>
#include <vector>

namespace
{
inline juce::uint32 rdScreen() noexcept      { return isUiLightTheme() ? 0xffe5e7e2u : 0xff080c0au; }
inline juce::uint32 rdRim() noexcept         { return isUiLightTheme() ? 0xffb3b9b0u : 0xff2b332fu; }
inline juce::uint32 rdNodeBg() noexcept      { return isUiLightTheme() ? 0xfff3f5f0u : 0xff151b18u; }
inline juce::uint32 rdNodeBgHover() noexcept { return isUiLightTheme() ? 0xffe7eee9u : 0xff1e2723u; }
inline juce::uint32 rdSilkRule() noexcept    { return isUiLightTheme() ? 0x551b231fu : 0x34e6e8ebu; }
inline juce::uint32 rdWireDim() noexcept     { return isUiLightTheme() ? 0xff9aa69eu : 0xff3b5248u; }
inline juce::uint32 rdTextPrimary() noexcept { return isUiLightTheme() ? 0xff18201cu : 0xffe6e8ebu; }
inline juce::uint32 rdTextWhite() noexcept   { return isUiLightTheme() ? 0xff101613u : 0xffffffffu; }
inline juce::uint32 rdTextSecond() noexcept  { return isUiLightTheme() ? 0xff4c5851u : 0xff9aa0a6u; }
inline juce::uint32 rdTextMuted() noexcept   { return isUiLightTheme() ? 0xff65756cu : 0xff5e786bu; }
inline juce::uint32 rdAccentGreen() noexcept { return isUiLightTheme() ? 0xff2d6a4fu : 0xff74c69du; }
inline juce::uint32 rdAccentInk() noexcept   { return isUiLightTheme() ? 0xffffffffu : 0xff0c1f17u; }
inline juce::uint32 rdDangerRed() noexcept   { return isUiLightTheme() ? 0xffc93535u : 0xffde4f4fu; }
inline juce::uint32 rdSoloAmber() noexcept   { return isUiLightTheme() ? 0xffb87410u : 0xffe5a93cu; }

#define kRdScreen      (rdScreen())
#define kRdRim         (rdRim())
#define kRdNodeBg      (rdNodeBg())
#define kRdNodeBgHover (rdNodeBgHover())
#define kRdSilkRule    (rdSilkRule())
#define kRdWireDim     (rdWireDim())
#define kRdTextPrimary (rdTextPrimary())
#define kRdTextWhite   (rdTextWhite())
#define kRdTextSecond  (rdTextSecond())
#define kRdTextMuted   (rdTextMuted())
#define kRdAccentGreen (rdAccentGreen())
#define kRdAccentInk   (rdAccentInk())
#define kRdDangerRed   (rdDangerRed())
#define kRdSoloAmber   (rdSoloAmber())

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

    g.setFont (juce::FontOptions (juce::Font::getDefaultSansSerifFontName(), 13.0f, juce::Font::bold));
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

    g.setFont (juce::FontOptions (juce::Font::getDefaultSansSerifFontName(), 13.0f, juce::Font::bold));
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

constexpr float kHeadRailGamma = 0.68f;

float delayMsToRailFrac (float delayMs, float axisMaxMs) noexcept
{
    const float lin = juce::jlimit (0.0f, 1.0f, delayMs / juce::jmax (1.0f, axisMaxMs));
    return std::pow (lin, kHeadRailGamma);
}

float railFracToDelayMs (float frac, float axisMaxMs) noexcept
{
    const float safeFrac = juce::jmax (0.002f, frac);
    const float lin = (safeFrac <= 1.0f)
                          ? std::pow (safeFrac, 1.0f / kHeadRailGamma)
                          : (1.0f + (safeFrac - 1.0f) * (1.0f / kHeadRailGamma));
    return juce::jlimit (1.0f, static_cast<float> (kMaxDelaySec * 1000.0), lin * juce::jmax (1.0f, axisMaxMs));
}

void drawBraunPlatter (juce::Graphics& g, float rcx, float rcy, float reelR, float phase, bool isDriveFlywheel)
{
    const float twoPi = juce::MathConstants<float>::twoPi;
    const bool lt = isUiLightTheme();

    // Subtle recessed deck well shadow under the aluminum reel
    g.setColour (juce::Colour (lt ? 0x26000000 : 0x66000000));
    g.fillEllipse (rcx - reelR - 1.5f, rcy - reelR + 1.5f, (reelR + 1.5f) * 2.0f, (reelR + 1.5f) * 2.0f);

    // Outer satin anodized platter disk (Braun TG-1000 radial sheen)
    juce::ColourGradient platterGrad (juce::Colour (lt ? 0xfff0f2ed : 0xff1a221e), rcx - reelR * 0.45f, rcy - reelR * 0.65f,
                                      juce::Colour (lt ? 0xffcfd4cc : 0xff0d1210), rcx + reelR * 0.55f, rcy + reelR * 0.70f, true);
    g.setGradientFill (platterGrad);
    g.fillEllipse (rcx - reelR, rcy - reelR, reelR * 2.0f, reelR * 2.0f);

    // Wound dark-oxide magnetic tape pack visible inside the left supply reel
    if (! isDriveFlywheel)
    {
        const float packOuter = reelR * 0.86f;
        const float packInner = reelR * 0.38f;
        g.setColour (juce::Colour (lt ? 0xff272e2a : 0xff111915));
        g.fillEllipse (rcx - packOuter, rcy - packOuter, packOuter * 2.0f, packOuter * 2.0f);
        g.setColour (juce::Colour (kRdAccentGreen).withAlpha (lt ? 0.16f : 0.10f));
        for (float rr = packInner + 3.5f; rr < packOuter - 1.5f; rr += 4.2f)
            g.drawEllipse (rcx - rr, rcy - rr, rr * 2.0f, rr * 2.0f, 0.7f);
    }

    // Precision outer machined bevel rim
    g.setColour (juce::Colour (lt ? 0xff8d968e : 0xff36453e));
    g.drawEllipse (rcx - reelR, rcy - reelR, reelR * 2.0f, reelR * 2.0f, 1.35f);
    g.setColour (juce::Colour (lt ? 0x88ffffff : 0x24e6e8eb));
    g.drawEllipse (rcx - reelR + 1.3f, rcy - reelR + 1.3f, (reelR - 1.3f) * 2.0f, (reelR - 1.3f) * 2.0f, 0.75f);

    // Precision strobe graduation ticks around right drive flywheel perimeter
    if (isDriveFlywheel)
    {
        constexpr int kStrobeTicks = 36;
        const float rIn = reelR - 6.0f;
        const float rOut = reelR - 2.3f;
        for (int d = 0; d < kStrobeTicks; ++d)
        {
            const float a = phase * twoPi + (static_cast<float> (d) / static_cast<float> (kStrobeTicks)) * twoPi;
            const bool major = (d % 3 == 0);
            g.setColour (juce::Colour (kRdAccentGreen).withAlpha (major ? (lt ? 0.55f : 0.34f) : (lt ? 0.25f : 0.16f)));
            g.drawLine (rcx + std::cos (a) * (major ? rIn - 1.0f : rIn),
                        rcy + std::sin (a) * (major ? rIn - 1.0f : rIn),
                        rcx + std::cos (a) * rOut,
                        rcy + std::sin (a) * rOut, major ? 1.15f : 0.8f);
        }
    }

    // Three tapered trapezoid Braun TG-1000 reel window cutouts
    const float winInner = juce::jmax (12.0f, reelR * 0.34f);
    const float winOuter = reelR * (isDriveFlywheel ? 0.78f : 0.84f);
    const float halfArcIn  = 0.32f;
    const float halfArcOut = 0.41f;
    for (int spoke = 0; spoke < 3; ++spoke)
    {
        const float sa = phase * twoPi + static_cast<float> (spoke) * (twoPi / 3.0f) - juce::MathConstants<float>::halfPi;
        juce::Path win;
        win.addCentredArc (rcx, rcy, winOuter, winOuter, 0.0f, sa - halfArcOut + juce::MathConstants<float>::halfPi,
                           sa + halfArcOut + juce::MathConstants<float>::halfPi, true);
        win.addCentredArc (rcx, rcy, winInner, winInner, 0.0f, sa + halfArcIn + juce::MathConstants<float>::halfPi,
                           sa - halfArcIn + juce::MathConstants<float>::halfPi, false);
        win.closeSubPath();

        g.setColour (juce::Colour (lt ? 0xff2c332f : 0xff080c0a).withAlpha (isDriveFlywheel ? 0.85f : 0.68f));
        g.fillPath (win);
        g.setColour (juce::Colour (kRdAccentGreen).withAlpha (lt ? 0.30f : 0.20f));
        g.strokePath (win, juce::PathStrokeType (0.85f));
    }

    // Dual-ring brushed NAB center hub adapter & spindle pin
    const float hubR = juce::jlimit (9.0f, 15.0f, reelR * 0.25f);
    g.setColour (juce::Colour (lt ? 0xff3b433f : 0xff1c2621));
    g.fillEllipse (rcx - hubR, rcy - hubR, hubR * 2.0f, hubR * 2.0f);
    g.setColour (juce::Colour (lt ? 0xff707c75 : 0xff475950));
    g.drawEllipse (rcx - hubR, rcy - hubR, hubR * 2.0f, hubR * 2.0f, 1.15f);

    // 3 tiny NAB locking notches
    g.setColour (juce::Colour (lt ? 0xff181e1b : 0xff0a0e0c));
    for (int n = 0; n < 3; ++n)
    {
        const float na = phase * twoPi + static_cast<float> (n) * (twoPi / 3.0f);
        g.drawLine (rcx + std::cos (na) * (hubR * 0.42f), rcy + std::sin (na) * (hubR * 0.42f),
                    rcx + std::cos (na) * (hubR - 1.2f),  rcy + std::sin (na) * (hubR - 1.2f), 1.6f);
    }

    g.setColour (juce::Colour (lt ? 0xffeef0ec : kRdTextPrimary).withAlpha (0.95f));
    g.fillEllipse (rcx - 2.6f, rcy - 2.6f, 5.2f, 5.2f);
    g.setColour (juce::Colour (0xff0c120f));
    g.fillEllipse (rcx - 0.9f, rcy - 0.9f, 1.8f, 1.8f);
}

juce::Rectangle<float> drawTimePillOnConnector (juce::Graphics& g, juce::Point<float> centre, const juce::String& text, bool bright)
{
    g.setFont (juce::FontOptions (juce::Font::getDefaultSansSerifFontName(), 9.0f, juce::Font::bold));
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
                           int headNumber = 0,
                           bool compact = false)
{
    const float ang = std::atan2 (outwardNormal.y, outwardNormal.x);
    const float scale = (compact ? 0.88f : 1.0f) + pulse * 0.08f;
    const float halfW = isRecordHead ? 8.2f : 9.8f;
    const float depth = isRecordHead ? 18.0f : 20.5f;

    // Local coordinates: x = 0 is the tape surface, +x points outward into the milled sliding head rail
    juce::Path housing;
    housing.startNewSubPath (0.4f, -(halfW * 0.58f) * scale);
    housing.lineTo (3.2f * scale, -halfW * scale);
    housing.lineTo ((depth - 2.2f) * scale, -halfW * scale);
    housing.lineTo (depth * scale, -(halfW - 1.8f) * scale);
    housing.lineTo (depth * scale, (halfW - 1.8f) * scale);
    housing.lineTo ((depth - 2.2f) * scale, halfW * scale);
    housing.lineTo (3.2f * scale, halfW * scale);
    housing.lineTo (0.4f, (halfW * 0.58f) * scale);
    housing.closeSubPath();

    const auto xf = juce::AffineTransform::rotation (ang).translated (tapePt.x, tapePt.y);
    housing.applyTransform (xf);

    if (pulse > 0.02f || hovered)
    {
        const float glowA = hovered ? 0.24f : (0.30f * pulse);
        g.setColour (juce::Colour (kRdAccentGreen).withAlpha (glowA));
        g.fillEllipse (tapePt.x - 10.5f, tapePt.y - 10.5f, 21.0f, 21.0f);
    }

    // Drop shadow into recessed rail slot
    juce::Path shadow = housing;
    shadow.applyTransform (juce::AffineTransform::translation (0.0f, 1.5f));
    const bool lt = isUiLightTheme();
    g.setColour (juce::Colour (lt ? 0x30000000 : 0x77000000));
    g.fillPath (shadow);

    g.setColour (juce::Colour (lt ? (hovered ? 0xffdce8e0 : (isRecordHead ? 0xff2b332f : 0xfff2f4ef))
                                  : (hovered ? 0xff283a31 : (isRecordHead ? 0xff1c2220 : 0xff17201c))));
    g.fillPath (housing);

    const auto rimCol = isRecordHead
                            ? juce::Colour (kRdTextPrimary)
                            : (audible ? juce::Colour (kRdAccentGreen).interpolatedWith (juce::Colour (kRdTextWhite), pulse * 0.45f)
                                       : juce::Colour (kRdWireDim));
    g.setColour (hovered ? juce::Colour (kRdTextWhite) : rimCol);
    g.strokePath (housing, juce::PathStrokeType (hovered || pulse > 0.15f ? 1.55f : 1.15f));

    // Pole-piece magnetic gap slit right on tape contact face
    juce::Point<float> gapB (4.0f * scale, 0.0f);
    gapB.applyTransform (xf);
    g.setColour (pulse > 0.05f || hovered ? juce::Colour (kRdTextWhite) : rimCol);
    g.drawLine (tapePt.x, tapePt.y, gapB.x, gapB.y, 2.0f);

    if (isRecordHead)
    {
        // Braun coral-red record tally lamp
        juce::Point<float> dotPt (10.5f * scale, 0.0f);
        dotPt.applyTransform (xf);
        g.setColour (juce::Colour (0x33e05a47));
        g.fillEllipse (dotPt.x - 4.4f, dotPt.y - 4.4f, 8.8f, 8.8f);
        g.setColour (juce::Colour (0xffe05a47));
        g.fillEllipse (dotPt.x - 2.4f, dotPt.y - 2.4f, 4.8f, 4.8f);
    }
    else
    {
        // Knurled thumb-grip grooves along rear edge of carriage so it reads as a tactile slider
        g.setColour ((hovered ? juce::Colour (kRdTextWhite) : rimCol).withAlpha (0.34f));
        for (float gx : { 15.6f, 17.5f })
        {
            juce::Point<float> ga (gx * scale, -5.2f * scale);
            juce::Point<float> gb (gx * scale,  5.2f * scale);
            ga.applyTransform (xf);
            gb.applyTransform (xf);
            g.drawLine (ga.x, ga.y, gb.x, gb.y, 0.85f);
        }

        if (headNumber > 0)
        {
            juce::Point<float> lblPt (9.6f * scale, 0.0f);
            lblPt.applyTransform (xf);
            g.setFont (juce::FontOptions (juce::Font::getDefaultSansSerifFontName(), compact ? 7.6f : 8.5f, juce::Font::bold));
            g.setColour (hovered ? juce::Colour (kRdTextWhite) : rimCol.withAlpha (audible ? 0.96f : 0.58f));
            g.drawText (juce::String (headNumber),
                        juce::Rectangle<float> (lblPt.x - 8.5f, lblPt.y - 5.5f, 17.0f, 11.0f),
                        juce::Justification::centred, false);
        }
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
                           .interpolatedWith (juce::Colour (isUiLightTheme() ? 0xffd5e6dc : 0xff21332a), pulse * 0.35f);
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
        g.setFont (juce::FontOptions (juce::Font::getDefaultSansSerifFontName(), 9.0f, juce::Font::bold));
        g.setColour (juce::Colour (kRdAccentInk));
        g.drawText (numStr, badgeRect, juce::Justification::centred, false);

        // Routing tag pill on far right ("IN" / "P" / "S")
        const auto routeRect = topRow.removeFromRight (16.0f).withSizeKeepingCentre (15.0f, 12.0f);
        g.setColour (isSerial ? juce::Colour (kRdAccentGreen).withAlpha (0.22f)
                              : juce::Colour (isUiLightTheme() ? 0xffdce1da : 0xff101512));
        g.fillRoundedRectangle (routeRect, 1.2f);
        g.setFont (juce::FontOptions (juce::Font::getDefaultSansSerifFontName(), 8.5f, juce::Font::bold));
        g.setColour (isSerial ? juce::Colour (kRdAccentGreen) : juce::Colour (kRdTextMuted));
        g.drawText (modeTag, routeRect, juce::Justification::centred, false);

        if (hasPlugin)
        {
            const auto dotArea = topRow.removeFromRight (7.0f);
            g.setColour (juce::Colour (kRdTextPrimary));
            g.fillEllipse (dotArea.getCentreX() - 2.0f, dotArea.getCentreY() - 2.0f, 4.0f, 4.0f);
        }

        topRow.removeFromLeft (4.0f);
        g.setFont (juce::FontOptions (juce::Font::getDefaultSansSerifFontName(), 10.0f, juce::Font::bold));
        g.setColour (audible ? juce::Colour (kRdTextPrimary) : juce::Colour (kRdTextSecond));
        g.drawFittedText (tapTitle, topRow.toNearestInt(), juce::Justification::centredLeft, 1, 1.0f);

        // Bottom row: Segmented VFD level meter + white CPU/RAM (in Schematic) + DB readout
        const float dbW = showCpuRam ? 42.0f : 44.0f;
        const auto dbRect = botRow.removeFromRight (dbW);
        g.setFont (juce::FontOptions (juce::Font::getDefaultSansSerifFontName(), 8.5f, juce::Font::plain));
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
                                        ? (overUnity ? juce::Colour (isUiLightTheme() ? 0xff1e523b : 0xff9be3bd) : juce::Colour (kRdAccentGreen))
                                        : juce::Colour (kRdTextMuted);
                g.setColour (lit ? litCol : juce::Colour (isUiLightTheme() ? 0xffdce1da : 0xff0e1411));
                g.fillRect (sx, meterArea.getY() + 1.0f, segW, juce::jmax (3.0f, meterArea.getHeight() - 2.0f));
            }

            botRow.removeFromLeft (4.0f);
            botRow.removeFromRight (3.0f);
            g.setFont (juce::FontOptions (juce::Font::getDefaultSansSerifFontName(), 8.5f, juce::Font::bold));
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
                                        ? (overUnity ? juce::Colour (isUiLightTheme() ? 0xff1e523b : 0xff9be3bd) : juce::Colour (kRdAccentGreen))
                                        : juce::Colour (kRdTextMuted);
                g.setColour (lit ? litCol : juce::Colour (isUiLightTheme() ? 0xffdce1da : 0xff0e1411));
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
        g.setFont (juce::FontOptions (juce::Font::getDefaultSansSerifFontName(), 8.5f, juce::Font::bold));
        g.setColour (juce::Colour (kRdAccentInk));
        g.drawText (numStr, badgeRect, juce::Justification::centred, false);

        const auto routeRect = inner.removeFromRight (14.0f);
        g.setFont (juce::FontOptions (juce::Font::getDefaultSansSerifFontName(), 8.0f, juce::Font::bold));
        g.setColour (isSerial ? juce::Colour (kRdAccentGreen) : juce::Colour (kRdTextMuted));
        g.drawText (modeTag, routeRect, juce::Justification::centred, false);

        if (showCpuRam)
        {
            const juce::String statsText = juce::String (juce::jlimit (0, 999, juce::roundToInt (cpuPercent))) + "% " + formatRamShort (ramBytes, true);
            const auto statsRect = inner.removeFromRight (66.0f);
            g.setFont (juce::FontOptions (juce::Font::getDefaultSansSerifFontName(), 8.0f, juce::Font::bold));
            g.setColour (juce::Colour (kRdTextWhite));
            g.drawFittedText (statsText, statsRect.toNearestInt(), juce::Justification::centredRight, 1, 1.0f);
            inner.removeFromRight (3.0f);
        }

        auto meterRect = inner.removeFromRight (28.0f).reduced (1.0f, 3.0f);
        g.setColour (juce::Colour (isUiLightTheme() ? 0xffdce1da : 0xff0e1411));
        g.fillRect (meterRect);
        const float fillW = meterRect.getWidth() * juce::jlimit (0.0f, 1.0f, gainLinear * 0.5f);
        g.setColour (audible ? juce::Colour (kRdAccentGreen) : juce::Colour (kRdTextMuted));
        g.fillRect (meterRect.withWidth (fillW));

        inner.removeFromLeft (3.0f);
        inner.removeFromRight (3.0f);
        g.setFont (juce::FontOptions (juce::Font::getDefaultSansSerifFontName(), 9.0f, juce::Font::bold));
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
    setOpaque (true);
    auto& apvts = proc.getAPVTS();
    rawFeedback = apvts.getRawParameterValue ("feedback");
    rawMix      = apvts.getRawParameterValue ("mix");
    rawKillDry  = apvts.getRawParameterValue ("killDry");
    for (int i = 0; i < kNumTaps; ++i)
    {
        auto& tr = tapRaw[static_cast<size_t> (i)];
        tr.mute   = apvts.getRawParameterValue (rdTapParamId (i, "mute"));
        tr.solo   = apvts.getRawParameterValue (rdTapParamId (i, "solo"));
        tr.gain   = apvts.getRawParameterValue (rdTapParamId (i, "gain"));
        tr.subdiv = apvts.getRawParameterValue (rdTapParamId (i, "subdiv"));
    }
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
    ed->setFont (juce::FontOptions (juce::Font::getDefaultSansSerifFontName(), 10.0f, juce::Font::bold));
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

void RoutingDiagram::addBusPill (juce::Rectangle<float> rect, int globalSlotIndex) const noexcept
{
    if (numBusPillHits < static_cast<int> (busPillHits.size()))
        busPillHits[static_cast<size_t> (numBusPillHits++)] = { rect, globalSlotIndex };
}

int RoutingDiagram::hitTestBusPill (juce::Point<float> pt) const noexcept
{
    for (int i = 0; i < numBusPillHits; ++i)
        if (busPillHits[static_cast<size_t> (i)].rect.expanded (3.0f).contains (pt))
            return i;
    return -1;
}

int RoutingDiagram::hitTestGlobalBusAt (juce::Point<float> pt, juce::Rectangle<float>* outRect) const noexcept
{
    const int idx = hitTestBusPill (pt);
    if (idx >= 0)
    {
        if (outRect != nullptr)
            *outRect = busPillHits[static_cast<size_t> (idx)].rect;
        return busPillHits[static_cast<size_t> (idx)].globalSlotIndex;
    }
    return -1;
}

int RoutingDiagram::hitTestTapAt (juce::Point<float> pt) const noexcept
{
    return hitTestTapNode (pt);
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
    ed->setFont (juce::FontOptions (juce::Font::getDefaultSansSerifFontName(), 10.0f, juce::Font::bold));
    ed->setIndents (2, 1);
    ed->setBorder (juce::BorderSize<int> (1));
    ed->setColour (juce::TextEditor::backgroundColourId, juce::Colour (0xff0a0e0c));
    ed->setColour (juce::TextEditor::textColourId, juce::Colour (kRdAccentGreen));
    ed->setColour (juce::TextEditor::highlightColourId, juce::Colour (0x4474c69d));
    ed->setColour (juce::TextEditor::highlightedTextColourId, juce::Colour (kRdTextWhite));
    ed->setColour (juce::TextEditor::outlineColourId, juce::Colour (kRdAccentGreen));
    ed->setColour (juce::TextEditor::focusedOutlineColourId, juce::Colour (0xff8fd4b2));
    editingTimeInitialText = juce::String (pill.valueMs, 1);
    ed->setText (editingTimeInitialText, false);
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

void RoutingDiagram::updateTimeEditorBounds()
{
    if (timeEditor == nullptr || editingTimeTap < 0 || editingTimeTap >= proc.getActiveTapCount())
        return;

    const auto& layout = ensureLayoutCache();
    if (editingTimeTap >= cachedActiveCount)
        return;

    const auto& info = layout[static_cast<size_t> (editingTimeTap)];
    const juce::Point<float> centre = circularMode
                                          ? juce::Point<float> (info.box.getCentreX(), info.box.getY() - 8.0f)
                                          : juce::Point<float> (0.5f * (info.connStart.x + info.connEnd.x),
                                                                0.5f * (info.connStart.y + info.connEnd.y));
    const auto area = juce::Rectangle<float> (centre.x - 32.0f, centre.y - 8.0f, 64.0f, 16.0f)
                          .toNearestInt().constrainedWithin (getLocalBounds().reduced (4));
    timeEditor->setBounds (area);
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

    if (text != editingTimeInitialText.trim()
        && tap >= 0 && tap < proc.getActiveTapCount()
        && text.containsAnyOf ("0123456789"))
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

    const float baseMs = juce::jmax (1.0f, proc.getEffectiveBaseTimeMs());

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
        numPillHits = 0;
        numBusPillHits = 0;
        hoveredTap = -1;
        hoveredHead = -1;
        hoveredPill = -1;
        pressedPill = -1;
        hoveredBusPill = -1;
        pressedBusPill = -1;
        draggingHeadTap = -1;
        dragLockedLoopMaxMs = 0.0f;
        dragHeadGrabOffsetX = 0.0f;
        dragShiftHeld = false;
        layoutCacheValid = false;
        repaint();
    }
}

bool RoutingDiagram::advancePlayhead (float deltaSeconds) noexcept
{
    const int active = proc.getActiveTapCount();
    bool anySolo = false;
    for (int i = 0; i < active; ++i)
    {
        if (const auto* sPtr = tapRaw[static_cast<size_t> (i)].solo)
            if (sPtr->load (std::memory_order_relaxed) > 0.5f) { anySolo = true; break; }
    }

    // Update lock-free real-time per-tap playback pulse envelope (~110 ms smooth release) without running layout when silent.
    const float releaseDecay = std::exp (-juce::jmax (0.001f, deltaSeconds) * 9.0f);
    bool anyLit = false;
    for (int i = 0; i < kNumTaps; ++i)
    {
        const auto ui = static_cast<size_t> (i);
        const float peak = proc.getTap (i).consumeOutputPeak();
        float targetPulse = 0.0f;
        if (i < active && peak > 0.004f)
        {
            const bool muted = tapRaw[ui].mute != nullptr && tapRaw[ui].mute->load (std::memory_order_relaxed) > 0.5f;
            const bool soloed = tapRaw[ui].solo != nullptr && tapRaw[ui].solo->load (std::memory_order_relaxed) > 0.5f;
            if (! muted && (! anySolo || soloed) && ! proc.getTap (i).isSleeping())
            {
                const float db = juce::Decibels::gainToDecibels (peak, -48.0f);
                targetPulse = juce::jlimit (0.0f, 1.0f, (db + 48.0f) / 42.0f);
            }
        }

        auto& env = tapPulseEnv[ui];
        env = juce::jmax (targetPulse, env * releaseDecay);
        if (env < 0.005f)
            env = 0.0f;

        anyLit = anyLit || env > 0.0f;
    }

    // The playhead only moves while audio is flowing, so a silent diagram stays still.
    if (anyLit)
    {
        const float maxMs = layoutCacheValid ? cachedMaxDelayMs : juce::jmax (20.0f, proc.getEffectiveBaseTimeMs());
        const float loopSec = juce::jmax (0.25f, maxMs * 0.001f);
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

    const auto& layout = ensureLayoutCache();
    return layout[static_cast<size_t> (tapIndex)].box;
}

juce::Point<float> RoutingDiagram::getTapHeadPosition (int tapIndex) const noexcept
{
    if (tapIndex < 0 || tapIndex >= proc.getActiveTapCount())
        return {};

    const auto& layout = ensureLayoutCache();
    return layout[static_cast<size_t> (tapIndex)].headTapePt;
}

int RoutingDiagram::hitTestTapNode (juce::Point<float> pt) const noexcept
{
    const auto& layout = ensureLayoutCache();
    for (int i = cachedActiveCount - 1; i >= 0; --i)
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

    const auto& layout = ensureLayoutCache();
    int bestTap = -1;
    float bestScore = 1.0e9f;
    for (int i = 0; i < cachedActiveCount; ++i)
    {
        const auto& info = layout[static_cast<size_t> (i)];
        // Tactile carriage box covering tape contact lip + sliding block body
        const juce::Rectangle<float> hitBox (info.headTapePt.x - 13.0f,
                                             info.headTapePt.y - 7.0f,
                                             26.0f,
                                             32.0f);
        if (hitBox.contains (pt))
        {
            const float dx = std::abs (pt.x - info.headTapePt.x);
            const float dy = std::abs (pt.y - (info.headTapePt.y + 9.0f));
            const float score = dx * 2.0f + dy * 0.25f; // strongly favor nearest horizontal carriage
            if (score < bestScore)
            {
                bestScore = score;
                bestTap = i;
            }
        }
    }
    return bestTap;
}

void RoutingDiagram::updateHeadDragTime (juce::Point<float> pt, bool quantizeToSubdiv)
{
    if (draggingHeadTap < 0 || draggingHeadTap >= proc.getActiveTapCount())
        return;

    (void) ensureLayoutCache();
    const auto& loop = cachedLoop;

    const float effectiveX = pt.x + dragHeadGrabOffsetX;
    const float railSpan = juce::jmax (24.0f, loop.headRailEndX - loop.headRailStartX);
    float frac = (effectiveX - loop.headRailStartX) / railSpan;

    // Swinging past the right capstan curve smoothly extends delay past 1.0x of the locked loop span
    if (effectiveX > loop.rightCx - 4.0f && pt.y < loop.tapeBotY - 14.0f)
    {
        const float upFrac = juce::jlimit (0.0f, 1.5f, (loop.tapeBotY - pt.y) / juce::jmax (24.0f, loop.endR * 2.0f));
        frac = juce::jmax (frac, 1.0f + upFrac);
    }

    const float axisMs = dragLockedLoopMaxMs > 1.0f ? dragLockedLoopMaxMs : loop.axisMaxMs;
    const float targetMs = railFracToDelayMs (frac, axisMs);

    auto& apvts = proc.getAPVTS();
    if (quantizeToSubdiv)
    {
        const float baseMs = juce::jmax (1.0f, proc.getEffectiveBaseTimeMs());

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

        proc.clearTapFreeTime (draggingHeadTap, false);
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

    if (hoveredBusPill >= 0 && activeTap < 0)
        return "Open bus plugin";

    if (hoveredPill >= 0 && activeTap < 0)
        return "Click: edit. Shift: quantize";

    const int idx = activeTap >= 0 ? activeTap : hoveredTap;
    if (idx >= 0 && idx < proc.getActiveTapCount())
        return "Click to rename";

    return circularMode ? "Drag heads for time" : "Drag taps for level";
}

const std::array<RoutingDiagram::TapLayoutInfo, kNumTaps>& RoutingDiagram::ensureLayoutCache() const noexcept
{
    const auto curBounds = getLocalBounds();
    // Key layout geometry on non-telemetry state so 1% CPU fluctuations never rebuild layout or the 200-step tape path.
    const uint64_t curHash = proc.getVisualStateHash (false);
    if (layoutCacheValid
        && curHash == cachedLayoutHash
        && curBounds == cachedLayoutBounds
        && circularMode == cachedLayoutCircular
        && draggingHeadTap == cachedLayoutDragHead
        && std::abs (dragLockedLoopMaxMs - cachedLayoutDragMaxMs) < 1.0e-3f)
    {
        for (int i = 0; i < cachedActiveCount; ++i)
        {
            auto& info = cachedLayout[static_cast<size_t> (i)];
            info.pulse      = tapPulseEnv[static_cast<size_t> (i)];
            info.cpuPercent = proc.getTapCpuPercent (i);
            info.ramBytes   = proc.getTapMemoryBytes (i);
        }
        return cachedLayout;
    }

    std::array<TapLayoutInfo, kNumTaps> tmpLayout {};
    int active = 0, chains = 0;
    float maxMs = 500.0f;
    computeLayout (tmpLayout, active, chains, maxMs);
    return cachedLayout;
}

void RoutingDiagram::computeLayout (std::array<TapLayoutInfo, kNumTaps>& outLayout,
                                    int& outActiveCount,
                                    int& outChainCount,
                                    float& outMaxDelayMs,
                                    SchematicMetrics* outSchem,
                                    TapeLoopMetrics* outLoop) const noexcept
{
    const auto curBounds = getLocalBounds();
    const uint64_t curHash = proc.getVisualStateHash (false);
    if (layoutCacheValid
        && curHash == cachedLayoutHash
        && curBounds == cachedLayoutBounds
        && circularMode == cachedLayoutCircular
        && draggingHeadTap == cachedLayoutDragHead
        && std::abs (dragLockedLoopMaxMs - cachedLayoutDragMaxMs) < 1.0e-3f)
    {
        outLayout = cachedLayout;
        outActiveCount = cachedActiveCount;
        outChainCount = cachedChainCount;
        outMaxDelayMs = cachedMaxDelayMs;
        for (int i = 0; i < outActiveCount; ++i)
        {
            auto& info = outLayout[static_cast<size_t> (i)];
            info.pulse      = tapPulseEnv[static_cast<size_t> (i)];
            info.cpuPercent = proc.getTapCpuPercent (i);
            info.ramBytes   = proc.getTapMemoryBytes (i);
        }
        if (outSchem != nullptr) *outSchem = cachedSchem;
        if (outLoop != nullptr)  *outLoop = cachedLoop;
        return;
    }

    outActiveCount = proc.getActiveTapCount();
    const auto bounds = curBounds.toFloat();
    const float W = juce::jmax (320.0f, bounds.getWidth());
    const float H = juce::jmax (220.0f, bounds.getHeight());

    bool anySolo = false;
    for (int i = 0; i < outActiveCount; ++i)
    {
        if (const auto* sPtr = tapRaw[static_cast<size_t> (i)].solo)
            if (sPtr->load (std::memory_order_relaxed) > 0.5f)
                anySolo = true;
    }

    float maxTapMs = 0.0f;
    std::vector<std::vector<int>> chains;

    for (int i = 0; i < outActiveCount; ++i)
    {
        const auto ui = static_cast<size_t> (i);
        auto& info = outLayout[ui];
        info.delayMs = proc.getTapEffectiveDelayMs (i);
        info.cpuPercent = proc.getTapCpuPercent (i);
        info.ramBytes = proc.getTapMemoryBytes (i);
        info.pulse = tapPulseEnv[ui];
        maxTapMs = juce::jmax (maxTapMs, info.delayMs);

        info.gainLinear = proc.getTapTaperedGain (i);
        if (const auto* mPtr = tapRaw[ui].mute)
            info.muted = mPtr->load (std::memory_order_relaxed) > 0.5f;
        if (const auto* sPtr = tapRaw[ui].solo)
            info.soloed = sPtr->load (std::memory_order_relaxed) > 0.5f;

        info.sleeping = proc.getTap (i).isSleeping();
        info.audible = ! info.muted && (! anySolo || info.soloed) && ! info.sleeping;
        info.hasPlugin = proc.getSlot (i).hasInstance();
        const auto custom = proc.getTapCustomName (i);
        const auto plug = info.hasPlugin ? proc.getSlot (i).getPluginName() : juce::String();
        cachedTapTitles[ui] = custom.isNotEmpty() ? custom : (plug.isNotEmpty() ? plug : ("Tap " + juce::String (i + 1).paddedLeft ('0', 2)));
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

        SchematicMetrics localSchem {};
        localSchem.busInX = busInX;
        localSchem.busOutX = busOutX;
        localSchem.midY = midY;
        localSchem.dryY = juce::jmax (16.0f, workTop - busRailGap);
        localSchem.fbY  = juce::jmin (H - 16.0f, workTop + rowsTotalH + busRailGap);
        if (outSchem != nullptr)
            *outSchem = localSchem;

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

        cachedLayout = outLayout;
        cachedActiveCount = outActiveCount;
        cachedChainCount = outChainCount;
        cachedMaxDelayMs = outMaxDelayMs;
        cachedSchem = localSchem;
        cachedLayoutHash = curHash;
        cachedLayoutBounds = curBounds;
        cachedLayoutCircular = circularMode;
        cachedLayoutDragHead = draggingHeadTap;
        cachedLayoutDragMaxMs = dragLockedLoopMaxMs;
        layoutCacheValid = true;
        return;
    }

    // Watkins Copicat × Dieter Rams endless tape-loop transport (wide anodized deck, perceptual head rail)
    const float baseTimeMs = juce::jmax (1.0f, proc.getEffectiveBaseTimeMs());

    const float autoAxisMs = juce::jmax (20.0f, maxTapMs * 1.06f, baseTimeMs * 1.05f);
    outMaxDelayMs = autoAxisMs;
    const float axisMaxMs = (draggingHeadTap >= 0 && dragLockedLoopMaxMs > 1.0f) ? dragLockedLoopMaxMs : autoAxisMs;

    const int cardRows = (outActiveCount <= 6) ? 1 : ((outActiveCount <= 12) ? 2 : 3);
    const float tabH = (H >= 340.0f) ? 14.0f : 11.0f;
    const float bottomPad = (H >= 320.0f) ? 20.0f : 8.0f;
    const float targetCardH = (cardRows == 1) ? 31.0f : ((cardRows == 2) ? 27.0f : 21.0f);
    const float targetRowGap = (cardRows == 1) ? 48.0f : ((cardRows == 2) ? (tabH + 40.0f) : (tabH + 22.0f));
    const float stemZoneH = (H >= 380.0f) ? 62.0f : 42.0f;
    const float estCardsH = stemZoneH + tabH + static_cast<float> (cardRows) * targetCardH
                          + static_cast<float> (juce::jmax (0, cardRows - 1)) * targetRowGap
                          + ((cardRows == 1) ? 54.0f : 38.0f) + bottomPad;

    const float deckLeft  = juce::jlimit (76.0f, 106.0f, W * 0.082f);
    const float deckRight = W - juce::jlimit (88.0f, 148.0f, W * 0.122f);
    const float tapeLeft  = deckLeft + 24.0f;
    const float tapeRight = juce::jmax (tapeLeft + 200.0f, deckRight - 28.0f);
    const float cx = 0.5f * (tapeLeft + tapeRight);
    const float rx = 0.5f * (tapeRight - tapeLeft);

    const float maxLoopH = (cardRows == 1) ? 186.0f : ((cardRows == 2) ? 168.0f : 138.0f);
    const float loopH = juce::jlimit (66.0f, maxLoopH, (H - estCardsH - 28.0f) * 0.92f);
    const float totalUsedH = loopH + estCardsH;
    const float topSlack = juce::jmax (0.0f, H - totalUsedH);
    const float tapeTopY = juce::jlimit (22.0f, 64.0f, 26.0f + topSlack * 0.42f);
    const float tapeBotY = tapeTopY + loopH;
    const float endR     = loopH * 0.5f;
    const float cy       = tapeTopY + endR;
    const float leftCx   = cx - rx + endR;
    const float rightCx  = cx + rx - endR;
    const float ersX     = leftCx - juce::jmin (8.0f, endR * 0.12f);
    const float recX     = ersX + 28.0f;
    const float headRailStartX = recX + 36.0f;
    const float headRailEndX   = juce::jmax (headRailStartX + 40.0f, rightCx + endR * 0.08f);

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

    TapeLoopMetrics localLoop {};
    localLoop.cx = cx;
    localLoop.cy = cy;
    localLoop.rx = rx;
    localLoop.ry = endR;
    localLoop.tapeTopY = tapeTopY;
    localLoop.tapeBotY = tapeBotY;
    localLoop.endR = endR;
    localLoop.leftCx = leftCx;
    localLoop.rightCx = rightCx;
    localLoop.ersX = ersX;
    localLoop.recX = recX;
    localLoop.headRailStartX = headRailStartX;
    localLoop.headRailEndX = headRailEndX;
    localLoop.axisMaxMs = axisMaxMs;
    localLoop.cardRows = cardRows;
    for (size_t k = 0; k < headOrder.size(); ++k)
        localLoop.order[k] = headOrder[k];
    if (outLoop != nullptr)
        *outLoop = localLoop;

    // Position all playback heads along the bottom milled track using perceptual power scaling
    const float railSpan = juce::jmax (40.0f, headRailEndX - headRailStartX);
    const float idealGap = (outActiveCount <= 10) ? 23.0f : 19.0f;
    const float minHeadGap = juce::jmin (idealGap, railSpan / (static_cast<float> (juce::jmax (2, outActiveCount)) + 0.5f));
    std::vector<float> headXs (headOrder.size(), headRailStartX);

    for (size_t rank = 0; rank < headOrder.size(); ++rank)
    {
        const int tapIdx = headOrder[rank];
        const float tNorm = delayMsToRailFrac (outLayout[static_cast<size_t> (tapIdx)].delayMs, axisMaxMs);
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
                headXs[rank] = juce::jmax (headXs[rank], headXs[rank - 1] + minHeadGap * 0.9f);
        }
    }

    float prevParallelDelay = 0.0f;
    for (size_t rank = 0; rank < headOrder.size(); ++rank)
    {
        const int tapIdx = headOrder[rank];
        auto& info = outLayout[static_cast<size_t> (tapIdx)];
        info.loopRank = static_cast<int> (rank);
        info.cardRow = static_cast<int> (rank) % cardRows;
        info.headAngle = headXs[rank];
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

    // Place tap strip cards in clean, airy rows below the deck with docked MS tabs strictly above each card
    const float cardsTopY = tapeBotY + stemZoneH + tabH;
    const float bottomCableReserve = (cardRows == 1) ? juce::jmin (56.0f, juce::jmax (18.0f, (H - cardsTopY) * 0.42f))
                                                     : juce::jmin (38.0f, juce::jmax (14.0f, (H - cardsTopY) * 0.22f));
    const float cardsBotLimit = juce::jmax (cardsTopY + 24.0f, H - bottomPad - bottomCableReserve);
    const float cardsLeftMin = 18.0f;
    const float cardsRightMax = juce::jmax (cardsLeftMin + 180.0f, W - juce::jlimit (154.0f, 198.0f, W * 0.165f));
    const float availCardsW = cardsRightMax - cardsLeftMin;
    const int maxColsInRow = (outActiveCount + cardRows - 1) / cardRows;
    const float colGap = (maxColsInRow <= 4) ? 18.0f : ((maxColsInRow <= 6) ? 12.0f : 8.0f);

    const float rawCardW = (availCardsW - static_cast<float> (juce::jmax (0, maxColsInRow - 1)) * colGap)
                         / static_cast<float> (juce::jmax (1, maxColsInRow));
    const float cardW = juce::jlimit (64.0f, 152.0f, rawCardW);

    const float availCardsH = juce::jmax (20.0f, cardsBotLimit - cardsTopY);
    float cardH = targetCardH;
    float rowGap = (cardRows == 1) ? 0.0f : targetRowGap;
    if (cardRows > 1)
    {
        const float neededH = static_cast<float> (cardRows) * cardH + static_cast<float> (cardRows - 1) * rowGap;
        if (neededH > availCardsH)
        {
            const float minGap = tabH + 8.0f;
            cardH = juce::jlimit (15.0f, targetCardH, (availCardsH - static_cast<float> (cardRows - 1) * minGap) / static_cast<float> (cardRows));
            rowGap = juce::jmax (4.0f, (availCardsH - static_cast<float> (cardRows) * cardH) / static_cast<float> (cardRows - 1));
        }
    }
    else
    {
        cardH = juce::jlimit (18.0f, 32.0f, availCardsH);
    }

    for (int row = 0; row < cardRows; ++row)
    {
        std::vector<int> rowTaps;
        for (size_t rank = 0; rank < headOrder.size(); ++rank)
            if (static_cast<int> (rank) % cardRows == row)
                rowTaps.push_back (headOrder[rank]);

        const int m = static_cast<int> (rowTaps.size());
        if (m == 0)
            continue;

        // Track head X softly while enforcing crisp spacing and keeping staggered rows aligned over gaps
        std::vector<float> xs (static_cast<size_t> (m), cardsLeftMin);
        const float rowSpanW = static_cast<float> (m) * cardW + static_cast<float> (juce::jmax (0, m - 1)) * colGap;
        const float staggerShift = (cardRows > 1) ? (static_cast<float> (row) * (cardW + colGap) * 0.42f) : 0.0f;
        const float evenStart = juce::jlimit (cardsLeftMin,
                                              juce::jmax (cardsLeftMin, cardsRightMax - rowSpanW),
                                              cx - rowSpanW * 0.5f + staggerShift * 0.35f);

        for (int k = 0; k < m; ++k)
        {
            const float headX = outLayout[static_cast<size_t> (rowTaps[static_cast<size_t> (k)])].headTapePt.x;
            const float evenX = evenStart + static_cast<float> (k) * (cardW + colGap);
            const float prefX = evenX * 0.38f + (headX - cardW * 0.5f) * 0.62f;
            const float minFeasible = cardsLeftMin + static_cast<float> (k) * (cardW + colGap);
            const float maxFeasible = cardsRightMax - static_cast<float> (m - k) * cardW - static_cast<float> (m - 1 - k) * colGap;
            xs[static_cast<size_t> (k)] = juce::jlimit (minFeasible, juce::jmax (minFeasible, maxFeasible), prefX);
        }

        for (int k = 1; k < m; ++k)
            xs[static_cast<size_t> (k)] = juce::jmax (xs[static_cast<size_t> (k)], xs[static_cast<size_t> (k - 1)] + cardW + colGap);
        for (int k = m - 2; k >= 0; --k)
            xs[static_cast<size_t> (k)] = juce::jmin (xs[static_cast<size_t> (k)], xs[static_cast<size_t> (k + 1)] - (cardW + colGap));

        const float rowY = cardsTopY + static_cast<float> (row) * (cardH + rowGap);
        for (int k = 0; k < m; ++k)
            outLayout[static_cast<size_t> (rowTaps[static_cast<size_t> (k)])].box = { xs[static_cast<size_t> (k)], rowY, cardW, cardH };
    }

    cachedTapePath.clear();
    constexpr int kTapeSteps = 200;
    for (int k = 0; k <= kTapeSteps; ++k)
    {
        const auto pt = copicatLoopPoint (leftCx, rightCx, cy, endR, static_cast<float> (k) / static_cast<float> (kTapeSteps));
        if (k == 0)
            cachedTapePath.startNewSubPath (pt);
        else
            cachedTapePath.lineTo (pt);
    }
    cachedTapePath.closeSubPath();

    cachedLayout = outLayout;
    cachedActiveCount = outActiveCount;
    cachedChainCount = outChainCount;
    cachedMaxDelayMs = outMaxDelayMs;
    cachedLoop = localLoop;
    cachedLayoutHash = curHash;
    cachedLayoutBounds = curBounds;
    cachedLayoutCircular = circularMode;
    cachedLayoutDragHead = draggingHeadTap;
    cachedLayoutDragMaxMs = dragLockedLoopMaxMs;
    layoutCacheValid = true;
}

void RoutingDiagram::paint (juce::Graphics& g)
{
    const auto bounds = getLocalBounds().toFloat();
    if (bounds.isEmpty())
        return;

    g.fillAll (juce::Colour (kBgWindow));

    // Recessed VFD / schematic screen bezel (unlabeled)
    g.setColour (juce::Colour (kChassisSeam));
    g.fillRoundedRectangle (bounds, 2.0f);
    g.setColour (juce::Colour (kBgSurface));
    g.fillRoundedRectangle (bounds.reduced (1.0f), 1.5f);

    const auto glass = bounds.reduced (3.0f);
    g.setColour (juce::Colour (kRdScreen));
    g.fillRoundedRectangle (glass, 1.5f);
    g.setColour (juce::Colour (kRdRim));
    g.drawRoundedRectangle (glass.reduced (0.5f), 1.5f, 1.0f);

    // Subtle vertical graticule lines
    g.setColour (juce::Colour (isUiLightTheme() ? 0x162d6a4f : 0x0e74c69d));
    for (float gx = glass.getX() + 28.0f; gx < glass.getRight() - 16.0f; gx += 36.0f)
        g.drawVerticalLine (juce::roundToInt (gx), glass.getY() + 10.0f, glass.getBottom() - 10.0f);

    numPillHits = 0;
    numBusPillHits = 0;

    const auto& layout = ensureLayoutCache();

    if (circularMode)
        paintCircular (g, layout, cachedActiveCount, cachedMaxDelayMs, cachedLoop);
    else
        paintSchematic (g, layout, cachedActiveCount, cachedSchem);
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
    if (rawFeedback != nullptr)
        feedbackPct = rawFeedback->load (std::memory_order_relaxed) * 100.0f;
    float mixPct = 50.0f;
    if (rawMix != nullptr)
        mixPct = rawMix->load (std::memory_order_relaxed) * 100.0f;
    bool killDry = false;
    if (rawKillDry != nullptr)
        killDry = rawKillDry->load (std::memory_order_relaxed) > 0.5f;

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
    g.setFont (juce::FontOptions (juce::Font::getDefaultSansSerifFontName(), 10.5f, juce::Font::bold));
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

    // Optional Verbos Odd / Even global bus badges on Schematic sum bus (clickable to open GUI / Inserts)
    {
        auto drawBusBadge = [&] (int slotIdx, const char* pfx, float by)
        {
            const auto& slot = proc.getGlobalSlot (slotIdx);
            const bool hasInst = slot.hasInstance();
            const bool missing = ! hasInst && slot.isMissing();
            if (! hasInst && ! missing)
                return;
            const juce::String name = hasInst ? slot.getPluginName().substring (0, 10)
                                              : ("! " + slot.getMissingPluginName().substring (0, 8));
            const int pillIdx = numBusPillHits;
            const auto rect = drawTimePillOnConnector (g, { busOutX, by }, juce::String (pfx) + name, hasInst);
            if (missing || hoveredBusPill == pillIdx)
            {
                g.setColour (missing ? juce::Colour (kRdSoloAmber) : juce::Colour (kRdTextWhite));
                g.drawRoundedRectangle (rect.reduced (0.5f), 2.0f, 1.25f);
            }
            addBusPill (rect, slotIdx);
        };
        drawBusBadge (MegaDelayProcessor::kGlobalSlotOdd,  "ODD: ",  juce::jmax (dryY + 14.0f, minOutY - 12.0f));
        drawBusBadge (MegaDelayProcessor::kGlobalSlotEven, "EVEN: ", juce::jmin (fbY - 14.0f,  maxOutY + 12.0f));
    }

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

        drawTapBlockCard (g, info.box, i, cachedTapTitles[static_cast<size_t> (i)], info.gainLinear,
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
    const float W = juce::jmax (320.0f, b.getWidth());
    const float H = juce::jmax (220.0f, b.getHeight());
    const float cx = loop.cx;
    const float cy = loop.cy;
    const float rx = loop.rx;
    const float endR = loop.endR;
    const float leftCx = loop.leftCx;
    const float rightCx = loop.rightCx;
    const float tapeTopY = loop.tapeTopY;
    const float tapeBotY = loop.tapeBotY;

    float feedbackPct = 35.0f;
    if (rawFeedback != nullptr)
        feedbackPct = rawFeedback->load (std::memory_order_relaxed) * 100.0f;

    const float deckTop = juce::jmax (8.0f, tapeTopY - 22.0f);
    const float deckBot = tapeBotY + 34.0f;
    const juce::Rectangle<float> deckPlate (cx - rx - 24.0f,
                                            deckTop,
                                            (rx + 24.0f) * 2.0f + 4.0f,
                                            deckBot - deckTop);

    // 1. Dieter Rams satin-anodized deck plate framing the endless-loop mechanism
    const bool lt = isUiLightTheme();
    g.setColour (juce::Colour (lt ? 0x22000000 : 0x55000000));
    g.fillRoundedRectangle (deckPlate.translated (0.0f, 2.0f), 6.0f);

    juce::ColourGradient deckGrad (juce::Colour (lt ? 0xfff3f4ef : 0xff151c19), deckPlate.getX(), deckPlate.getY(),
                                   juce::Colour (lt ? 0xffe0e3dc : 0xff0c110f), deckPlate.getX(), deckPlate.getBottom(), false);
    g.setGradientFill (deckGrad);
    g.fillRoundedRectangle (deckPlate, 6.0f);

    // Subtle top specular hairline + precision machined outer bevel
    g.setColour (juce::Colour (lt ? 0xb0ffffff : 0x20e6e8eb));
    g.drawLine (deckPlate.getX() + 8.0f, deckPlate.getY() + 1.0f, deckPlate.getRight() - 8.0f, deckPlate.getY() + 1.0f, 1.0f);
    g.setColour (juce::Colour (lt ? 0xffadb3aa : 0xff2c3832));
    g.drawRoundedRectangle (deckPlate.reduced (0.5f), 6.0f, 1.1f);

    // Precision slotted-head corner fasteners
    for (float fx : { deckPlate.getX() + 9.0f, deckPlate.getRight() - 9.0f })
    {
        for (float fy : { deckPlate.getY() + 9.0f, deckPlate.getBottom() - 9.0f })
        {
            g.setColour (juce::Colour (lt ? 0xffc6cbc2 : 0xff0b0f0d));
            g.fillEllipse (fx - 2.6f, fy - 2.6f, 5.2f, 5.2f);
            g.setColour (juce::Colour (lt ? 0xff778079 : 0xff36453e));
            g.drawEllipse (fx - 2.6f, fy - 2.6f, 5.2f, 5.2f, 0.85f);
            g.drawLine (fx - 1.6f, fy - 1.1f, fx + 1.6f, fy + 1.1f, 0.75f);
        }
    }

    // Quiet Braun deck silkscreen badge at top-left
    if (deckPlate.getWidth() >= 360.0f)
    {
        g.setColour (juce::Colour (kRdAccentGreen).withAlpha (0.80f));
        g.fillEllipse (deckPlate.getX() + 20.0f, deckPlate.getY() + 7.2f, 4.2f, 4.2f);
        g.setFont (juce::FontOptions (juce::Font::getDefaultSansSerifFontName(), 7.8f, juce::Font::bold));
        g.setColour (juce::Colour (kRdTextMuted).withAlpha (0.88f));
        g.drawText ("MD-1  ENDLESS TAPE LOOP",
                    juce::Rectangle<float> (deckPlate.getX() + 28.0f, deckPlate.getY() + 4.0f, 160.0f, 11.0f),
                    juce::Justification::centredLeft, false);
    }

    // 2. Sculpted Braun TG-1000 aluminum reels (left wound-oxide supply spool, right strobe flywheel)
    const float leftPlatterR  = juce::jlimit (22.0f, 64.0f, endR * 0.72f);
    const float rightPlatterR = juce::jlimit (24.0f, 70.0f, endR * 0.78f);
    const float leftReelX  = juce::jmin (cx - leftPlatterR - 54.0f, leftCx + endR * 0.72f);
    const float rightReelX = juce::jmax (cx + rightPlatterR + 54.0f, rightCx - endR * 0.64f);
    if (rightReelX - leftReelX > leftPlatterR + rightPlatterR + 20.0f)
    {
        drawBraunPlatter (g, leftReelX,  cy + 1.0f, leftPlatterR,  -playheadPhase, false);
        drawBraunPlatter (g, rightReelX, cy + 1.0f, rightPlatterR, -playheadPhase, true);
    }

    // Watkins Copicat pivoted spring-loaded tensioner arm & crowned upper idler roller
    {
        const juce::Point<float> pivotPt (cx - 66.0f, tapeTopY + 24.0f);
        const juce::Point<float> rollerPt (cx, tapeTopY - 2.0f);
        const juce::Point<float> springA (pivotPt.x - 22.0f, pivotPt.y + 5.0f);
        const juce::Point<float> springB ((pivotPt.x + rollerPt.x) * 0.48f, (pivotPt.y + rollerPt.y) * 0.48f);

        // Helical tension spring line
        juce::Path spring;
        spring.startNewSubPath (springA);
        for (int s = 1; s < 6; ++s)
        {
            const float t = static_cast<float> (s) / 6.0f;
            const float sx = springA.x + (springB.x - springA.x) * t;
            const float sy = springA.y + (springB.y - springA.y) * t + ((s & 1) ? -2.2f : 2.2f);
            spring.lineTo (sx, sy);
        }
        spring.lineTo (springB);
        g.setColour (juce::Colour (0xff3c4c44));
        g.strokePath (spring, juce::PathStrokeType (0.95f));

        // Machined aluminum tensioner arm
        g.setColour (juce::Colour (0xff3c4d45));
        g.drawLine (pivotPt.x, pivotPt.y, rollerPt.x, rollerPt.y, 3.8f);
        g.setColour (juce::Colour (0x38e6e8eb));
        g.drawLine (pivotPt.x, pivotPt.y - 0.8f, rollerPt.x, rollerPt.y - 0.8f, 1.0f);

        g.setColour (juce::Colour (0xff151d19));
        g.fillEllipse (pivotPt.x - 5.0f, pivotPt.y - 5.0f, 10.0f, 10.0f);
        g.setColour (juce::Colour (0xff495c53));
        g.drawEllipse (pivotPt.x - 5.0f, pivotPt.y - 5.0f, 10.0f, 10.0f, 1.05f);
        g.fillEllipse (pivotPt.x - 1.5f, pivotPt.y - 1.5f, 3.0f, 3.0f);

        g.setColour (juce::Colour (0xff16211c));
        g.fillEllipse (rollerPt.x - 8.0f, rollerPt.y - 8.0f, 16.0f, 16.0f);
        g.setColour (juce::Colour (kRdAccentGreen).withAlpha (0.58f));
        g.drawEllipse (rollerPt.x - 8.0f, rollerPt.y - 8.0f, 16.0f, 16.0f, 1.2f);
        g.setColour (juce::Colour (kRdTextPrimary).withAlpha (0.8f));
        g.fillEllipse (rollerPt.x - 2.0f, rollerPt.y - 2.0f, 4.0f, 4.0f);
    }

    // Precision ball-bearing corner guide posts + capstan shaft + external rubber pinch roller
    for (juce::Point<float> gp : { juce::Point<float> (leftCx - endR + 12.0f, cy),
                                   juce::Point<float> (leftCx - endR * 0.58f, cy + endR * 0.72f),
                                   juce::Point<float> (rightCx + endR - 12.0f, cy + 10.0f) })
    {
        g.setColour (juce::Colour (0xff121a16));
        g.fillEllipse (gp.x - 5.5f, gp.y - 5.5f, 11.0f, 11.0f);
        g.setColour (juce::Colour (kRdAccentGreen).withAlpha (0.48f));
        g.drawEllipse (gp.x - 5.5f, gp.y - 5.5f, 11.0f, 11.0f, 1.1f);
        g.fillEllipse (gp.x - 1.6f, gp.y - 1.6f, 3.2f, 3.2f);
    }
    {
        const float pinchAng = 0.48f;
        const juce::Point<float> pinchPt (rightCx + std::cos (pinchAng) * (endR + 12.0f),
                                          cy + std::sin (pinchAng) * (endR + 12.0f));
        // Pivoted matte-steel pinch bracket
        g.setColour (juce::Colour (0xff2b3631));
        g.drawLine (pinchPt.x + 12.0f, pinchPt.y + 12.0f, pinchPt.x, pinchPt.y, 4.0f);
        // Matte rubber pinch tire
        g.setColour (juce::Colour (0xff0f1311));
        g.fillEllipse (pinchPt.x - 9.0f, pinchPt.y - 9.0f, 18.0f, 18.0f);
        g.setColour (juce::Colour (0xff43524b));
        g.drawEllipse (pinchPt.x - 9.0f, pinchPt.y - 9.0f, 18.0f, 18.0f, 1.3f);
        g.setColour (juce::Colour (0xff222b27));
        g.fillEllipse (pinchPt.x - 4.8f, pinchPt.y - 4.8f, 9.6f, 9.6f);
        g.setColour (juce::Colour (kRdTextPrimary).withAlpha (0.8f));
        g.fillEllipse (pinchPt.x - 1.8f, pinchPt.y - 1.8f, 3.6f, 3.6f);
    }

    // Center loop-span readout inside the quiet bay between the two aluminum reels
    {
        g.setFont (juce::FontOptions (juce::Font::getDefaultSansSerifFontName(), 11.5f, juce::Font::bold));
        g.setColour (juce::Colour (kRdTextSecond).withAlpha (0.85f));
        g.drawText (formatMsShort (loop.axisMaxMs),
                    juce::Rectangle<float> (cx - 56.0f, cy - 8.0f, 112.0f, 15.0f),
                    juce::Justification::centred, false);
        g.setFont (juce::FontOptions (juce::Font::getDefaultSansSerifFontName(), 7.2f, juce::Font::bold));
        g.setColour (juce::Colour (kRdTextMuted).withAlpha (0.72f));
        g.drawText ("LOOP SPAN",
                    juce::Rectangle<float> (cx - 56.0f, cy + 6.5f, 112.0f, 10.0f),
                    juce::Justification::centred, false);
    }

    // 3. Milled recessed sliding head-block track along the bottom tape run
    const float railLeft  = loop.ersX - 14.0f;
    const float railRight = loop.headRailEndX + 14.0f;
    const juce::Rectangle<float> headRail (railLeft, tapeBotY + 1.5f, railRight - railLeft, 24.5f);
    g.setColour (juce::Colour (lt ? 0xffcfd5cd : 0xff070a09));
    g.fillRoundedRectangle (headRail, 3.0f);
    // Horizontal milled carrier slot inside the track
    g.setColour (juce::Colour (lt ? 0xff2c3430 : 0xff121916));
    g.fillRect (loop.headRailStartX - 6.0f, tapeBotY + 10.0f, (loop.headRailEndX - loop.headRailStartX) + 12.0f, 4.5f);
    g.setColour (juce::Colour (lt ? 0xff9aa39b : 0xff2b3932));
    g.drawRoundedRectangle (headRail.reduced (0.5f), 3.0f, 1.0f);

    // Calibrated perceptual delay scale ticks (matches pow(ms / axisMaxMs, kHeadRailGamma))
    const float trackW = juce::jmax (24.0f, loop.headRailEndX - loop.headRailStartX);
    const float baseMs = juce::jmax (1.0f, proc.getEffectiveBaseTimeMs());
    const bool showSnapGuides = (draggingHeadTap >= 0 || hoveredHead >= 0);

    constexpr int kGradTicks = 20;
    for (int t = 0; t <= kGradTicks; ++t)
    {
        const float ms = (static_cast<float> (t) / static_cast<float> (kGradTicks)) * loop.axisMaxMs;
        const float tx = loop.headRailStartX + delayMsToRailFrac (ms, loop.axisMaxMs) * trackW;
        if (tx > rightCx + 6.0f)
            break;
        const bool major = (t % 5 == 0);
        const float tickH = major ? 5.0f : 2.5f;
        g.setColour (juce::Colour (kRdTextMuted).withAlpha (major ? 0.45f : 0.22f));
        g.drawVerticalLine (juce::roundToInt (tx), headRail.getBottom() - tickH - 1.0f, headRail.getBottom() - 1.0f);
    }

    // Musical subdivision index ticks along upper rim of rail (brighten during head hover/drag & Shift snap)
    for (int s = 0; s < kNumSubdivs; ++s)
    {
        const float subMs = baseMs * kSubdivTable[static_cast<size_t> (s)].multiplier;
        if (subMs < 1.0f || subMs > loop.axisMaxMs * 1.005f)
            continue;
        const float tx = loop.headRailStartX + delayMsToRailFrac (subMs, loop.axisMaxMs) * trackW;
        if (tx < loop.headRailStartX || tx > loop.headRailEndX)
            continue;
        const auto tickCol = (draggingHeadTap >= 0 && dragShiftHeld)
                                 ? juce::Colour (kRdSoloAmber).withAlpha (0.85f)
                                 : juce::Colour (kRdAccentGreen).withAlpha (showSnapGuides ? 0.58f : 0.24f);
        g.setColour (tickCol);
        g.drawVerticalLine (juce::roundToInt (tx), tapeBotY + 2.0f, tapeBotY + (showSnapGuides ? 7.5f : 5.0f));
    }

    // 4. Endless magnetic tape ribbon (precomputed in computeLayout) + counter-clockwise oxide motion marks
    g.setColour (juce::Colour (lt ? 0xff222925 : 0xff070c0a));
    g.strokePath (cachedTapePath, juce::PathStrokeType (6.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    g.setColour (juce::Colour (kRdAccentGreen).withAlpha (lt ? 0.92f : 0.82f));
    g.strokePath (cachedTapePath, juce::PathStrokeType (2.3f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    constexpr int kTapeMarks = 42;
    for (int m = 0; m < kTapeMarks; ++m)
    {
        const float u0 = static_cast<float> (m) / static_cast<float> (kTapeMarks) + playheadPhase;
        const auto m0 = copicatLoopPoint (leftCx, rightCx, cy, endR - 3.0f, u0);
        const auto m1 = copicatLoopPoint (leftCx, rightCx, cy, endR - 3.0f, u0 + 0.007f);
        g.setColour (juce::Colour (kRdAccentGreen).withAlpha (0.34f));
        g.drawLine (m0.x, m0.y, m1.x, m1.y, 1.25f);
    }

    // Live scrolling magnetic tape-signal flux ribbon hugging the bottom playback span (REC -> right roller)
    {
        float tapeBins[MegaDelayProcessor::kTapeVisBins] {};
        proc.copyTapeSignalHistory (tapeBins, MegaDelayProcessor::kTapeVisBins);
        float maxBin = 0.0f;
        for (float v : tapeBins)
            maxBin = juce::jmax (maxBin, v);

        const float sigX0 = loop.recX + 14.0f;
        const float sigX1 = rightCx - 6.0f;
        if (maxBin > 0.008f && sigX1 > sigX0 + 24.0f)
        {
            const float baseY = tapeBotY - 3.5f;
            const float maxH = juce::jmin (14.0f, juce::jmax (6.0f, endR * 0.24f));
            juce::Path ribbon;
            ribbon.startNewSubPath (sigX0, baseY);
            for (int binIdx = 0; binIdx < MegaDelayProcessor::kTapeVisBins; ++binIdx)
            {
                const float frac = static_cast<float> (binIdx) / static_cast<float> (MegaDelayProcessor::kTapeVisBins - 1);
                const float bx = sigX0 + frac * (sigX1 - sigX0);
                const float amp = std::sqrt (juce::jlimit (0.0f, 1.0f, tapeBins[binIdx]));
                const float by = baseY - amp * maxH;
                ribbon.lineTo (bx, by);
            }
            ribbon.lineTo (sigX1, baseY);
            ribbon.closeSubPath();

            g.setColour (juce::Colour (kRdAccentGreen).withAlpha (0.20f));
            g.fillPath (ribbon);

            juce::Path crest;
            for (int binIdx = 0; binIdx < MegaDelayProcessor::kTapeVisBins; ++binIdx)
            {
                const float frac = static_cast<float> (binIdx) / static_cast<float> (MegaDelayProcessor::kTapeVisBins - 1);
                const float bx = sigX0 + frac * (sigX1 - sigX0);
                const float amp = std::sqrt (juce::jlimit (0.0f, 1.0f, tapeBins[binIdx]));
                const float by = baseY - amp * maxH;
                if (binIdx == 0) crest.startNewSubPath (bx, by);
                else             crest.lineTo (bx, by);
            }
            g.setColour (juce::Colour (kRdAccentGreen).withAlpha (0.68f));
            g.strokePath (crest, juce::PathStrokeType (1.15f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }
    }

    // Feedback return pill & return chevron on the upper return span
    {
        const juce::Point<float> fbPt (cx + rx * 0.36f, tapeTopY - 3.0f);
        drawArrowHead (g, { cx - rx * 0.36f, tapeTopY - 3.0f }, juce::MathConstants<float>::pi, 5.6f, 3.2f,
                       juce::Colour (kRdAccentGreen).withAlpha (feedbackPct > 0.5f ? 0.82f : 0.32f));
        const juce::String fbPrefix = proc.isFeedbackAllTaps() ? "FB ALL " : "FB LAST ";
        drawTimePillOnConnector (g, fbPt, fbPrefix + juce::String (juce::roundToInt (feedbackPct)) + "%", feedbackPct > 0.5f);
    }

    // 5. Fixed bottom-left Erase (ERS) + Record (REC) heads & left-side "INPUT ->" feed
    {
        const juce::Rectangle<float> ersBlock (loop.ersX - 5.5f, tapeBotY + 1.0f, 11.0f, 15.0f);
        g.setColour (juce::Colour (0xff151c19));
        g.fillRoundedRectangle (ersBlock, 1.5f);
        g.setColour (juce::Colour (0xff495951));
        g.drawRoundedRectangle (ersBlock, 1.5f, 1.0f);
        g.setColour (juce::Colour (kRdSoloAmber).withAlpha (0.80f));
        g.drawLine (loop.ersX, tapeBotY, loop.ersX, tapeBotY + 4.0f, 1.8f);
        g.setFont (juce::FontOptions (juce::Font::getDefaultSansSerifFontName(), 6.8f, juce::Font::bold));
        g.setColour (juce::Colour (kRdTextMuted));
        g.drawText ("ERS", juce::Rectangle<float> (loop.ersX - 12.0f, tapeBotY - 12.5f, 24.0f, 9.5f),
                    juce::Justification::centred, false);

        const juce::Point<float> recTapePt (loop.recX, tapeBotY);
        drawMagneticTapeHead (g, recTapePt, { 0.0f, 1.0f }, 0.0f, true, true, false, 0, false);

        // Route INPUT -> cleanly into the rear of REC without crossing ERS
        const float inTipX = juce::jmax (70.0f, deckPlate.getX() - 10.0f);
        const float inY = headRail.getBottom() + 9.0f;
        drawLs2InputTerminal (g, inTipX, inY);

        juce::Path inWire;
        inWire.startNewSubPath (inTipX + 2.0f, inY);
        inWire.lineTo (loop.recX, inY);
        inWire.lineTo (loop.recX, tapeBotY + 18.5f);
        g.setColour (juce::Colour (kRdTextPrimary).withAlpha (0.85f));
        g.strokePath (inWire.createPathWithRoundedCorners (6.0f),
                      juce::PathStrokeType (1.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        g.setFont (juce::FontOptions (juce::Font::getDefaultSansSerifFontName(), 7.4f, juce::Font::bold));
        g.setColour (juce::Colour (kRdTextPrimary));
        g.drawText ("REC", juce::Rectangle<float> (loop.recX - 13.0f, tapeBotY - 13.0f, 26.0f, 10.0f),
                    juce::Justification::centred, false);
    }

    // 6. Right-side summing node (+) + "-> OUTPUT" with supple non-crossing cubic-Bezier patch cords
    float maxTagRight = 0.0f;
    float minCardY = tapeBotY + 60.0f;
    float maxCardY = tapeBotY + 90.0f;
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

    const float outCollectLoX = maxTagRight + 54.0f;
    const float outCollectHiX = juce::jmax (outCollectLoX, W - 96.0f);
    const float outCollectX = juce::jlimit (outCollectLoX, outCollectHiX, W - 106.0f);
    const float outCollectLoY = minCardY + 10.0f;
    const float outCollectHiY = juce::jmax (outCollectLoY, H - 28.0f);
    const float outCollectY = juce::jlimit (outCollectLoY, outCollectHiY, 0.5f * (minCardY + maxCardY) + (loop.cardRows == 1 ? 18.0f : 12.0f));
    const float sumRadius = 11.5f;
    const float outArrowTailX = outCollectX + 18.0f;
    const juce::Point<float> outCollectPt (outCollectX, outCollectY);

    const float tabH = (H >= 340.0f) ? 14.0f : 11.0f;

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
                const float nextRowCeiling = (r + 1 < loop.cardRows)
                                                 ? (rowTop[static_cast<size_t> (r + 1)] - tabH - 6.0f)
                                                 : (H - ((H >= 320.0f) ? 22.0f : 6.0f));
                const float gapAvail = juce::jmax (12.0f, (nextRowCeiling - rowBottom[static_cast<size_t> (r)]) - 6.0f);
                const float step = juce::jlimit (4.8f, 11.5f, gapAvail / static_cast<float> (tot));
                const float chanY = rowBottom[static_cast<size_t> (r)] + 6.5f + static_cast<float> (idx) * step;
                cables.push_back ({ tapIdx, r, false, bx.getCentreX() + bx.getWidth() * 0.22f, bx.getBottom(), chanY });
            }
        }

        std::stable_sort (cables.begin(), cables.end(), [] (const OutCable& lhs, const OutCable& rhs)
        {
            return lhs.chanY < rhs.chanY;
        });

        const size_t nCab = cables.size();
        const float bayLeft = maxTagRight + 10.0f;
        const float baySpan = juce::jmax (38.0f, (outCollectPt.x - sumRadius) - bayLeft);

        for (size_t k = 0; k < nCab; ++k)
        {
            const auto& cb = cables[k];
            const float normK = (nCab > 1) ? (static_cast<float> (k) / static_cast<float> (nCab - 1) - 0.5f) : 0.0f;
            const float fanAng = normK * 2.66f; // wide 152-degree non-crossing fan around (+)
            const juce::Point<float> endPt (outCollectPt.x - std::cos (fanAng) * sumRadius,
                                            outCollectPt.y + std::sin (fanAng) * sumRadius);
            const float leadLen = juce::jlimit (18.0f, 48.0f, baySpan * (0.28f + 0.16f * std::abs (normK)));
            const juce::Point<float> arrivalCtrl (endPt.x - std::cos (fanAng) * leadLen,
                                                  endPt.y + std::sin (fanAng) * leadLen);
            const float departT = juce::jlimit (0.28f, 0.72f, 0.64f - std::abs (normK) * 0.52f);

            juce::Path wire;
            if (cb.rightmostInRow)
            {
                const float c1x = cb.startX + (outCollectPt.x - cb.startX) * departT;
                const float sag = (normK >= 0.0f ? 5.0f : -4.0f) + normK * 8.0f;
                wire.startNewSubPath (cb.startX, cb.startY);
                wire.cubicTo (c1x, cb.startY + sag, arrivalCtrl.x, arrivalCtrl.y, endPt.x, endPt.y);
            }
            else
            {
                const float dropSpan = juce::jmax (6.0f, cb.chanY - cb.startY);
                const float sweepEndX = juce::jmin (bayLeft + baySpan * 0.12f, cb.startX + juce::jmax (42.0f, dropSpan * 2.5f));
                wire.startNewSubPath (cb.startX, cb.startY);
                wire.cubicTo (cb.startX + 4.0f, cb.startY + dropSpan * 0.85f,
                              cb.startX + (sweepEndX - cb.startX) * 0.44f, cb.chanY + 1.5f,
                              sweepEndX, cb.chanY);

                const float c1x = juce::jmax (sweepEndX + 16.0f, bayLeft + baySpan * departT);
                const float sway = (cb.chanY > outCollectPt.y) ? 4.0f : -2.5f;
                wire.cubicTo (c1x, cb.chanY + sway, arrivalCtrl.x, arrivalCtrl.y, endPt.x, endPt.y);
            }

            const bool hot = (hoveredTap == cb.tap || activeTap == cb.tap || hoveredHead == cb.tap || draggingHeadTap == cb.tap);
            g.setColour (juce::Colour (kRdAccentGreen).withAlpha (hot ? 0.90f : 0.48f));
            g.strokePath (wire, juce::PathStrokeType (hot ? 1.8f : 1.3f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }
    }

    // Machined summing node (+) -> OUTPUT (+ clickable Verbos Odd / Even global bus badges when loaded/missing)
    {
        const float badgeX = juce::jmax (maxTagRight + 4.0f, outCollectPt.x - 42.0f);
        auto drawBusBadge = [&] (int slotIdx, const char* pfx, float by)
        {
            const auto& slot = proc.getGlobalSlot (slotIdx);
            const bool hasInst = slot.hasInstance();
            const bool missing = ! hasInst && slot.isMissing();
            if (! hasInst && ! missing)
                return;
            const juce::String name = hasInst ? slot.getPluginName().substring (0, 10)
                                              : ("! " + slot.getMissingPluginName().substring (0, 8));
            const int pillIdx = numBusPillHits;
            const auto rect = drawTimePillOnConnector (g, { badgeX, by }, juce::String (pfx) + name, hasInst);
            if (missing || hoveredBusPill == pillIdx)
            {
                g.setColour (missing ? juce::Colour (kRdSoloAmber) : juce::Colour (kRdTextWhite));
                g.drawRoundedRectangle (rect.reduced (0.5f), 2.0f, 1.25f);
            }
            addBusPill (rect, slotIdx);
        };
        drawBusBadge (MegaDelayProcessor::kGlobalSlotOdd,  "ODD: ",  juce::jmax (tapeBotY + 46.0f, outCollectPt.y - 24.0f));
        drawBusBadge (MegaDelayProcessor::kGlobalSlotEven, "EVEN: ", juce::jmin (H - 12.0f,        outCollectPt.y + 24.0f));
    }

    g.setColour (juce::Colour (kRdNodeBg));
    g.fillEllipse (outCollectPt.x - sumRadius, outCollectPt.y - sumRadius, sumRadius * 2.0f, sumRadius * 2.0f);
    g.setColour (juce::Colour (kRdAccentGreen));
    g.drawEllipse (outCollectPt.x - sumRadius, outCollectPt.y - sumRadius, sumRadius * 2.0f, sumRadius * 2.0f, 1.4f);
    g.setFont (juce::FontOptions (juce::Font::getDefaultSansSerifFontName(), 10.5f, juce::Font::bold));
    g.drawText ("+", juce::Rectangle<float> (outCollectPt.x - sumRadius, outCollectPt.y - sumRadius - 0.5f, sumRadius * 2.0f, sumRadius * 2.0f), juce::Justification::centred, false);
    g.drawLine (outCollectPt.x + sumRadius, outCollectPt.y, outArrowTailX - 2.0f, outCollectPt.y, 1.9f);
    drawLs2OutputTerminal (g, outArrowTailX, outCollectPt.y);

    // 7. Smooth curved head-to-card stems routed cleanly around upper-row cards into each card's docked top MS tab
    std::vector<float> row0AlleyXs;
    float row0TopY = H;
    float row0BotY = 0.0f;
    {
        std::vector<juce::Rectangle<float>> row0Boxes;
        for (int i = 0; i < activeCount; ++i)
        {
            if (layout[static_cast<size_t> (i)].cardRow == 0)
            {
                const auto& bx = layout[static_cast<size_t> (i)].box;
                row0Boxes.push_back (bx);
                row0TopY = juce::jmin (row0TopY, bx.getY() - tabH - 2.0f);
                row0BotY = juce::jmax (row0BotY, bx.getBottom() + 2.0f);
            }
        }
        std::sort (row0Boxes.begin(), row0Boxes.end(), [] (const auto& lhs, const auto& rhs) { return lhs.getX() < rhs.getX(); });
        if (! row0Boxes.empty())
        {
            row0AlleyXs.push_back (juce::jmax (10.0f, row0Boxes.front().getX() - 8.0f));
            for (size_t k = 0; k + 1 < row0Boxes.size(); ++k)
                row0AlleyXs.push_back (0.5f * (row0Boxes[k].getRight() + row0Boxes[k + 1].getX()));
            row0AlleyXs.push_back (row0Boxes.back().getRight() + 8.0f);
        }
    }

    for (int rank = 0; rank < activeCount; ++rank)
    {
        const int tapIdx = loop.order[static_cast<size_t> (rank)];
        const auto& info = layout[static_cast<size_t> (tapIdx)];
        const auto headRear = info.headTapePt + info.headNormal * 20.0f;
        const float tabTopY = info.box.getY() - tabH - 1.0f;
        const float targetX = info.box.getCentreX();

        juce::Path stem;
        stem.startNewSubPath (headRear);
        if (info.cardRow == 0 || row0AlleyXs.empty())
        {
            const float midY = headRear.y + (tabTopY - headRear.y) * 0.52f;
            stem.cubicTo (headRear.x, midY, targetX, midY, targetX, tabTopY);
        }
        else
        {
            // Pick the open vertical alley between top-row cards nearest to the midpoint of headRear.x and targetX
            const float prefX = 0.55f * headRear.x + 0.45f * targetX;
            float alleyX = row0AlleyXs.front();
            float bestDist = std::abs (alleyX - prefX);
            for (float ax : row0AlleyXs)
            {
                const float d = std::abs (ax - prefX);
                if (d < bestDist)
                {
                    bestDist = d;
                    alleyX = ax;
                }
            }
            const float entryY = juce::jmax (headRear.y + 4.0f, row0TopY - 4.0f);
            const float exitY  = juce::jmin (tabTopY - 4.0f, row0BotY + 3.0f);
            const float preMidY = 0.5f * (headRear.y + entryY);
            const float postMidY = 0.5f * (exitY + tabTopY);
            stem.cubicTo (headRear.x, preMidY, alleyX, preMidY, alleyX, entryY);
            stem.lineTo (alleyX, exitY);
            stem.cubicTo (alleyX, postMidY, targetX, postMidY, targetX, tabTopY);
        }

        const bool headHot = (hoveredHead == tapIdx || draggingHeadTap == tapIdx || hoveredTap == tapIdx || activeTap == tapIdx);
        const float baseAlpha = (info.cardRow == 0) ? 0.56f : 0.36f;
        g.setColour ((info.audible ? juce::Colour (kRdAccentGreen) : juce::Colour (kRdWireDim)).withAlpha (headHot ? 0.92f : baseAlpha));
        g.strokePath (stem, juce::PathStrokeType (headHot ? 1.65f : 1.15f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    // 8. Clean unobstructed serial jumper arcs & sliding mu-metal playback heads along the bottom rail
    const bool compactHeads = (activeCount >= 11) || (W < 760.0f);
    for (int rank = 0; rank < activeCount; ++rank)
    {
        const int tapIdx = loop.order[static_cast<size_t> (rank)];
        const auto& info = layout[static_cast<size_t> (tapIdx)];
        const float prevX = (rank == 0) ? loop.recX
                                        : layout[static_cast<size_t> (loop.order[static_cast<size_t> (rank - 1)])].headTapePt.x;
        const float currX = info.headTapePt.x;

        // Tape motion chevron entering head along bottom run
        if (currX - prevX > 30.0f && currX <= rightCx)
            drawArrowHead (g, { currX - 11.5f, tapeBotY }, 0.0f, 4.8f, 2.8f,
                           info.audible ? juce::Colour (kRdAccentGreen) : juce::Colour (kRdWireDim));

        // Clean low-profile curved serial cascade jumper arching above tapeBotY (zero colliding pills!)
        if (info.isSerial && rank > 0)
        {
            const auto& prevInfo = layout[static_cast<size_t> (loop.order[static_cast<size_t> (rank - 1)])];
            const auto p0 = prevInfo.headTapePt + juce::Point<float> (0.0f, -2.5f);
            const auto p2 = info.headTapePt + juce::Point<float> (0.0f, -2.5f);
            const float arcRise = juce::jlimit (14.0f, 28.0f, (p2.x - p0.x) * 0.34f);
            const juce::Point<float> apex (0.5f * (p0.x + p2.x), tapeBotY - arcRise);
            const juce::Point<float> ctrl (apex.x, 2.0f * apex.y - 0.5f * (p0.y + p2.y));

            juce::Path serialArc;
            serialArc.startNewSubPath (p0);
            serialArc.quadraticTo (ctrl, p2);

            const auto sCol = info.audible ? juce::Colour (kRdAccentGreen) : juce::Colour (kRdWireDim);
            g.setColour (sCol.withAlpha (info.audible ? 0.88f : 0.42f));
            g.strokePath (serialArc, juce::PathStrokeType (1.65f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            drawArrowHead (g, { apex.x + 2.5f, apex.y }, 0.0f, 4.6f, 2.6f, sCol.withAlpha (info.audible ? 0.92f : 0.45f));
        }

        const bool headHighlight = (hoveredHead == tapIdx || draggingHeadTap == tapIdx || hoveredTap == tapIdx || activeTap == tapIdx);
        drawMagneticTapeHead (g, info.headTapePt, info.headNormal, info.pulse, false, info.audible, headHighlight, tapIdx + 1, compactHeads);
    }

    // Single floating VFD readout badge strictly above the currently hovered or dragged playback head
    const int focusHead = (draggingHeadTap >= 0) ? draggingHeadTap : hoveredHead;
    if (focusHead >= 0 && focusHead < activeCount)
    {
        const auto& finfo = layout[static_cast<size_t> (focusHead)];
        const bool isFree = proc.isTapUsingFreeTime (focusHead);
        juce::String subTag = "FREE";
        if (! isFree)
        {
            if (const auto* sRaw = tapRaw[static_cast<size_t> (focusHead)].subdiv)
            {
                const int sIdx = juce::jlimit (0, kNumSubdivs - 1, juce::roundToInt (sRaw->load (std::memory_order_relaxed)));
                subTag = kSubdivTable[static_cast<size_t> (sIdx)].label;
            }
        }
        const bool snapNow = (draggingHeadTap >= 0 && dragShiftHeld);
        const juce::String badgeText = "H" + juce::String (focusHead + 1).paddedLeft ('0', 2)
                                     + "  " + formatMsShort (finfo.delayMs)
                                     + "  " + subTag
                                     + (snapNow ? "  SNAP" : "");
        g.setFont (juce::FontOptions (juce::Font::getDefaultSansSerifFontName(), 9.0f, juce::Font::bold));
        const float bw = std::ceil (juce::GlyphArrangement::getStringWidth (g.getCurrentFont(), badgeText)) + 14.0f;
        const float bxLo = deckPlate.getX() + 8.0f;
        const float bxHi = juce::jmax (bxLo, deckPlate.getRight() - bw - 8.0f);
        const float bx = juce::jlimit (bxLo, bxHi, finfo.headTapePt.x - bw * 0.5f);
        const float by = juce::jmax (tapeTopY + 12.0f, finfo.headTapePt.y - 36.0f);
        const juce::Rectangle<float> callout (bx, by, bw, 18.0f);

        g.setColour (juce::Colour (lt ? 0xfff3f5f0 : 0xff0a0f0d).withAlpha (0.96f));
        g.fillRoundedRectangle (callout, 3.0f);
        const auto accent = snapNow ? juce::Colour (kRdSoloAmber) : juce::Colour (kRdAccentGreen);
        g.setColour (accent);
        g.drawRoundedRectangle (callout.reduced (0.5f), 3.0f, 1.15f);
        g.drawLine (finfo.headTapePt.x, callout.getBottom(), finfo.headTapePt.x, finfo.headTapePt.y - 2.5f, 1.0f);
        g.setColour (juce::Colour (kRdTextWhite));
        g.drawText (badgeText, callout, juce::Justification::centred, false);
    }

    // 9. Tap strip cards with flush-docked clickable MS tabs strictly above each card's top rim
    for (int i = 0; i < activeCount; ++i)
    {
        const auto& info = layout[static_cast<size_t> (i)];
        const bool cardHot = (hoveredTap == i || activeTap == i || hoveredHead == i || draggingHeadTap == i);

        // Card-docked clickable MS tab (never overlaps card center -> tap rename click stays unobstructed!)
        const juce::String msStr = formatMsShort (info.delayMs);
        g.setFont (juce::FontOptions (juce::Font::getDefaultSansSerifFontName(), (tabH >= 13.0f) ? 8.4f : 7.4f, juce::Font::bold));
        const float textW = std::ceil (juce::GlyphArrangement::getStringWidth (g.getCurrentFont(), msStr)) + 10.0f;
        const float tabW = juce::jlimit (44.0f, info.box.getWidth() - 4.0f, textW);
        const juce::Rectangle<float> tabRect (info.box.getCentreX() - tabW * 0.5f,
                                              info.box.getY() - tabH - 1.0f,
                                              tabW,
                                              tabH);
        const bool pillHot = (hoveredPill == numPillHits);
        const bool isFree = proc.isTapUsingFreeTime (i);

        g.setColour (juce::Colour (lt ? (pillHot ? 0xffd8e6de : 0xffeef0eb) : (pillHot ? 0xff1e2d26 : 0xff0d1310)));
        g.fillRoundedRectangle (tabRect, 2.0f);
        g.setColour ((info.audible ? juce::Colour (kRdAccentGreen) : juce::Colour (kRdRim))
                         .withAlpha (pillHot || cardHot ? 0.95f : (isFree ? 0.72f : 0.45f)));
        g.drawRoundedRectangle (tabRect.reduced (0.5f), 2.0f, (pillHot || cardHot) ? 1.15f : 0.85f);
        g.setColour (pillHot ? juce::Colour (kRdTextWhite)
                             : (info.audible ? juce::Colour (kRdAccentGreen) : juce::Colour (kRdTextSecond)));
        g.drawFittedText (msStr, tabRect.reduced (2.0f, 0.0f).toNearestInt(), juce::Justification::centred, 1, 1.0f);
        addPill (tabRect, i, 0.0f, info.delayMs);

        drawTapBlockCard (g, info.box, i, cachedTapTitles[static_cast<size_t> (i)], info.gainLinear,
                          info.cpuPercent, info.ramBytes, info.pulse, true,
                          info.isSerial, info.audible, info.muted, info.soloed, info.hasPlugin,
                          cardHot);
    }

    // Subtle Dieter Rams micro-legend along the bottom glass margin
    if (H >= 320.0f && W >= 540.0f)
    {
        g.setFont (juce::FontOptions (juce::Font::getDefaultSansSerifFontName(), 7.8f, juce::Font::bold));
        g.setColour (juce::Colour (kRdTextMuted).withAlpha (0.62f));
        g.drawText ("DRAG HEADS: TIME   |   SHIFT: SNAP   |   CLICK MS: EDIT   |   SHIFT-CLICK MS: QUANTIZE   |   DRAG CARD: LEVEL",
                    juce::Rectangle<float> (18.0f, H - 17.0f, W - 36.0f, 11.0f),
                    juce::Justification::centredLeft, false);
    }
}

void RoutingDiagram::resized()
{
    layoutCacheValid = false;
    updateNameEditorBounds();
    updateTimeEditorBounds();
    repaint();
}

void RoutingDiagram::mouseMove (const juce::MouseEvent& e)
{
    const int head = hitTestTapeHead (e.position);
    const int bus  = head >= 0 ? -1 : hitTestBusPill (e.position);
    const int pill = (head >= 0 || bus >= 0) ? -1 : hitTestTimePill (e.position);
    const int hit  = (pill >= 0 || head >= 0 || bus >= 0) ? -1 : hitTestTapNode (e.position);
    if (head >= 0)
        setMouseCursor (juce::MouseCursor::LeftRightResizeCursor);
    else if (pill >= 0 || bus >= 0)
        setMouseCursor (juce::MouseCursor::PointingHandCursor);
    else
        setMouseCursor (juce::MouseCursor::NormalCursor);

    if (hit != hoveredTap || pill != hoveredPill || head != hoveredHead || bus != hoveredBusPill)
    {
        hoveredTap = hit;
        hoveredPill = pill;
        hoveredHead = head;
        hoveredBusPill = bus;
        repaint();
    }
}

void RoutingDiagram::mouseExit (const juce::MouseEvent&)
{
    setMouseCursor (juce::MouseCursor::NormalCursor);
    if (hoveredTap != -1 || hoveredPill != -1 || hoveredHead != -1 || hoveredBusPill != -1)
    {
        hoveredTap = -1;
        hoveredPill = -1;
        hoveredHead = -1;
        hoveredBusPill = -1;
        repaint();
    }
}

void RoutingDiagram::mouseDown (const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu() || e.mods.isRightButtonDown())
        return;

    commitNameEdit();
    commitTimeEdit();
    endActiveGesture();

    // Always test tape heads first so sliding carriages never lose grabs to nearby MS pills
    const int hitHead = hitTestTapeHead (e.position);
    if (hitHead >= 0)
    {
        dragLockedLoopMaxMs = 0.0f;
        std::array<TapLayoutInfo, kNumTaps> layout {};
        int active = 0, chains = 0;
        float maxMs = 500.0f;
        TapeLoopMetrics loop {};
        computeLayout (layout, active, chains, maxMs, nullptr, &loop);
        dragLockedLoopMaxMs = juce::jmax (20.0f, maxMs);

        // Preserve exact grab offset so heads never jump on drag start
        const float railSpan = juce::jmax (24.0f, loop.headRailEndX - loop.headRailStartX);
        const float trueHeadX = loop.headRailStartX + delayMsToRailFrac (layout[static_cast<size_t> (hitHead)].delayMs, dragLockedLoopMaxMs) * railSpan;
        dragHeadGrabOffsetX = trueHeadX - e.position.x;
        dragShiftHeld = e.mods.isShiftDown();

        pressedPill = -1;
        draggingHeadTap = hitHead;
        hoveredHead = hitHead;
        activeTap = -1;
        hoveredTap = -1;
        dragThresholdMet = false;
        mouseDownPos = e.position;
        repaint();
        return;
    }

    pressedBusPill = hitTestBusPill (e.position);
    if (pressedBusPill >= 0)
    {
        pressedPill = -1;
        activeTap = -1;
        hoveredTap = -1;
        draggingHeadTap = -1;
        dragThresholdMet = false;
        return;
    }

    pressedPill = hitTestTimePill (e.position);
    if (pressedPill >= 0)
    {
        activeTap = -1;
        hoveredTap = -1;
        draggingHeadTap = -1;
        dragThresholdMet = false;
        return;
    }

    activeTap = hitTestTapNode (e.position);
    hoveredTap = activeTap;
    draggingHeadTap = -1;
    dragThresholdMet = false;
    mouseDownPos = e.position;

    if (activeTap >= 0)
    {
        if (const auto* gRaw = tapRaw[static_cast<size_t> (activeTap)].gain)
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
            setMouseCursor (juce::MouseCursor::LeftRightResizeCursor);
        }

        dragShiftHeld = e.mods.isShiftDown();
        updateHeadDragTime (e.position, dragShiftHeld);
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
    if (e.mods.isPopupMenu() || e.mods.isRightButtonDown())
        return;

    if (pressedBusPill >= 0)
    {
        const int bus = pressedBusPill;
        pressedBusPill = -1;
        if (bus < numBusPillHits && hitTestBusPill (e.position) == bus && ! e.mouseWasDraggedSinceMouseDown())
        {
            const int slotIdx = busPillHits[static_cast<size_t> (bus)].globalSlotIndex;
            if (slotIdx >= 0 && onOpenGlobalSlot != nullptr)
                onOpenGlobalSlot (slotIdx);
        }
        return;
    }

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
        dragHeadGrabOffsetX = 0.0f;
        dragShiftHeld = false;
        setMouseCursor (hitTestTapeHead (e.position) >= 0 ? juce::MouseCursor::LeftRightResizeCursor
                                                          : (hitTestTimePill (e.position) >= 0 ? juce::MouseCursor::PointingHandCursor
                                                                                               : juce::MouseCursor::NormalCursor));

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
    if (e.mods.isPopupMenu() || e.mods.isRightButtonDown())
        return;

    if (hitTestTimePill (e.position) >= 0)
        return;

    cancelTimeEdit();
    cancelNameEdit();
    const int headHit = hitTestTapeHead (e.position);
    const int hit = headHit >= 0 ? headHit : hitTestTapNode (e.position);
    if (hit >= 0 && onOpenTapGui != nullptr)
        onOpenTapGui (hit);
}
