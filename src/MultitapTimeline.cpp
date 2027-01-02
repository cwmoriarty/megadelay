#include "MultitapTimeline.h"
#include "EditorUiHelpers.h"
#include <cmath>

namespace
{
constexpr juce::uint32 kTlVfdScreen   = 0xff080c0a;
constexpr juce::uint32 kTlVfdRim      = 0xff2b332f;
constexpr juce::uint32 kTlControl     = 0xff1d2421;
constexpr juce::uint32 kTlBorder      = 0x3074c69d;
constexpr juce::uint32 kTlGridLine    = 0x2074c69d;
constexpr juce::uint32 kTlTextPrimary = 0xffe6e8eb;
constexpr juce::uint32 kTlTextSecond  = 0xff9aa0a6;
constexpr juce::uint32 kTlTextMuted   = 0xff5a7a6a;
constexpr juce::uint32 kTlAccentGreen = 0xff74c69d;
constexpr juce::uint32 kTlAccentInk   = 0xff0c1f17;

juce::String tapId (int tapIndex, const char* suffix)
{
    return "tap" + juce::String (tapIndex) + suffix;
}

class TimelineInlineEditor : public juce::TextEditor
{
public:
    TimelineInlineEditor() : juce::TextEditor ("TimelineTapNameEditor") {}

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

MultitapTimeline::MultitapTimeline (MegaDelayProcessor& processor)
    : proc (processor)
{
    setOpaque (true);
    auto& apvts = proc.getAPVTS();
    rawFreeze   = apvts.getRawParameterValue ("freeze");
    rawFeedback = apvts.getRawParameterValue ("feedback");
    for (int i = 0; i < kNumTaps; ++i)
    {
        auto& tr = tapRaw[static_cast<size_t> (i)];
        tr.pan     = apvts.getRawParameterValue (tapId (i, "pan"));
        tr.mute    = apvts.getRawParameterValue (tapId (i, "mute"));
        tr.solo    = apvts.getRawParameterValue (tapId (i, "solo"));
        tr.attack  = apvts.getRawParameterValue (tapId (i, "attack"));
        tr.disp    = apvts.getRawParameterValue (tapId (i, "disp"));
        tr.reverse = apvts.getRawParameterValue (tapId (i, "reverse"));
        tr.pitch   = apvts.getRawParameterValue (tapId (i, "pitch"));
        tr.subdiv  = apvts.getRawParameterValue (tapId (i, "subdiv"));
    }
}

MultitapTimeline::~MultitapTimeline()
{
    cancelNameEdit();
    endActiveGestures();
}

void MultitapTimeline::updateNameEditorBounds()
{
    if (nameEditor == nullptr || editingTap < 0 || editingTap >= proc.getActiveTapCount())
        return;

    const auto pos = getTapHandlePosition (editingTap);
    const auto safeArea = getLocalBounds().reduced (6);
    const juce::Rectangle<int> raw (juce::roundToInt (pos.x - 52.0f),
                                    juce::roundToInt (pos.y - 26.0f),
                                    104,
                                    18);
    nameEditor->setBounds (raw.constrainedWithin (safeArea));
}

void MultitapTimeline::beginNameEdit (int tapIndex)
{
    if (tapIndex < 0 || tapIndex >= proc.getActiveTapCount())
        return;

    commitNameEdit();
    editingTap = tapIndex;
    editingOriginalName = proc.getTapCustomName (tapIndex);
    editingStartMs = juce::Time::getMillisecondCounter();

    auto ed = std::make_unique<TimelineInlineEditor>();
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
    ed->setColour (juce::TextEditor::textColourId, juce::Colour (kTlAccentGreen));
    ed->setColour (juce::TextEditor::highlightColourId, juce::Colour (0x4474c69d));
    ed->setColour (juce::TextEditor::highlightedTextColourId, juce::Colour (0xffffffff));
    ed->setColour (juce::TextEditor::outlineColourId, juce::Colour (kTlAccentGreen));
    ed->setColour (juce::TextEditor::focusedOutlineColourId, juce::Colour (0xff8fd4b2));
    ed->setTextToShowWhenEmpty ("Tap " + juce::String (tapIndex + 1).paddedLeft ('0', 2),
                                juce::Colour (kTlTextMuted));
    ed->setText (editingOriginalName, false);
    ed->selectAll();

    juce::Component::SafePointer<MultitapTimeline> safeThis (this);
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

void MultitapTimeline::commitNameEdit()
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

void MultitapTimeline::cancelNameEdit()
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

void MultitapTimeline::resized()
{
    updateNameEditorBounds();
    repaint();
}

void MultitapTimeline::endActiveGestures() noexcept
{
    if (activeGainGestureParam != nullptr)
    {
        activeGainGestureParam->endChangeGesture();
        activeGainGestureParam = nullptr;
    }
    if (activeTimeGestureParam != nullptr)
    {
        activeTimeGestureParam->endChangeGesture();
        activeTimeGestureParam = nullptr;
    }
    if (activeFreeGestureParam != nullptr)
    {
        activeFreeGestureParam->endChangeGesture();
        activeFreeGestureParam = nullptr;
    }
    if (activeFreeFlagGestureParam != nullptr)
    {
        activeFreeFlagGestureParam->endChangeGesture();
        activeFreeFlagGestureParam = nullptr;
    }
    for (auto*& bp : brushGestureParams)
    {
        if (bp != nullptr)
        {
            bp->endChangeGesture();
            bp = nullptr;
        }
    }
}

void MultitapTimeline::applyCurveBrushSegment (juce::Point<float> p0, juce::Point<float> p1)
{
    const auto plot = getPlotBounds();
    if (plot.getWidth() < 8.0f || plot.getHeight() < 8.0f)
        return;

    const int active = proc.getActiveTapCount();
    const float maxMs = juce::jmax (1.0f, getAxisMaxMs());
    auto& apvts = proc.getAPVTS();

    float taperAmt = 0.0f;
    if (const auto* taperRaw = apvts.getRawParameterValue ("taper"))
        taperAmt = taperRaw->load (std::memory_order_relaxed);
    int accCurve = 0;
    if (const auto* accRaw = apvts.getRawParameterValue ("accentCurve"))
        accCurve = juce::roundToInt (accRaw->load (std::memory_order_relaxed));
    float accDepth = 0.5f;
    if (const auto* accDRaw = apvts.getRawParameterValue ("accentDepth"))
        accDepth = accDRaw->load (std::memory_order_relaxed);

    const float xLo = juce::jmin (p0.x, p1.x) - 10.0f;
    const float xHi = juce::jmax (p0.x, p1.x) + 10.0f;
    const float dx = p1.x - p0.x;

    for (int i = 0; i < active; ++i)
    {
        const float tapMs = juce::jlimit (0.0f, maxMs, proc.getTapEffectiveDelayMs (i));
        const float tapX = plot.getX() + (tapMs / maxMs) * plot.getWidth();
        if (tapX < xLo || tapX > xHi)
            continue;

        const float frac = (std::abs (dx) > 1.0f) ? juce::jlimit (0.0f, 1.0f, (tapX - p0.x) / dx) : 1.0f;
        const float interpY = p0.y + (p1.y - p0.y) * frac;
        const float normY = juce::jlimit (0.0f, 1.0f, (plot.getBottom() - interpY) / plot.getHeight());

        const float taperFactor = juce::jmax (0.05f, Layer2Routing::computeTaperGain (taperAmt, i, active)
                                                     * Layer2Routing::computeAccentGain (accCurve, accDepth, i, active));
        const float rawGainTarget = juce::jlimit (0.0f, 2.0f, (normY * 2.0f) / taperFactor);

        const auto ui = static_cast<size_t> (i);
        if (brushGestureParams[ui] == nullptr)
        {
            if (auto* gp = apvts.getParameter (tapId (i, "gain")))
            {
                gp->beginChangeGesture();
                brushGestureParams[ui] = gp;
            }
        }
        if (brushGestureParams[ui] != nullptr)
            brushGestureParams[ui]->setValueNotifyingHost (brushGestureParams[ui]->convertTo0to1 (rawGainTarget));
    }
}

juce::String MultitapTimeline::getTooltip()
{
    const int idx = draggedTap >= 0 ? draggedTap : hoveredTap;
    if (idx >= 0 && idx < proc.getActiveTapCount())
        return "Hold Shift to quantize";

    return "Drag taps freely";
}

bool MultitapTimeline::advanceMeters (float deltaSeconds) noexcept
{
    const int active = proc.getActiveTapCount();
    bool anySolo = false;
    for (int i = 0; i < active; ++i)
    {
        if (const auto* s = tapRaw[static_cast<size_t> (i)].solo)
        {
            if (s->load (std::memory_order_relaxed) > 0.5f)
            {
                anySolo = true;
                break;
            }
        }
    }

    const float dt = juce::jmax (0.001f, deltaSeconds);
    const float vuDecay = std::exp (-dt * 8.5f);
    const float holdDecay = std::exp (-dt * 2.4f);

    bool anyLit = false;
    for (int i = 0; i < kNumTaps; ++i)
    {
        const float peak = proc.getTap (i).consumeOutputPeak();
        float targetVu = 0.0f;
        if (i < active && isTapAudible (i, anySolo) && peak > 0.002f)
        {
            const float db = juce::Decibels::gainToDecibels (peak, -45.0f);
            targetVu = juce::jlimit (0.0f, 1.0f, (db + 45.0f) / 45.0f);
        }

        auto& env = tapVuEnv[static_cast<size_t> (i)];
        env = juce::jmax (targetVu, env * vuDecay);
        if (env < 0.005f)
            env = 0.0f;

        auto& hold = tapPeakHold[static_cast<size_t> (i)];
        hold = juce::jmax (env, hold * holdDecay);
        if (hold < 0.01f)
            hold = 0.0f;

        anyLit = anyLit || env > 0.0f || hold > 0.0f;
    }

    return anyLit;
}

float MultitapTimeline::getTapVuLevel (int tapIndex) const noexcept
{
    if (tapIndex < 0 || tapIndex >= kNumTaps)
        return 0.0f;
    return tapVuEnv[static_cast<size_t> (tapIndex)];
}

float MultitapTimeline::getFeedbackVisualLevel() const noexcept
{
    if (rawFreeze != nullptr && rawFreeze->load (std::memory_order_relaxed) > 0.5f)
        return 1.0f;

    if (rawFeedback != nullptr)
        return juce::jlimit (0.0f, 1.2f, rawFeedback->load (std::memory_order_relaxed));

    return 0.0f;
}

void MultitapTimeline::refresh()
{
    repaint();
}

bool MultitapTimeline::refreshIfNeeded (bool metersMoved)
{
    const auto hash = proc.getVisualStateHash (false);
    const bool changed = hash != lastVisualHash;
    lastVisualHash = hash;

    if (! (metersMoved || changed || draggedTap >= 0))
        return false;

    repaint();
    return true;
}

juce::Rectangle<float> MultitapTimeline::getPlotBounds() const noexcept
{
    auto b = getLocalBounds().toFloat();
    return juce::Rectangle<float> (
        b.getX() + 28.0f,
        b.getY() + 16.0f,
        juce::jmax (16.0f, b.getWidth() - 52.0f),
        juce::jmax (16.0f, b.getHeight() - 38.0f));
}

float MultitapTimeline::getAxisMaxMs() const noexcept
{
    if (draggedTap >= 0 && dragLockedAxisMaxMs > 0.0f)
        return dragLockedAxisMaxMs;

    const int active = proc.getActiveTapCount();
    float maxTapMs = 0.0f;
    for (int i = 0; i < active; ++i)
        maxTapMs = juce::jmax (maxTapMs, proc.getTapEffectiveDelayMs (i));

    return juce::jmax (1.0f, maxTapMs * 1.05f);
}

float MultitapTimeline::getTapGain (int tapIndex) const noexcept
{
    return proc.getTapTaperedGain (tapIndex);
}

float MultitapTimeline::getTapPan (int tapIndex) const noexcept
{
    if (tapIndex >= 0 && tapIndex < kNumTaps)
        if (const auto* raw = tapRaw[static_cast<size_t> (tapIndex)].pan)
            return juce::jlimit (-1.0f, 1.0f, raw->load (std::memory_order_relaxed));
    return 0.0f;
}

bool MultitapTimeline::isTapAudible (int tapIndex, bool anySolo) const noexcept
{
    if (tapIndex < 0 || tapIndex >= kNumTaps)
        return false;
    const auto& tr = tapRaw[static_cast<size_t> (tapIndex)];
    const bool muted = tr.mute != nullptr && tr.mute->load (std::memory_order_relaxed) > 0.5f;
    const bool soloed = tr.solo != nullptr && tr.solo->load (std::memory_order_relaxed) > 0.5f;
    const bool sleeping = proc.getTap (tapIndex).isSleeping();
    return ! muted && (! anySolo || soloed) && ! sleeping;
}

juce::Point<float> MultitapTimeline::getTapHandlePosition (int tapIndex) const noexcept
{
    const auto plot = getPlotBounds();
    const float maxMs = juce::jmax (1.0f, getAxisMaxMs());
    const float delayMs = juce::jlimit (0.0f, maxMs, proc.getTapEffectiveDelayMs (tapIndex));
    const float normX = delayMs / maxMs;
    const float normY = juce::jlimit (0.0f, 1.0f, getTapGain (tapIndex) * 0.5f);

    const float x = plot.getX() + normX * plot.getWidth();
    const float y = plot.getBottom() - normY * plot.getHeight();
    return { x, y };
}

int MultitapTimeline::hitTestTapHandle (juce::Point<float> pt) const noexcept
{
    const int active = proc.getActiveTapCount();
    const auto plot = getPlotBounds();
    const float maxMs = juce::jmax (1.0f, getAxisMaxMs());
    int bestIdx = -1;
    float bestDistSq = 144.0f; // 12px radius

    for (int i = active - 1; i >= 0; --i)
    {
        const float delayMs = juce::jlimit (0.0f, maxMs, proc.getTapEffectiveDelayMs (i));
        const float normX = delayMs / maxMs;
        const float normY = juce::jlimit (0.0f, 1.0f, getTapGain (i) * 0.5f);
        const juce::Point<float> handle (plot.getX() + normX * plot.getWidth(),
                                         plot.getBottom() - normY * plot.getHeight());
        const float dSq = handle.getDistanceSquaredFrom (pt);
        if (dSq <= bestDistSq)
        {
            bestDistSq = dSq;
            bestIdx = i;
        }
    }
    return bestIdx;
}

void MultitapTimeline::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colour (kBgWindow));
    const auto bounds = getLocalBounds().toFloat();

