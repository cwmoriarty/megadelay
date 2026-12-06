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

void drawArrowHead (juce::Graphics& g, juce::Point<float> tip, float angleRadians, float length, float halfWidth, juce::Colour col)
{
    juce::Path p;
    p.addTriangle ({ 0.0f, 0.0f }, { -length, -halfWidth }, { -length, halfWidth });
    p.applyTransform (juce::AffineTransform::rotation (angleRadians).translated (tip.x, tip.y));
    g.setColour (col);
    g.fillPath (p);
}

void drawBossIoBlock (juce::Graphics& g, juce::Rectangle<float> rect, const juce::String& text, bool arrowOnRight)
{
    // Classic 1980s BOSS manual / LS-2 pedal silkscreen INPUT / OUTPUT terminal badge + heavy arrow
    g.setColour (juce::Colour (kRdAccentGreen));
    g.fillRoundedRectangle (rect, 1.5f);

    g.setFont (juce::FontOptions ("Google Sans", 10.5f, juce::Font::bold));
    g.setColour (juce::Colour (kRdAccentInk));
    g.drawText (text, rect, juce::Justification::centred, false);

    const float cy = rect.getCentreY();
    if (arrowOnRight)
    {
        const float ax = rect.getRight() + 9.0f;
        g.setColour (juce::Colour (kRdAccentGreen));
        g.drawLine (rect.getRight(), cy, ax - 3.0f, cy, 2.0f);
        drawArrowHead (g, { ax, cy }, 0.0f, 6.5f, 4.0f, juce::Colour (kRdAccentGreen));
    }
    else
    {
        const float ax = rect.getX() - 9.0f;
        g.setColour (juce::Colour (kRdAccentGreen));
        g.drawLine (ax, cy, rect.getX() - 3.0f, cy, 2.0f);
        drawArrowHead (g, { rect.getX() - 0.5f, cy }, 0.0f, 6.5f, 4.0f, juce::Colour (kRdAccentGreen));
    }
}

void drawTimePillOnConnector (juce::Graphics& g, juce::Point<float> centre, const juce::String& text, bool bright)
{
    g.setFont (juce::FontOptions ("Google Sans", 9.5f, juce::Font::bold));
    const float w = juce::jmax (42.0f, std::ceil (juce::GlyphArrangement::getStringWidth (g.getCurrentFont(), text)) + 8.0f);
    const juce::Rectangle<float> pill (centre.x - w * 0.5f, centre.y - 7.5f, w, 15.0f);

    g.setColour (juce::Colour (kRdScreen));
    g.fillRoundedRectangle (pill, 1.5f);
    g.setColour (bright ? juce::Colour (kRdAccentGreen).withAlpha (0.65f) : juce::Colour (kRdRim));
    g.drawRoundedRectangle (pill.reduced (0.5f), 1.5f, 1.0f);

    g.setColour (bright ? juce::Colour (kRdAccentGreen) : juce::Colour (kRdTextSecond));
    g.drawText (text, pill, juce::Justification::centred, false);
}

void drawTapBlockCard (juce::Graphics& g,
                       const juce::Rectangle<float>& box,
                       int tapIndex,
                       const juce::String& tapTitle,
                       float gainLinear,
                       bool isSerial,
                       bool audible,
                       bool muted,
                       bool soloed,
                       bool hasPlugin,
                       bool hovered)
{
    const auto bgCol = hovered ? juce::Colour (kRdNodeBgHover) : juce::Colour (kRdNodeBg);
    g.setColour (bgCol);
    g.fillRoundedRectangle (box, 2.0f);

    const auto borderCol = soloed ? juce::Colour (kRdSoloAmber)
                         : (muted ? juce::Colour (kRdDangerRed).withAlpha (0.75f)
                         : (audible ? juce::Colour (kRdAccentGreen).withAlpha (hovered ? 0.95f : 0.65f)
                                    : juce::Colour (kRdRim)));
    g.setColour (borderCol);
    g.drawRoundedRectangle (box.reduced (0.5f), 2.0f, hovered ? 1.4f : 1.0f);

    const bool twoLine = box.getHeight() >= 27.0f;
    auto inner = box.reduced (4.0f, twoLine ? 3.0f : 2.0f);

    if (twoLine)
    {
        auto topRow = inner.removeFromTop (inner.getHeight() * 0.54f);
        auto botRow = inner;

        // Inverted BOSS tap number badge ("01".."16")
        const auto badgeRect = topRow.removeFromLeft (19.0f).withSizeKeepingCentre (19.0f, 13.0f);
        g.setColour (audible ? juce::Colour (kRdAccentGreen) : juce::Colour (kRdTextMuted));
        g.fillRoundedRectangle (badgeRect, 1.2f);
        g.setFont (juce::FontOptions ("Google Sans", 9.5f, juce::Font::bold));
        g.setColour (juce::Colour (kRdAccentInk));
        g.drawText (juce::String (tapIndex + 1).paddedLeft ('0', 2), badgeRect, juce::Justification::centred, false);
        topRow.removeFromLeft (4.0f);

        // Right status tag (M / S / P / S-chain)
        const auto tagRect = topRow.removeFromRight (16.0f).withSizeKeepingCentre (16.0f, 12.0f);
        const juce::String tagTxt = muted ? "M" : (soloed ? "S" : (tapIndex == 0 ? "IN" : (isSerial ? "S" : "P")));
        const auto tagBg = muted ? juce::Colour (kRdDangerRed)
                         : (soloed ? juce::Colour (kRdSoloAmber)
                         : (isSerial ? juce::Colour (kRdAccentGreen).withAlpha (0.25f) : juce::Colour (0xff222825)));
        g.setColour (tagBg);
        g.fillRoundedRectangle (tagRect, 1.2f);
        g.setFont (juce::FontOptions ("Google Sans", 8.5f, juce::Font::bold));
        g.setColour ((muted || soloed) ? juce::Colour (kRdAccentInk)
                                       : (isSerial ? juce::Colour (kRdAccentGreen) : juce::Colour (kRdTextSecond)));
        g.drawText (tagTxt, tagRect, juce::Justification::centred, false);
        topRow.removeFromRight (3.0f);

        // Tap name (custom name / plugin name)
        g.setFont (juce::FontOptions ("Google Sans", 10.5f, juce::Font::bold));
        g.setColour (audible ? (hasPlugin ? juce::Colour (kRdAccentGreen) : juce::Colour (kRdTextPrimary))
                             : juce::Colour (kRdTextSecond));
        g.drawFittedText (tapTitle, topRow.toNearestInt(), juce::Justification::centredLeft, 1, 1.0f);

        // Bottom row: Segmented 8-bar BOSS VFD level meter + DB readout
        const auto dbTxt = formatDbShort (gainLinear);
        g.setFont (juce::FontOptions ("Google Sans", 9.0f, juce::Font::plain));
        auto dbRect = botRow.removeFromRight (44.0f);
        g.setColour (audible ? juce::Colour (kRdAccentGreen) : juce::Colour (kRdTextMuted));
        g.drawText (dbTxt, dbRect, juce::Justification::centredRight, false);
        botRow.removeFromRight (4.0f);

        constexpr int kSegs = 8;
        const float meterH = juce::jmin (6.0f, botRow.getHeight() - 2.0f);
        const auto meterArea = botRow.withSizeKeepingCentre (botRow.getWidth(), meterH);
        const float gap = 1.5f;
        const float segW = juce::jmax (2.0f, (meterArea.getWidth() - gap * (kSegs - 1)) / static_cast<float> (kSegs));

        // 0..1.0 maps to first 6 segments (up to 0.0 DB unity); 1.0..2.0 maps to segments 7..8 (+6.0 DB boost)
        const float normSegs = (gainLinear <= 1.0f) ? (gainLinear * 6.0f) : (6.0f + (gainLinear - 1.0f) * 2.0f);
        const int litSegs = muted ? 0 : juce::jlimit (0, kSegs, juce::roundToInt (normSegs));

        for (int s = 0; s < kSegs; ++s)
        {
            const float sx = meterArea.getX() + static_cast<float> (s) * (segW + gap);
            const juce::Rectangle<float> segRect (sx, meterArea.getY(), segW, meterArea.getHeight());
            if (s < litSegs && audible)
                g.setColour (s >= 6 ? juce::Colour (kRdSoloAmber) : juce::Colour (kRdAccentGreen));
            else if (s < litSegs)
                g.setColour (juce::Colour (kRdTextMuted).withAlpha (0.55f));
            else
                g.setColour (juce::Colour (0xff101815));
            g.fillRect (segRect);
        }

        // Tiny unity tick at segment 6
        const float unityX = meterArea.getX() + 6.0f * (segW + gap) - gap * 0.5f;
        g.setColour (juce::Colour (kRdTextPrimary).withAlpha (0.45f));
        g.drawVerticalLine (juce::roundToInt (unityX), meterArea.getY() - 1.0f, meterArea.getBottom() + 1.0f);
    }
    else
    {
        // Compact single-line layout for dense 12..16 parallel rows
        const auto badgeRect = inner.removeFromLeft (18.0f).withSizeKeepingCentre (18.0f, 12.0f);
        g.setColour (audible ? juce::Colour (kRdAccentGreen) : juce::Colour (kRdTextMuted));
        g.fillRoundedRectangle (badgeRect, 1.0f);
        g.setFont (juce::FontOptions ("Google Sans", 9.0f, juce::Font::bold));
        g.setColour (juce::Colour (kRdAccentInk));
        g.drawText (juce::String (tapIndex + 1).paddedLeft ('0', 2), badgeRect, juce::Justification::centred, false);
        inner.removeFromLeft (4.0f);

        auto meterSlot = inner.removeFromRight (52.0f);
        constexpr int kSegs = 6;
        const float meterH = juce::jmin (5.5f, meterSlot.getHeight() - 3.0f);
        const auto meterArea = meterSlot.withSizeKeepingCentre (meterSlot.getWidth(), meterH);
        const float segW = juce::jmax (2.0f, (meterArea.getWidth() - 7.5f) / static_cast<float> (kSegs));
        const int litSegs = muted ? 0 : juce::jlimit (0, kSegs, juce::roundToInt (juce::jmin (1.0f, gainLinear / 1.5f) * kSegs));
        for (int s = 0; s < kSegs; ++s)
        {
            g.setColour ((s < litSegs && audible) ? (s >= 5 ? juce::Colour (kRdSoloAmber) : juce::Colour (kRdAccentGreen))
                                                  : juce::Colour (0xff101815));
            g.fillRect (meterArea.getX() + static_cast<float> (s) * (segW + 1.5f), meterArea.getY(), segW, meterArea.getHeight());
        }
        inner.removeFromRight (4.0f);

        g.setFont (juce::FontOptions ("Google Sans", 10.0f, juce::Font::bold));
        g.setColour (audible ? juce::Colour (kRdTextPrimary) : juce::Colour (kRdTextSecond));
        g.drawFittedText (tapTitle, inner.toNearestInt(), juce::Justification::centredLeft, 1, 1.0f);
    }
}
} // namespace