    // Recessed 80s Japanese VFD / oscilloscope bezel + dark green-black display glass
    g.setColour (juce::Colour (kChassisSeam));
    g.fillRoundedRectangle (bounds, 2.0f);
    g.setColour (juce::Colour (kBgSurface));
    g.fillRoundedRectangle (bounds.reduced (1.0f), 1.5f);

    const auto glass = bounds.reduced (3.0f);
    g.setColour (juce::Colour (kTlVfdScreen));
    g.fillRoundedRectangle (glass, 1.5f);
    g.setColour (juce::Colour (0x66000000));
    g.drawHorizontalLine (juce::roundToInt (glass.getY() + 1.0f), glass.getX() + 1.0f, glass.getRight() - 1.0f);
    g.setColour (juce::Colour (kTlVfdRim));
    g.drawRoundedRectangle (glass.reduced (0.5f), 1.5f, 1.0f);

    const auto plot = getPlotBounds();
    const int active = proc.getActiveTapCount();

    bool anySolo = false;
    for (int i = 0; i < active; ++i)
    {
        if (const auto* s = tapRaw[static_cast<size_t> (i)].solo)
        {
            if (s->load (std::memory_order_relaxed) > 0.5f)
            {
                anySolo = true;
                break;
            }
        }
    }

    // Precompute per-tap geometry and visibility once per frame (O(N) instead of O(N^3))
    std::array<float, kNumTaps> delayMsArr {};
    std::array<float, kNumTaps> gainArr {};
    std::array<float, kNumTaps> panArr {};
    std::array<bool, kNumTaps> audibleArr {};
    std::array<juce::Point<float>, kNumTaps> handlePos {};