RoutingDiagram::RoutingDiagram (MegaDelayProcessor& processor)
    : proc (processor)
{
}

RoutingDiagram::~RoutingDiagram()
{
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

void RoutingDiagram::setCircularMode (bool circular) noexcept
{
    if (circularMode != circular)
    {
        circularMode = circular;
        repaint();
    }
}

void RoutingDiagram::advancePlayhead (float deltaSeconds) noexcept
{
    std::array<TapLayoutInfo, kNumTaps> layout {};
    int active = 0, chains = 0;
    float maxMs = 500.0f;
    computeLayout (layout, active, chains, maxMs);

    const float loopSec = juce::jmax (0.25f, maxMs * 0.001f);
    playheadPhase = std::fmod (playheadPhase + (deltaSeconds / loopSec), 1.0f);
    if (playheadPhase < 0.0f)
        playheadPhase += 1.0f;
}

void RoutingDiagram::refresh()
{
    repaint();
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
        if (layout[static_cast<size_t> (i)].box.expanded (2.0f).contains (pt))
            return i;
    }
    return -1;
}

juce::String RoutingDiagram::getTooltip()
{
    const int idx = activeTap >= 0 ? activeTap : hoveredTap;
    if (idx >= 0 && idx < proc.getActiveTapCount())
    {
        const auto custom = proc.getTapCustomName (idx);
        const auto plug = proc.getSlot (idx).getPluginName();
        const auto title = custom.isNotEmpty() ? custom : (plug.isNotEmpty() ? plug : ("Tap " + juce::String (idx + 1).paddedLeft ('0', 2)));
        const auto msStr = formatMsShort (proc.getTapEffectiveDelayMs (idx));
        float gLin = 0.75f;
        if (const auto* gRaw = proc.getAPVTS().getRawParameterValue (rdTapParamId (idx, "gain")))
            gLin = gRaw->load (std::memory_order_relaxed);
        const auto route = (idx == 0) ? "Input Delay Bus" : (proc.getTapSerialBlend (idx) >= 0.5f ? "Serial Cascade" : "Parallel Branch");

        return "Tap " + juce::String (idx + 1).paddedLeft ('0', 2) + " (" + title + ") / "
             + msStr + " / " + formatDbShort (gLin) + " / " + route
             + " - click to toggle P/S, drag vertically for DB, double-click for plugin GUI";
    }

    return circularMode
        ? "Circular Playhead Routing: shows INPUT write head, rotating delay drum, tap read-heads with MS times, serial chains, and OUTPUT"
        : "BOSS Schematic Routing: shows INPUT split bus, parallel branches vs serial chains with MS times on connectors, tap levels, and OUTPUT";
}