    float maxTapMs = 0.0f;
    for (int i = 0; i < active; ++i)
    {
        const auto ui = static_cast<size_t> (i);
        delayMsArr[ui] = proc.getTapEffectiveDelayMs (i);
        gainArr[ui]    = getTapGain (i);
        panArr[ui]     = getTapPan (i);
        audibleArr[ui] = isTapAudible (i, anySolo);
        maxTapMs       = juce::jmax (maxTapMs, delayMsArr[ui]);
    }
    const float maxMs = (draggedTap >= 0 && dragLockedAxisMaxMs > 0.0f)
                            ? dragLockedAxisMaxMs
                            : juce::jmax (1.0f, maxTapMs * 1.05f);
    for (int i = 0; i < active; ++i)
    {
        const auto ui = static_cast<size_t> (i);
        const float normX = juce::jlimit (0.0f, maxMs, delayMsArr[ui]) / maxMs;
        const float normY = juce::jlimit (0.0f, 1.0f, gainArr[ui] * 0.5f);
        handlePos[ui] = { plot.getX() + normX * plot.getWidth(),
                          plot.getBottom() - normY * plot.getHeight() };
    }

    // Phosphor graticule baseline + 0 DB unity line + minor horizontal divisions
    g.setColour (juce::Colour (kTlBorder));
    g.drawHorizontalLine (juce::roundToInt (plot.getBottom()), plot.getX(), plot.getRight());
    const float unityY = plot.getBottom() - 0.5f * plot.getHeight();
    for (float dx = plot.getX(); dx < plot.getRight() - 2.0f; dx += 6.0f)
        g.fillRect (dx, std::round (unityY), 3.0f, 1.0f);

    g.setFont (juce::FontOptions (juce::Font::getDefaultSansSerifFontName(), 9.0f, juce::Font::bold));
    g.setColour (juce::Colour (kTlTextMuted));
    g.drawText ("0DB",
                juce::Rectangle<float> (glass.getX() + 2.0f, unityY - 6.0f, 23.0f, 12.0f),
                juce::Justification::centredRight,
                false);

    g.setFont (juce::FontOptions (juce::Font::getDefaultSansSerifFontName(), 10.0f, juce::Font::plain));
    constexpr int kNumTicks = 4;
    for (int t = 0; t <= kNumTicks; ++t)
    {
        const float frac = static_cast<float> (t) / static_cast<float> (kNumTicks);
        const float x = plot.getX() + frac * plot.getWidth();
        g.setColour (juce::Colour (kTlGridLine));
        g.drawVerticalLine (juce::roundToInt (x), plot.getY(), plot.getBottom());
        g.setColour (juce::Colour (kTlBorder));
        g.drawVerticalLine (juce::roundToInt (x), plot.getBottom() - 3.0f, plot.getBottom() + 2.0f);

        const float tickValMs = frac * maxMs;
        const int tickMs = juce::roundToInt (tickValMs);
        juce::String label;
        if (t == 0)
            label = "0 MS";
        else if (maxMs < 20.0f)
            label = juce::String (tickValMs, 1) + " MS";
        else if (tickMs >= 1000 && tickMs % 100 == 0)
            label = juce::String (static_cast<float> (tickMs) * 0.001f, 1) + " S";
        else
            label = juce::String (tickMs) + " MS";

        g.setColour (juce::Colour (kTlTextMuted));
        g.drawText (label,
                    juce::Rectangle<float> (x - 28.0f, plot.getBottom() + 3.0f, 56.0f, 13.0f),
                    juce::Justification::centred,
                    false);
    }