void RoutingDiagram::computeLayout (std::array<TapLayoutInfo, kNumTaps>& outLayout,
                                    int& outActiveCount,
                                    int& outChainCount,
                                    float& outMaxDelayMs) const noexcept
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

    float maxTapMs = 250.0f;
    std::vector<std::vector<int>> chains;

    for (int i = 0; i < outActiveCount; ++i)
    {
        auto& info = outLayout[static_cast<size_t> (i)];
        info.delayMs = proc.getTapEffectiveDelayMs (i);
        maxTapMs = juce::jmax (maxTapMs, info.delayMs);

        if (const auto* gPtr = proc.getAPVTS().getRawParameterValue (rdTapParamId (i, "gain")))
            info.gainLinear = juce::jlimit (0.0f, 2.0f, gPtr->load (std::memory_order_relaxed));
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
    outMaxDelayMs = juce::jmax (500.0f, maxTapMs * 1.15f);

    if (! circularMode)
    {
        // Break any chain longer than 4 stages into serpentine sub-rows so every tap box + MS connector stays wide & legible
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
        const float busInX = 96.0f;
        const float busOutX = W - 108.0f;
        const float workX = busInX + 6.0f;
        const float workW = juce::jmax (180.0f, busOutX - 10.0f - workX);
        const float workTop = 40.0f;
        const float workBot = H - 34.0f;
        const float workH = juce::jmax (64.0f, workBot - workTop);
        const float rowPitch = workH / static_cast<float> (totalRows);
        const float boxH = juce::jlimit (16.0f, 44.0f, rowPitch - 5.0f);

        int maxColsAcrossRows = 1;
        for (const auto& sr : subRows)
            maxColsAcrossRows = juce::jmax (maxColsAcrossRows, static_cast<int> (sr.taps.size()));

        const float slotW = workW / static_cast<float> (maxColsAcrossRows);
        const float connW = (maxColsAcrossRows == 1)
                                ? juce::jlimit (74.0f, 128.0f, workW * 0.28f)
                                : juce::jlimit (56.0f, 94.0f, slotW * 0.35f);
        const float nodeW = (maxColsAcrossRows == 1)
                                ? juce::jlimit (150.0f, 250.0f, workW - connW - 36.0f)
                                : juce::jlimit (76.0f, 210.0f, slotW - connW - 6.0f);

        for (size_t r = 0; r < subRows.size(); ++r)
        {
            const auto& sr = subRows[r];
            const float cy = workTop + (static_cast<float> (r) + 0.5f) * rowPitch;

            for (size_t col = 0; col < sr.taps.size(); ++col)
            {
                const int tapIdx = sr.taps[col];
                auto& info = outLayout[static_cast<size_t> (tapIdx)];

                const float slotX = workX + static_cast<float> (col) * ((maxColsAcrossRows == 1) ? 0.0f : slotW);
                const float bx = slotX + connW;
                info.box = juce::Rectangle<float> (bx, cy - boxH * 0.5f, nodeW, boxH);

                if (sr.startStage == 0 && col == 0)
                    info.connStart = { busInX, cy };
                else if (col > 0)
                    info.connStart = { outLayout[static_cast<size_t> (sr.taps[col - 1])].box.getRight(), cy };
                else
                    info.connStart = { workX + 4.0f, cy };

                info.connEnd = { info.box.getX(), cy };
            }
        }
        return;
    }

    // Circular Playhead layout
    const float cx = W * 0.5f;
    const float cy = H * 0.52f;
    const float drumR = juce::jlimit (38.0f, 82.0f, juce::jmin (W, H) * 0.165f);
    const float cardW = (outActiveCount > 10) ? 102.0f : 118.0f;
    const float cardH = (outActiveCount > 10) ? 23.0f : 30.0f;

    const float halfPi = juce::MathConstants<float>::halfPi;
    const float twoPi  = juce::MathConstants<float>::twoPi;

    // Drum read-head anchors follow delay time clockwise from 12 o'clock (-pi/2)
    for (size_t c = 0; c < chains.size(); ++c)
    {
        const int rootTap = chains[c].front();
        const float rootFrac = juce::jlimit (0.0f, 1.0f, outLayout[static_cast<size_t> (rootTap)].delayMs / outMaxDelayMs);
        const float drumAng = -halfPi + 0.24f + rootFrac * (twoPi - 0.48f);
        const juce::Point<float> anchor (cx + std::cos (drumAng) * drumR, cy + std::sin (drumAng) * drumR);

        for (int tapIdx : chains[c])
            outLayout[static_cast<size_t> (tapIdx)].drumAnchor = anchor;
    }

    // Sort taps by (chain root delay, tapIndex) so outer cards orbit smoothly clockwise around the playhead drum
    std::vector<int> order (static_cast<size_t> (outActiveCount));
    std::iota (order.begin(), order.end(), 0);
    std::stable_sort (order.begin(), order.end(), [&] (int a, int b)
    {
        const int rootA = chains[static_cast<size_t> (outLayout[static_cast<size_t> (a)].chainIndex)].front();
        const int rootB = chains[static_cast<size_t> (outLayout[static_cast<size_t> (b)].chainIndex)].front();
        const float dA = outLayout[static_cast<size_t> (rootA)].delayMs;
        const float dB = outLayout[static_cast<size_t> (rootB)].delayMs;
        if (std::abs (dA - dB) > 0.5f)
            return dA < dB;
        return a < b;
    });

    const juce::Rectangle<float> safeZone (84.0f, 38.0f, juce::jmax (cardW + 16.0f, W - 172.0f), juce::jmax (cardH + 16.0f, H - 72.0f));
    const float baseOrbitX = juce::jmin (safeZone.getWidth() * 0.43f, juce::jmax (drumR + 82.0f, W * 0.29f));
    const float baseOrbitY = juce::jmin (safeZone.getHeight() * 0.43f, juce::jmax (drumR + 54.0f, H * 0.32f));

    for (size_t rank = 0; rank < order.size(); ++rank)
    {
        const int tapIdx = order[rank];
        auto& info = outLayout[static_cast<size_t> (tapIdx)];

        const float frac = (static_cast<float> (rank) + 0.5f) / static_cast<float> (outActiveCount);
        const float ang = -halfPi + 0.26f + frac * (twoPi - 0.52f);
        const float tierBoost = (outActiveCount >= 10 && (rank % 2 == 1)) ? 1.14f : 1.0f;

        const float nx = cx + std::cos (ang) * baseOrbitX * tierBoost;
        const float ny = cy + std::sin (ang) * baseOrbitY * tierBoost;

        info.box = juce::Rectangle<float> (nx - cardW * 0.5f, ny - cardH * 0.5f, cardW, cardH)
                       .constrainedWithin (safeZone);
    }

    // Deterministic separation pass so no two tap cards ever overlap AND none overlap the central drum
    const juce::Rectangle<float> drumKeepOut (cx - drumR - 10.0f, cy - drumR - 10.0f, (drumR + 10.0f) * 2.0f, (drumR + 10.0f) * 2.0f);
    for (int iter = 0; iter < 24; ++iter)
    {
        for (int i = 0; i < outActiveCount; ++i)
        {
            auto& bi = outLayout[static_cast<size_t> (i)].box;
            if (bi.intersects (drumKeepOut))
            {
                auto d = bi.getCentre() - juce::Point<float> (cx, cy);
                if (d.getDistanceFromOrigin() < 1.0f)
                    d = { 1.0f, 0.0f };
                d /= d.getDistanceFromOrigin();
                bi = bi.translated (d.x * 6.0f, d.y * 6.0f).constrainedWithin (safeZone);
            }

            for (int j = i + 1; j < outActiveCount; ++j)
            {
                auto& bj = outLayout[static_cast<size_t> (j)].box;
                const auto expI = bi.expanded (2.5f);
                const auto expJ = bj.expanded (2.5f);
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

    // Populate connector start/end anchors for circular mode
    for (int i = 0; i < outActiveCount; ++i)
    {
        auto& info = outLayout[static_cast<size_t> (i)];
        if (info.isSerial && i > 0)
        {
            const auto prevC = outLayout[static_cast<size_t> (i - 1)].box.getCentre();
            info.connStart = outLayout[static_cast<size_t> (i - 1)].box.getConstrainedPoint (info.box.getCentre());
            info.connEnd   = info.box.getConstrainedPoint (prevC);
        }
        else
        {
            info.connStart = info.drumAnchor;
            info.connEnd   = info.box.getConstrainedPoint (info.drumAnchor);
        }
    }
}

void RoutingDiagram::paint (juce::Graphics& g)
{
    const auto bounds = getLocalBounds().toFloat();
    if (bounds.isEmpty())
        return;

    // Recessed 80s Japanese BOSS VFD / schematic screen bezel
    g.setColour (juce::Colour (kRdChassisSeam));
    g.fillRoundedRectangle (bounds, 2.0f);
    g.setColour (juce::Colour (kRdBezel));
    g.fillRoundedRectangle (bounds.reduced (1.0f), 1.5f);

    const auto glass = bounds.reduced (3.0f);
    g.setColour (juce::Colour (kRdScreen));
    g.fillRoundedRectangle (glass, 1.5f);
    g.setColour (juce::Colour (kRdRim));
    g.drawRoundedRectangle (glass.reduced (0.5f), 1.5f, 1.0f);

    // Subtle VFD dot-matrix graticule
    g.setColour (juce::Colour (0x1274c69d));
    for (float gx = glass.getX() + 24.0f; gx < glass.getRight() - 16.0f; gx += 32.0f)
        g.drawVerticalLine (juce::roundToInt (gx), glass.getY() + 22.0f, glass.getBottom() - 20.0f);

    // Top silkscreen header strip
    g.setFont (juce::FontOptions ("Google Sans", 9.5f, juce::Font::bold));
    g.setColour (juce::Colour (kRdAccentGreen));
    g.drawText (circularMode ? "BOSS MD-1 SIGNAL ROUTING   /   CIRCULAR PLAYHEAD"
                             : "BOSS MD-1 SIGNAL ROUTING   /   LEFT-RIGHT SCHEMATIC",
                juce::Rectangle<float> (glass.getX() + 10.0f, glass.getY() + 4.0f, glass.getWidth() * 0.55f, 14.0f),
                juce::Justification::centredLeft,
                false);

    g.setFont (juce::FontOptions ("Google Sans", 9.0f, juce::Font::plain));
    g.setColour (juce::Colour (kRdTextMuted));
    g.drawText ("CLICK TAP: P/S   |   DRAG: DB   |   DBL-CLICK: GUI   |   CLICK MD-1: CLOSE",
                juce::Rectangle<float> (glass.getX() + glass.getWidth() * 0.42f, glass.getY() + 4.0f, glass.getWidth() * 0.58f - 10.0f, 14.0f),
                juce::Justification::centredRight,
                false);

    std::array<TapLayoutInfo, kNumTaps> layout {};
    int activeCount = 0;
    int chainCount = 0;
    float maxDelayMs = 500.0f;
    computeLayout (layout, activeCount, chainCount, maxDelayMs);

    if (circularMode)
        paintCircular (g, layout, activeCount, maxDelayMs);
    else
        paintSchematic (g, layout, activeCount, chainCount);
}

void RoutingDiagram::paintSchematic (juce::Graphics& g,
                                     const std::array<TapLayoutInfo, kNumTaps>& layout,
                                     int activeCount,
                                     int /*chainCount*/) const
{
    const auto b = getLocalBounds().toFloat();
    const float W = b.getWidth();
    const float H = b.getHeight();
    const float midY = H * 0.52f;
    const float busInX = 96.0f;
    const float busOutX = W - 108.0f;

    float feedbackPct = 35.0f;
    if (const auto* fbRaw = proc.getAPVTS().getRawParameterValue ("feedback"))
        feedbackPct = fbRaw->load (std::memory_order_relaxed) * 100.0f;
    float mixPct = 50.0f;
    if (const auto* mixRaw = proc.getAPVTS().getRawParameterValue ("mix"))
        mixPct = mixRaw->load (std::memory_order_relaxed) * 100.0f;
    bool killDry = false;
    if (const auto* kdRaw = proc.getAPVTS().getRawParameterValue ("killDry"))
        killDry = kdRaw->load (std::memory_order_relaxed) > 0.5f;

    // 1. BOSS-style INPUT & OUTPUT blocks
    const juce::Rectangle<float> inRect (14.0f, midY - 11.0f, 54.0f, 22.0f);
    const juce::Rectangle<float> outRect (W - 68.0f, midY - 11.0f, 54.0f, 22.0f);
    drawBossIoBlock (g, inRect, "INPUT", true);
    drawBossIoBlock (g, outRect, "OUTPUT", false);

    // Connect INPUT arrow into busInX and busOutX into summing node -> OUTPUT arrow
    g.setColour (juce::Colour (kRdAccentGreen));
    g.drawLine (inRect.getRight() + 9.0f, midY, busInX, midY, 2.0f);

    const juce::Point<float> sumPt (busOutX + 18.0f, midY);
    g.drawLine (busOutX, midY, sumPt.x - 9.0f, midY, 2.0f);
    g.setColour (juce::Colour (kRdNodeBg));
    g.fillEllipse (sumPt.x - 9.0f, sumPt.y - 9.0f, 18.0f, 18.0f);
    g.setColour (juce::Colour (kRdAccentGreen));
    g.drawEllipse (sumPt.x - 9.0f, sumPt.y - 9.0f, 18.0f, 18.0f, 1.4f);
    g.setFont (juce::FontOptions ("Google Sans", 10.5f, juce::Font::bold));
    g.drawText ("+", juce::Rectangle<float> (sumPt.x - 9.0f, sumPt.y - 9.5f, 18.0f, 18.0f), juce::Justification::centred, false);
    g.drawLine (sumPt.x + 9.0f, midY, outRect.getX() - 9.0f, midY, 2.0f);

    // 2. Top DRY path (INPUT -> + MIX)
    const float dryY = 26.0f;
    const auto dryCol = killDry ? juce::Colour (kRdTextMuted).withAlpha (0.35f) : juce::Colour (kRdSilkRule);
    g.setColour (dryCol);
    g.drawLine (busInX - 10.0f, midY, busInX - 10.0f, dryY, 1.2f);
    for (float dx = busInX - 10.0f; dx < sumPt.x - 2.0f; dx += 8.0f)
        g.fillRect (dx, dryY - 0.5f, 4.5f, 1.2f);
    g.drawLine (sumPt.x, dryY, sumPt.x, sumPt.y - 9.5f, 1.2f);
    drawArrowHead (g, { sumPt.x, sumPt.y - 9.0f }, juce::MathConstants<float>::halfPi, 5.0f, 3.0f, dryCol);
    drawTimePillOnConnector (g, { W * 0.5f, dryY }, killDry ? "DRY MUTED (KILL DRY)" : ("DRY  /  MIX " + juce::String (juce::roundToInt (mixPct)) + "%"), false);

    // 3. Bottom FEEDBACK return loop (WET SUM -> INPUT DELAY BUS)
    const float fbY = H - 17.0f;
    const bool fbActive = feedbackPct > 0.5f;
    const auto fbCol = fbActive ? juce::Colour (kRdAccentGreen).withAlpha (0.5f) : juce::Colour (kRdTextMuted).withAlpha (0.3f);
    g.setColour (fbCol);
    g.drawLine (busOutX, midY, busOutX, fbY, 1.3f);
    g.drawLine (busOutX, fbY, busInX, fbY, 1.3f);
    g.drawLine (busInX, fbY, busInX, midY + 4.0f, 1.3f);
    drawArrowHead (g, { W * 0.36f, fbY }, juce::MathConstants<float>::pi, 6.0f, 3.5f, fbCol);
    drawTimePillOnConnector (g, { W * 0.5f, fbY }, "FEEDBACK  " + juce::String (juce::roundToInt (feedbackPct)) + "%", fbActive);

    // 4. Vertical split bus (busInX) & vertical wet sum bus (busOutX) spanning parallel chain roots/tails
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

    g.setColour (juce::Colour (kRdAccentGreen).withAlpha (0.75f));
    g.drawLine (busInX, minInY, busInX, maxInY, 2.0f);
    g.drawLine (busOutX, minOutY, busOutX, maxOutY, 2.0f);

    // 5. Draw connectors + MS labels + tap block cards
    for (int i = 0; i < activeCount; ++i)
    {
        const auto& info = layout[static_cast<size_t> (i)];
        const auto wireCol = info.audible ? juce::Colour (kRdAccentGreen) : juce::Colour (kRdWireDim);

        // Serpentine wrap connector if serial tap wrapped to a new sub-row
        if (info.isSerial && i > 0 && std::abs (layout[static_cast<size_t> (i - 1)].box.getCentreY() - info.box.getCentreY()) > 4.0f)
        {
            const auto& prev = layout[static_cast<size_t> (i - 1)];
            const float midWrapY = (prev.box.getBottom() + info.box.getY()) * 0.5f;
            const float wrapRightX = juce::jmin (busOutX - 8.0f, prev.box.getRight() + 14.0f);
            g.setColour (wireCol.withAlpha (0.75f));
            g.drawLine (prev.box.getRight(), prev.box.getCentreY(), wrapRightX, prev.box.getCentreY(), 1.6f);
            g.drawLine (wrapRightX, prev.box.getCentreY(), wrapRightX, midWrapY, 1.6f);
            g.drawLine (wrapRightX, midWrapY, info.connStart.x, midWrapY, 1.6f);
            g.drawLine (info.connStart.x, midWrapY, info.connStart.x, info.connStart.y, 1.6f);
        }

        // Input / serial connector wire + arrowhead + delay time pill
        g.setColour (wireCol.withAlpha (info.audible ? 0.9f : 0.45f));
        g.drawLine (info.connStart.x, info.connStart.y, info.connEnd.x - 3.0f, info.connEnd.y, info.isSerial ? 2.0f : 1.6f);
        drawArrowHead (g, info.connEnd, 0.0f, 5.8f, 3.4f, wireCol);

        // Solder junction dot on busInX for parallel taps
        if (! info.isSerial)
            g.fillEllipse (busInX - 2.5f, info.connStart.y - 2.5f, 5.0f, 5.0f);

        const auto connMid = (info.connStart + info.connEnd) * 0.5f;
        drawTimePillOnConnector (g, connMid, formatMsShort (info.delayMs), info.audible);

        // If this tap is the end of its chain, route its output to the wet sum bus (busOutX)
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

        drawTapBlockCard (g, info.box, i, title, info.gainLinear, info.isSerial,
                          info.audible, info.muted, info.soloed, info.hasPlugin,
                          (hoveredTap == i || activeTap == i));
    }
}

void RoutingDiagram::paintCircular (juce::Graphics& g,
                                    const std::array<TapLayoutInfo, kNumTaps>& layout,
                                    int activeCount,
                                    float maxDelayMs) const
{
    const auto b = getLocalBounds().toFloat();
    const float W = b.getWidth();
    const float H = b.getHeight();
    const float cx = W * 0.5f;
    const float cy = H * 0.52f;
    const float drumR = juce::jlimit (38.0f, 82.0f, juce::jmin (W, H) * 0.165f);
    const float halfPi = juce::MathConstants<float>::halfPi;
    const float twoPi  = juce::MathConstants<float>::twoPi;

    float feedbackPct = 35.0f;
    if (const auto* fbRaw = proc.getAPVTS().getRawParameterValue ("feedback"))
        feedbackPct = fbRaw->load (std::memory_order_relaxed) * 100.0f;

    // 1. BOSS-style INPUT (top-left feeding 12 o'clock write head) & OUTPUT (right collector)
    const juce::Rectangle<float> inRect (14.0f, 28.0f, 54.0f, 22.0f);
    const juce::Rectangle<float> outRect (W - 68.0f, cy - 11.0f, 54.0f, 22.0f);
    drawBossIoBlock (g, inRect, "INPUT", true);
    drawBossIoBlock (g, outRect, "OUTPUT", false);

    // Wire from INPUT to 12 o'clock write-head on circular drum
    const juce::Point<float> writeHead (cx, cy - drumR);
    g.setColour (juce::Colour (kRdAccentGreen).withAlpha (0.75f));
    g.drawLine (inRect.getRight() + 9.0f, inRect.getCentreY(), cx, inRect.getCentreY(), 1.6f);
    g.drawLine (cx, inRect.getCentreY(), writeHead.x, writeHead.y - 4.0f, 1.6f);
    drawArrowHead (g, writeHead, halfPi, 6.0f, 3.6f, juce::Colour (kRdAccentGreen));

    // 2. Central Circular Delay Drum + Degree Graticules + Rotating Playhead Sweep
    g.setColour (juce::Colour (0xff0d1512));
    g.fillEllipse (cx - drumR, cy - drumR, drumR * 2.0f, drumR * 2.0f);
    g.setColour (juce::Colour (kRdAccentGreen).withAlpha (0.55f));
    g.drawEllipse (cx - drumR, cy - drumR, drumR * 2.0f, drumR * 2.0f, 1.8f);
    g.setColour (juce::Colour (kRdRim));
    g.drawEllipse (cx - drumR * 0.68f, cy - drumR * 0.68f, drumR * 1.36f, drumR * 1.36f, 1.0f);

    for (int tick = 0; tick < 24; ++tick)
    {
        const float a = -halfPi + (static_cast<float> (tick) / 24.0f) * twoPi;
        const float r0 = (tick % 6 == 0) ? (drumR - 6.0f) : (drumR - 3.5f);
        g.setColour (juce::Colour (kRdAccentGreen).withAlpha (tick % 6 == 0 ? 0.6f : 0.25f));
        g.drawLine (cx + std::cos (a) * r0, cy + std::sin (a) * r0,
                    cx + std::cos (a) * drumR, cy + std::sin (a) * drumR, 1.0f);
    }

    // Phosphor playhead sweep arc + needle
    const float playAng = -halfPi + playheadPhase * twoPi;
    juce::Path sweepArc;
    sweepArc.addCentredArc (cx, cy, drumR - 8.0f, drumR - 8.0f, 0.0f, playAng - 0.55f + halfPi, playAng + halfPi, true);
    g.setColour (juce::Colour (kRdAccentGreen).withAlpha (0.28f));
    g.strokePath (sweepArc, juce::PathStrokeType (4.0f));

    g.setColour (juce::Colour (kRdAccentGreen));
    g.drawLine (cx, cy, cx + std::cos (playAng) * (drumR - 4.0f), cy + std::sin (playAng) * (drumR - 4.0f), 2.0f);
    g.fillEllipse (cx - 3.5f, cy - 3.5f, 7.0f, 7.0f);

    // Center loop period readout + feedback indicator inside drum
    g.setFont (juce::FontOptions ("Google Sans", 9.5f, juce::Font::bold));
    g.setColour (juce::Colour (kRdAccentGreen));
    g.drawText (formatMsShort (maxDelayMs),
                juce::Rectangle<float> (cx - drumR * 0.65f, cy + 5.0f, drumR * 1.3f, 13.0f),
                juce::Justification::centred, false);
    g.setFont (juce::FontOptions ("Google Sans", 8.5f, juce::Font::plain));
    g.setColour (juce::Colour (kRdTextMuted));
    g.drawText ("FB " + juce::String (juce::roundToInt (feedbackPct)) + "%",
                juce::Rectangle<float> (cx - drumR * 0.65f, cy + 17.0f, drumR * 1.3f, 11.0f),
                juce::Justification::centred, false);

    // 3. Connectors (Drum -> Parallel Taps, Tap N-1 -> Serial Tap N, and Chain Tails -> OUTPUT)
    const juce::Point<float> outCollectPt (outRect.getX() - 16.0f, cy);
    g.setColour (juce::Colour (kRdNodeBg));
    g.fillEllipse (outCollectPt.x - 7.5f, outCollectPt.y - 7.5f, 15.0f, 15.0f);
    g.setColour (juce::Colour (kRdAccentGreen));
    g.drawEllipse (outCollectPt.x - 7.5f, outCollectPt.y - 7.5f, 15.0f, 15.0f, 1.3f);
    g.setFont (juce::FontOptions ("Google Sans", 10.0f, juce::Font::bold));
    g.drawText ("+", juce::Rectangle<float> (outCollectPt.x - 7.5f, outCollectPt.y - 8.0f, 15.0f, 15.0f), juce::Justification::centred, false);

    // Subtle summing wires from chain ends to (+) OUTPUT collector first (behind cards)
    for (int i = 0; i < activeCount; ++i)
    {
        const bool isChainEnd = (i == activeCount - 1) || ! layout[static_cast<size_t> (i + 1)].isSerial;
        if (isChainEnd && layout[static_cast<size_t> (i)].audible)
        {
            const auto fromPt = layout[static_cast<size_t> (i)].box.getConstrainedPoint (outCollectPt);
            g.setColour (juce::Colour (kRdAccentGreen).withAlpha (0.22f));
            g.drawLine (fromPt.x, fromPt.y, outCollectPt.x - 7.5f, outCollectPt.y, 1.1f);
        }
    }

    // Primary input/serial connectors + MS pills
    for (int i = 0; i < activeCount; ++i)
    {
        const auto& info = layout[static_cast<size_t> (i)];
        const auto wireCol = info.audible ? juce::Colour (kRdAccentGreen) : juce::Colour (kRdWireDim);

        if (! info.isSerial)
        {
            // Read-head marker dot on the circular delay drum
            g.setColour (wireCol);
            g.fillEllipse (info.drumAnchor.x - 3.5f, info.drumAnchor.y - 3.5f, 7.0f, 7.0f);
        }

        const float angle = std::atan2 (info.connEnd.y - info.connStart.y, info.connEnd.x - info.connStart.x);
        g.setColour (wireCol.withAlpha (info.audible ? 0.9f : 0.45f));
        g.drawLine (info.connStart.x, info.connStart.y,
                    info.connEnd.x - std::cos (angle) * 3.0f,
                    info.connEnd.y - std::sin (angle) * 3.0f,
                    info.isSerial ? 2.0f : 1.5f);
        drawArrowHead (g, info.connEnd, angle, 5.8f, 3.3f, wireCol);

        const auto midPt = info.connStart + (info.connEnd - info.connStart) * 0.52f;
        drawTimePillOnConnector (g, midPt, formatMsShort (info.delayMs), info.audible);
    }

    // 4. Tap cards on top of wires
    for (int i = 0; i < activeCount; ++i)
    {
        const auto& info = layout[static_cast<size_t> (i)];
        const auto custom = proc.getTapCustomName (i);
        const auto plug = proc.getSlot (i).getPluginName();
        const auto title = custom.isNotEmpty() ? custom : (plug.isNotEmpty() ? plug : ("Tap " + juce::String (i + 1).paddedLeft ('0', 2)));

        drawTapBlockCard (g, info.box, i, title, info.gainLinear, info.isSerial,
                          info.audible, info.muted, info.soloed, info.hasPlugin,
                          (hoveredTap == i || activeTap == i));
    }
}

void RoutingDiagram::resized()
{
    repaint();
}

void RoutingDiagram::mouseMove (const juce::MouseEvent& e)
{
    const int hit = hitTestTapNode (e.position);
    if (hit != hoveredTap)
    {
        hoveredTap = hit;
        repaint();
    }
}

void RoutingDiagram::mouseExit (const juce::MouseEvent&)
{
    if (hoveredTap != -1)
    {
        hoveredTap = -1;
        repaint();
    }
}

void RoutingDiagram::mouseDown (const juce::MouseEvent& e)
{
    endActiveGesture();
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
        if (e.position.getDistanceSquaredFrom (mouseDownPos) < 16.0f) // 4px threshold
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
    const bool wasDragged = dragThresholdMet;
    const int releasedTap = activeTap;

    endActiveGesture();
    activeTap = -1;
    dragThresholdMet = false;

    // Single click (no drag, single click count) on Taps 2..16 toggles Parallel <-> Serial
    if (! wasDragged && e.getNumberOfClicks() == 1 && releasedTap > 0 && releasedTap < proc.getActiveTapCount())
    {
        if (hitTestTapNode (e.position) == releasedTap)
        {
            const bool currentlySerial = proc.getTapSerialBlend (releasedTap) >= 0.5f;
            proc.setTapSerialBlendParam (releasedTap, currentlySerial ? 0.0f : 1.0f);
        }
    }

    repaint();
}

void RoutingDiagram::mouseDoubleClick (const juce::MouseEvent& e)
{
    const int hit = hitTestTapNode (e.position);
    if (hit >= 0 && onOpenTapGui != nullptr)
        onOpenTapGui (hit);
}