    // Live scrolling phosphor input flux ribbon along the bottom of the timeline glass
    {
        float fluxBins[MegaDelayProcessor::kTapeVisBins] {};
        proc.copyTapeSignalHistory (fluxBins, MegaDelayProcessor::kTapeVisBins);
        float maxFlux = 0.0f;
        for (float v : fluxBins)
            maxFlux = juce::jmax (maxFlux, v);

        if (maxFlux > 0.008f)
        {
            const float maxH = juce::jmin (22.0f, plot.getHeight() * 0.28f);
            const float baseY = plot.getBottom() - 0.5f;
            juce::Path fluxFill;
            juce::Path fluxTop;
            fluxFill.startNewSubPath (plot.getX(), baseY);
            for (int b = 0; b < MegaDelayProcessor::kTapeVisBins; ++b)
            {
                const float frac = static_cast<float> (b) / static_cast<float> (MegaDelayProcessor::kTapeVisBins - 1);
                const float bx = plot.getX() + frac * plot.getWidth();
                const float amp = std::sqrt (juce::jlimit (0.0f, 1.0f, fluxBins[b]));
                const float by = baseY - amp * maxH;
                fluxFill.lineTo (bx, by);
                if (b == 0) fluxTop.startNewSubPath (bx, by);
                else        fluxTop.lineTo (bx, by);
            }
            fluxFill.lineTo (plot.getRight(), baseY);
            fluxFill.closeSubPath();
            g.setColour (juce::Colour (kTlAccentGreen).withAlpha (0.10f));
            g.fillPath (fluxFill);
            g.setColour (juce::Colour (kTlAccentGreen).withAlpha (0.34f));
            g.strokePath (fluxTop, juce::PathStrokeType (1.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }
    }

    // Faint Feedback Percent visualization behind all taps (recirculation decay envelope + ghost repeat trails)
    const float fbAmt = getFeedbackVisualLevel();
    if (fbAmt > 0.005f)
    {
        const bool fbAll = proc.isFeedbackAllTaps();
        int lastAudible = -1;
        int audibleCount = 0;
        float sumAudibleNormY = 0.0f;
        for (int i = 0; i < active; ++i)
        {
            const auto ui = static_cast<size_t> (i);
            if (audibleArr[ui])
            {
                lastAudible = i;
                ++audibleCount;
                sumAudibleNormY += juce::jlimit (0.0f, 1.0f, gainArr[ui] * 0.5f);
            }
        }

        if (audibleCount > 0)
        {
            const float overUnity = juce::jlimit (0.0f, 1.0f, (fbAmt - 1.0f) * 5.0f);
            const auto fbTint = juce::Colour (kTlAccentGreen).interpolatedWith (juce::Colour (0xffe5a93c), overUnity * 0.45f);

            const float lastNormY = (lastAudible >= 0) ? juce::jlimit (0.0f, 1.0f, gainArr[static_cast<size_t> (lastAudible)] * 0.5f) : 0.375f;
            const float avgNormY = sumAudibleNormY / static_cast<float> (audibleCount);
            const float densityBoost = fbAll ? juce::jmin (1.35f, 1.0f + 0.08f * static_cast<float> (audibleCount - 1)) : 1.0f;
            const float seedNormY = juce::jlimit (0.05f, 0.90f, (fbAll ? avgNormY : lastNormY) * juce::jmin (1.12f, fbAmt) * densityBoost);

            // 1. Subtle background recirculation decay wash across plot
            juce::Path fbWash;
            juce::Path fbHorizon;
            constexpr int kCurveSteps = 28;
            const float baseBot = plot.getBottom() - 0.5f;
            const float clampedFb = juce::jlimit (0.03f, 0.992f, fbAmt);
            const float decayLambda = (fbAmt < 1.0f) ? (-std::log (clampedFb) * (fbAll ? 1.15f : 1.65f)) : 0.0f;

            fbWash.startNewSubPath (plot.getX(), baseBot);
            for (int st = 0; st <= kCurveSteps; ++st)
            {
                const float t = static_cast<float> (st) / static_cast<float> (kCurveSteps);
                const float x = plot.getX() + t * plot.getWidth();
                const float envFactor = (fbAmt < 1.0f)
                                            ? std::exp (-decayLambda * t)
                                            : juce::jmin (1.25f, 1.0f + (fbAmt - 1.0f) * 0.55f * t);
                const float hNorm = juce::jlimit (0.0f, 0.88f, seedNormY * envFactor);
                const float y = baseBot - hNorm * plot.getHeight();
                fbWash.lineTo (x, y);
                if (st == 0) fbHorizon.startNewSubPath (x, y);
                else         fbHorizon.lineTo (x, y);
            }
            fbWash.lineTo (plot.getRight(), baseBot);
            fbWash.closeSubPath();

            const float fillAlpha = 0.030f + 0.060f * juce::jmin (1.0f, fbAmt) + 0.020f * overUnity;
            g.setColour (fbTint.withAlpha (fillAlpha));
            g.fillPath (fbWash);

            const float lineAlpha = 0.10f + 0.14f * juce::jmin (1.0f, fbAmt) + 0.05f * overUnity;
            g.setColour (fbTint.withAlpha (lineAlpha));
            g.strokePath (fbHorizon, juce::PathStrokeType (1.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

            // 2. Faint multi-pass ghost repeat stems trailing behind each audible tap
            const int maxPasses = fbAmt >= 0.75f ? 5 : (fbAmt >= 0.35f ? 4 : 3);
            for (int i = 0; i < active; ++i)
            {
                const auto ui = static_cast<size_t> (i);
                if (! audibleArr[ui])
                    continue;

                const auto pos = handlePos[ui];
                const float tapNormY = juce::jlimit (0.0f, 1.0f, gainArr[ui] * 0.5f);
                if (tapNormY <= 0.01f)
                    continue;

                for (int pass = 1; pass <= maxPasses; ++pass)
                {
                    const float gainPow = std::pow (juce::jmin (1.04f, fbAmt), static_cast<float> (pass));
                    const float ghostNorm = juce::jlimit (0.0f, 0.92f, tapNormY * gainPow);
                    if (ghostNorm < 0.025f)
                        break;

                    const float gx = pos.x + static_cast<float> (pass) * 4.2f;
                    if (gx > plot.getRight() - 1.5f)
                        break;

                    const float gyTop = plot.getBottom() - ghostNorm * plot.getHeight();
                    const float passFade = std::pow (0.68f, static_cast<float> (pass - 1));
                    const float ghostAlpha = (0.09f + 0.14f * juce::jmin (1.0f, fbAmt)) * passFade;
                    g.setColour (fbTint.withAlpha (ghostAlpha));
                    for (float sy = plot.getBottom() - 2.5f; sy > gyTop + 2.0f; sy -= 3.5f)
                        g.fillRect (gx - 0.8f, sy, 1.6f, 1.8f);
                }
            }

            // 3. In FB All mode, faint secondary sum reflections (d_i + d_j) between taps
            if (fbAll && active >= 2)
            {
                for (int i = 0; i < active; ++i)
                {
                    const auto ui = static_cast<size_t> (i);
                    if (! audibleArr[ui])
                        continue;
                    const float di = delayMsArr[ui];
                    const float gi = juce::jlimit (0.0f, 1.0f, gainArr[ui] * 0.5f);
                    if (di <= 0.5f || gi <= 0.02f)
                        continue;

                    for (int j = i; j < active; ++j)
                    {
                        const auto uj = static_cast<size_t> (j);
                        if (! audibleArr[uj])
                            continue;
                        const float sumMs = di + delayMsArr[uj];
                        if (sumMs <= 0.5f || sumMs >= maxMs * 0.99f)
                            continue;

                        const float gj = juce::jlimit (0.0f, 1.0f, gainArr[uj] * 0.5f);
                        const float echoNorm = juce::jlimit (0.0f, 0.85f, std::sqrt (gi * gj) * juce::jmin (1.0f, fbAmt) * 0.85f);
                        if (echoNorm < 0.03f)
                            continue;

                        const float ex = plot.getX() + (sumMs / maxMs) * plot.getWidth();
                        const float eyTop = plot.getBottom() - echoNorm * plot.getHeight();
                        g.setColour (fbTint.withAlpha (0.06f + 0.09f * juce::jmin (1.0f, fbAmt)));
                        g.drawVerticalLine (juce::roundToInt (ex), eyTop, plot.getBottom() - 1.5f);
                    }
                }
            }
        }
    }

    // Serial cascade connectors (Tap i-1 -> Tap i)
    for (int i = 1; i < active; ++i)
    {
        const float sb = proc.getTapSerialBlend (i);
        if (sb >= 0.5f)
        {
            const auto prevPt = handlePos[static_cast<size_t> (i - 1)];
            const auto currPt = handlePos[static_cast<size_t> (i)];
            g.setColour (juce::Colour (kTlAccentGreen).withAlpha (0.48f));
            g.drawLine (prevPt.x, prevPt.y, currPt.x, currPt.y, 1.25f);

            const auto mid = (prevPt + currPt) * 0.5f;
            const float angle = std::atan2 (currPt.y - prevPt.y, currPt.x - prevPt.x);
            juce::Path arrow;
            arrow.addTriangle ({ 4.2f, 0.0f }, { -3.0f, -2.8f }, { -3.0f, 2.8f });
            arrow.applyTransform (juce::AffineTransform::rotation (angle).translated (mid.x, mid.y));
            g.fillPath (arrow);
        }
    }

    // Segmented VFD bar-graph stems, voicing ramps, pan crossbars, square VFD block handles, and plugin indicators
    for (int i = 0; i < active; ++i)
    {
        const auto ui = static_cast<size_t> (i);
        const auto pos = handlePos[ui];
        const bool audible = audibleArr[ui];
        const auto stemCol = audible ? juce::Colour (kTlAccentGreen) : juce::Colour (kTlTextMuted);

        const auto& tr = tapRaw[ui];
        const float atkAmt = (tr.attack != nullptr) ? juce::jlimit (0.0f, 1.0f, tr.attack->load (std::memory_order_relaxed)) : 0.0f;
        const float dispAmt = (tr.disp != nullptr) ? juce::jlimit (0.0f, 1.0f, tr.disp->load (std::memory_order_relaxed)) : 0.0f;
        const bool revOn = (tr.reverse != nullptr) && (tr.reverse->load (std::memory_order_relaxed) > 0.5f);

        int pitchSemi = 0;
        if (tr.pitch != nullptr)
        {
            const int pIdx = juce::jlimit (0, kNumPitchChoices - 1, juce::roundToInt (tr.pitch->load (std::memory_order_relaxed)));
            pitchSemi = kPitchSemitoneTable[static_cast<size_t> (pIdx)];
        }

        const float stemTopY = juce::jmin (plot.getBottom() - 2.0f, pos.y + 7.5f);
        const float baseBotY = plot.getBottom() - 1.0f;

        // Playhead Attack swell: leading concave fade-in ramp before the tap stem
        if (atkAmt > 0.01f && baseBotY > stemTopY + 2.0f)
        {
            const float rampW = 7.0f + atkAmt * 26.0f;
            const float x0 = juce::jmax (plot.getX(), pos.x - rampW);
            const float x1 = pos.x - 1.5f;
            if (x1 > x0 + 1.5f)
            {
                juce::Path atkFill;
                atkFill.startNewSubPath (x0, baseBotY);
                atkFill.quadraticTo (x0 + (x1 - x0) * 0.58f, baseBotY - (baseBotY - stemTopY) * 0.18f, x1, stemTopY);
                atkFill.lineTo (x1, baseBotY);
                atkFill.closeSubPath();
                g.setColour (stemCol.withAlpha (audible ? 0.22f : 0.09f));
                g.fillPath (atkFill);

                juce::Path atkEdge;
                atkEdge.startNewSubPath (x0, baseBotY);
                atkEdge.quadraticTo (x0 + (x1 - x0) * 0.58f, baseBotY - (baseBotY - stemTopY) * 0.18f, x1, stemTopY);
                g.setColour (stemCol.withAlpha (audible ? 0.78f : 0.32f));
                g.strokePath (atkEdge, juce::PathStrokeType (1.35f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            }
        }

        // Playhead Dispersion: trailing all-pass smear ramp with diffused echo ticks after the tap stem
        if (dispAmt > 0.01f && baseBotY > stemTopY + 2.0f)
        {
            const float rampW = 7.0f + dispAmt * 28.0f;
            const float x0 = pos.x + 1.5f;
            const float x1 = juce::jmin (plot.getRight(), pos.x + rampW);
            if (x1 > x0 + 1.5f)
            {
                juce::Path dispFill;
                dispFill.startNewSubPath (x0, stemTopY);
                dispFill.quadraticTo (x0 + (x1 - x0) * 0.42f, stemTopY + (baseBotY - stemTopY) * 0.58f, x1, baseBotY);
                dispFill.lineTo (x0, baseBotY);
                dispFill.closeSubPath();
                g.setColour (stemCol.withAlpha (audible ? 0.17f : 0.07f));
                g.fillPath (dispFill);

                for (int r = 1; r <= 3; ++r)
                {
                    const float frac = static_cast<float> (r) * 0.25f;
                    const float rx = x0 + (x1 - x0) * frac;
                    const float ry = stemTopY + (baseBotY - stemTopY) * std::sqrt (frac);
                    g.setColour (stemCol.withAlpha ((audible ? 0.42f : 0.18f) * (1.0f - frac * 0.55f)));
                    g.drawVerticalLine (juce::roundToInt (rx), ry, baseBotY);
                }

                juce::Path dispEdge;
                dispEdge.startNewSubPath (x0, stemTopY);
                dispEdge.quadraticTo (x0 + (x1 - x0) * 0.42f, stemTopY + (baseBotY - stemTopY) * 0.58f, x1, baseBotY);
                g.setColour (stemCol.withAlpha (audible ? 0.65f : 0.28f));
                g.strokePath (dispEdge, juce::PathStrokeType (1.2f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            }
        }

        // Segmented VFD vertical column
        g.setColour (stemCol.withAlpha (audible ? 0.85f : 0.4f));
        for (float sy = plot.getBottom() - 2.5f; sy > pos.y + 7.5f; sy -= 3.5f)
            g.fillRect (pos.x - 1.5f, sy, 3.0f, 2.2f);

        // Stereo pan crossbar just below handle
        const float pan = panArr[ui];
        const float tickY = juce::jmin (plot.getBottom() - 2.0f, pos.y + 10.0f);
        g.drawLine (pos.x, tickY, pos.x + pan * 8.0f, tickY, 1.6f);

        // Small segmented output VU meter beside each vertical tap bar
        float minRightDist = 999.0f;
        for (int j = 0; j < active; ++j)
        {
            if (j == i)
                continue;
            const float dx = handlePos[static_cast<size_t> (j)].x - pos.x;
            if (dx > 0.0f && dx < minRightDist)
                minRightDist = dx;
        }

        const float vuW = 4.6f;
        const float vuH = juce::jmin (34.0f, plot.getHeight() * 0.56f);
        const float vuX = (minRightDist >= 18.0f) ? (pos.x + 10.5f) : (pos.x + 2.5f);
        const float vuBot = plot.getBottom() - 1.5f;
        const juce::Rectangle<float> vuWell (vuX, vuBot - vuH, vuW, vuH);

        g.setColour (juce::Colour (0xff050807));
        g.fillRoundedRectangle (vuWell, 1.0f);
        g.setColour (juce::Colour (kTlBorder).withMultipliedAlpha (audible ? 1.1f : 0.6f));
        g.drawRoundedRectangle (vuWell, 1.0f, 0.8f);

        constexpr int kVuSegs = 8;
        const float innerTop = vuWell.getY() + 1.4f;
        const float innerH = vuWell.getHeight() - 2.8f;
        const float segGap = 1.1f;
        const float segH = juce::jmax (1.6f, (innerH - segGap * static_cast<float> (kVuSegs - 1)) / static_cast<float> (kVuSegs));

        const float vuVal = audible ? tapVuEnv[static_cast<size_t> (i)] : 0.0f;
        const float holdVal = audible ? tapPeakHold[static_cast<size_t> (i)] : 0.0f;
        const int litSegs = vuVal > 0.01f ? juce::jmax (1, juce::roundToInt (vuVal * static_cast<float> (kVuSegs))) : 0;
        const int holdSeg = holdVal > 0.06f ? juce::jlimit (0, kVuSegs - 1, static_cast<int> ( std::ceil (holdVal * static_cast<float> (kVuSegs))) - 1) : -1;

        for (int s = 0; s < kVuSegs; ++s)
        {
            const float sy = vuWell.getBottom() - 1.4f - segH - static_cast<float> (s) * (segH + segGap);
            const bool isLit = (s < litSegs) || (s == holdSeg);
            const auto segCol = (s == kVuSegs - 1) ? juce::Colour (0xffde4f4f)
                              : ((s == kVuSegs - 2) ? juce::Colour (0xffe5a93c)
                                                    : juce::Colour (kTlAccentGreen));
            g.setColour (isLit ? segCol : juce::Colour (0xff101915));
            g.fillRect (vuWell.getX() + 1.0f, juce::jmax (innerTop, sy), vuWell.getWidth() - 2.0f, segH);
        }

        // Squared VFD block marker ("01".."16") — amber outline when hosted plugin is missing
        const bool isMissingPlugin = proc.getSlot (i).isMissing();
        const juce::Rectangle<float> cap (pos.x - 9.0f, pos.y - 7.5f, 18.0f, 15.0f);
        if (isMissingPlugin)
        {
            g.setColour (juce::Colour (kSoloAmber).withAlpha (0.28f));
            g.fillRoundedRectangle (cap.expanded (1.4f), 2.0f);
            g.setColour (juce::Colour (kSoloAmber));
            g.fillRoundedRectangle (cap, 1.5f);
        }
        else if (audible)
        {
            g.setColour (juce::Colour (kTlAccentGreen).withAlpha (0.2f));
            g.fillRoundedRectangle (cap.expanded (1.2f), 2.0f);
            g.setColour (juce::Colour (kTlAccentGreen));
            g.fillRoundedRectangle (cap, 1.5f);
        }
        else
        {
            g.setColour (juce::Colour (kTlControl));
            g.fillRoundedRectangle (cap, 1.5f);
            g.setColour (juce::Colour (kTlBorder));
            g.drawRoundedRectangle (cap.reduced (0.5f), 1.5f, 1.0f);
        }

        g.setFont (juce::FontOptions (juce::Font::getDefaultSansSerifFontName(), 10.0f, juce::Font::bold));
        g.setColour (audible ? juce::Colour (kTlAccentInk) : juce::Colour (kTlTextSecond));
        g.drawText (juce::String (i + 1).paddedLeft ('0', 2), cap, juce::Justification::centred, false);

        // Compact stereo pan micro-bar directly under cap when panned (shows L/R field at a glance)
        const float tapPan = panArr[ui];
        if (std::abs (tapPan) > 0.03f && cap.getBottom() + 4.5f < plot.getBottom())
        {
            const float panY = cap.getBottom() + 2.2f;
            const float halfBar = 8.0f;
            g.setColour (juce::Colour (kTlBorder).withAlpha (0.75f));
            g.fillRect (pos.x - halfBar, panY, halfBar * 2.0f, 1.5f);
            const float fillW = std::abs (tapPan) * halfBar;
            const float fillX = (tapPan < 0.0f) ? (pos.x - fillW) : pos.x;
            g.setColour (audible ? juce::Colour (kTlAccentGreen).withAlpha (0.85f) : juce::Colour (kTlTextMuted));
            g.fillRect (fillX, panY - 0.3f, fillW, 2.1f);
        }

        // Reverse playhead indicator chevron ("◀") next to cap
        if (revOn)
        {
            juce::Path revTri;
            const float rx = cap.getX() - 2.2f;
            revTri.addTriangle ({ rx - 4.4f, pos.y }, { rx, pos.y - 3.0f }, { rx, pos.y + 3.0f });
            g.setColour (audible ? juce::Colour (0xffe5a93c) : juce::Colour (kTlTextMuted));
            g.fillPath (revTri);
        }

        const bool hasPlug = proc.getSlot (i).hasInstance();
        if (hasPlug)
        {
            g.setColour (juce::Colour (kTlTextPrimary));
            g.fillRect (pos.x - 3.5f, pos.y - 11.5f, 7.0f, 2.5f);
        }

        // Semitone pitch shift tag above cap ("+12", "+7", "-12", etc.)
        if (pitchSemi != 0)
        {
            const juce::String pStr = (pitchSemi > 0 ? "+" : "") + juce::String (pitchSemi);
            const float tagTop = hasPlug ? (pos.y - 22.5f) : (pos.y - 19.0f);
            g.setFont (juce::FontOptions (juce::Font::getDefaultSansSerifFontName(), 8.5f, juce::Font::bold));
            g.setColour (audible ? juce::Colour (kTlAccentGreen) : juce::Colour (kTlTextMuted));
            g.drawText (pStr,
                        juce::Rectangle<float> (pos.x - 13.0f, juce::jmax (glass.getY() + 1.0f, tagTop), 26.0f, 10.5f),
                        juce::Justification::centred,
                        false);
        }
    }

    if (brushPainting)
    {
        g.setColour (juce::Colour (kTlAccentGreen).withAlpha (0.85f));
        g.drawEllipse (brushCurrPt.x - 5.0f, brushCurrPt.y - 5.0f, 10.0f, 10.0f, 1.4f);
        g.setFont (juce::FontOptions (juce::Font::getDefaultSansSerifFontName(), 9.0f, juce::Font::bold));
        const juce::String bTip = "Curve Brush";
        const float bw = 72.0f;
        const auto bRect = juce::Rectangle<float> (brushCurrPt.x - bw * 0.5f, brushCurrPt.y - 22.0f, bw, 15.0f)
                               .constrainedWithin (glass.reduced (4.0f));
        g.setColour (juce::Colour (kTlAccentGreen));
        g.fillRoundedRectangle (bRect, 3.0f);
        g.setColour (juce::Colour (kTlAccentInk));
        g.drawText (bTip, bRect, juce::Justification::centred, false);
    }

    // Live tooltip pill during horizontal/vertical tap dragging ("Hold Shift to quantize")
    if (draggedTap >= 0 && dragThresholdMet && draggedTap < active)
    {
        const auto pos = handlePos[static_cast<size_t> (draggedTap)];
        juce::String tipText = "Hold Shift to quantize";
        if (dragQuantizingShift)
        {
            int subdivIdx = 0;
            if (const auto* subdivRaw = tapRaw[static_cast<size_t> (draggedTap)].subdiv)
                subdivIdx = juce::jlimit (0, kNumSubdivs - 1, juce::roundToInt (subdivRaw->load (std::memory_order_relaxed)));
            tipText = "Quantize: " + juce::String (kSubdivTable[static_cast<size_t> (subdivIdx)].label);
        }

        g.setFont (juce::FontOptions (juce::Font::getDefaultSansSerifFontName(), 9.5f, juce::Font::bold));
        const float pillW = std::ceil (juce::GlyphArrangement::getStringWidth (g.getCurrentFont(), tipText)) + 14.0f;
        const float pillH = 16.0f;
        const float rawY = (pos.y - 26.0f >= glass.getY() + 3.0f) ? (pos.y - 25.0f) : (pos.y + 11.0f);
        const auto pillRect = juce::Rectangle<float> (pos.x - pillW * 0.5f, rawY, pillW, pillH)
                                  .constrainedWithin (glass.reduced (4.0f));

        g.setColour (juce::Colour (kTlAccentGreen));
        g.fillRoundedRectangle (pillRect, 3.0f);
        g.setColour (juce::Colour (kTlAccentInk));
        g.drawText (tipText, pillRect, juce::Justification::centred, false);
    }
}

void MultitapTimeline::mouseMove (const juce::MouseEvent& e)
{
    hoveredTap = hitTestTapHandle (e.position);
}

void MultitapTimeline::mouseExit (const juce::MouseEvent&)
{
    hoveredTap = -1;
}

void MultitapTimeline::mouseDown (const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu() || e.mods.isRightButtonDown())
        return;

    commitNameEdit();
    endActiveGestures();

    if (e.mods.isAltDown())
    {
        brushPainting = true;
        brushPrevPt = e.position;
        brushCurrPt = e.position;
        draggedTap = -1;
        dragThresholdMet = false;
        applyCurveBrushSegment (e.position, e.position);
        repaint();
        return;
    }

    brushPainting = false;
    draggedTap = hitTestTapHandle (e.position);
    hoveredTap = draggedTap;
    dragThresholdMet = false;
    dragQuantizingShift = e.mods.isShiftDown();
    dragOrigin = e.position;
    dragLockedAxisMaxMs = (draggedTap >= 0) ? getAxisMaxMs() : 0.0f;
}

void MultitapTimeline::mouseDrag (const juce::MouseEvent& e)
{
    if (brushPainting)
    {
        applyCurveBrushSegment (brushPrevPt, e.position);
        brushPrevPt = e.position;
        brushCurrPt = e.position;
        repaint();
        return;
    }

    if (draggedTap < 0 || draggedTap >= proc.getActiveTapCount())
        return;

    auto& apvts = proc.getAPVTS();

    if (! dragThresholdMet)
    {
        if (e.position.getDistanceSquaredFrom (dragOrigin) < 9.0f) // 3px drag threshold
            return;

        dragThresholdMet = true;
        activeGainGestureParam = apvts.getParameter (tapId (draggedTap, "gain"));
        activeTimeGestureParam = apvts.getParameter (tapId (draggedTap, "subdiv"));
        activeFreeGestureParam = apvts.getParameter (tapId (draggedTap, "freeRatio"));

        if (activeGainGestureParam != nullptr)
            activeGainGestureParam->beginChangeGesture();
        if (activeTimeGestureParam != nullptr)
            activeTimeGestureParam->beginChangeGesture();
        if (activeFreeGestureParam != nullptr)
            activeFreeGestureParam->beginChangeGesture();

        activeFreeFlagGestureParam = apvts.getParameter (tapId (draggedTap, "freeTime"));
        if (activeFreeFlagGestureParam != nullptr)
            activeFreeFlagGestureParam->beginChangeGesture();
    }

    const auto plot = getPlotBounds();
    dragQuantizingShift = e.mods.isShiftDown();

    // 1. Vertical -> Tap Gain (0.0 .. 2.0)
    const float normY = juce::jlimit (0.0f, 1.0f, (plot.getBottom() - e.position.y) / plot.getHeight());
    // The drawn handle shows the tapered gain, so undo the taper to make the handle follow the cursor
    float taperAmt = 0.0f;
    if (const auto* taperRaw = apvts.getRawParameterValue ("taper"))
        taperAmt = taperRaw->load (std::memory_order_relaxed);
    int accCurve = 0;
    if (const auto* accRaw = apvts.getRawParameterValue ("accentCurve"))
        accCurve = juce::roundToInt (accRaw->load (std::memory_order_relaxed));
    float accDepth = 0.5f;
    if (const auto* accDRaw = apvts.getRawParameterValue ("accentDepth"))
        accDepth = accDRaw->load (std::memory_order_relaxed);
    const int activeN = proc.getActiveTapCount();
    const float taperFactor = juce::jmax (0.05f, Layer2Routing::computeTaperGain (taperAmt, draggedTap, activeN)
                                                 * Layer2Routing::computeAccentGain (accCurve, accDepth, draggedTap, activeN));
    const float rawGainTarget = juce::jlimit (0.0f, 2.0f, (normY * 2.0f) / taperFactor);
    if (auto* gainParam = apvts.getParameter (tapId (draggedTap, "gain")))
        gainParam->setValueNotifyingHost (gainParam->convertTo0to1 (rawGainTarget));

    // 2. Horizontal -> Fluid free delay by default; snap to subdivision when Shift is held
    const float normX = juce::jlimit (0.0f, 4.0f, (e.position.x - plot.getX()) / plot.getWidth());
    const float targetMs = juce::jlimit (0.5f, static_cast<float> (kMaxDelaySec * 1000.0), normX * getAxisMaxMs());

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

    if (dragQuantizingShift)
    {
        proc.clearTapFreeTime (draggedTap, false);

        int currentIdx = -1;
        if (const auto* subdivRaw = apvts.getRawParameterValue (tapId (draggedTap, "subdiv")))
            currentIdx = juce::roundToInt (subdivRaw->load (std::memory_order_relaxed));

        if (bestIdx != currentIdx)
        {
            if (auto* subdivParam = apvts.getParameter (tapId (draggedTap, "subdiv")))
                subdivParam->setValueNotifyingHost (subdivParam->convertTo0to1 (static_cast<float> (bestIdx)));
        }
    }
    else
    {
        proc.setTapFreeDelayMs (draggedTap, targetMs);
    }

    repaint();
}

void MultitapTimeline::mouseUp (const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu() || e.mods.isRightButtonDown())
        return;

    if (brushPainting)
    {
        brushPainting = false;
        endActiveGestures();
        repaint();
        return;
    }

    const bool wasDragged = dragThresholdMet;
    const int releasedTap = draggedTap;

    endActiveGestures();
    draggedTap = -1;
    dragThresholdMet = false;
    dragQuantizingShift = false;
    dragLockedAxisMaxMs = 0.0f;

    if (! wasDragged && e.getNumberOfClicks() == 1 && releasedTap >= 0 && releasedTap < proc.getActiveTapCount())
    {
        if (hitTestTapHandle (e.position) == releasedTap)
        {
            beginNameEdit (releasedTap);
            return;
        }
    }

    repaint();
}

void MultitapTimeline::mouseDoubleClick (const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu() || e.mods.isRightButtonDown())
        return;

    cancelNameEdit();
    const int hit = hitTestTapHandle (e.position);
    if (hit >= 0 && onOpenTapGui != nullptr)
        onOpenTapGui (hit);
}
