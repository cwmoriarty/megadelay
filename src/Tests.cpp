#include "PluginProcessor.h"
#include "MultitapTimeline.h"
#include "RoutingDiagram.h"
#include "PluginEditor.h"
#include "PedalRigs.h"
#include "ClapHostFormat.h"
#include "ClapPresetDiscovery.h"
#include "OutOfProcessScanner.h"
#include <juce_graphics/juce_graphics.h>
#if HAS_CLAP_JUCE_EXTENSIONS
 #ifdef None
  #undef None
 #endif
 #include <clap/clap.h>
 #include <clap/factory/preset-discovery.h>
#endif
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <new>
#if defined(_WIN32)
 #ifndef NOMINMAX
  #define NOMINMAX 1
 #endif
 #include <windows.h>
 #include <cstdio>
#endif

static thread_local bool gTrackRtHeapAllocs = false;
static thread_local int  gRtHeapAllocCount  = 0;

void* operator new (std::size_t sz)
{
    if (gTrackRtHeapAllocs)
        ++gRtHeapAllocCount;
    if (void* p = std::malloc (sz > 0 ? sz : 1))
        return p;
    throw std::bad_alloc();
}

void operator delete (void* p) noexcept
{
    std::free (p);
}

void operator delete (void* p, std::size_t) noexcept
{
    std::free (p);
}

namespace
{
int gFailures = 0;
const char* gCurrentTest = "startup";

#if defined(_WIN32)
LONG WINAPI winCrashFilter (EXCEPTION_POINTERS* ep)
{
    const unsigned long code = (ep != nullptr && ep->ExceptionRecord != nullptr)
                                   ? ep->ExceptionRecord->ExceptionCode
                                   : 0UL;
    const void* addr = (ep != nullptr && ep->ExceptionRecord != nullptr)
                           ? ep->ExceptionRecord->ExceptionAddress
                           : nullptr;
    std::printf ("CRASH in %s: exception 0x%08lX at %p\n", gCurrentTest, code, addr);
    std::fflush (stdout);
    return EXCEPTION_EXECUTE_HANDLER;
}
#endif

void expect (bool cond, const char* expr, int line)
{
    if (! cond)
    {
        std::cout << "FAIL [" << gCurrentTest << " Tests.cpp:" << line << "]: " << expr << std::endl;
        std::cerr << "FAIL [" << gCurrentTest << " Tests.cpp:" << line << "]: " << expr << std::endl;
        ++gFailures;
    }
}

#define EXPECT_TRUE(x) expect ((x), #x, __LINE__)
#define EXPECT_NEAR(a, b, tol) expect (std::abs (static_cast<double> (a) - static_cast<double> (b)) <= (tol), #a " ~= " #b, __LINE__)

void setBoolParam (MegaDelayProcessor& proc, const juce::String& id, bool value)
{
    if (auto* p = proc.getAPVTS().getParameter (id))
        p->setValueNotifyingHost (value ? 1.0f : 0.0f);
}

void setFloatParam (MegaDelayProcessor& proc, const juce::String& id, float plainVal)
{
    if (auto* p = proc.getAPVTS().getParameter (id))
        p->setValueNotifyingHost (p->convertTo0to1 (plainVal));
}

void setChoiceParam (MegaDelayProcessor& proc, const juce::String& id, int choiceIdx)
{
    if (auto* p = dynamic_cast<juce::AudioParameterChoice*> (proc.getAPVTS().getParameter (id)))
        p->setValueNotifyingHost (p->convertTo0to1 (static_cast<float> (choiceIdx)));
}

float getRawParam (MegaDelayProcessor& proc, const juce::String& id)
{
    if (auto* v = proc.getAPVTS().getRawParameterValue (id))
        return v->load();
    return -999.0f;
}

void testPerTapSerialRouting()
{
    MegaDelayProcessor proc;
    EXPECT_TRUE (juce::String (JucePlugin_Manufacturer) == "CWMFX");
    EXPECT_TRUE (proc.getName() == "MegaDelay MD-1");
    EXPECT_TRUE (proc.getAPVTS().getParameter ("tap1serial") != nullptr);
    EXPECT_NEAR (proc.getTapSerialBlend (1), 0.0f, 1e-4);

    proc.setTapSerialBlendParam (1, 1.0f);
    EXPECT_NEAR (proc.getTapSerialBlend (1), 1.0f, 1e-4);
    EXPECT_NEAR (proc.getTapSerialBlend (0), 0.0f, 1e-4);
    EXPECT_TRUE (! proc.areAllActiveTapsSerial());

    juce::AudioBuffer<float> buf (2, 256);
    buf.clear();
    buf.setSample (0, 0, 0.5f);
    buf.setSample (1, 0, 0.5f);
    juce::MidiBuffer midi;
    proc.processBlock (buf, midi);

    // Global parallelSerial (default false) must NOT overwrite per-tap serial blend
    EXPECT_NEAR (proc.getTapSerialBlend (1), 1.0f, 1e-4);

    proc.setAllTapsSerialBlend (1.0f);
    EXPECT_TRUE (proc.areAllActiveTapsSerial());
    proc.setAllTapsSerialBlend (0.0f);
    EXPECT_TRUE (! proc.areAllActiveTapsSerial());
}

void testRemovedSyncAndInertParams()
{
    MegaDelayProcessor proc;
    EXPECT_TRUE (proc.getAPVTS().getParameter ("sync") == nullptr);
    EXPECT_TRUE (proc.getAPVTS().getParameter ("parallelSerial") == nullptr);
}

void testSafetyMeterHotAndNaN()
{
    MegaDelayProcessor proc;
    proc.prepareToPlay (48000.0, 256);

    // Drain any initial values
    (void) proc.consumeOutputPeakLinear();
    (void) proc.consumeGainReductionDb();

    // Normal signal below -0.3 dBFS ceiling (0.90f ~ -0.9 dBFS) must NOT trigger safety limiter LED
    juce::AudioBuffer<float> normal (2, 256);
    for (int i = 0; i < 256; ++i)
    {
        normal.setSample (0, i, 0.90f);
        normal.setSample (1, i, -0.90f);
    }
    juce::MidiBuffer midi;
    proc.processBlock (normal, midi);
    (void) proc.consumeOutputPeakLinear();
    EXPECT_NEAR (proc.consumeGainReductionDb(), 0.0f, 1e-5);

    juce::AudioBuffer<float> hot (2, 256);
    for (int i = 0; i < 256; ++i)
    {
        hot.setSample (0, i, 15.85f); // ~ +24 dBFS
        hot.setSample (1, i, (i == 10) ? std::numeric_limits<float>::quiet_NaN() : -15.85f);
    }
    proc.processBlock (hot, midi);

    const float peak = proc.consumeOutputPeakLinear();
    const float grDb = proc.consumeGainReductionDb();
    EXPECT_TRUE (std::isfinite (peak));
    EXPECT_TRUE (std::isfinite (grDb));
    EXPECT_TRUE (peak > 0.5f && peak <= 0.97f);
    EXPECT_TRUE (grDb > 6.0f);

    // Consuming resets max-hold to 0
    EXPECT_NEAR (proc.consumeOutputPeakLinear(), 0.0f, 1e-6);
    EXPECT_NEAR (proc.consumeGainReductionDb(), 0.0f, 1e-6);
}

void testStateV2AndV1Migration()
{
    // 1. v2 round-trip + unknown future tags tolerance
    MegaDelayProcessor src;
    src.setStackVerticalPref (false);
    src.setTapSerialBlendParam (2, 0.85f);
    src.setTapCustomName (0, "Warm Slap");

    juce::MemoryBlock stateData;
    src.getStateInformation (stateData);

    auto xml = juce::AudioProcessor::getXmlFromBinary (stateData.getData(), static_cast<int> (stateData.getSize()));
    EXPECT_TRUE (xml != nullptr);
    if (xml != nullptr)
    {
        EXPECT_TRUE (xml->getIntAttribute ("version") == 2);
        auto* future1 = xml->createNewChildElement ("Layer1Future");
        future1->setAttribute ("foo", 1);
        xml->createNewChildElement ("ModMatrix");
        juce::AudioProcessor::copyXmlToBinary (*xml, stateData);
    }

    MegaDelayProcessor dst;
    dst.setStateInformation (stateData.getData(), static_cast<int> (stateData.getSize()));
    EXPECT_TRUE (! dst.getStackVerticalPref());
    EXPECT_NEAR (dst.getTapSerialBlend (2), 0.85f, 0.02);
    EXPECT_TRUE (dst.getTapCustomName (0) == "Warm Slap");

    // 2. v1 migration: parallelSerial=1 without tap{i}serial migrates taps 1..N-1 to 1.0
    juce::XmlElement v1Root ("MegaDelayState");
    v1Root.setAttribute ("version", 1);
    if (auto paramsXml = src.getAPVTS().copyState().createXml())
    {
        for (int i = paramsXml->getNumChildElements() - 1; i >= 0; --i)
        {
            auto* child = paramsXml->getChildElement (i);
            const auto id = child->getStringAttribute ("id");
            if (id.endsWith ("serial") || id == "parallelSerial")
                paramsXml->removeChildElement (child, true);
        }
        auto* legacy = paramsXml->createNewChildElement ("PARAM");
        legacy->setAttribute ("id", "parallelSerial");
        legacy->setAttribute ("value", 1.0);
        v1Root.addChildElement (paramsXml.release());
    }

    juce::MemoryBlock v1Block;
    juce::AudioProcessor::copyXmlToBinary (v1Root, v1Block);

    MegaDelayProcessor v1Loaded;
    v1Loaded.setStateInformation (v1Block.getData(), static_cast<int> (v1Block.getSize()));
    EXPECT_NEAR (v1Loaded.getTapSerialBlend (0), 0.0f, 1e-4);
    for (int i = 1; i < 8; ++i)
        EXPECT_NEAR (v1Loaded.getTapSerialBlend (i), 1.0f, 1e-4);

    // 3. v1 parallelSerial=0 resets stale serial taps back to 0.0
    if (auto* p = v1Root.getChildByName ("Params"))
        for (auto* c : p->getChildIterator())
            if (c->getStringAttribute ("id") == "parallelSerial")
                c->setAttribute ("value", 0.0);
    juce::AudioProcessor::copyXmlToBinary (v1Root, v1Block);
    v1Loaded.setStateInformation (v1Block.getData(), static_cast<int> (v1Block.getSize()));
    for (int i = 1; i < 8; ++i)
        EXPECT_NEAR (v1Loaded.getTapSerialBlend (i), 0.0f, 1e-4);
}

void testIdleViewsSkipRepaint()
{
    MegaDelayProcessor proc;
    MultitapTimeline timeline (proc);
    timeline.setBounds (0, 0, 1200, 104);
    RoutingDiagram routing (proc);
    routing.setBounds (0, 0, 900, 500);

    // First call sees a new fingerprint, so it repaints once.
    EXPECT_TRUE (timeline.refreshIfNeeded (false));
    EXPECT_TRUE (routing.refreshIfNeeded (false));

    // Silent and unchanged: meters are dark and nothing repaints.
    for (int i = 0; i < 10; ++i)
    {
        EXPECT_TRUE (! timeline.advanceMeters (1.0f / 30.0f));
        EXPECT_TRUE (! timeline.refreshIfNeeded (false));
        EXPECT_TRUE (! routing.advancePlayhead (1.0f / 30.0f));
        EXPECT_TRUE (! routing.refreshIfNeeded (false));
    }

    // A parameter, a tap count, or a tap name change repaints once, then goes quiet again.
    if (auto* p = proc.getAPVTS().getParameter ("feedback"))
        p->setValueNotifyingHost (0.7f);
    EXPECT_TRUE (timeline.refreshIfNeeded (false));
    EXPECT_TRUE (! timeline.refreshIfNeeded (false));
    EXPECT_TRUE (routing.refreshIfNeeded (false));

    proc.setTapCustomName (0, "Idle Check");
    EXPECT_TRUE (timeline.refreshIfNeeded (false));
    EXPECT_TRUE (routing.refreshIfNeeded (false));
    EXPECT_TRUE (! routing.refreshIfNeeded (false));

    proc.setActiveTapCount (proc.getActiveTapCount() == 4 ? 5 : 4);
    EXPECT_TRUE (timeline.refreshIfNeeded (false));
    EXPECT_TRUE (routing.refreshIfNeeded (false));

    // Moving meters or animation always repaints.
    EXPECT_TRUE (timeline.refreshIfNeeded (true));
    EXPECT_TRUE (routing.refreshIfNeeded (true));
}

void testMultitapTimeline()
{
    MegaDelayProcessor proc;
    MultitapTimeline timeline (proc);
    timeline.setBounds (0, 0, 1200, 104);
    timeline.refresh();

    EXPECT_TRUE (timeline.getAxisMaxMs() >= 1500.0f);
    EXPECT_TRUE (timeline.getAxisMaxMs() <= 1500.0f * 1.06f);
    const auto bounds = timeline.getLocalBounds().toFloat();
    for (int i = 0; i < 8; ++i)
    {
        const auto pos = timeline.getTapHandlePosition (i);
        EXPECT_TRUE (bounds.contains (pos));
    }

    if (auto* gainParam = proc.getAPVTS().getParameter ("tap0gain"))
    {
        gainParam->setValueNotifyingHost (gainParam->convertTo0to1 (0.2f));
        const float yLow = timeline.getTapHandlePosition (0).y;
        gainParam->setValueNotifyingHost (gainParam->convertTo0to1 (1.8f));
        const float yHigh = timeline.getTapHandlePosition (0).y;
        EXPECT_TRUE (yHigh < yLow);
    }

    // Sub-500ms scaling: 2 short taps (20 ms and ~26.7 ms) scale tightly around the last tap instead of clamping to 500 ms
    proc.setActiveTapCount (2);
    if (auto* tParam = proc.getAPVTS().getParameter ("timeMs"))
        tParam->setValueNotifyingHost (tParam->convertTo0to1 (80.0f));
    const float lastShortTapMs = proc.getTapEffectiveDelayMs (1);
    EXPECT_TRUE (lastShortTapMs < 40.0f);
    EXPECT_TRUE (timeline.getAxisMaxMs() >= lastShortTapMs);
    EXPECT_TRUE (timeline.getAxisMaxMs() <= lastShortTapMs * 1.06f);
    EXPECT_TRUE (timeline.getTapHandlePosition (1).x > bounds.getWidth() * 0.85f);
}

MultitapTimeline* findTimelineChild (juce::Component& root)
{
    for (int i = 0; i < root.getNumChildComponents(); ++i)
        if (auto* tl = dynamic_cast<MultitapTimeline*> (root.getChildComponent (i)))
            return tl;
    return nullptr;
}

int countWords (const juce::String& text)
{
    return juce::StringArray::fromTokens (text.trim(), " \t\r\n", "").size();
}

void collectLabelsAndCheckControlsRecursive (juce::Component& comp,
                                             bool expectHorizontalSliders,
                                             juce::StringArray& labelTexts,
                                             juce::StringArray& buttonTexts)
{
    if (auto* rootTip = dynamic_cast<juce::TooltipClient*> (&comp))
    {
        const auto rt = rootTip->getTooltip();
        if (rt.isNotEmpty())
            EXPECT_TRUE (countWords (rt) <= 4);
    }

    for (int i = 0; i < comp.getNumChildComponents(); ++i)
    {
        auto* c = comp.getChildComponent (i);
        if (c == nullptr || ! c->isVisible())
            continue;

        EXPECT_TRUE (c->getWidth() > 0 && c->getHeight() > 0);

        if (auto* anyTip = dynamic_cast<juce::TooltipClient*> (c))
        {
            const auto tip = anyTip->getTooltip();
            if (tip.isNotEmpty())
                EXPECT_TRUE (countWords (tip) <= 4);
        }

        if (auto* s = dynamic_cast<juce::Slider*> (c))
        {
            const auto sTip = s->getTooltip();
            const bool isStripRotary = (sTip == "Low-pass filter cutoff"
                                     || sTip == "High-pass filter cutoff"
                                     || sTip == "Tap filter resonance"
                                     || sTip == "Stereo pan position");
            if (isStripRotary)
            {
                EXPECT_TRUE (s->isRotary());
                EXPECT_TRUE (s->getWidth() >= 48);
            }
            else if (expectHorizontalSliders)
            {
                EXPECT_TRUE (! s->isRotary());
                if (comp.getHeight() < 80)
                    EXPECT_TRUE (s->getSliderStyle() == juce::Slider::LinearHorizontal && s->getWidth() >= 68);
            }
            else if (sTip == "Tap output level")
            {
                EXPECT_TRUE (s->getSliderStyle() == juce::Slider::LinearVertical);
            }
            EXPECT_TRUE (sTip.isNotEmpty());
        }
        else if (auto* cb = dynamic_cast<juce::ComboBox*> (c))
        {
            EXPECT_TRUE (cb->getTooltip().isNotEmpty());
        }
        else if (auto* btn = dynamic_cast<juce::Button*> (c))
        {
            EXPECT_TRUE (btn->getTooltip().isNotEmpty());
            if (auto* tb = dynamic_cast<juce::TextButton*> (btn))
            {
                const auto bTxt = tb->getButtonText();
                buttonTexts.add (bTxt);
                if (bTxt.isNotEmpty())
                {
                    const bool hasLed = static_cast<bool> (tb->getProperties()["chickletHasLed"]);
                    const int availH = juce::jmax (8, tb->getHeight() - (hasLed ? 4 : 0));
                    const float btnFontH = juce::jmin (11.5f, static_cast<float> (availH) * 0.58f);
                    const int innerW = juce::jmax (1, tb->getWidth() - 6);
                    const float glyphW = juce::GlyphArrangement::getStringWidth (
                        juce::Font (juce::FontOptions ("Google Sans", btnFontH, juce::Font::plain)), bTxt);
                    if (static_cast<float> (innerW) < std::floor (glyphW))
                        std::cout << "  btn width mismatch: '" << bTxt << "' innerW=" << innerW << " glyphW=" << glyphW << std::endl;
                    EXPECT_TRUE (static_cast<float> (innerW) >= std::floor (glyphW));
                }
            }
        }
        else if (auto* lbl = dynamic_cast<juce::Label*> (c))
        {
            EXPECT_NEAR (lbl->getMinimumHorizontalScale(), 1.0f, 1e-4);
            const auto txt = lbl->getText();
            if (dynamic_cast<juce::Slider*> (c->getParentComponent()) == nullptr)
            {
                labelTexts.add (txt);
                if (txt == "LPF" || txt == "HPF" || txt == "RES" || txt == "PAN" || txt == "DB" || txt.endsWith (" MS"))
                {
                    const int innerW = lbl->getBorderSize().subtractedFrom (lbl->getLocalBounds()).getWidth();
                    const float glyphW = juce::GlyphArrangement::getStringWidth (lbl->getFont(), txt);
                    if (static_cast<float> (innerW) < std::ceil (glyphW))
                    std::cout << "  slider lbl mismatch: '" << txt << "' innerW=" << innerW << " glyphW=" << glyphW << std::endl;
                EXPECT_TRUE (static_cast<float> (innerW) >= std::ceil (glyphW));
                }
            }
            else
            {
                const int innerW = lbl->getBorderSize().subtractedFrom (lbl->getLocalBounds()).getWidth();
                const float glyphW = juce::GlyphArrangement::getStringWidth (lbl->getFont(), txt);
                if (static_cast<float> (innerW) < std::ceil (glyphW))
                    std::cout << "  slider lbl mismatch: '" << txt << "' innerW=" << innerW << " glyphW=" << glyphW << std::endl;
                EXPECT_TRUE (static_cast<float> (innerW) >= std::ceil (glyphW));
            }
        }

        collectLabelsAndCheckControlsRecursive (*c, expectHorizontalSliders, labelTexts, buttonTexts);
    }
}

void verifyTopBarNoOverlap (juce::Component& ed, int topBarLimitY)
{
    std::vector<juce::Component*> topItems;
    for (int i = 0; i < ed.getNumChildComponents(); ++i)
    {
        auto* c = ed.getChildComponent (i);
        if (c != nullptr && c->isVisible() && c->getBounds().getBottom() <= topBarLimitY)
            topItems.push_back (c);
    }

    for (size_t i = 0; i < topItems.size(); ++i)
    {
        for (size_t j = i + 1; j < topItems.size(); ++j)
            EXPECT_TRUE (! topItems[i]->getBounds().intersects (topItems[j]->getBounds()));
    }
}

void testEditorDynamicShrinkLinearSlidersAndLabels()
{
    MegaDelayProcessor proc;
    MegaDelayEditor ed (proc);

    // 1. Default 8 taps in Row mode: verify labels LP/HP/PN, combined "1 · Empty", "Serial/Parallel", no Tap/Sync
    juce::StringArray labels;
    juce::StringArray buttons;
    verifyTopBarNoOverlap (ed, 96);
    collectLabelsAndCheckControlsRecursive (ed, true, labels, buttons);

    EXPECT_TRUE (labels.contains ("LPF"));
    EXPECT_TRUE (labels.contains ("HPF"));
    EXPECT_TRUE (labels.contains ("PAN"));
    EXPECT_TRUE (labels.contains ("DB"));
    EXPECT_TRUE (! labels.contains ("Gain"));
    EXPECT_TRUE (labels.contains ("Empty"));
    EXPECT_TRUE (! labels.contains (juce::String::fromUTF8 ("1 \xc2\xb7 Empty")));
    EXPECT_TRUE (buttons.contains ("Parallel"));
    EXPECT_TRUE (buttons.contains ("Plugins"));
    EXPECT_TRUE (! buttons.contains ("Scan"));
    EXPECT_TRUE (! buttons.contains ("Serial/Parallel"));
    EXPECT_TRUE (! buttons.contains ("Load"));
    EXPECT_TRUE (! buttons.contains ("CLR"));
    EXPECT_TRUE (! buttons.contains ("AutoSleep"));
    EXPECT_TRUE (buttons.contains ("FX"));
    EXPECT_TRUE (! buttons.contains ("BYP"));
    EXPECT_TRUE (! buttons.contains ("IN"));
    EXPECT_TRUE (! buttons.contains ("P"));
    EXPECT_TRUE (! buttons.contains ("S") || buttons.contains ("M"));
    EXPECT_TRUE (! buttons.contains ("GUI"));
    EXPECT_TRUE (! buttons.contains ("Clr"));
    EXPECT_TRUE (! buttons.contains ("Byp"));
    EXPECT_TRUE (! buttons.contains ("In"));
    EXPECT_TRUE (! buttons.contains ("Tap"));
    EXPECT_TRUE (! buttons.contains ("Sync"));
    EXPECT_TRUE (! buttons.contains ("Rows"));
    EXPECT_TRUE (! buttons.contains ("Cols"));

    // Verify Serial/Parallel button is placed to the right of Mix slider, adjacent to Kill Dry,
    // and build timestamp font is small (<= 9.0f)
    juce::Component* serialBtnComp = nullptr;
    juce::Component* killDryComp = nullptr;
    juce::Component* mixSliderComp = nullptr;
    juce::Component* panicBtnComp = nullptr;
    juce::Component* limLedComp = nullptr;
    juce::Label* buildTimeLbl = nullptr;
    for (int i = 0; i < ed.getNumChildComponents(); ++i)
    {
        auto* c = ed.getChildComponent (i);
        if (auto* b = dynamic_cast<juce::TextButton*> (c))
        {
            if (b->getButtonText() == "Parallel" || b->getButtonText() == "Serial")
                serialBtnComp = b;
            else if (b->getButtonText() == "Kill Dry")
                killDryComp = b;
            else if (b->getButtonText() == "Panic")
                panicBtnComp = b;
        }
        else if (auto* s = dynamic_cast<juce::Slider*> (c))
        {
            if (s->getTooltip() == "Wet Mix Percent")
                mixSliderComp = s;
            else if (s->getTooltip() == "Base Delay Time" || s->getTooltip() == "Feedback Percent")
                EXPECT_TRUE (true);
            else
                EXPECT_TRUE (false);
        }
        else if (auto* tt = dynamic_cast<juce::TooltipClient*> (c))
        {
            if (tt->getTooltip().startsWith ("LIM:"))
                limLedComp = c;
            else if (tt->getTooltip() == "routing")
            {
                for (int k = 0; k < c->getNumChildComponents(); ++k)
                    if (auto* l = dynamic_cast<juce::Label*> (c->getChildComponent (k)))
                        if (l->getText().containsChar ('-') && l->getText().containsChar (':'))
                            buildTimeLbl = l;
            }
        }
    }
    EXPECT_TRUE (serialBtnComp != nullptr && killDryComp != nullptr && mixSliderComp != nullptr);
    if (serialBtnComp != nullptr && killDryComp != nullptr && mixSliderComp != nullptr)
    {
        EXPECT_TRUE (serialBtnComp->getX() > mixSliderComp->getRight());
        EXPECT_TRUE (std::abs (killDryComp->getX() - serialBtnComp->getRight()) <= 12);
    }
    EXPECT_TRUE (limLedComp != nullptr && panicBtnComp != nullptr);
    if (limLedComp != nullptr && panicBtnComp != nullptr)
        EXPECT_TRUE (std::abs (panicBtnComp->getX() - limLedComp->getRight()) <= 10);
    EXPECT_TRUE (buildTimeLbl != nullptr);
    if (buildTimeLbl != nullptr)
        EXPECT_TRUE (buildTimeLbl->getFont().getHeight() <= 9.0f);

    // Clicking "Parallel" toggles all taps to Serial and updates button label to "Serial"
    for (int i = 0; i < ed.getNumChildComponents(); ++i)
        if (auto* b = dynamic_cast<juce::TextButton*> (ed.getChildComponent (i)))
            if (b->getButtonText() == "Parallel")
                b->onClick();
    EXPECT_TRUE (proc.areAllActiveTapsSerial());
    juce::StringArray afterToggleLabels, afterToggleButtons;
    collectLabelsAndCheckControlsRecursive (ed, true, afterToggleLabels, afterToggleButtons);
    EXPECT_TRUE (afterToggleButtons.contains ("Serial"));

    // Verify per-tap CPU/RAM meter, live tap rename on TapStrip, and double-clicking empty tap opens "Load"
    bool foundResourceMeter = false;
    proc.setTapCustomName (0, "Tape 1");
    MegaDelayEditor edNamed (proc);
    int loadMenuOpenedForTap = -1;
    edNamed.onShowLoadMenuForTest = [&] (int tapIdx) { loadMenuOpenedForTap = tapIdx; };

    juce::StringArray namedLabels, namedButtons;
    collectLabelsAndCheckControlsRecursive (edNamed, true, namedLabels, namedButtons);
    EXPECT_TRUE (namedLabels.contains (juce::String::fromUTF8 ("Tape 1 \xc2\xb7 Empty")));
    for (int i = 0; i < edNamed.getNumChildComponents(); ++i)
    {
        if (auto* vp = dynamic_cast<juce::Viewport*> (edNamed.getChildComponent (i)))
        {
            if (auto* cont = vp->getViewedComponent())
            {
                if (cont->getNumChildComponents() > 0)
                {
                    auto* strip0 = cont->getChildComponent (0);
                    juce::Label* titleLbl = nullptr;
                    juce::TextButton* fxBtn = nullptr;
                    juce::TextButton* sleepBtnComp = nullptr;
                    bool foundRouteIcon = false;

                    for (int c = 0; c < strip0->getNumChildComponents(); ++c)
                    {
                        auto* child = strip0->getChildComponent (c);
                        if (auto* l = dynamic_cast<juce::Label*> (child))
                        {
                            if (l->getText().contains ("Empty"))
                                titleLbl = l;
                        }
                        else if (auto* tb = dynamic_cast<juce::TextButton*> (child))
                        {
                            if (tb->getButtonText() == "FX")
                                fxBtn = tb;
                            if (tb->getProperties()["chickletIcon"].toString() == "sleep")
                                sleepBtnComp = tb;
                            if (tb->getProperties()["chickletIcon"].toString().startsWith ("route_"))
                                foundRouteIcon = tb->isVisible();
                        }
                    }
                    EXPECT_TRUE (sleepBtnComp != nullptr && ! sleepBtnComp->isVisible() && foundRouteIcon && fxBtn != nullptr);

                    // Toggle FX on Tap 0 -> title becomes "DLY", reveals Load, Sleep, BYP, GUI, VOX, and stacked CPU/RAM cell
                    if (fxBtn != nullptr && fxBtn->onClick)
                        fxBtn->onClick();

                    EXPECT_TRUE (fxBtn != nullptr && fxBtn->getButtonText() == "DLY");
                    EXPECT_TRUE (sleepBtnComp != nullptr && sleepBtnComp->isVisible());

                    juce::StringArray fxLabels, fxButtons;
                    collectLabelsAndCheckControlsRecursive (*strip0, true, fxLabels, fxButtons);
                    EXPECT_TRUE (fxButtons.contains ("DLY"));
                    EXPECT_TRUE (fxButtons.contains ("Load"));
                    EXPECT_TRUE (fxButtons.contains ("BYP"));
                    EXPECT_TRUE (fxButtons.contains ("GUI"));
                    EXPECT_TRUE (fxButtons.contains ("VOX"));
                    EXPECT_TRUE (! fxButtons.contains ("M"));

                    for (int c = 0; c < strip0->getNumChildComponents(); ++c)
                    {
                        auto* child = strip0->getChildComponent (c);
                        if (auto* tt = dynamic_cast<juce::TooltipClient*> (child))
                        {
                            const auto tip = tt->getTooltip();
                            if (tip.startsWith ("CPU ") && tip.contains ("RAM "))
                            {
                                EXPECT_TRUE (countWords (tip) <= 4);
                                EXPECT_TRUE (! tip.contains (".0%") && ! tip.contains ("KB"));
                                foundResourceMeter = child->isVisible() && child->getWidth() >= 34 && child->getWidth() <= 56 && child->getHeight() >= 20;
                            }
                        }
                    }

                    EXPECT_TRUE (titleLbl != nullptr);
                    if (titleLbl != nullptr)
                    {
                        auto& desktop = juce::Desktop::getInstance();
                        auto src = desktop.getMainMouseSource();
                        const auto mods = juce::ModifierKeys::leftButtonModifier;
                        const auto now = juce::Time::getCurrentTime();
                        const auto pt = titleLbl->getBounds().getCentre().toFloat();

                        // Single-clicking the tap title opens StripInlineEditor and live-saves on text change
                        strip0->mouseDown (juce::MouseEvent (src, pt, mods, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, strip0, strip0, now, pt, now, 1, false));
                        strip0->mouseUp   (juce::MouseEvent (src, pt, juce::ModifierKeys(), 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, strip0, strip0, now, pt, now, 1, false));

                        juce::TextEditor* inlineEd = nullptr;
                        for (int c = 0; c < strip0->getNumChildComponents(); ++c)
                            if (auto* te = dynamic_cast<juce::TextEditor*> (strip0->getChildComponent (c)))
                                inlineEd = te;

                        EXPECT_TRUE (inlineEd != nullptr);
                        if (inlineEd != nullptr)
                        {
                            inlineEd->setText ("Dub Echo", false);
                            if (inlineEd->onTextChange)
                                inlineEd->onTextChange();
                            EXPECT_TRUE (proc.getTapCustomName (0) == "Dub Echo");
                            if (inlineEd->onReturnKey)
                                inlineEd->onReturnKey();
                        }

                        // Single-clicking the Tap number badge ("01") opens Load or Clear menu
                        loadMenuOpenedForTap = -1;
                        const juce::Point<float> badgePt (32.0f, static_cast<float> (strip0->getHeight()) * 0.5f);
                        strip0->mouseDown (juce::MouseEvent (src, badgePt, mods, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, strip0, strip0, now, badgePt, now, 1, false));
                        strip0->mouseUp   (juce::MouseEvent (src, badgePt, juce::ModifierKeys(), 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, strip0, strip0, now, badgePt, now, 1, false));
                        EXPECT_TRUE (loadMenuOpenedForTap == 0);

                        // Double-clicking an empty tap strip also opens "Load"
                        loadMenuOpenedForTap = -1;
                        strip0->mouseDoubleClick (juce::MouseEvent (src, pt, mods, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, strip0, strip0, now, pt, now, 2, false));
                        EXPECT_TRUE (loadMenuOpenedForTap == 0);
                    }
                }
            }
        }
    }
    EXPECT_TRUE (foundResourceMeter);

    const int eightTapsH = ed.getHeight();
    EXPECT_TRUE (eightTapsH >= 600);

    // 2. Shrink to 2 taps in Row mode -> max height & window height shrink automatically
    for (int k = 0; k < 6; ++k)
    {
        for (int i = 0; i < ed.getNumChildComponents(); ++i)
            if (auto* b = dynamic_cast<juce::TextButton*> (ed.getChildComponent (i)))
                if (b->getButtonText() == "-")
                    b->onClick();
    }
    EXPECT_TRUE (proc.getActiveTapCount() == 2);
    EXPECT_TRUE (ed.getHeight() <= 380);
    if (auto* constr = ed.getConstrainer())
        EXPECT_TRUE (constr->getMaximumHeight() <= 390);
    verifyTopBarNoOverlap (ed, 96);

    // 3. Switch to Cols mode with 2 taps -> max width & window width shrink automatically, sliders vertical
    proc.setStackVerticalPref (false);
    MegaDelayEditor edCols2 (proc);
    EXPECT_TRUE (edCols2.getWidth() <= 660);
    if (auto* constr = edCols2.getConstrainer())
        EXPECT_TRUE (constr->getMaximumWidth() <= 680);

    juce::StringArray colLabels;
    juce::StringArray colButtons;
    verifyTopBarNoOverlap (edCols2, 120);
    collectLabelsAndCheckControlsRecursive (edCols2, false, colLabels, colButtons);

    // 4. Expand to 16 taps in Cols mode -> widens cleanly
    proc.setActiveTapCount (16);
    MegaDelayEditor edCols16 (proc);
    edCols16.setSize (1600, 720);
    verifyTopBarNoOverlap (edCols16, 96);

    // 5. Verify 80s hardware styling primitives:
    //    - Toggle chicklet buttons carry "chickletHasLed" property and matte dark cap (not full green flood)
    //    - Slider readout boxes use recessed dark VFD screen background (#0a0e0c) and green phosphor text (#74c69d)
    //    - Full editor + VFD timeline offscreen snapshots render cleanly in both Row and Column modes
    bool foundLedChicklet = false;
    bool foundVfdSliderReadout = false;
    for (int i = 0; i < ed.getNumChildComponents(); ++i)
    {
        auto* c = ed.getChildComponent (i);
        if (auto* b = dynamic_cast<juce::TextButton*> (c))
        {
            if (b->getButtonText() == "Trails")
            {
                foundLedChicklet = static_cast<bool> (b->getProperties()["chickletHasLed"]);
                EXPECT_TRUE (b->findColour (juce::TextButton::buttonOnColourId) == b->findColour (juce::TextButton::buttonColourId));
            }
        }
        else if (auto* s = dynamic_cast<juce::Slider*> (c))
        {
            if (s->getTooltip().containsIgnoreCase ("mix"))
            {
                foundVfdSliderReadout = (s->findColour (juce::Slider::textBoxBackgroundColourId) == juce::Colour (0xff0a0e0c))
                                     && (s->findColour (juce::Slider::textBoxTextColourId) == juce::Colour (0xff74c69d));
            }
        }
    }
    EXPECT_TRUE (foundLedChicklet);
    EXPECT_TRUE (foundVfdSliderReadout);

    // Verify zero horizontal overflow in Row mode (even at minW) and zero vertical overflow in Cols mode (even at minH)
    MegaDelayEditor edRowDefault (proc);
    proc.setStackVerticalPref (true);
    proc.setActiveTapCount (8);
    MegaDelayEditor edRow8 (proc);
    EXPECT_TRUE (edRow8.getWidth() == 1240);
    edRow8.setSize (1064, edRow8.getHeight());
    for (int i = 0; i < edRow8.getNumChildComponents(); ++i)
        if (auto* vp = dynamic_cast<juce::Viewport*> (edRow8.getChildComponent (i)))
            if (auto* cont = vp->getViewedComponent())
                EXPECT_TRUE (cont->getWidth() <= vp->getWidth());

    edCols2.setSize (edCols2.getWidth(), 620);
    for (int i = 0; i < edCols2.getNumChildComponents(); ++i)
        if (auto* vp = dynamic_cast<juce::Viewport*> (edCols2.getChildComponent (i)))
            if (auto* cont = vp->getViewedComponent())
                EXPECT_TRUE (cont->getHeight() <= vp->getHeight());

    const auto rowSnap = ed.createComponentSnapshot (ed.getLocalBounds());
    const auto colSnap = edCols2.createComponentSnapshot (edCols2.getLocalBounds());
    EXPECT_TRUE (rowSnap.isValid() && rowSnap.getWidth() == ed.getWidth());
    EXPECT_TRUE (colSnap.isValid() && colSnap.getWidth() == edCols2.getWidth());
}

void testNaNAndInfDoNotPoisonTapFilters()
{
    MegaDelayProcessor proc;
    proc.prepareToPlay (48000.0, 256);

    if (auto* t = proc.getAPVTS().getParameter ("timeMs"))
        t->setValueNotifyingHost (t->convertTo0to1 (1.0f));
    if (auto* m = proc.getAPVTS().getParameter ("mix"))
        m->setValueNotifyingHost (1.0f);
    setBoolParam (proc, "killDry", true);

    juce::AudioBuffer<float> poison (2, 256);
    poison.clear();
    poison.setSample (0, 0, std::numeric_limits<float>::quiet_NaN());
    poison.setSample (1, 0, std::numeric_limits<float>::infinity());
    poison.setSample (0, 1, -std::numeric_limits<float>::infinity());
    juce::MidiBuffer midi;
    proc.processBlock (poison, midi);

    float maxCleanWet = 0.0f;
    for (int b = 0; b < 6; ++b)
    {
        juce::AudioBuffer<float> sig (2, 256);
        for (int i = 0; i < 256; ++i)
        {
            const float v = 0.3f * std::sin (0.1f * static_cast<float> (b * 256 + i));
            sig.setSample (0, i, v);
            sig.setSample (1, i, v);
        }
        proc.processBlock (sig, midi);
        for (int i = 0; i < 256; ++i)
        {
            const float outSample = sig.getSample (0, i);
            EXPECT_TRUE (std::isfinite (outSample));
            maxCleanWet = juce::jmax (maxCleanWet, std::abs (outSample));
        }
    }
    EXPECT_TRUE (maxCleanWet > 0.02f);
}

struct GestureCounter : public juce::AudioProcessorParameter::Listener
{
    int begins = 0;
    int ends = 0;
    void parameterValueChanged (int, float) override {}
    void parameterGestureChanged (int, bool starting) override
    {
        if (starting) ++begins;
        else ++ends;
    }
};

void testTimelineDragThresholdAndGestures()
{
    MegaDelayProcessor proc;
    MultitapTimeline tl (proc);
    tl.setBounds (0, 0, 1200, 104);

    auto* gainParam = proc.getAPVTS().getParameter ("tap0gain");
    EXPECT_TRUE (gainParam != nullptr);
    if (gainParam == nullptr)
        return;

    GestureCounter counter;
    gainParam->addListener (&counter);

    const float initialGain = getRawParam (proc, "tap0gain");
    const auto handle = tl.getTapHandlePosition (0);

    auto& desktop = juce::Desktop::getInstance();
    auto src = desktop.getMainMouseSource();
    const auto mods = juce::ModifierKeys::leftButtonModifier;
    const auto now = juce::Time::getCurrentTime();

    // 1 px jitter must NOT change gain or start gesture
    tl.mouseDown (juce::MouseEvent (src, handle, mods, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, &tl, &tl, now, handle, now, 1, false));
    tl.mouseDrag (juce::MouseEvent (src, handle + juce::Point<float> (1.0f, 1.0f), mods, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, &tl, &tl, now, handle, now, 1, false));
    tl.mouseUp   (juce::MouseEvent (src, handle + juce::Point<float> (1.0f, 1.0f), juce::ModifierKeys(), 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, &tl, &tl, now, handle, now, 1, false));
    EXPECT_NEAR (getRawParam (proc, "tap0gain"), initialGain, 1e-4);
    EXPECT_TRUE (counter.begins == 0 && counter.ends == 0);

    // 25 px drag MUST bracket gesture once and update gain
    tl.mouseDown (juce::MouseEvent (src, handle, mods, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, &tl, &tl, now, handle, now, 1, false));
    tl.mouseDrag (juce::MouseEvent (src, handle + juce::Point<float> (0.0f, -25.0f), mods, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, &tl, &tl, now, handle, now, 1, false));
    tl.mouseDrag (juce::MouseEvent (src, handle + juce::Point<float> (0.0f, -30.0f), mods, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, &tl, &tl, now, handle, now, 1, false));
    tl.mouseUp   (juce::MouseEvent (src, handle + juce::Point<float> (0.0f, -30.0f), juce::ModifierKeys(), 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, &tl, &tl, now, handle, now, 1, false));

    EXPECT_TRUE (getRawParam (proc, "tap0gain") > initialGain + 0.05f);
    EXPECT_TRUE (counter.begins == 1 && counter.ends == 1);

    gainParam->removeListener (&counter);
}

void testRoutingViewToggleSchematicCircularAndInteraction()
{
    MegaDelayProcessor proc;
    proc.setTapCustomName (0, "Space Echo");
    proc.setTapCustomName (1, "Chorus");
    proc.setTapSerialBlendParam (1, 1.0f);
    proc.setActiveTapCount (2);

    MegaDelayEditor ed (proc);
    EXPECT_TRUE (! ed.isRoutingViewVisible());
    EXPECT_TRUE (! ed.isRoutingCircularMode());
    const int shrunkEditorH = ed.getHeight();
    EXPECT_TRUE (shrunkEditorH <= 380);

    // Locate unified brand+build badge (tooltip == "routing") and layout mode toggle button
    juce::Component* brandComp = nullptr;
    juce::Button* modeBtn = nullptr;
    RoutingDiagram* routingComp = nullptr;
    for (int i = 0; i < ed.getNumChildComponents(); ++i)
    {
        auto* c = ed.getChildComponent (i);
        if (auto* r = dynamic_cast<RoutingDiagram*> (c))
            routingComp = r;
        else if (auto* tt = dynamic_cast<juce::TooltipClient*> (c))
            if (tt->getTooltip() == "routing")
                brandComp = c;

        if (auto* b = dynamic_cast<juce::Button*> (c))
            if (dynamic_cast<juce::TextButton*> (c) == nullptr)
                modeBtn = b;
    }
    EXPECT_TRUE (brandComp != nullptr && modeBtn != nullptr && routingComp != nullptr);
    if (brandComp == nullptr || modeBtn == nullptr || routingComp == nullptr)
        return;

    auto& desktop = juce::Desktop::getInstance();
    auto src = desktop.getMainMouseSource();
    const auto mods = juce::ModifierKeys::leftButtonModifier;
    const auto now = juce::Time::getCurrentTime();

    // 1. Brand+build unit must NOT visually change or underline when clicked
    const auto badgeImgClosed = brandComp->createComponentSnapshot (brandComp->getLocalBounds());
    const auto badgePt = brandComp->getLocalBounds().getCentre().toFloat();
    brandComp->mouseDown (juce::MouseEvent (src, badgePt, mods, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, brandComp, brandComp, now, badgePt, now, 1, false));
    brandComp->mouseUp   (juce::MouseEvent (src, badgePt, juce::ModifierKeys(), 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, brandComp, brandComp, now, badgePt, now, 1, false));
    const auto badgeImgOpen = brandComp->createComponentSnapshot (brandComp->getLocalBounds());

    EXPECT_TRUE (badgeImgClosed.getWidth() == badgeImgOpen.getWidth() && badgeImgClosed.getHeight() == badgeImgOpen.getHeight());
    bool anyBadgePixelDiff = false;
    for (int py = 0; py < badgeImgClosed.getHeight() && ! anyBadgePixelDiff; ++py)
        for (int px = 0; px < badgeImgClosed.getWidth(); ++px)
            if (badgeImgClosed.getPixelAt (px, py) != badgeImgOpen.getPixelAt (px, py))
                anyBadgePixelDiff = true;
    EXPECT_TRUE (! anyBadgePixelDiff);

    EXPECT_TRUE (ed.isRoutingViewVisible());
    EXPECT_TRUE (routingComp->isVisible());
    EXPECT_TRUE (ed.getHeight() >= 480);

    // 1b. Verify 8-tap parallel schematic is horizontally centered (not hugging the far left) and per-tap CPU/RAM/pulse work
    proc.setAllTapsSerialBlend (0.0f);
    proc.setActiveTapCount (8);
    ed.resized();
    routingComp->setCircularMode (false);
    const auto parallelBox0 = routingComp->getTapNodeBounds (0);
    const float diagCentreX = routingComp->getLocalBounds().toFloat().getCentreX();
    EXPECT_TRUE (std::abs (parallelBox0.getCentreX() - diagCentreX) < 120.0f);
    EXPECT_TRUE (proc.getTapMemoryBytes (0) > 1024u);

    proc.prepareToPlay (48000.0, 256);
    if (auto* tParam = proc.getAPVTS().getParameter ("timeMs"))
        tParam->setValueNotifyingHost (tParam->convertTo0to1 (4.0f));
    juce::MidiBuffer dummyMidi;
    for (int blk = 0; blk < 4; ++blk)
    {
        juce::AudioBuffer<float> burst (2, 256);
        for (int s = 0; s < 256; ++s)
        {
            const float v = 0.6f * std::sin (0.2f * static_cast<float> (s));
            burst.setSample (0, s, v);
            burst.setSample (1, s, v);
        }
        proc.processBlock (burst, dummyMidi);
    }
    EXPECT_TRUE (proc.getTapCpuPercent (0) >= 0.0f);
    EXPECT_TRUE (proc.getTap (0).consumeOutputPeak() > 0.01f);

    proc.setTapSerialBlendParam (1, 1.0f);
    proc.setActiveTapCount (2);
    if (auto* tParam = proc.getAPVTS().getParameter ("timeMs"))
        tParam->setValueNotifyingHost (tParam->convertTo0to1 (500.0f));
    ed.resized();

    // 2. While in Routing View, clicking LayoutModeButton toggles Schematic <-> Circular without altering stackVertical
    const bool prevStackVert = proc.getStackVerticalPref();
    if (modeBtn->onClick)
        modeBtn->onClick();
    EXPECT_TRUE (ed.isRoutingCircularMode());
    EXPECT_TRUE (routingComp->isCircularMode());
    EXPECT_TRUE (proc.getStackVerticalPref() == prevStackVert);

    if (modeBtn->onClick)
        modeBtn->onClick();
    EXPECT_TRUE (! ed.isRoutingCircularMode());
    EXPECT_TRUE (! routingComp->isCircularMode());

    // 3. Verify non-overlapping, in-bounds tap nodes across 2, 8, and 16 taps in both Schematic and Circular modes
    for (int count : { 2, 8, 16 })
    {
        proc.setActiveTapCount (count);
        ed.resized();

        for (bool circular : { false, true })
        {
            routingComp->setCircularMode (circular);
            const auto diagBounds = routingComp->getLocalBounds().toFloat();

            for (int i = 0; i < count; ++i)
            {
                const auto ni = routingComp->getTapNodeBounds (i);
                EXPECT_TRUE (! ni.isEmpty());
                EXPECT_TRUE (diagBounds.contains (ni.getCentre()));
                for (int j = i + 1; j < count; ++j)
                {
                    const auto nj = routingComp->getTapNodeBounds (j);
                    EXPECT_TRUE (! ni.intersects (nj));
                }
            }
        }
    }

    // 4. Verify tapping playhead opens inline name editing, clicking P/S badge toggles P/S, vertical drag adjusts DB, and double-click opens GUI
    proc.setActiveTapCount (6);
    routingComp->setCircularMode (false);
    int openedTapGui = -1;
    routingComp->onOpenTapGui = [&] (int idx) { openedTapGui = idx; };

    // 4a. Tapping center of Playhead 1 in Schematic mode opens inline name editor and commits custom name
    const auto tap1Box = routingComp->getTapNodeBounds (1);
    const auto tap1Pt = tap1Box.getCentre();
    routingComp->mouseDown (juce::MouseEvent (src, tap1Pt, mods, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, routingComp, routingComp, now, tap1Pt, now, 1, false));
    routingComp->mouseUp   (juce::MouseEvent (src, tap1Pt, juce::ModifierKeys(), 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, routingComp, routingComp, now, tap1Pt, now, 1, false));
    EXPECT_TRUE (routingComp->isEditingTapName());
    EXPECT_TRUE (routingComp->getEditingTapIndex() == 1);
    if (auto* nameEd = routingComp->getActiveNameEditor())
        nameEd->setText ("Warm Tape", false);
    routingComp->commitNameEdit();
    EXPECT_TRUE (! routingComp->isEditingTapName());
    EXPECT_TRUE (proc.getTapCustomName (1) == "Warm Tape");

    // 4b. Tapping Playhead 0 in Circular Tape-Loop mode also opens inline name editor and commits custom name
    routingComp->setCircularMode (true);
    const auto tap0CircPt = routingComp->getTapNodeBounds (0).getCentre();
    routingComp->mouseDown (juce::MouseEvent (src, tap0CircPt, mods, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, routingComp, routingComp, now, tap0CircPt, now, 1, false));
    routingComp->mouseUp   (juce::MouseEvent (src, tap0CircPt, juce::ModifierKeys(), 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, routingComp, routingComp, now, tap0CircPt, now, 1, false));
    EXPECT_TRUE (routingComp->isEditingTapName());
    if (auto* nameEd0 = routingComp->getActiveNameEditor())
        nameEd0->setText ("Slap Head", false);
    routingComp->commitNameEdit();
    EXPECT_TRUE (proc.getTapCustomName (0) == "Slap Head");

    // 4c. Clicking the P/S badge in the top-right corner of Playhead 1 toggles P <-> S
    routingComp->setCircularMode (false);
    const float prevSerial = proc.getTapSerialBlend (1);
    const auto tap1RouteBadgePt = juce::Point<float> (tap1Box.getRight() - 10.0f, tap1Box.getY() + 8.0f);
    routingComp->mouseDown (juce::MouseEvent (src, tap1RouteBadgePt, mods, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, routingComp, routingComp, now, tap1RouteBadgePt, now, 1, false));
    routingComp->mouseUp   (juce::MouseEvent (src, tap1RouteBadgePt, juce::ModifierKeys(), 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, routingComp, routingComp, now, tap1RouteBadgePt, now, 1, false));
    EXPECT_TRUE (std::abs (proc.getTapSerialBlend (1) - prevSerial) > 0.5f);

    auto* gain1 = proc.getAPVTS().getParameter ("tap1gain");
    GestureCounter gCounter;
    if (gain1 != nullptr)
        gain1->addListener (&gCounter);
    const float initialG1 = getRawParam (proc, "tap1gain");
    const auto tap1DragPt = routingComp->getTapNodeBounds (1).getCentre();
    routingComp->mouseDown (juce::MouseEvent (src, tap1DragPt, mods, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, routingComp, routingComp, now, tap1DragPt, now, 1, false));
    routingComp->mouseDrag (juce::MouseEvent (src, tap1DragPt + juce::Point<float> (0.0f, -30.0f), mods, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, routingComp, routingComp, now, tap1DragPt, now, 1, false));
    routingComp->mouseUp   (juce::MouseEvent (src, tap1DragPt + juce::Point<float> (0.0f, -30.0f), juce::ModifierKeys(), 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, routingComp, routingComp, now, tap1DragPt, now, 1, false));
    EXPECT_TRUE (getRawParam (proc, "tap1gain") > initialG1 + 0.05f);
    EXPECT_TRUE (gCounter.begins == 1 && gCounter.ends == 1);
    if (gain1 != nullptr)
        gain1->removeListener (&gCounter);

    routingComp->mouseDoubleClick (juce::MouseEvent (src, tap1DragPt, mods, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, routingComp, routingComp, now, tap1DragPt, now, 2, false));
    EXPECT_TRUE (openedTapGui == 1);

    // 5. Clicking brand lockup again returns to normal editor, shrinks back for 2 taps, and timeline handle tap also edits name
    proc.setActiveTapCount (2);
    brandComp->mouseDown (juce::MouseEvent (src, badgePt, mods, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, brandComp, brandComp, now, badgePt, now, 1, false));
    brandComp->mouseUp   (juce::MouseEvent (src, badgePt, juce::ModifierKeys(), 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, brandComp, brandComp, now, badgePt, now, 1, false));
    EXPECT_TRUE (! ed.isRoutingViewVisible());
    EXPECT_TRUE (ed.getHeight() <= 380);

    if (auto* tl = findTimelineChild (ed))
    {
        const auto h0 = tl->getTapHandlePosition (0);
        tl->mouseDown (juce::MouseEvent (src, h0, mods, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, tl, tl, now, h0, now, 1, false));
        tl->mouseUp   (juce::MouseEvent (src, h0, juce::ModifierKeys(), 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, tl, tl, now, h0, now, 1, false));
        EXPECT_TRUE (tl->isEditingTapName());
        if (auto* tlEd = tl->getActiveNameEditor())
        {
            tlEd->setText ("Lead Tap", false);
            if (tlEd->onTextChange)
                tlEd->onTextChange();
        }
        EXPECT_TRUE (proc.getTapCustomName (0) == "Lead Tap");
        tl->commitNameEdit();
        EXPECT_TRUE (proc.getTapCustomName (0) == "Lead Tap");

        // Double-clicking an empty tap handle on timeline opens "Load" via MegaDelayEditor
        int timelineLoadTap = -1;
        ed.onShowLoadMenuForTest = [&] (int tapIdx) { timelineLoadTap = tapIdx; };
        const auto h1 = tl->getTapHandlePosition (1);
        tl->mouseDoubleClick (juce::MouseEvent (src, h1, mods, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, tl, tl, now, h1, now, 2, false));
        EXPECT_TRUE (timelineLoadTap == 1);
    }
}

void testFeedbackSourceAndZoneB()
{
    // 1. Feedback tap source: FB Last vs FB All
    // With 2 taps: Tap 0 at 1/4 (10 ms) and Tap 1 at 1/1 (40 ms), feedback = 0.75:
    // - In FB Last mode (default false), the first feedback repeat returns after ~40 ms (not at 20 ms!)
    // - In FB All mode (true), Tap 0 also feeds back, so a repeat appears right around ~20 ms!
    auto measureEarlyRepeatPeak = [] (bool fbAll) -> float
    {
        MegaDelayProcessor p;
        p.prepareToPlay (48000.0, 64);
        p.setActiveTapCount (2);
        setFloatParam (p, "timeMs", 40.0f);
        setFloatParam (p, "feedback", 0.78f);
        setFloatParam (p, "mix", 1.0f);
        setBoolParam (p, "killDry", true);
        setChoiceParam (p, "tap0subdiv", 2); // 1/16 -> 10 ms (480 samples)
        setChoiceParam (p, "tap1subdiv", 8); // 1/4  -> 40 ms (1920 samples)
        p.setFeedbackAllTaps (fbAll);

        juce::MidiBuffer midi;
        float peakAt20ms = 0.0f;
        int sampleCursor = 0;
        for (int b = 0; b < 24; ++b)
        {
            juce::AudioBuffer<float> blk (2, 64);
            blk.clear();
            if (b == 0)
            {
                for (int s = 0; s < 32; ++s)
                {
                    const float v = 0.8f * std::sin (juce::MathConstants<float>::twoPi * static_cast<float> (s) / 16.0f);
                    blk.setSample (0, s, v);
                    blk.setSample (1, s, v);
                }
            }
            p.processBlock (blk, midi);

            for (int s = 0; s < 64; ++s)
            {
                const int idx = sampleCursor + s;
                // Window 900..1250 samples (~18.7 ms .. 26 ms): catches 2x Tap 0 (20 ms) before Tap 1 (40 ms)!
                if (idx >= 900 && idx <= 1250)
                    peakAt20ms = juce::jmax (peakAt20ms, std::abs (blk.getSample (0, s)));
            }
            sampleCursor += 64;
        }
        return peakAt20ms;
    };

    const float earlyLast = measureEarlyRepeatPeak (false);
    const float earlyAll  = measureEarlyRepeatPeak (true);
    EXPECT_TRUE (earlyLast < 0.02f);
    EXPECT_TRUE (earlyAll > 0.20f);

    // 2. Pillar 1: Spacing modes (Golden, Bounce, Euclid), Taper (-1..+1), Drag (5-40 ms cluster)
    {
        MegaDelayProcessor p;
        p.prepareToPlay (48000.0, 128);
        p.setActiveTapCount (6);
        setFloatParam (p, "timeMs", 500.0f);

        setChoiceParam (p, "spacingMode", 1); // Golden
        const float g0 = p.getTapEffectiveDelayMs (0);
        const float g5 = p.getTapEffectiveDelayMs (5);
        EXPECT_TRUE (g0 < g5 && g5 <= 505.0f);

        setChoiceParam (p, "spacingMode", 2); // Bounce
        EXPECT_TRUE (p.getTapEffectiveDelayMs (1) > p.getTapEffectiveDelayMs (0));

        setChoiceParam (p, "spacingMode", 3); // Euclid
        EXPECT_TRUE (p.getTapEffectiveDelayMs (5) > p.getTapEffectiveDelayMs (0));

        setFloatParam (p, "drag", 1.0f); // Full cluster: compresses all taps into ~5-40 ms
        EXPECT_TRUE (p.getTapEffectiveDelayMs (0) >= 4.5f && p.getTapEffectiveDelayMs (5) <= 42.0f);
        setFloatParam (p, "drag", 0.0f);

        setFloatParam (p, "taper", -1.0f); // Natural decay
        EXPECT_TRUE (p.getTapTaperedGain (0) > p.getTapTaperedGain (5));
        setFloatParam (p, "taper", 1.0f); // Reverse swell
        EXPECT_TRUE (p.getTapTaperedGain (5) > p.getTapTaperedGain (0));

        // Delay Off mode sets effective delay to 0.0 ms
        setBoolParam (p, "delayOff", true);
        EXPECT_NEAR (p.getTapEffectiveDelayMs (0), 0.0f, 1e-4);
        EXPECT_NEAR (p.getTapEffectiveDelayMs (5), 0.0f, 1e-4);
    }

    // 3. Pillar 2 & Pillar 3: Preamp drive, 12-Bit DAC, 4X Clock, Per-Tap Reverse, +12 Pitch, 24LP Resonance, Dispersion, Attack
    {
        MegaDelayProcessor p;
        p.prepareToPlay (48000.0, 128);
        p.setActiveTapCount (2);
        setFloatParam (p, "timeMs", 20.0f);
        setFloatParam (p, "mix", 1.0f);
        setBoolParam (p, "killDry", true);
        setChoiceParam (p, "preampModel", 1); // EP-3
        setFloatParam (p, "preampDrive", 0.75f);
        setChoiceParam (p, "dacModel", 3);    // 12-Bit
        setChoiceParam (p, "clockMult", 2);   // 4X

        setBoolParam (p, "tap0reverse", true);
        setChoiceParam (p, "tap0pitch", 6);   // +12 semitones
        setChoiceParam (p, "tap0fltMode", 1); // 24LP
        setFloatParam (p, "tap0hiCut", 1800.0f);
        setFloatParam (p, "tap0res", 0.88f);
        setFloatParam (p, "tap0disp", 0.7f);
        setFloatParam (p, "tap0attack", 0.5f);
        EXPECT_TRUE (p.hasActiveTapZoneBEffects (0));
        EXPECT_TRUE (! p.hasActiveTapZoneBEffects (1));

        juce::MidiBuffer midi;
        float peakOut = 0.0f;
        for (int b = 0; b < 24; ++b)
        {
            juce::AudioBuffer<float> sig (2, 128);
            for (int s = 0; s < 128; ++s)
            {
                const float v = (b < 8) ? (0.5f * std::sin (0.12f * static_cast<float> (b * 128 + s))) : 0.0f;
                sig.setSample (0, s, v);
                sig.setSample (1, s, v);
            }
            p.processBlock (sig, midi);
            for (int s = 0; s < 128; ++s)
            {
                const float outL = sig.getSample (0, s);
                const float outR = sig.getSample (1, s);
                EXPECT_TRUE (std::isfinite (outL) && std::isfinite (outR));
                peakOut = juce::jmax (peakOut, std::abs (outL));
            }
        }
        EXPECT_TRUE (peakOut > 0.01f && peakOut <= 1.05f);
    }

    // 4. Pillar 4: Freeze buffer sustain + TC 2290 Dynamic Ducking
    {
        MegaDelayProcessor p;
        p.prepareToPlay (48000.0, 128);
        p.setActiveTapCount (2);
        setFloatParam (p, "timeMs", 15.0f);
        setFloatParam (p, "feedback", 0.0f); // Even with 0% feedback, Freeze holds the buffer indefinitely!
        setFloatParam (p, "mix", 1.0f);
        setBoolParam (p, "killDry", true);

        juce::MidiBuffer midi;
        for (int b = 0; b < 12; ++b)
        {
            juce::AudioBuffer<float> sig (2, 128);
            for (int s = 0; s < 128; ++s)
            {
                const float v = 0.6f * std::sin (0.15f * static_cast<float> (b * 128 + s));
                sig.setSample (0, s, v);
                sig.setSample (1, s, v);
            }
            p.processBlock (sig, midi);
        }

        setBoolParam (p, "freeze", true);
        float frozenTailPeak = 0.0f;
        for (int b = 0; b < 40; ++b)
        {
            juce::AudioBuffer<float> silence (2, 128);
            silence.clear();
            p.processBlock (silence, midi);
            if (b >= 30)
            {
                for (int s = 0; s < 128; ++s)
                    frozenTailPeak = juce::jmax (frozenTailPeak, std::abs (silence.getSample (0, s)));
            }
        }
        EXPECT_TRUE (frozenTailPeak > 0.05f);

        // Dynamic ducking attenuates wet signal while hot dry input is present
        float hotDuckPeak = 0.0f;
        setFloatParam (p, "duck", 1.0f);
        for (int b = 0; b < 10; ++b)
        {
            juce::AudioBuffer<float> hotDry (2, 128);
            for (int s = 0; s < 128; ++s)
            {
                hotDry.setSample (0, s, 0.9f);
                hotDry.setSample (1, s, 0.9f);
            }
            p.processBlock (hotDry, midi);
            if (b == 9)
            {
                for (int s = 0; s < 128; ++s)
                    hotDuckPeak = juce::jmax (hotDuckPeak, std::abs (hotDry.getSample (0, s)));
            }
        }
        EXPECT_TRUE (hotDuckPeak < frozenTailPeak * 0.65f);
    }
}

void testVoiceDrawerAndPerTapFxUi()
{
    MegaDelayProcessor proc;
    MegaDelayEditor ed (proc);

    // 1. Verify "FB Tap:" label + "Last"/"All" button next to "Trails", and "Voice" right of tap count near Row/Col
    juce::TextButton* trailsComp = nullptr;
    juce::Label* fbTapLblComp = nullptr;
    juce::TextButton* fbSrcComp = nullptr;
    juce::TextButton* addTapComp = nullptr;
    juce::TextButton* voiceBtnComp = nullptr;
    juce::Button* layoutBtnComp = nullptr;
    juce::Component* brandComp = nullptr;
    juce::Label* timeLblComp = nullptr;
    for (int i = 0; i < ed.getNumChildComponents(); ++i)
    {
        auto* child = ed.getChildComponent (i);
        if (auto* b = dynamic_cast<juce::TextButton*> (child))
        {
            if (b->getButtonText() == "Trails")
                trailsComp = b;
            else if (b->getButtonText() == "Last" || b->getButtonText() == "All")
                fbSrcComp = b;
            else if (b->getButtonText() == "+")
                addTapComp = b;
            else if (b->getButtonText() == "Voice")
                voiceBtnComp = b;
        }
        else if (auto* l = dynamic_cast<juce::Label*> (child))
        {
            if (l->getText() == "FB Tap:")
                fbTapLblComp = l;
            else if (l->getText() == "Time")
                timeLblComp = l;
        }
        else if (auto* btn = dynamic_cast<juce::Button*> (child))
        {
            layoutBtnComp = btn;
        }
        else if (auto* tt = dynamic_cast<juce::TooltipClient*> (child))
        {
            if (tt->getTooltip() == "routing")
                brandComp = child;
        }
    }
    EXPECT_TRUE (trailsComp != nullptr && fbTapLblComp != nullptr && fbSrcComp != nullptr && voiceBtnComp != nullptr);
    EXPECT_TRUE (addTapComp != nullptr && layoutBtnComp != nullptr && brandComp != nullptr && timeLblComp != nullptr);
    if (brandComp != nullptr && timeLblComp != nullptr)
    {
        // Generous horizontal buffer between Mega Delay MD-1 badge and Time slider
        EXPECT_TRUE (timeLblComp->getX() - brandComp->getRight() >= 18);
    }
    if (addTapComp != nullptr && voiceBtnComp != nullptr && layoutBtnComp != nullptr)
    {
        // Voice sits immediately right of tap count editor (+) and immediately left of Row/Col toggle
        EXPECT_TRUE (voiceBtnComp->getX() > addTapComp->getRight());
        EXPECT_TRUE (voiceBtnComp->getX() - addTapComp->getRight() <= 10);
        EXPECT_TRUE (layoutBtnComp->getX() > voiceBtnComp->getRight());
        EXPECT_TRUE (layoutBtnComp->getX() - voiceBtnComp->getRight() <= 10);
    }
    if (trailsComp != nullptr && fbTapLblComp != nullptr && fbSrcComp != nullptr)
    {
        EXPECT_TRUE (fbTapLblComp->getX() > trailsComp->getRight());
        EXPECT_TRUE (fbSrcComp->getX() >= fbTapLblComp->getRight());
        EXPECT_TRUE (! proc.isFeedbackAllTaps());
        if (fbSrcComp->onClick)
            fbSrcComp->onClick();
        EXPECT_TRUE (proc.isFeedbackAllTaps());
        EXPECT_TRUE (fbSrcComp->getButtonText() == "All");
    }

    // 2. Open Voice drawer and expand Tap 0 FX ("FX" -> "DLY") & VOX sub-row in Row mode -> verify invariants
    EXPECT_TRUE (! ed.isVoiceDrawerVisible());
    if (voiceBtnComp != nullptr && voiceBtnComp->onClick)
        voiceBtnComp->onClick();
    EXPECT_TRUE (ed.isVoiceDrawerVisible());

    for (int i = 0; i < ed.getNumChildComponents(); ++i)
    {
        if (auto* vp = dynamic_cast<juce::Viewport*> (ed.getChildComponent (i)))
        {
            if (auto* cont = vp->getViewedComponent())
            {
                if (cont->getNumChildComponents() > 0)
                {
                    auto* strip0 = cont->getChildComponent (0);
                    // Sleep button is hidden in Delay mode before clicking FX
                    for (int c = 0; c < strip0->getNumChildComponents(); ++c)
                        if (auto* b = dynamic_cast<juce::TextButton*> (strip0->getChildComponent (c)))
                            if (b->getTooltip() == "Auto sleep tap")
                                EXPECT_TRUE (! b->isVisible());

                    for (int c = 0; c < strip0->getNumChildComponents(); ++c)
                        if (auto* b = dynamic_cast<juce::TextButton*> (strip0->getChildComponent (c)))
                            if (b->getButtonText() == "FX" && b->onClick)
                            {
                                b->onClick();
                                EXPECT_TRUE (b->getButtonText() == "DLY");
                            }

                    // Sleep button is now visible in FX mode
                    for (int c = 0; c < strip0->getNumChildComponents(); ++c)
                        if (auto* b = dynamic_cast<juce::TextButton*> (strip0->getChildComponent (c)))
                            if (b->getTooltip() == "Auto sleep tap")
                                EXPECT_TRUE (b->isVisible());

                    for (int c = 0; c < strip0->getNumChildComponents(); ++c)
                        if (auto* b = dynamic_cast<juce::TextButton*> (strip0->getChildComponent (c)))
                            if (b->getButtonText() == "VOX" && b->onClick)
                                b->onClick();
                }
            }
        }
    }

    ed.setSize (1064, ed.getHeight());
    verifyTopBarNoOverlap (ed, 96);
    juce::StringArray rowVoiceLabels, rowVoiceBtns;
    collectLabelsAndCheckControlsRecursive (ed, true, rowVoiceLabels, rowVoiceBtns);
    EXPECT_TRUE (rowVoiceLabels.contains ("GRID"));
    EXPECT_TRUE (rowVoiceLabels.contains ("TAPER"));
    EXPECT_TRUE (rowVoiceLabels.contains ("PRE"));
    EXPECT_TRUE (rowVoiceLabels.contains ("DUCK"));
    EXPECT_TRUE (rowVoiceLabels.contains ("MACRO"));
    EXPECT_TRUE (rowVoiceLabels.contains ("XOVR"));
    EXPECT_TRUE (rowVoiceLabels.contains ("STEREO"));
    EXPECT_TRUE (rowVoiceLabels.contains ("ERA"));
    EXPECT_TRUE (rowVoiceLabels.contains ("DENS"));
    EXPECT_TRUE (rowVoiceLabels.contains ("MORPH"));
    EXPECT_TRUE (rowVoiceLabels.contains ("PITCH"));
    EXPECT_TRUE (rowVoiceLabels.contains ("RES"));
    EXPECT_TRUE (rowVoiceBtns.contains ("DLY"));
    EXPECT_TRUE (rowVoiceBtns.contains ("VOX"));
    EXPECT_TRUE (rowVoiceBtns.contains ("Shape"));
    EXPECT_TRUE (rowVoiceBtns.contains ("Freeze"));
    EXPECT_TRUE (rowVoiceBtns.contains ("Loop"));
    EXPECT_TRUE (rowVoiceBtns.contains ("Rubber"));
    EXPECT_TRUE (rowVoiceBtns.contains ("Map"));
    EXPECT_TRUE (rowVoiceBtns.contains ("Set A"));
    EXPECT_TRUE (rowVoiceBtns.contains ("Set B"));
    EXPECT_TRUE (rowVoiceBtns.contains ("REV"));
    EXPECT_TRUE (rowVoiceBtns.contains ("MAC"));

    // Verify momentary press-and-hold "Rubber" switch sets & clears processor atomic on mouseDown / mouseUp
    auto& desktop = juce::Desktop::getInstance();
    auto src = desktop.getMainMouseSource();
    const auto mods = juce::ModifierKeys::leftButtonModifier;
    const auto now = juce::Time::getCurrentTime();
    bool testedRubberHold = false;
    for (int i = 0; i < ed.getNumChildComponents(); ++i)
    {
        auto* child = ed.getChildComponent (i);
        for (int k = 0; k < child->getNumChildComponents(); ++k)
        {
            if (auto* b = dynamic_cast<juce::TextButton*> (child->getChildComponent (k)))
            {
                if (b->getButtonText() == "Rubber")
                {
                    auto* comp = static_cast<juce::Component*> (b);
                    const auto pt = b->getLocalBounds().getCentre().toFloat();
                    comp->mouseDown (juce::MouseEvent (src, pt, mods, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, comp, comp, now, pt, now, 1, false));
                    EXPECT_TRUE (proc.isMomentaryRubber());
                    comp->mouseUp   (juce::MouseEvent (src, pt, juce::ModifierKeys(), 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, comp, comp, now, pt, now, 1, false));
                    EXPECT_TRUE (! proc.isMomentaryRubber());
                    testedRubberHold = true;
                }
            }
        }
    }
    EXPECT_TRUE (testedRubberHold);

    // 3. Switch to narrow 2-tap Column mode (580 px) with Voice drawer & Tap 0 FX open -> verify compact layout invariants
    proc.setActiveTapCount (2);
    proc.setStackVerticalPref (false);
    MegaDelayEditor edCol (proc);
    edCol.toggleVoiceDrawer();
    for (int i = 0; i < edCol.getNumChildComponents(); ++i)
        if (auto* vp = dynamic_cast<juce::Viewport*> (edCol.getChildComponent (i)))
            if (auto* cont = vp->getViewedComponent())
                if (cont->getNumChildComponents() > 0)
                {
                    auto* strip0 = cont->getChildComponent (0);
                    for (int c = 0; c < strip0->getNumChildComponents(); ++c)
                        if (auto* b = dynamic_cast<juce::TextButton*> (strip0->getChildComponent (c)))
                            if (b->getButtonText() == "FX" && b->onClick)
                                b->onClick();
                    for (int c = 0; c < strip0->getNumChildComponents(); ++c)
                        if (auto* b = dynamic_cast<juce::TextButton*> (strip0->getChildComponent (c)))
                            if (b->getButtonText() == "VOX" && b->onClick)
                                b->onClick();
                }

    edCol.setSize (580, edCol.getHeight());
    verifyTopBarNoOverlap (edCol, 120);
    juce::StringArray colVoiceLabels, colVoiceBtns;
    collectLabelsAndCheckControlsRecursive (edCol, false, colVoiceLabels, colVoiceBtns);
    EXPECT_TRUE (colVoiceBtns.contains ("FB Comp"));
    EXPECT_TRUE (colVoiceBtns.contains ("DLY"));
    EXPECT_TRUE (colVoiceBtns.contains ("VOX"));
    EXPECT_TRUE (colVoiceBtns.contains ("REV"));

    // Verify double-clicking delay readout MS on TapStrip edits free delay time without opening Load menu,
    // and verify plugin type-to-filter + enable/disable check toggles!
    {
        MegaDelayProcessor pEdit;
        pEdit.prepareToPlay (48000.0, 128);
        MegaDelayEditor edMs (pEdit);
        bool loadMenuOpened = false;
        edMs.onShowLoadMenuForTest = [&] (int) { loadMenuOpened = true; };

        juce::Component* strip0 = nullptr;
        juce::Label* msLabel = nullptr;
        for (int i = 0; i < edMs.getNumChildComponents(); ++i)
            if (auto* vp = dynamic_cast<juce::Viewport*> (edMs.getChildComponent (i)))
                if (auto* cont = vp->getViewedComponent())
                    if (cont->getNumChildComponents() > 0)
                        strip0 = cont->getChildComponent (0);

        EXPECT_TRUE (strip0 != nullptr);
        if (strip0 != nullptr)
        {
            for (int c = 0; c < strip0->getNumChildComponents(); ++c)
                if (auto* l = dynamic_cast<juce::Label*> (strip0->getChildComponent (c)))
                    if (l->getText().endsWith (" MS"))
                        msLabel = l;

            EXPECT_TRUE (msLabel != nullptr);
            if (msLabel != nullptr)
            {
                const auto pt = msLabel->getBounds().getCentre().toFloat();
                strip0->mouseDoubleClick (juce::MouseEvent (src, pt, mods, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, strip0, strip0, now, pt, now, 2, false));
                EXPECT_TRUE (! loadMenuOpened);

                juce::TextEditor* delayEd = nullptr;
                for (int c = 0; c < strip0->getNumChildComponents(); ++c)
                    if (auto* te = dynamic_cast<juce::TextEditor*> (strip0->getChildComponent (c)))
                        if (te->getName() == "TapDelayMsEditor")
                            delayEd = te;

                EXPECT_TRUE (delayEd != nullptr);
                if (delayEd != nullptr)
                {
                    delayEd->setText ("333.5", false);
                    delayEd->keyPressed (juce::KeyPress (juce::KeyPress::returnKey));
                }
                EXPECT_TRUE (pEdit.isTapUsingFreeTime (0));
                EXPECT_NEAR (pEdit.getTapEffectiveDelayMs (0), 333.5f, 1.0);
            }
        }

        // Verify Plugin filtering and check-toggle enable/disable state
        juce::PluginDescription d1, d2;
        d1.name = "Vintage Chorus";
        d1.manufacturerName = "Acme Audio";
        d1.category = "Modulation";
        d1.pluginFormatName = "VST3";
        d1.fileOrIdentifier = "/tmp/fake_chorus.vst3";

        d2.name = "Plate Hall";
        d2.manufacturerName = "Studio DSP";
        d2.category = "Reverb";
        d2.pluginFormatName = "AudioUnit";
        d2.fileOrIdentifier = "/tmp/fake_plate.component";

        pEdit.getKnownPlugins().addType (d1);
        pEdit.getKnownPlugins().addType (d2);

        EXPECT_TRUE (pEdit.getFilteredKnownPlugins ("chorus", true).size() >= 1);
        EXPECT_TRUE (pEdit.getFilteredKnownPlugins ("plate acme", true).isEmpty());
        EXPECT_TRUE (pEdit.isPluginEnabledForLoad (d1));

        pEdit.setPluginEnabledForLoad (d1, false);
        EXPECT_TRUE (! pEdit.isPluginEnabledForLoad (d1));
        EXPECT_TRUE (pEdit.getFilteredKnownPlugins ("vintage chorus", true).isEmpty());
        EXPECT_TRUE (pEdit.getFilteredKnownPlugins ("vintage chorus", false).size() == 1);

        pEdit.setPluginEnabledForLoad (d1, true);
        pEdit.getKnownPlugins().removeType (d1);
        pEdit.getKnownPlugins().removeType (d2);
    }
    // Verify MultitapTimeline per-tap output VU meters light up on active taps and stay 0 on muted taps
    {
        MegaDelayProcessor pVu;
        pVu.prepareToPlay (48000.0, 128);
        pVu.setActiveTapCount (2);
        setFloatParam (pVu, "timeMs", 8.0f);
        setBoolParam (pVu, "tap1mute", true);
        juce::MidiBuffer m;
        for (int b = 0; b < 6; ++b)
        {
            juce::AudioBuffer<float> sig (2, 128);
            for (int s = 0; s < 128; ++s)
            {
                const float v = 0.7f * std::sin (0.18f * static_cast<float> (b * 128 + s));
                sig.setSample (0, s, v);
                sig.setSample (1, s, v);
            }
            pVu.processBlock (sig, m);
        }
        MultitapTimeline tlVu (pVu);
        tlVu.setBounds (0, 0, 1000, 104);
        tlVu.advanceMeters (1.0f / 30.0f);
        EXPECT_TRUE (tlVu.getTapVuLevel (0) > 0.25f);
        EXPECT_NEAR (tlVu.getTapVuLevel (1), 0.0f, 1e-4);
    }

    // Verify fluid horizontal tap dragging by default, "Hold Shift to quantize" tooltip, and Shift-quantize snapping
    {
        MegaDelayProcessor pFluid;
        pFluid.prepareToPlay (48000.0, 128);
        pFluid.setActiveTapCount (2);
        setFloatParam (pFluid, "timeMs", 500.0f);
        MultitapTimeline tl (pFluid);
        tl.setBounds (0, 0, 1000, 104);

        const auto h0 = tl.getTapHandlePosition (0);
        tl.mouseMove (juce::MouseEvent (src, h0, juce::ModifierKeys(), 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, &tl, &tl, now, h0, now, 0, false));
        EXPECT_TRUE (tl.getTooltip() == "Hold Shift to quantize");
        EXPECT_TRUE (countWords (tl.getTooltip()) <= 4);

        // Axis max for 2 default taps (125 ms & 166.7 ms) is ~175 ms; drag to x=600 (~105.6 ms, mid-way between 1/16T=83.3ms and 1/16=125ms)
        const juce::Point<float> dragTarget (600.0f, h0.y);
        tl.mouseDown (juce::MouseEvent (src, h0, mods, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, &tl, &tl, now, h0, now, 1, false));
        tl.mouseDrag (juce::MouseEvent (src, dragTarget, mods, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, &tl, &tl, now, h0, now, 1, false));
        tl.mouseUp   (juce::MouseEvent (src, dragTarget, juce::ModifierKeys(), 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, &tl, &tl, now, h0, now, 1, false));

        const float fluidMs = pFluid.getTapEffectiveDelayMs (0);
        EXPECT_TRUE (pFluid.isTapUsingFreeTime (0));
        EXPECT_TRUE (fluidMs > 90.0f && fluidMs < 118.0f);

        // Now drag with Shift held -> snaps cleanly to subdivision (83.3 ms or 125.0 ms) and clears freeTime!
        const auto hFluid = tl.getTapHandlePosition (0);
        const auto shiftMods = juce::ModifierKeys (juce::ModifierKeys::leftButtonModifier | juce::ModifierKeys::shiftModifier);
        tl.mouseDown (juce::MouseEvent (src, hFluid, shiftMods, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, &tl, &tl, now, hFluid, now, 1, false));
        tl.mouseDrag (juce::MouseEvent (src, hFluid + juce::Point<float> (12.0f, 0.0f), shiftMods, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, &tl, &tl, now, hFluid, now, 1, false));
        tl.mouseUp   (juce::MouseEvent (src, hFluid + juce::Point<float> (12.0f, 0.0f), juce::ModifierKeys::shiftModifier, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, &tl, &tl, now, hFluid, now, 1, false));

        EXPECT_TRUE (! pFluid.isTapUsingFreeTime (0));
        const float snappedMs = pFluid.getTapEffectiveDelayMs (0);
        EXPECT_TRUE (std::abs (snappedMs - 83.3f) < 1.0f || std::abs (snappedMs - 125.0f) < 1.0f);
    }

    // Verify 7-tap serial snake schematic has generous vertical breathing room between rows (>= 40 px)
    {
        MegaDelayProcessor pSnake;
        pSnake.setActiveTapCount (7);
        pSnake.setAllTapsSerialBlend (1.0f);
        RoutingDiagram rdSnake (pSnake);
        rdSnake.setBounds (0, 0, 1200, 480);
        const auto row1Box = rdSnake.getTapNodeBounds (0);
        const auto row2Box = rdSnake.getTapNodeBounds (4);
        EXPECT_TRUE ((row2Box.getY() - row1Box.getBottom()) >= 40.0f);
    }
    // Verify 9000 ms maximum delay ceiling & unclipped "9000.0 MS" UI readouts
    {
        MegaDelayProcessor pMax;
        pMax.prepareToPlay (48000.0, 128);
        setFloatParam (pMax, "timeMs", 9000.0f);
        EXPECT_NEAR (getRawParam (pMax, "timeMs"), 9000.0f, 0.5);
        // Tap 4 default subdiv is 1/4 (1.0x) -> 9000 ms; Tap 7 is 1/2. (3.0x) -> clamped at 9000 ms max delay
        EXPECT_NEAR (pMax.getTapEffectiveDelayMs (4), 9000.0f, 1.0);
        EXPECT_NEAR (pMax.getTapEffectiveDelayMs (7), 9000.0f, 1.0);

        MegaDelayEditor edMax (pMax);
        edMax.setSize (1064, edMax.getHeight());
        juce::StringArray maxLabels, maxBtns;
        collectLabelsAndCheckControlsRecursive (edMax, true, maxLabels, maxBtns);
        EXPECT_TRUE (maxLabels.contains ("9000.0 MS"));
    }
}

void testFactoryPresetsAndUiMenu()
{
    MegaDelayProcessor proc;
    proc.prepareToPlay (48000.0, 256);

    const int numPresets = proc.getNumPrograms();
    EXPECT_TRUE (numPresets == 10);
    EXPECT_TRUE (proc.getCurrentProgram() == 0);

    juce::MidiBuffer midi;
    for (int i = 0; i < numPresets; ++i)
    {
        const auto name = proc.getProgramName (i);
        EXPECT_TRUE (name.isNotEmpty());

        proc.setCurrentProgram (i);
        EXPECT_TRUE (proc.getCurrentProgram() == i);

        for (int b = 0; b < 4; ++b)
        {
            juce::AudioBuffer<float> buf (2, 256);
            for (int s = 0; s < 256; ++s)
            {
                const float v = 0.5f * std::sin (0.14f * static_cast<float> (b * 256 + s));
                buf.setSample (0, s, v);
                buf.setSample (1, s, v);
            }
            proc.processBlock (buf, midi);

            for (int ch = 0; ch < 2; ++ch)
                for (int s = 0; s < 256; ++s)
                    EXPECT_TRUE (std::isfinite (buf.getSample (ch, s)));
        }
    }

    // Verify 4-Slot FX Rack (index 9) activates zero-delay mode & 4 taps, then Clean 8-Tap (index 0) resets cleanly
    proc.setCurrentProgram (9);
    EXPECT_TRUE (proc.getActiveTapCount() == 4);
    EXPECT_TRUE (getRawParam (proc, "delayOff") > 0.5f);

    juce::MemoryBlock savedState;
    proc.getStateInformation (savedState);
    MegaDelayProcessor restored;
    restored.setStateInformation (savedState.getData(), static_cast<int> (savedState.getSize()));
    EXPECT_TRUE (restored.getCurrentProgram() == 9);

    proc.setCurrentProgram (0);
    EXPECT_TRUE (proc.getActiveTapCount() == 8);
    EXPECT_TRUE (getRawParam (proc, "delayOff") < 0.5f);
    EXPECT_NEAR (getRawParam (proc, "timeMs"), 500.0f, 0.5);

    // Verify UI Preset button & top-bar non-overlap at 980 px (Routing minW), 1064 px, and 1240 px
    MegaDelayEditor ed (proc);
    int menuCountObserved = 0;
    ed.onShowPresetMenuForTest = [&] (int count) { menuCountObserved = count; };

    bool clickedPreset = false;
    for (int i = 0; i < ed.getNumChildComponents(); ++i)
    {
        if (auto* b = dynamic_cast<juce::TextButton*> (ed.getChildComponent (i)))
        {
            if (b->getButtonText() == "Preset" && b->onClick)
            {
                EXPECT_TRUE (countWords (b->getTooltip()) <= 4);
                b->onClick();
                clickedPreset = true;
            }
        }
    }
    EXPECT_TRUE (clickedPreset);
    EXPECT_TRUE (menuCountObserved == numPresets);

    ed.toggleRoutingView();
    ed.setSize (980, 560);
    verifyTopBarNoOverlap (ed, 120);

    // Verify faint Feedback Percent visualization renders behind taps on MultitapTimeline
    {
        MegaDelayProcessor pFbVis;
        pFbVis.prepareToPlay (48000.0, 256);
        MultitapTimeline tlFb (pFbVis);
        tlFb.setBounds (0, 0, 1000, 104);

        setFloatParam (pFbVis, "feedback", 0.0f);
        EXPECT_NEAR (tlFb.getFeedbackVisualLevel(), 0.0f, 1e-4);
        const auto snapZero = tlFb.createComponentSnapshot (tlFb.getLocalBounds());

        setFloatParam (pFbVis, "feedback", 0.85f);
        EXPECT_NEAR (tlFb.getFeedbackVisualLevel(), 0.85f, 0.02);
        const auto snapHigh = tlFb.createComponentSnapshot (tlFb.getLocalBounds());

        pFbVis.setFeedbackAllTaps (true);
        const auto snapAll = tlFb.createComponentSnapshot (tlFb.getLocalBounds());

        int diffPixelsHigh = 0;
        int diffPixelsAll = 0;
        for (int y = 20; y < 80; ++y)
        {
            for (int x = 32; x < 960; ++x)
            {
                if (snapZero.getPixelAt (x, y) != snapHigh.getPixelAt (x, y))
                    ++diffPixelsHigh;
                if (snapHigh.getPixelAt (x, y) != snapAll.getPixelAt (x, y))
                    ++diffPixelsAll;
            }
        }
        EXPECT_TRUE (diffPixelsHigh > 200);
        EXPECT_TRUE (diffPixelsAll > 50);
    }
}

class DummyMacroTestPlugin : public juce::AudioPluginInstance
{
public:
    DummyMacroTestPlugin()
        : AudioPluginInstance (BusesProperties()
                                   .withInput ("Input", juce::AudioChannelSet::stereo(), true)
                                   .withOutput ("Output", juce::AudioChannelSet::stereo(), true))
    {
        static_cast<juce::AudioProcessor*> (this)->addParameter (driveParam = new juce::AudioParameterFloat (juce::ParameterID { "drive", 1 }, "Drive", 0.0f, 1.0f, 0.0f));
        static_cast<juce::AudioProcessor*> (this)->addParameter (depthParam = new juce::AudioParameterFloat (juce::ParameterID { "depth", 1 }, "Depth", 0.0f, 1.0f, 0.0f));
        static_cast<juce::AudioProcessor*> (this)->addParameter (mixParam   = new juce::AudioParameterFloat (juce::ParameterID { "mix",   1 }, "Mix",   0.0f, 1.0f, 0.5f));
    }

    const juce::String getName() const override { return "DummyMacroTestPlugin"; }
    void fillInPluginDescription (juce::PluginDescription& d) const override
    {
        d.name = "DummyMacroTestPlugin";
        d.pluginFormatName = "Internal";
        d.manufacturerName = "CWMFX";
    }
    void prepareToPlay (double, int) override {}
    void releaseResources() override {}
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override {}
    double getTailLengthSeconds() const override { return 0.0; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    juce::AudioProcessorEditor* createEditor() override { return nullptr; }
    bool hasEditor() const override { return false; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock&) override {}
    void setStateInformation (const void*, int) override {}

    juce::AudioParameterFloat* driveParam = nullptr;
    juce::AudioParameterFloat* depthParam = nullptr;
    juce::AudioParameterFloat* mixParam   = nullptr;
};

void testMacroParameterPickerAndUserPresets()
{
    EXPECT_TRUE (juce::String (JucePlugin_VersionString) == "1.13.0");

    MegaDelayProcessor proc;
    proc.prepareToPlay (48000.0, 128);
    proc.setActiveTapCount (2);

    auto p0 = std::make_unique<DummyMacroTestPlugin>();
    auto p1 = std::make_unique<DummyMacroTestPlugin>();
    auto* rawP0 = p0.get();
    auto* rawP1 = p1.get();

    juce::PluginDescription desc;
    rawP0->fillInPluginDescription (desc);

    EXPECT_TRUE (proc.getSlot (0).loadPluginInstance (std::move (p0), desc, 48000.0, 128, &proc.getDeletionPool()));
    EXPECT_TRUE (proc.getSlot (1).loadPluginInstance (std::move (p1), desc, 48000.0, 128, &proc.getDeletionPool()));

    const auto params0 = proc.getSlot (0).getAutomatableParameters();
    EXPECT_TRUE (params0.size() == 3);
    EXPECT_TRUE (params0[0].name == "Drive");
    EXPECT_TRUE (params0[1].name == "Depth");
    EXPECT_TRUE (params0[2].name == "Mix");

    // Map Tap 0 MACRO -> Depth (index 1) over [0.20, 0.80]
    // Map Tap 1 MACRO -> Mix   (index 2) over [0.90, 0.10] (inverted sweep)
    proc.setTapMacroParamIndex (0, 1);
    setFloatParam (proc, "tap0macroMin", 0.20f);
    setFloatParam (proc, "tap0macroMax", 0.80f);

    proc.setTapMacroParamIndex (1, 2);
    setFloatParam (proc, "tap1macroMin", 0.90f);
    setFloatParam (proc, "tap1macroMax", 0.10f);

    proc.applyVstMacroEscalation (1.0f);

    // With 2 active taps: Tap 0 ramp = 0.35 -> 0.20 + 0.35 * (0.80 - 0.20) = 0.41
    //                     Tap 1 ramp = 1.00 -> 0.90 + 1.00 * (0.10 - 0.90) = 0.10
    EXPECT_NEAR (rawP0->driveParam->get(), 0.0f, 1e-4);
    EXPECT_NEAR (rawP0->depthParam->get(), 0.41f, 0.015);
    EXPECT_NEAR (rawP1->driveParam->get(), 0.0f, 1e-4);
    EXPECT_NEAR (rawP1->mixParam->get(),   0.10f, 0.015);

    // User Preset save / list / load / delete round-trip in isolated temp folder
    const auto tempDir = juce::File::getSpecialLocation (juce::File::tempDirectory)
                             .getChildFile ("MegaDelayPresetTest_" + juce::Uuid().toString());
    tempDir.createDirectory();
    proc.setUserPresetsDirectoryForTest (tempDir);

    setFloatParam (proc, "timeMs", 642.0f);
    setChoiceParam (proc, "xoverMode", 1);
    setFloatParam (proc, "xoverFreq", 480.0f);
    setChoiceParam (proc, "stereoMode", 1);
    setFloatParam (proc, "stereoWidth", 1.35f);
    proc.setTapCustomName (0, "Tape Head A");

    juce::File savedFile;
    EXPECT_TRUE (proc.saveUserPreset ("My Touring Rig", &savedFile));
    EXPECT_TRUE (savedFile.existsAsFile());
    EXPECT_TRUE (proc.getUserPresetFiles().size() == 1);
    EXPECT_TRUE (proc.getActivePresetDisplayName() == "My Touring Rig");

    MegaDelayProcessor loadedProc;
    loadedProc.prepareToPlay (48000.0, 128);
    loadedProc.setUserPresetsDirectoryForTest (tempDir);
    EXPECT_TRUE (loadedProc.loadUserPresetFromFile (savedFile));

    EXPECT_NEAR (getRawParam (loadedProc, "timeMs"), 642.0f, 0.5);
    EXPECT_TRUE (juce::roundToInt (getRawParam (loadedProc, "xoverMode")) == 1);
    EXPECT_NEAR (getRawParam (loadedProc, "xoverFreq"), 480.0f, 2.0);
    EXPECT_TRUE (juce::roundToInt (getRawParam (loadedProc, "stereoMode")) == 1);
    EXPECT_NEAR (getRawParam (loadedProc, "stereoWidth"), 1.35f, 0.02);
    EXPECT_TRUE (loadedProc.getTapCustomName (0) == "Tape Head A");
    EXPECT_TRUE (loadedProc.getTapMacroParamIndex (0) == 1);
    EXPECT_TRUE (loadedProc.getTapMacroParamIndex (1) == 2);
    EXPECT_NEAR (getRawParam (loadedProc, "tap0macroMin"), 0.20f, 0.015);
    EXPECT_NEAR (getRawParam (loadedProc, "tap1macroMax"), 0.10f, 0.015);
    EXPECT_TRUE (loadedProc.getActivePresetDisplayName() == "My Touring Rig");

    // Verify launching Map and MAC callouts on MegaDelayEditor instantiates cleanly with <= 4-word tooltips
    {
        MegaDelayEditor edMacro (proc);
        edMacro.toggleVoiceDrawer();
        bool clickedMap = false;
        for (int i = 0; i < edMacro.getNumChildComponents(); ++i)
        {
            auto* child = edMacro.getChildComponent (i);
            for (int k = 0; k < child->getNumChildComponents(); ++k)
                if (auto* b = dynamic_cast<juce::TextButton*> (child->getChildComponent (k)))
                    if (b->getButtonText() == "Map" && b->onClick)
                    {
                        b->onClick();
                        clickedMap = true;
                    }
        }
        EXPECT_TRUE (clickedMap);

        bool clickedMac = false;
        for (int i = 0; i < edMacro.getNumChildComponents(); ++i)
            if (auto* vp = dynamic_cast<juce::Viewport*> (edMacro.getChildComponent (i)))
                if (auto* cont = vp->getViewedComponent())
                    if (cont->getNumChildComponents() > 0)
                    {
                        auto* strip0 = cont->getChildComponent (0);
                        for (int c = 0; c < strip0->getNumChildComponents(); ++c)
                            if (auto* b = dynamic_cast<juce::TextButton*> (strip0->getChildComponent (c)))
                                if (b->getButtonText() == "FX" && b->onClick)
                                    b->onClick();
                        for (int c = 0; c < strip0->getNumChildComponents(); ++c)
                            if (auto* b = dynamic_cast<juce::TextButton*> (strip0->getChildComponent (c)))
                                if (b->getButtonText() == "VOX" && b->onClick)
                                    b->onClick();
                        for (int c = 0; c < strip0->getNumChildComponents(); ++c)
                            if (auto* b = dynamic_cast<juce::TextButton*> (strip0->getChildComponent (c)))
                                if (b->getButtonText() == "MAC" && b->onClick)
                                {
                                    b->onClick();
                                    clickedMac = true;
                                }
                    }
        EXPECT_TRUE (clickedMac);
    }

    EXPECT_TRUE (proc.deleteUserPreset (savedFile));
    EXPECT_TRUE (proc.getUserPresetFiles().isEmpty());
    tempDir.deleteRecursively();
}

void testFrequencyCrossoverAndStereoMatrix()
{
    constexpr double sr = 48000.0;
    constexpr int blockSz = 256;
    juce::MidiBuffer midi;

    auto measureToneMag = [&] (const juce::AudioBuffer<float>& buf, int ch, double freqHz) -> double
    {
        const int n = buf.getNumSamples();
        const float* d = buf.getReadPointer (ch);
        double re = 0.0, im = 0.0;
        const double w = juce::MathConstants<double>::twoPi * freqHz / sr;
        for (int i = 0; i < n; ++i)
        {
            re += static_cast<double> (d[i]) * std::cos (w * static_cast<double> (i));
            im -= static_cast<double> (d[i]) * std::sin (w * static_cast<double> (i));
        }
        return std::sqrt (re * re + im * im) / static_cast<double> (juce::jmax (1, n));
    };

    // 1. Frequency Crossover (Split mode @ 600 Hz: Tap 0 = Low band, Tap 1 = High band)
    {
        MegaDelayProcessor proc;
        proc.prepareToPlay (sr, blockSz);
        proc.setActiveTapCount (2);
        setBoolParam (proc, "delayOff", true);
        setBoolParam (proc, "killDry", true);
        setFloatParam (proc, "mix", 1.0f);
        setFloatParam (proc, "feedback", 0.0f);
        setChoiceParam (proc, "xoverMode", 1); // Split (first half Low, second half High)
        setFloatParam (proc, "xoverFreq", 600.0f);

        auto runTwoTone = [&] (bool soloTap0, bool soloTap1) -> juce::AudioBuffer<float>
        {
            setBoolParam (proc, "tap0solo", soloTap0);
            setBoolParam (proc, "tap1solo", soloTap1);
            juce::AudioBuffer<float> lastOut (2, blockSz);
            int sampleCounter = 0;
            for (int b = 0; b < 12; ++b)
            {
                juce::AudioBuffer<float> buf (2, blockSz);
                for (int s = 0; s < blockSz; ++s, ++sampleCounter)
                {
                    const double t = static_cast<double> (sampleCounter) / sr;
                    const float v = static_cast<float> (0.45 * std::sin (juce::MathConstants<double>::twoPi * 110.0 * t)
                                                      + 0.45 * std::sin (juce::MathConstants<double>::twoPi * 4800.0 * t));
                    buf.setSample (0, s, v);
                    buf.setSample (1, s, v);
                }
                proc.processBlock (buf, midi);
                if (b == 11)
                    lastOut.makeCopyOf (buf);
            }
            return lastOut;
        };

        const auto lowOut = runTwoTone (true, false);
        const double lowTap110  = measureToneMag (lowOut, 0, 110.0);
        const double lowTap4800 = measureToneMag (lowOut, 0, 4800.0);
        EXPECT_TRUE (lowTap110 > 0.08);
        EXPECT_TRUE (lowTap110 > lowTap4800 * 6.0);

        const auto highOut = runTwoTone (false, true);
        const double highTap110  = measureToneMag (highOut, 0, 110.0);
        const double highTap4800 = measureToneMag (highOut, 0, 4800.0);
        EXPECT_TRUE (highTap4800 > 0.08);
        EXPECT_TRUE (highTap4800 > highTap110 * 6.0);
    }

    // 2. Ping-Pong Stereo Mode: Tap 0 hard Left, Tap 1 hard Right, and feedback cross-bounces L -> R
    {
        MegaDelayProcessor proc;
        proc.prepareToPlay (sr, blockSz);
        proc.setActiveTapCount (2);
        setFloatParam (proc, "timeMs", 20.0f); // 1/4 = 20 ms -> 960 samples @ 48 kHz
        setChoiceParam (proc, "tap0subdiv", 8); // 1.0x = 20 ms
        setChoiceParam (proc, "tap1subdiv", 11); // 2.0x = 40 ms
        setBoolParam (proc, "killDry", true);
        setFloatParam (proc, "mix", 1.0f);
        setFloatParam (proc, "feedback", 0.75f);
        setBoolParam (proc, "fbAllTaps", false);
        setChoiceParam (proc, "stereoMode", 1); // PingPong
        setBoolParam (proc, "tap1mute", true);  // Isolate single Tap 0 with Ping-Pong feedback!

        // Feed 1 block of signal (256 samples = 5.3 ms), then silence; pass 1 @ ~20ms = Left, pass 2 @ ~40ms = Right!
        double pass1L = 0.0, pass1R = 0.0, pass2L = 0.0, pass2R = 0.0;
        for (int b = 0; b < 12; ++b)
        {
            juce::AudioBuffer<float> buf (2, blockSz);
            buf.clear();
            if (b == 0)
            {
                for (int s = 0; s < blockSz; ++s)
                {
                    const float v = 0.6f * std::sin (0.2f * static_cast<float> (s));
                    buf.setSample (0, s, v);
                    buf.setSample (1, s, v);
                }
            }
            proc.processBlock (buf, midi);
            const int startSamp = b * blockSz;
            for (int s = 0; s < blockSz; ++s)
            {
                const int idx = startSamp + s;
                const double eL = static_cast<double> (buf.getSample (0, s)) * static_cast<double> (buf.getSample (0, s));
                const double eR = static_cast<double> (buf.getSample (1, s)) * static_cast<double> (buf.getSample (1, s));
                if (idx >= 900 && idx < 1300) { pass1L += eL; pass1R += eR; }
                if (idx >= 1850 && idx < 2350) { pass2L += eL; pass2R += eR; }
            }
        }
        EXPECT_TRUE (pass1L > 0.5 && pass1R < 0.02);
        EXPECT_TRUE (pass2R > 0.1 && pass2L < 0.02);
    }

    // 3. Mid/Side Mode: Left-only input -> Tap 0 (Mid) outputs L == R, Tap 1 (Side) outputs L == -R
    {
        MegaDelayProcessor proc;
        proc.prepareToPlay (sr, blockSz);
        proc.setActiveTapCount (2);
        setBoolParam (proc, "delayOff", true);
        setBoolParam (proc, "killDry", true);
        setFloatParam (proc, "mix", 1.0f);
        setFloatParam (proc, "feedback", 0.0f);
        setChoiceParam (proc, "stereoMode", 3); // Mid/Side

        setBoolParam (proc, "tap0solo", true);
        setBoolParam (proc, "tap1solo", false);
        juce::AudioBuffer<float> midBuf (2, blockSz);
        for (int b = 0; b < 4; ++b)
        {
            midBuf.clear();
            for (int s = 0; s < blockSz; ++s)
                midBuf.setSample (0, s, 0.6f * std::sin (0.15f * static_cast<float> (s))); // Left only!
            proc.processBlock (midBuf, midi);
        }
        double midDiff = 0.0, midEnergy = 0.0;
        for (int s = 0; s < blockSz; ++s)
        {
            const float l = midBuf.getSample (0, s);
            const float r = midBuf.getSample (1, s);
            midDiff += std::abs (l - r);
            midEnergy += std::abs (l);
        }
        EXPECT_TRUE (midEnergy > 5.0);
        EXPECT_TRUE (midDiff < 1e-3);

        setBoolParam (proc, "tap0solo", false);
        setBoolParam (proc, "tap1solo", true);
        juce::AudioBuffer<float> sideBuf (2, blockSz);
        for (int b = 0; b < 24; ++b)
        {
            sideBuf.clear();
            for (int s = 0; s < blockSz; ++s)
                sideBuf.setSample (0, s, 0.6f * std::sin (0.15f * static_cast<float> (s))); // Left only!
            proc.processBlock (sideBuf, midi);
        }
        double sideMonoSum = 0.0, sideEnergy = 0.0;
        for (int s = 0; s < blockSz; ++s)
        {
            const float l = sideBuf.getSample (0, s);
            const float r = sideBuf.getSample (1, s);
            sideMonoSum += std::abs (l + r);
            sideEnergy += std::abs (l);
        }
        EXPECT_TRUE (sideEnergy > 5.0);
        EXPECT_TRUE ((sideMonoSum / static_cast<double> (blockSz)) < 5e-4);
    }

    // 4. Haas & Dim-W create stereo difference from pure mono input, and Width=0% collapses to mono
    for (int mode : { 4, 5 }) // 4 = Haas, 5 = Dim-W
    {
        MegaDelayProcessor proc;
        proc.prepareToPlay (sr, blockSz);
        proc.setActiveTapCount (2);
        setBoolParam (proc, "delayOff", true);
        setBoolParam (proc, "killDry", true);
        setFloatParam (proc, "mix", 1.0f);
        setChoiceParam (proc, "stereoMode", mode);
        setFloatParam (proc, "stereoWidth", 1.0f);

        double stereoDiff = 0.0;
        for (int b = 0; b < 8; ++b)
        {
            juce::AudioBuffer<float> buf (2, blockSz);
            for (int s = 0; s < blockSz; ++s)
            {
                const float v = 0.5f * std::sin (0.21f * static_cast<float> (b * blockSz + s));
                buf.setSample (0, s, v);
                buf.setSample (1, s, v);
            }
            proc.processBlock (buf, midi);
            if (b >= 4)
                for (int s = 0; s < blockSz; ++s)
                    stereoDiff += std::abs (buf.getSample (0, s) - buf.getSample (1, s));
        }
        EXPECT_TRUE (stereoDiff > 2.0);

        // Now set stereoWidth = 0.0f -> collapses wet stereo to pure mono once smoother & 20 Hz DC blocker settle!
        setFloatParam (proc, "stereoWidth", 0.0f);
        double collapsedDiff = 0.0;
        for (int b = 0; b < 24; ++b)
        {
            juce::AudioBuffer<float> buf (2, blockSz);
            for (int s = 0; s < blockSz; ++s)
            {
                const float v = 0.5f * std::sin (0.21f * static_cast<float> (b * blockSz + s));
                buf.setSample (0, s, v);
                buf.setSample (1, s, v);
            }
            proc.processBlock (buf, midi);
            if (b == 23)
                for (int s = 0; s < blockSz; ++s)
                    collapsedDiff += std::abs (buf.getSample (0, s) - buf.getSample (1, s));
        }
        EXPECT_TRUE ((collapsedDiff / static_cast<double> (blockSz)) < 5e-4);
    }
}

void testGrooveSkewAndTapShaping()
{
    MegaDelayProcessor proc;
    proc.prepareToPlay (48000.0, 128);
    proc.setActiveTapCount (4);
    setFloatParam (proc, "timeMs", 400.0f);
    // Give taps 0..3 evenly spaced free ratios: 0.25, 0.50, 0.75, 1.00 -> 100, 200, 300, 400 ms
    proc.setTapFreeDelayMs (0, 100.0f);
    proc.setTapFreeDelayMs (1, 200.0f);
    proc.setTapFreeDelayMs (2, 300.0f);
    proc.setTapFreeDelayMs (3, 400.0f);

    const float base0 = proc.getTapEffectiveDelayMs (0);
    const float base1 = proc.getTapEffectiveDelayMs (1);
    const float base2 = proc.getTapEffectiveDelayMs (2);
    const float base3 = proc.getTapEffectiveDelayMs (3);
    EXPECT_NEAR (base0, 100.0f, 1.0);
    EXPECT_NEAR (base1, 200.0f, 1.0);
    EXPECT_NEAR (base2, 300.0f, 1.0);
    EXPECT_NEAR (base3, 400.0f, 1.0);

    // 1. Groove Swing: shifts odd-indexed taps (1, 3) later when positive and earlier when negative
    setFloatParam (proc, "grooveSwing", 0.75f);
    EXPECT_NEAR (proc.getTapEffectiveDelayMs (0), base0, 0.5);
    EXPECT_TRUE (proc.getTapEffectiveDelayMs (1) > base1 + 12.0f);
    EXPECT_NEAR (proc.getTapEffectiveDelayMs (2), base2, 0.5);
    setFloatParam (proc, "grooveSwing", -0.75f);
    EXPECT_TRUE (proc.getTapEffectiveDelayMs (1) < base1 - 12.0f);
    setFloatParam (proc, "grooveSwing", 0.0f);

    // 2. Groove Feel: positive drags all taps later, negative rushes all taps earlier
    setFloatParam (proc, "grooveFeel", 1.0f);
    EXPECT_TRUE (proc.getTapEffectiveDelayMs (0) > base0 + 20.0f);
    EXPECT_TRUE (proc.getTapEffectiveDelayMs (3) > base3 + 20.0f);
    setFloatParam (proc, "grooveFeel", -1.0f);
    EXPECT_TRUE (proc.getTapEffectiveDelayMs (0) < base0 - 20.0f);
    setFloatParam (proc, "grooveFeel", 0.0f);

    // 3. ÜberMod Spread: 1.0 = full span (300 ms), 0.05 = tightly stacked around cluster center
    setFloatParam (proc, "tapSpread", 0.05f);
    const float spanCompressed = proc.getTapEffectiveDelayMs (3) - proc.getTapEffectiveDelayMs (0);
    EXPECT_TRUE (spanCompressed < 30.0f);
    setFloatParam (proc, "tapSpread", 1.0f);

    // 4. ÜberMod Skew: negative crowds interior taps earlier; positive pushes interior taps later
    setFloatParam (proc, "tapSkew", -0.85f);
    const float earlySkewMid = proc.getTapEffectiveDelayMs (1);
    setFloatParam (proc, "tapSkew", 0.85f);
    const float lateSkewMid = proc.getTapEffectiveDelayMs (1);
    EXPECT_TRUE (earlySkewMid < base1 - 20.0f);
    EXPECT_TRUE (lateSkewMid > base1 + 20.0f);
    setFloatParam (proc, "tapSkew", 0.0f);

    // 5. ÜberMod Random: deterministic non-zero jitter per tap, stable across consecutive queries
    setFloatParam (proc, "tapRandom", 1.0f);
    const float rand1A = proc.getTapEffectiveDelayMs (1);
    const float rand1B = proc.getTapEffectiveDelayMs (1);
    EXPECT_NEAR (rand1A, rand1B, 1e-4);
    EXPECT_TRUE (std::abs (rand1A - base1) > 2.0f);
}

void testLooperOverdubHalfReverseAndMorph()
{
    constexpr double sr = 48000.0;
    constexpr int blockSz = 256;
    juce::MidiBuffer midi;

    auto toneMag = [&] (const juce::AudioBuffer<float>& buf, double freqHz) -> double
    {
        const int n = buf.getNumSamples();
        const float* d = buf.getReadPointer (0);
        double re = 0.0, im = 0.0;
        const double w = juce::MathConstants<double>::twoPi * freqHz / sr;
        for (int i = 0; i < n; ++i)
        {
            re += static_cast<double> (d[i]) * std::cos (w * static_cast<double> (i));
            im -= static_cast<double> (d[i]) * std::sin (w * static_cast<double> (i));
        }
        return std::sqrt (re * re + im * im) / static_cast<double> (juce::jmax (1, n));
    };

    // 1. Freeze Lock vs Overdub vs Replace + Half-Speed (octave down)
    {
        MegaDelayProcessor proc;
        proc.prepareToPlay (sr, blockSz);
        proc.setActiveTapCount (2);
        setFloatParam (proc, "timeMs", 80.0f); // 3840 samples @ 48 kHz
        setChoiceParam (proc, "tap0subdiv", 8); // 1.0x = 80 ms
        setBoolParam (proc, "tap0solo", true);
        setBoolParam (proc, "killDry", true);
        setFloatParam (proc, "mix", 1.0f);
        setFloatParam (proc, "feedback", 0.0f);

        // Record 880 Hz into buffer for 20 blocks (~106 ms)
        int sampleIdx = 0;
        for (int b = 0; b < 20; ++b)
        {
            juce::AudioBuffer<float> buf (2, blockSz);
            for (int s = 0; s < blockSz; ++s, ++sampleIdx)
            {
                const float v = 0.45f * static_cast<float> (std::sin (juce::MathConstants<double>::twoPi * 880.0 * static_cast<double> (sampleIdx) / sr));
                buf.setSample (0, s, v);
                buf.setSample (1, s, v);
            }
            proc.processBlock (buf, midi);
        }

        // Engage Freeze in Lock mode (0) and feed 1760 Hz -> 1760 Hz must NOT enter locked loop!
        setBoolParam (proc, "freeze", true);
        setChoiceParam (proc, "freezeMode", 0);
        for (int b = 0; b < 18; ++b)
        {
            juce::AudioBuffer<float> buf (2, blockSz);
            for (int s = 0; s < blockSz; ++s, ++sampleIdx)
            {
                const float v = 0.45f * static_cast<float> (std::sin (juce::MathConstants<double>::twoPi * 1760.0 * static_cast<double> (sampleIdx) / sr));
                buf.setSample (0, s, v);
                buf.setSample (1, s, v);
            }
            proc.processBlock (buf, midi);
        }

        juce::AudioBuffer<float> lockOut (2, blockSz);
        lockOut.clear();
        proc.processBlock (lockOut, midi);
        EXPECT_TRUE (toneMag (lockOut, 880.0) > 0.05);
        EXPECT_TRUE (toneMag (lockOut, 1760.0) < 0.015);

        // Switch freezeMode to Overdub (1) and feed 1760 Hz -> BOTH 880 Hz and 1760 Hz stay in loop!
        setChoiceParam (proc, "freezeMode", 1);
        for (int b = 0; b < 16; ++b)
        {
            juce::AudioBuffer<float> buf (2, blockSz);
            for (int s = 0; s < blockSz; ++s, ++sampleIdx)
            {
                const float v = 0.40f * static_cast<float> (std::sin (juce::MathConstants<double>::twoPi * 1760.0 * static_cast<double> (sampleIdx) / sr));
                buf.setSample (0, s, v);
                buf.setSample (1, s, v);
            }
            proc.processBlock (buf, midi);
        }
        setChoiceParam (proc, "freezeMode", 0); // Lock overdubbed result and feed silence
        juce::AudioBuffer<float> dubOut (2, blockSz);
        for (int b = 0; b < 18; ++b)
        {
            dubOut.clear();
            proc.processBlock (dubOut, midi);
        }
        EXPECT_TRUE (toneMag (dubOut, 880.0) > 0.04);
        EXPECT_TRUE (toneMag (dubOut, 1760.0) > 0.04);

        // Engage loopHalfSpeed -> 880 Hz drops one octave to 440 Hz!
        setBoolParam (proc, "loopHalfSpeed", true);
        juce::AudioBuffer<float> halfOut (2, blockSz);
        for (int b = 0; b < 20; ++b)
        {
            halfOut.clear();
            proc.processBlock (halfOut, midi);
        }
        EXPECT_TRUE (toneMag (halfOut, 440.0) > 0.03);
        setBoolParam (proc, "loopHalfSpeed", false);

        // Engage loopReverse -> still outputs sustained loop energy cleanly without NaNs
        setBoolParam (proc, "loopReverse", true);
        double revEnergy = 0.0;
        for (int b = 0; b < 20; ++b)
        {
            juce::AudioBuffer<float> revOut (2, blockSz);
            revOut.clear();
            proc.processBlock (revOut, midi);
            if (b >= 16)
                for (int s = 0; s < blockSz; ++s)
                    revEnergy += std::abs (revOut.getSample (0, s));
        }
        EXPECT_TRUE (revEnergy > 5.0);
        setBoolParam (proc, "loopReverse", false);

        // Switch freezeMode to Replace (2) with silent input -> loop clears cleanly!
        setChoiceParam (proc, "freezeMode", 2);
        double repPeak = 0.0;
        for (int b = 0; b < 24; ++b)
        {
            juce::AudioBuffer<float> repOut (2, blockSz);
            repOut.clear();
            proc.processBlock (repOut, midi);
            if (b == 23)
                repPeak = repOut.getMagnitude (0, blockSz);
        }
        EXPECT_TRUE (repPeak < 0.02);
    }

    // 2. A/B State Morph capture, interpolation, and state persistence
    {
        MegaDelayProcessor proc;
        proc.prepareToPlay (sr, blockSz);
        setFloatParam (proc, "timeMs", 200.0f);
        setFloatParam (proc, "feedback", 0.20f);
        setFloatParam (proc, "mix", 0.25f);
        proc.captureMorphSnapshot (0); // Set A

        setFloatParam (proc, "timeMs", 800.0f);
        setFloatParam (proc, "feedback", 0.80f);
        setFloatParam (proc, "mix", 0.75f);
        proc.captureMorphSnapshot (1); // Set B

        EXPECT_TRUE (proc.hasMorphSnapshot (0) && proc.hasMorphSnapshot (1));

        proc.applyMorphPosition (0.5f);
        EXPECT_NEAR (getRawParam (proc, "timeMs"), 500.0f, 35.0);
        EXPECT_NEAR (getRawParam (proc, "feedback"), 0.50f, 0.03);
        EXPECT_NEAR (getRawParam (proc, "mix"), 0.50f, 0.03);

        juce::MemoryBlock stateBlob;
        proc.getStateInformation (stateBlob);

        MegaDelayProcessor loaded;
        loaded.prepareToPlay (sr, blockSz);
        loaded.setStateInformation (stateBlob.getData(), static_cast<int> (stateBlob.getSize()));
        EXPECT_TRUE (loaded.hasMorphSnapshot (0) && loaded.hasMorphSnapshot (1));

        loaded.applyMorphPosition (0.0f);
        EXPECT_NEAR (getRawParam (loaded, "timeMs"), 200.0f, 2.0);
        loaded.applyMorphPosition (1.0f);
        EXPECT_NEAR (getRawParam (loaded, "timeMs"), 800.0f, 2.0);
    }
}

void testEchoVerbDensityAndEraVoicing()
{
    constexpr double sr = 48000.0;
    constexpr int blockSz = 256;
    juce::MidiBuffer midi;

    // 1. EchoVerb Density: spreads a sparse impulse into a dense stereo reflection cloud
    auto countActiveSamplesForDensity = [&] (float densityVal, double& sideEnergyOut) -> int
    {
        MegaDelayProcessor proc;
        proc.prepareToPlay (sr, blockSz);
        proc.setActiveTapCount (4);
        setFloatParam (proc, "timeMs", 60.0f);
        setBoolParam (proc, "killDry", true);
        setFloatParam (proc, "mix", 1.0f);
        setFloatParam (proc, "feedback", 0.45f);
        setFloatParam (proc, "echoDensity", densityVal);

        int activeCount = 0;
        sideEnergyOut = 0.0;
        for (int b = 0; b < 32; ++b)
        {
            juce::AudioBuffer<float> buf (2, blockSz);
            buf.clear();
            if (b == 0)
            {
                buf.setSample (0, 0, 0.9f);
                buf.setSample (1, 0, 0.9f);
            }
            proc.processBlock (buf, midi);
            for (int s = 0; s < blockSz; ++s)
            {
                const float l = buf.getSample (0, s);
                const float r = buf.getSample (1, s);
                if (std::abs (l) > 5.0e-3f || std::abs (r) > 5.0e-3f)
                    ++activeCount;
                sideEnergyOut += std::abs (l - r);
            }
        }
        return activeCount;
    };

    double sideZero = 0.0, sideDense = 0.0;
    const int sparseSamples = countActiveSamplesForDensity (0.0f, sideZero);
    const int denseSamples  = countActiveSamplesForDensity (0.85f, sideDense);
    EXPECT_TRUE (denseSamples > sparseSamples * 3);
    EXPECT_TRUE (sideDense > 0.25);

    // 2. Era Voicing: Past (1) warms/rolls off HF vs Present (0), Future (2) adds crisp HF vs LF tilt
    auto measureEraRatio = [&] (int eraChoice) -> double
    {
        MegaDelayProcessor proc;
        proc.prepareToPlay (sr, blockSz);
        proc.setActiveTapCount (2);
        setBoolParam (proc, "delayOff", true);
        setBoolParam (proc, "killDry", true);
        setFloatParam (proc, "mix", 1.0f);
        setFloatParam (proc, "feedback", 0.0f);
        setChoiceParam (proc, "eraMode", eraChoice);

        juce::AudioBuffer<float> last (2, blockSz);
        int nIdx = 0;
        for (int b = 0; b < 12; ++b)
        {
            juce::AudioBuffer<float> buf (2, blockSz);
            for (int s = 0; s < blockSz; ++s, ++nIdx)
            {
                const double t = static_cast<double> (nIdx) / sr;
                const float v = static_cast<float> (0.40 * std::sin (juce::MathConstants<double>::twoPi * 180.0 * t)
                                                  + 0.40 * std::sin (juce::MathConstants<double>::twoPi * 7500.0 * t));
                buf.setSample (0, s, v);
                buf.setSample (1, s, v);
            }
            proc.processBlock (buf, midi);
            if (b == 11)
                last.makeCopyOf (buf);
        }

        auto dftMag = [&] (double fHz) -> double
        {
            const float* d = last.getReadPointer (0);
            double re = 0.0, im = 0.0;
            const double w = juce::MathConstants<double>::twoPi * fHz / sr;
            for (int i = 0; i < blockSz; ++i)
            {
                re += static_cast<double> (d[i]) * std::cos (w * static_cast<double> (i));
                im -= static_cast<double> (d[i]) * std::sin (w * static_cast<double> (i));
            }
            return std::sqrt (re * re + im * im) / static_cast<double> (blockSz);
        };

        return dftMag (7500.0) / juce::jmax (1e-6, dftMag (180.0));
    };

    const double hfRatioPresent = measureEraRatio (0);
    const double hfRatioPast    = measureEraRatio (1);
    const double hfRatioFuture  = measureEraRatio (2);
    EXPECT_TRUE (hfRatioPast < hfRatioPresent * 0.65);
    EXPECT_TRUE (hfRatioFuture > hfRatioPresent * 1.25);

    // 3. Verify Shape and Loop callouts launch cleanly on MegaDelayEditor
    {
        MegaDelayProcessor pUi;
        MegaDelayEditor ed (pUi);
        ed.toggleVoiceDrawer();
        bool clickedShape = false, clickedLoop = false;
        for (int i = 0; i < ed.getNumChildComponents(); ++i)
        {
            auto* child = ed.getChildComponent (i);
            for (int k = 0; k < child->getNumChildComponents(); ++k)
            {
                if (auto* b = dynamic_cast<juce::TextButton*> (child->getChildComponent (k)))
                {
                    if (b->getButtonText() == "Shape" && b->onClick)
                    {
                        b->onClick();
                        clickedShape = true;
                    }
                    else if (b->getButtonText() == "Loop" && b->onClick)
                    {
                        b->onClick();
                        clickedLoop = true;
                    }
                }
            }
        }
        EXPECT_TRUE (clickedShape && clickedLoop);
    }
}

void testUiPolishAndPresetSizeGuard()
{
    // 1. Voice button stays lit when drawer is closed if global Zone B voicing is active
    MegaDelayProcessor proc;
    EXPECT_TRUE (! proc.hasActiveGlobalZoneBEffects());
    MegaDelayEditor ed (proc);

    juce::TextButton* voiceBtn = nullptr;
    for (int i = 0; i < ed.getNumChildComponents(); ++i)
    {
        if (auto* b = dynamic_cast<juce::TextButton*> (ed.getChildComponent (i)))
            if (b->getButtonText() == "Voice")
                voiceBtn = b;
    }
    EXPECT_TRUE (voiceBtn != nullptr);
    if (voiceBtn != nullptr)
        EXPECT_TRUE (! static_cast<bool> (voiceBtn->getProperties()["chickletLedOn"]));

    setChoiceParam (proc, "preampModel", 1); // EP-3
    EXPECT_TRUE (proc.hasActiveGlobalZoneBEffects());
    ed.refreshUiForTest();
    if (voiceBtn != nullptr)
        EXPECT_TRUE (static_cast<bool> (voiceBtn->getProperties()["chickletLedOn"]));

    // 2. XHZ slider is disabled when XOVR == Off, and enabled when Split is selected; MORPH enables once snapshots exist
    ed.toggleVoiceDrawer();
    ed.refreshUiForTest();
    juce::Slider* xhzSlider = nullptr;
    juce::Slider* morphSlider = nullptr;
    for (int i = 0; i < ed.getNumChildComponents(); ++i)
    {
        auto* drawer = ed.getChildComponent (i);
        for (int c = 0; c < drawer->getNumChildComponents(); ++c)
        {
            if (auto* s = dynamic_cast<juce::Slider*> (drawer->getChildComponent (c)))
            {
                if (s->getTooltip() == "Crossover split frequency")
                    xhzSlider = s;
                else if (s->getTooltip() == "Morph between snapshots")
                    morphSlider = s;
            }
        }
    }
    EXPECT_TRUE (xhzSlider != nullptr && morphSlider != nullptr);
    if (xhzSlider != nullptr)
    {
        EXPECT_TRUE (! xhzSlider->isEnabled());
        setChoiceParam (proc, "xoverMode", 1); // Split
        ed.refreshUiForTest();
        EXPECT_TRUE (xhzSlider->isEnabled());
    }
    if (morphSlider != nullptr)
    {
        EXPECT_TRUE (! morphSlider->isEnabled());
        proc.captureMorphSnapshot (0);
        ed.refreshUiForTest();
        EXPECT_TRUE (morphSlider->isEnabled());
    }

    // 3. Column mode shrinks back when Voice drawer is closed
    ed.toggleVoiceDrawer(); // close first
    proc.setStackVerticalPref (false);
    ed.refreshUiForTest();
    const int baseColH = ed.getHeight();
    ed.toggleVoiceDrawer();
    const int openColH = ed.getHeight();
    EXPECT_TRUE (openColH > baseColH + 80);
    ed.toggleVoiceDrawer();
    EXPECT_TRUE (ed.getHeight() <= baseColH + 4);

    // 4. Empty and malformed/null preset/state inputs are rejected cleanly
    const auto tmpEmpty = juce::File::getSpecialLocation (juce::File::tempDirectory)
                              .getChildFile ("megadelay_empty_test.mdpreset");
    tmpEmpty.replaceWithData (nullptr, 0);
    EXPECT_TRUE (! proc.loadUserPresetFromFile (tmpEmpty));
    tmpEmpty.deleteFile();

    proc.setStateInformation (nullptr, 0);
    proc.setStateInformation ("x", 70 * 1024 * 1024);
}

void testAuditFixes()
{
    // Host bypass passes the input through, even with Kill Dry on
    {
        MegaDelayProcessor p;
        p.prepareToPlay (48000.0, 128);
        setBoolParam (p, "killDry", true);
        setBoolParam (p, "trails", false);
        juce::MidiBuffer midi;
        juce::AudioBuffer<float> buf (2, 128);
        for (int ch = 0; ch < 2; ++ch)
            for (int s = 0; s < 128; ++s)
                buf.setSample (ch, s, 0.5f);
        p.processBlockBypassed (buf, midi);
        EXPECT_NEAR (buf.getSample (0, 64), 0.5f, 1.0e-6);
        EXPECT_NEAR (buf.getSample (1, 64), 0.5f, 1.0e-6);
    }

    // Reported tail covers the echoes even with Trails off
    {
        MegaDelayProcessor p;
        p.prepareToPlay (48000.0, 128);
        setBoolParam (p, "trails", false);
        setFloatParam (p, "feedback", 0.5f);
        EXPECT_TRUE (p.getTailLengthSeconds() > 0.1);
        EXPECT_TRUE (p.getTailLengthSeconds() <= 60.0);
    }

    // XML that is not a MegaDelay state is rejected
    {
        MegaDelayProcessor p;
        const auto bogus = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("megadelay_bogus_test.mdpreset");
        bogus.replaceWithText ("<NotAMegaDelayState/>");
        EXPECT_TRUE (! p.loadUserPresetFromFile (bogus));
        bogus.deleteFile();
    }

    // Names that map to the same legal file name do not overwrite each other
    {
        MegaDelayProcessor p;
        const auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("megadelay_collision_test");
        dir.deleteRecursively();
        dir.createDirectory();
        p.setUserPresetsDirectoryForTest (dir);
        juce::File f1, f2;
        EXPECT_TRUE (p.saveUserPreset ("A/B", &f1));
        EXPECT_TRUE (p.saveUserPreset ("A:B", &f2));
        EXPECT_TRUE (f1 != f2);
        EXPECT_TRUE (p.getUserPresetFiles().size() == 2);
        // Saving the same name again reuses its own file
        juce::File f3;
        EXPECT_TRUE (p.saveUserPreset ("A/B", &f3));
        EXPECT_TRUE (f3 == f1);
        dir.deleteRecursively();
    }
}

class DummyLatencyTestPlugin : public juce::AudioPluginInstance
{
public:
    explicit DummyLatencyTestPlugin (int fixedLatencySamples)
        : AudioPluginInstance (BusesProperties()
                                   .withInput ("Input", juce::AudioChannelSet::stereo(), true)
                                   .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
          latency (fixedLatencySamples)
    {
        setLatencySamples (latency);
    }

    const juce::String getName() const override { return "DummyLatencyTestPlugin"; }
    void fillInPluginDescription (juce::PluginDescription& d) const override
    {
        d.name = "DummyLatencyTestPlugin";
        d.pluginFormatName = "Internal";
        d.manufacturerName = "CWMFX";
    }
    void prepareToPlay (double sr, int bs) override
    {
        lastPreparedRate = sr;
        lastPreparedBlock = bs;
        ring.setSize (2, juce::jmax (16, latency + 1), false, true, false);
        ring.clear();
        wPos = 0;
    }
    void releaseResources() override {}
    void processBlock (juce::AudioBuffer<float>& buf, juce::MidiBuffer&) override
    {
        if (latency <= 0 || ring.getNumSamples() <= latency)
            return;

        const int ringLen = ring.getNumSamples();
        const int n = buf.getNumSamples();
        for (int s = 0; s < n; ++s)
        {
            int rPos = wPos - latency;
            if (rPos < 0)
                rPos += ringLen;
            for (int ch = 0; ch < juce::jmin (2, buf.getNumChannels()); ++ch)
            {
                const float inVal = buf.getSample (ch, s);
                const float outVal = ring.getSample (ch, rPos);
                ring.setSample (ch, wPos, inVal);
                buf.setSample (ch, s, outVal);
            }
            if (++wPos >= ringLen)
                wPos = 0;
        }
    }
    double getTailLengthSeconds() const override { return 0.0; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    juce::AudioProcessorEditor* createEditor() override { return nullptr; }
    bool hasEditor() const override { return false; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock&) override {}
    void setStateInformation (const void*, int) override {}

    int latency = 0;
    double lastPreparedRate = 0.0;
    int lastPreparedBlock = 0;
    juce::AudioBuffer<float> ring;
    int wPos = 0;
};

struct GestureCountListener : public juce::AudioProcessorParameter::Listener
{
    void parameterValueChanged (int, float) override {}
    void parameterGestureChanged (int, bool gestureIsStarting) override
    {
        if (gestureIsStarting)
            ++begins;
        else
            ++ends;
    }
    int begins = 0;
    int ends = 0;
};

void collectComboBoxesRecursive (juce::Component& root, std::vector<juce::ComboBox*>& out)
{
    for (int i = 0; i < root.getNumChildComponents(); ++i)
    {
        auto* c = root.getChildComponent (i);
        if (c == nullptr || ! c->isVisible())
            continue;
        if (auto* cb = dynamic_cast<juce::ComboBox*> (c))
            out.push_back (cb);
        collectComboBoxesRecursive (*c, out);
    }
}

void testRemainingAuditFixes17To25()
{
    // #17: HostedSlot::loadPluginInstance uses latest prepared rate/block if prepare() ran before swap
    {
        HostedSlot slot;
        slot.prepare (96000.0, 256);
        auto plug = std::make_unique<DummyLatencyTestPlugin> (0);
        auto* rawPlug = plug.get();
        juce::PluginDescription desc;
        rawPlug->fillInPluginDescription (desc);
        EXPECT_TRUE (slot.loadPluginInstance (std::move (plug), desc, 44100.0, 512, nullptr));
        EXPECT_NEAR (rawPlug->lastPreparedRate, 96000.0, 1.0e-3);
        EXPECT_TRUE (rawPlug->lastPreparedBlock == 256);
    }

    // #19: Uncompensated hosted plugin latency (e.g. in delayOff mode) is reported to host and dry/wet align
    {
        MegaDelayProcessor p;
        p.prepareToPlay (48000.0, 128);
        p.setActiveTapCount (2);
        setBoolParam (p, "delayOff", true);
        setFloatParam (p, "feedback", 0.0f);
        setFloatParam (p, "mix", 0.5f);
        setBoolParam (p, "killDry", false);
        setFloatParam (p, "tap0gain", 1.0f);
        setFloatParam (p, "tap1gain", 0.0f);

        auto plug = std::make_unique<DummyLatencyTestPlugin> (64);
        juce::PluginDescription desc;
        plug->fillInPluginDescription (desc);
        EXPECT_TRUE (p.getSlot (0).loadPluginInstance (std::move (plug), desc, 48000.0, 128, &p.getDeletionPool()));

        // Settle smoothers for one silent block first
        juce::MidiBuffer midi;
        juce::AudioBuffer<float> warm (2, 128);
        warm.clear();
        p.processBlock (warm, midi);
        EXPECT_TRUE (p.getLatencySamples() == 64);

        juce::AudioBuffer<float> imp (2, 128);
        imp.clear();
        imp.setSample (0, 0, 0.7f);
        imp.setSample (1, 0, 0.7f);
        p.processBlock (imp, midi);

        // Dry signal must NOT leak un-delayed at sample 0; dry + wet arrive aligned at sample 64
        EXPECT_TRUE (std::abs (imp.getSample (0, 0)) < 0.02f);
        EXPECT_TRUE (std::abs (imp.getSample (0, 64)) > 0.45f);
    }

    // #20: Host program display reflects the active user preset name
    {
        MegaDelayProcessor p;
        const auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("megadelay_progdisplay_test");
        dir.deleteRecursively();
        dir.createDirectory();
        p.setUserPresetsDirectoryForTest (dir);
        juce::File saved;
        EXPECT_TRUE (p.saveUserPreset ("My Tape Custom", &saved));
        EXPECT_TRUE (p.loadUserPresetFromFile (saved));
        EXPECT_TRUE (p.getProgramName (p.getCurrentProgram()) == "My Tape Custom");
        p.setCurrentProgram (0);
        EXPECT_TRUE (p.getProgramName (0) == "Clean 8-Tap");
        dir.deleteRecursively();
    }

    // #21: FB Tap: All does not self-oscillate at 55% feedback when many taps are active
    {
        MegaDelayProcessor p;
        p.prepareToPlay (48000.0, 128);
        p.setActiveTapCount (12);
        setFloatParam (p, "timeMs", 36.0f);
        setFloatParam (p, "feedback", 0.55f);
        setFloatParam (p, "mix", 1.0f);
        setBoolParam (p, "killDry", true);
        setBoolParam (p, "fbAllTaps", true);
        setBoolParam (p, "fbComp", false);
        for (int t = 0; t < 12; ++t)
            setChoiceParam (p, "tap" + juce::String (t) + "subdiv", 2); // 1/16 -> 9 ms each

        juce::MidiBuffer midi;
        float earlyPeak = 0.0f;
        float latePeak = 0.0f;
        for (int b = 0; b < 85; ++b)
        {
            juce::AudioBuffer<float> blk (2, 128);
            blk.clear();
            if (b == 0)
            {
                for (int s = 0; s < 64; ++s)
                {
                    const float v = 0.6f * std::sin (0.2f * static_cast<float> (s));
                    blk.setSample (0, s, v);
                    blk.setSample (1, s, v);
                }
            }
            p.processBlock (blk, midi);
            for (int s = 0; s < 128; ++s)
            {
                const float a = std::abs (blk.getSample (0, s));
                if (b >= 6 && b <= 18)
                    earlyPeak = juce::jmax (earlyPeak, a);
                if (b >= 70 && b <= 84)
                    latePeak = juce::jmax (latePeak, a);
            }
        }
        EXPECT_TRUE (earlyPeak > 0.05f);
        EXPECT_TRUE (latePeak < earlyPeak * 0.75f);
    }

    // #22: Ducking release timing is consistent across sample rates (48 kHz vs 192 kHz)
    {
        auto measureDuckRecovery = [] (double sr) -> float
        {
            Layer4Safety safety;
            safety.prepare (sr, 256);
            const int burstSamples = static_cast<int> (std::round (sr * 0.040));   // 40 ms hot dry
            const int releaseSamples = static_cast<int> (std::round (sr * 0.035)); // 35 ms silence
            juce::AudioBuffer<float> dry (2, 128), wet (2, 128), out (2, 128);
            for (int ch = 0; ch < 2; ++ch)
                for (int s = 0; s < 128; ++s)
                    wet.setSample (ch, s, 0.3f);

            int rem = burstSamples;
            while (rem > 0)
            {
                const int n = juce::jmin (128, rem);
                for (int ch = 0; ch < 2; ++ch)
                    for (int s = 0; s < n; ++s)
                        dry.setSample (ch, s, 0.8f);
                safety.processMasterOutput (out, dry, wet, n, 1.0f, true, 1.0f, 0, 1.0f);
                rem -= n;
            }

            dry.clear();
            float lastSample = 0.0f;
            rem = releaseSamples;
            while (rem > 0)
            {
                const int n = juce::jmin (128, rem);
                safety.processMasterOutput (out, dry, wet, n, 1.0f, true, 1.0f, 0, 1.0f);
                lastSample = out.getSample (0, n - 1);
                rem -= n;
            }
            return lastSample;
        };

        const float rec48  = measureDuckRecovery (48000.0);
        const float rec192 = measureDuckRecovery (192000.0);
        EXPECT_NEAR (rec48, rec192, 0.04);
    }

    // #23: CLK combo fits inside Voice drawer at 932 px editor width, and Row mode has no horizontal scrollbar at 1064 px
    {
        MegaDelayProcessor pCol;
        pCol.setStackVerticalPref (false);
        pCol.setActiveTapCount (6);
        MegaDelayEditor edCol (pCol);
        edCol.toggleVoiceDrawer();
        edCol.setSize (932, edCol.getHeight());

        std::vector<juce::ComboBox*> combos;
        collectComboBoxesRecursive (edCol, combos);
        EXPECT_TRUE (! combos.empty());
        for (auto* cb : combos)
        {
            if (auto* parent = cb->getParentComponent())
            {
                EXPECT_TRUE (cb->getWidth() >= 46);
                EXPECT_TRUE (cb->getRight() <= parent->getWidth() - 4);
            }
        }

        MegaDelayProcessor pRow;
        pRow.setStackVerticalPref (true);
        pRow.setActiveTapCount (16);
        MegaDelayEditor edRow (pRow);
        edRow.setSize (1064, 500);
        bool foundVp = false;
        for (int i = 0; i < edRow.getNumChildComponents(); ++i)
        {
            if (auto* vp = dynamic_cast<juce::Viewport*> (edRow.getChildComponent (i)))
            {
                foundVp = true;
                EXPECT_TRUE (vp->getVerticalScrollBar().isVisible());
                EXPECT_TRUE (! vp->getHorizontalScrollBar().isVisible());
            }
        }
        EXPECT_TRUE (foundVp);
    }

    // #24: Direct processor helpers used by UI buttons send parameter change gestures
    {
        MegaDelayProcessor p;
        GestureCountListener listener;
        auto* numTapsParam = p.getAPVTS().getParameter ("numTaps");
        auto* fbAllParam   = p.getAPVTS().getParameter ("fbAllTaps");
        EXPECT_TRUE (numTapsParam != nullptr && fbAllParam != nullptr);
        numTapsParam->addListener (&listener);
        fbAllParam->addListener (&listener);

        p.setActiveTapCount (6);
        p.setFeedbackAllTaps (true);

        numTapsParam->removeListener (&listener);
        fbAllParam->removeListener (&listener);
        EXPECT_TRUE (listener.begins == 2);
        EXPECT_TRUE (listener.ends == 2);
    }
}

void testCopicatBottomHeadsAndHeadTimeDrag()
{
    MegaDelayProcessor proc;
    proc.prepareToPlay (48000.0, 128);
    proc.setActiveTapCount (6);
    setFloatParam (proc, "timeMs", 500.0f);

    RoutingDiagram rd (proc);
    rd.setBounds (0, 0, 1200, 500);
    rd.setCircularMode (true);
    (void) rd.createComponentSnapshot (rd.getLocalBounds());

    // 1. All playback heads sit along the bottom run of the tape loop (ordered left-to-right with increasing delay),
    //    and none sit on the upper half of the tape loop.
    float prevHeadX = -1.0f;
    for (int i = 0; i < 6; ++i)
    {
        const auto hp = rd.getTapHeadPosition (i);
        EXPECT_TRUE (hp.y >= 180.0f);
        EXPECT_TRUE (hp.x > prevHeadX);
        prevHeadX = hp.x;
    }

    auto& desktop = juce::Desktop::getInstance();
    auto src = desktop.getMainMouseSource();
    const auto leftBtn = juce::ModifierKeys::leftButtonModifier;
    const auto shiftLeftBtn = juce::ModifierKeys (juce::ModifierKeys::leftButtonModifier | juce::ModifierKeys::shiftModifier);
    const auto now = juce::Time::getCurrentTime();

    // 2. Dragging playback head 1 rightward along the tape loop changes its delay time (free ms), NOT its gain!
    const float gainBefore = getRawParam (proc, "tap1gain");
    const float msBefore = proc.getTapEffectiveDelayMs (1);
    const auto head1Start = rd.getTapHeadPosition (1);
    const auto dragRightPt = head1Start + juce::Point<float> (140.0f, 0.0f);

    rd.mouseDown (juce::MouseEvent (src, head1Start, leftBtn, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, &rd, &rd, now, head1Start, now, 1, false));
    rd.mouseDrag (juce::MouseEvent (src, dragRightPt, leftBtn, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, &rd, &rd, now, head1Start, now, 1, false));
    rd.mouseUp   (juce::MouseEvent (src, dragRightPt, juce::ModifierKeys(), 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, &rd, &rd, now, head1Start, now, 1, false));

    EXPECT_TRUE (proc.isTapUsingFreeTime (1));
    EXPECT_TRUE (proc.getTapEffectiveDelayMs (1) > msBefore + 60.0f);
    EXPECT_NEAR (getRawParam (proc, "tap1gain"), gainBefore, 1.0e-4);

    // 3. Shift-dragging playback head 1 quantizes it back to a musical subdivision (clears free-time override)
    const auto head1FreePos = rd.getTapHeadPosition (1);
    const auto dragSnapLeft = head1FreePos + juce::Point<float> (-110.0f, 0.0f);
    rd.mouseDown (juce::MouseEvent (src, head1FreePos, shiftLeftBtn, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, &rd, &rd, now, head1FreePos, now, 1, false));
    rd.mouseDrag (juce::MouseEvent (src, dragSnapLeft, shiftLeftBtn, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, &rd, &rd, now, head1FreePos, now, 1, false));
    rd.mouseUp   (juce::MouseEvent (src, dragSnapLeft, juce::ModifierKeys (juce::ModifierKeys::shiftModifier), 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, &rd, &rd, now, head1FreePos, now, 1, false));

    EXPECT_TRUE (! proc.isTapUsingFreeTime (1));
    const float snappedMs = proc.getTapEffectiveDelayMs (1);
    bool matchesSubdiv = false;
    for (int s = 0; s < kNumSubdivs; ++s)
        if (std::abs (snappedMs - 500.0f * kSubdivTable[static_cast<size_t> (s)].multiplier) < 1.0f)
            matchesSubdiv = true;
    EXPECT_TRUE (matchesSubdiv);
}
} // namespace

class MockTempoPlayHead : public juce::AudioPlayHead
{
public:
    bool reportBpm = true;
    double bpm = 150.0;

    juce::Optional<PositionInfo> getPosition() const override
    {
        PositionInfo info;
        if (reportBpm)
            info.setBpm (bpm);
        info.setIsPlaying (true);
        return info;
    }
};

class SignFlipTestPlugin : public juce::AudioPluginInstance
{
public:
    SignFlipTestPlugin()
        : AudioPluginInstance (BusesProperties()
                                   .withInput ("In", juce::AudioChannelSet::stereo(), true)
                                   .withOutput ("Out", juce::AudioChannelSet::stereo(), true))
    {}

    const juce::String getName() const override { return "SignFlip"; }
    void fillInPluginDescription (juce::PluginDescription& d) const override
    {
        d.name = "SignFlip";
        d.pluginFormatName = "Dummy";
        d.fileOrIdentifier = "dummy://signflip";
        d.uniqueId = 0x51a7f110;
    }
    void prepareToPlay (double, int) override {}
    void releaseResources() override {}
    void processBlock (juce::AudioBuffer<float>& b, juce::MidiBuffer&) override
    {
        for (int ch = 0; ch < b.getNumChannels(); ++ch)
            b.applyGain (ch, 0, b.getNumSamples(), -1.0f);
    }
    double getTailLengthSeconds() const override { return 0.0; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    juce::AudioProcessorEditor* createEditor() override { return nullptr; }
    bool hasEditor() const override { return false; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock&) override {}
    void setStateInformation (const void*, int) override {}
};

double measureSingleBinMagnitude (const std::vector<float>& samples, double sampleRate, double targetHz, size_t skip = 0)
{
    if (samples.size() <= skip + 64)
        return 0.0;
    double re = 0.0, im = 0.0;
    const size_t n = samples.size() - skip;
    const double w = juce::MathConstants<double>::twoPi * targetHz / sampleRate;
    for (size_t i = 0; i < n; ++i)
    {
        const double v = static_cast<double> (samples[skip + i]);
        re += v * std::cos (w * static_cast<double> (i));
        im -= v * std::sin (w * static_cast<double> (i));
    }
    return std::sqrt (re * re + im * im) / static_cast<double> (n);
}

double measurePeakBandMagnitude (const std::vector<float>& samples,
                                 double sampleRate,
                                 double centerHz,
                                 double halfSpanHz,
                                 double stepHz,
                                 size_t skip = 0)
{
    double peak = 0.0;
    for (double f = centerHz - halfSpanHz; f <= centerHz + halfSpanHz + 1e-6; f += stepHz)
        peak = std::max (peak, measureSingleBinMagnitude (samples, sampleRate, f, skip));
    return peak;
}

void testZoneBCompleteAndCrashSafety()
{
    constexpr double kSr = 48000.0;
    juce::MidiBuffer midi;

    // 0. Crash safety: MegaDelayEditor startup & extreme/empty bounds resizing never crashes
    {
        MegaDelayProcessor proc;
        proc.prepareToPlay (kSr, 128);
        MegaDelayEditor ed (proc);
        ed.setBounds (0, 0, 0, 0);
        ed.resized();
        ed.setBounds (0, 0, 12, 12);
        ed.resized();
        ed.toggleVoiceDrawer();
        ed.setSize (580, 680);
        ed.setSize (1064, 720);
        ed.toggleRoutingView();
        ed.setSize (980, 560);
        ed.toggleRoutingView();
        EXPECT_TRUE (ed.getWidth() >= 580);
    }

    // 1. Issue #1: Scale-quantized harmony, multi-octave shimmer/anti-shimmer, micro-pitch RevPitch, tap clock rate, transient reverse
    {
        // Scale degree math
        EXPECT_TRUE (Layer3TapStrip::computeScaleDegreeSemitones (1, 0, 2) == 4);   // Major +2 = M3 (+4)
        EXPECT_TRUE (Layer3TapStrip::computeScaleDegreeSemitones (2, 0, 2) == 3);   // Minor +2 = m3 (+3)
        EXPECT_TRUE (Layer3TapStrip::computeScaleDegreeSemitones (1, 0, 4) == 7);   // Major +4 = P5 (+7)
        EXPECT_TRUE (Layer3TapStrip::computeScaleDegreeSemitones (1, 0, 7) == 12);  // Major +7 = +1 oct
        EXPECT_TRUE (Layer3TapStrip::computeScaleDegreeSemitones (1, 0, -7) == -12);// Major -7 = -1 oct
        EXPECT_TRUE (Layer3TapStrip::computeScaleDegreeSemitones (1, 0, -1) == -1); // Major -1 = leading tone
        EXPECT_TRUE (Layer3TapStrip::computeScaleDegreeSemitones (2, 0, -1) == -2); // Minor -1 = subtonic
        EXPECT_TRUE (Layer3TapStrip::computeScaleDegreeSemitones (5, 0, 3) == 6);   // Lydian +3 = #4 (+6)
        EXPECT_TRUE (Layer3TapStrip::computeScaleDegreeSemitones (4, 0, 1) == 1);   // Phrygian +1 = b2 (+1)
        EXPECT_TRUE (Layer3TapStrip::computeScaleDegreeSemitones (7, 0, 5) == 12);  // PentaM +5 = +1 oct

        // Per-tap clock mult/div (/4 = 4x delay, 4x = 0.25x delay)
        MegaDelayProcessor p;
        p.prepareToPlay (kSr, 128);
        p.setActiveTapCount (2);
        setFloatParam (p, "timeMs", 400.0f);
        setChoiceParam (p, "tap0subdiv", 8); // 1/4 = 400 ms
        setChoiceParam (p, "tap0clkRate", 3); // 1x
        EXPECT_NEAR (p.getTapEffectiveDelayMs (0), 400.0f, 1.0);
        setChoiceParam (p, "tap0clkRate", 0); // /4 -> 1600 ms
        EXPECT_NEAR (p.getTapEffectiveDelayMs (0), 1600.0f, 2.0);
        setChoiceParam (p, "tap0clkRate", 7); // 4x -> 100 ms
        EXPECT_NEAR (p.getTapEffectiveDelayMs (0), 100.0f, 1.0);

        // Multi-octave voice blend (-1, +1, +2 octaves) generates real spectral energy at 220/880/1760 Hz for 440 Hz tone
        auto runSineAndMeasure = [&] (float subM, float up1M, float up2M, double probeHz, double halfSpanHz)
        {
            MegaDelayProcessor ps;
            ps.prepareToPlay (kSr, 128);
            ps.setActiveTapCount (2);
            setFloatParam (ps, "timeMs", 10.0f);
            setFloatParam (ps, "feedback", 0.0f);
            setFloatParam (ps, "mix", 1.0f);
            setBoolParam (ps, "killDry", true);
            setBoolParam (ps, "tap1mute", true);
            setFloatParam (ps, "tap0gain", 1.0f);
            setChoiceParam (ps, "tap0subdiv", 8);
            setFloatParam (ps, "octSubMix", subM);
            setFloatParam (ps, "octUp1Mix", up1M);
            setFloatParam (ps, "octUp2Mix", up2M);

            std::vector<float> cap;
            cap.reserve (24000);
            for (int blk = 0; blk < 180; ++blk)
            {
                juce::AudioBuffer<float> buf (2, 128);
                for (int s = 0; s < 128; ++s)
                {
                    const double ph = juce::MathConstants<double>::twoPi * 440.0 * static_cast<double> (blk * 128 + s) / kSr;
                    const float v = 0.45f * static_cast<float> (std::sin (ph));
                    buf.setSample (0, s, v);
                    buf.setSample (1, s, v);
                }
                ps.processBlock (buf, midi);
                for (int s = 0; s < 128; ++s)
                    cap.push_back (buf.getSample (0, s));
            }
            return measurePeakBandMagnitude (cap, kSr, probeHz, halfSpanHz, 1.5, 8192);
        };
        const double base220  = runSineAndMeasure (0.0f, 0.0f, 0.0f, 220.0, 18.0);
        const double sub220   = runSineAndMeasure (0.9f, 0.0f, 0.0f, 220.0, 18.0);
        const double sub610   = runSineAndMeasure (0.9f, 0.0f, 0.0f, 610.0, 15.0);
        const double base880  = runSineAndMeasure (0.0f, 0.0f, 0.0f, 880.0, 25.0);
        const double up1_880  = runSineAndMeasure (0.0f, 0.9f, 0.0f, 880.0, 25.0);
        const double base1760 = runSineAndMeasure (0.0f, 0.0f, 0.0f, 1760.0, 40.0);
        const double up2_1760 = runSineAndMeasure (0.0f, 0.0f, 0.9f, 1760.0, 40.0);
        EXPECT_TRUE (sub220 > base220 * 5.0 + 0.02);
        EXPECT_TRUE (sub220 > sub610 * 3.0);
        EXPECT_TRUE (up1_880 > base880 * 5.0 + 0.02);
        EXPECT_TRUE (up2_1760 > base1760 * 5.0 + 0.015);

        // Stereo micro-pitch detune (+35 ct) with reverse (RevPitch) creates stereo L != R divergence
        setFloatParam (p, "timeMs", 10.0f);
        setFloatParam (p, "feedback", 0.0f);
        setFloatParam (p, "mix", 1.0f);
        setBoolParam (p, "killDry", true);
        setBoolParam (p, "tap1mute", true);
        setChoiceParam (p, "tap0clkRate", 3);
        setBoolParam (p, "tap0reverse", true);
        setFloatParam (p, "tap0detune", 35.0f);
        double lrDiff = 0.0;
        for (int blk = 0; blk < 60; ++blk)
        {
            juce::AudioBuffer<float> buf (2, 128);
            for (int s = 0; s < 128; ++s)
            {
                const float v = 0.4f * static_cast<float> (std::sin (juce::MathConstants<double>::twoPi * 330.0 * static_cast<double> (blk * 128 + s) / kSr));
                buf.setSample (0, s, v);
                buf.setSample (1, s, v);
            }
            p.processBlock (buf, midi);
            if (blk > 20)
                for (int s = 0; s < 128; ++s)
                    lrDiff += std::abs (buf.getSample (0, s) - buf.getSample (1, s));
        }
        EXPECT_TRUE (lrDiff > 2.0);

        // Transient-Reverse activates cleanly on note onset
        setBoolParam (p, "tap0reverse", false);
        setFloatParam (p, "tap0detune", 0.0f);
        setBoolParam (p, "tap0transRev", true);
        float maxTr = 0.0f;
        for (int blk = 0; blk < 50; ++blk)
        {
            juce::AudioBuffer<float> buf (2, 128);
            buf.clear();
            if (blk >= 4 && blk < 14)
                for (int s = 0; s < 128; ++s)
                {
                    const float v = 0.6f * static_cast<float> (std::sin (0.12 * static_cast<double> (blk * 128 + s)));
                    buf.setSample (0, s, v);
                    buf.setSample (1, s, v);
                }
            p.processBlock (buf, midi);
            for (int s = 0; s < 128; ++s)
            {
                EXPECT_TRUE (std::isfinite (buf.getSample (0, s)));
                maxTr = juce::jmax (maxTr, std::abs (buf.getSample (0, s)));
            }
        }
        EXPECT_TRUE (maxTr > 0.05f);
    }

    // 2. Issue #2: Parametric EQ, Tilt EQ, Sweep, Autopan, Diffusion Size/Mod, Slurm, RecPan, Stereo Ratio/Spread, Bipolar Width, Wet Phase
    {
        auto measureWetRmsAtFreq = [&] (double freqHz, std::function<void (MegaDelayProcessor&)> configure)
        {
            MegaDelayProcessor pe;
            pe.prepareToPlay (kSr, 128);
            pe.setActiveTapCount (2);
            setFloatParam (pe, "timeMs", 8.0f);
            setFloatParam (pe, "feedback", 0.0f);
            setFloatParam (pe, "mix", 1.0f);
            setBoolParam (pe, "killDry", true);
            setBoolParam (pe, "tap1mute", true);
            setFloatParam (pe, "tap0gain", 0.5f);
            setChoiceParam (pe, "tap0subdiv", 8);
            configure (pe);

            double sumSq = 0.0;
            int cnt = 0;
            for (int blk = 0; blk < 70; ++blk)
            {
                juce::AudioBuffer<float> buf (2, 128);
                for (int s = 0; s < 128; ++s)
                {
                    const float v = 0.25f * static_cast<float> (std::sin (juce::MathConstants<double>::twoPi * freqHz * static_cast<double> (blk * 128 + s) / kSr));
                    buf.setSample (0, s, v);
                    buf.setSample (1, s, v);
                }
                pe.processBlock (buf, midi);
                if (blk >= 35)
                {
                    for (int s = 0; s < 128; ++s)
                    {
                        const float o = buf.getSample (0, s);
                        sumSq += static_cast<double> (o) * static_cast<double> (o);
                        ++cnt;
                    }
                }
            }
            return std::sqrt (sumSq / static_cast<double> (juce::jmax (1, cnt)));
        };

        const double flat2k  = measureWetRmsAtFreq (2000.0, [] (MegaDelayProcessor&) {});
        const double boost2k = measureWetRmsAtFreq (2000.0, [] (MegaDelayProcessor& pr)
        {
            setFloatParam (pr, "fbEqFreq", 2000.0f);
            setFloatParam (pr, "fbEqQ", 8.0f);
            setFloatParam (pr, "fbEqGainDb", 12.0f);
        });
        const double cut2k = measureWetRmsAtFreq (2000.0, [] (MegaDelayProcessor& pr)
        {
            setFloatParam (pr, "fbEqFreq", 2000.0f);
            setFloatParam (pr, "fbEqQ", 8.0f);
            setFloatParam (pr, "fbEqGainDb", -12.0f);
        });
        EXPECT_TRUE (boost2k > flat2k * 2.2);
        EXPECT_TRUE (cut2k < flat2k * 0.45);

        const double tiltHiBright = measureWetRmsAtFreq (4000.0, [] (MegaDelayProcessor& pr) { setFloatParam (pr, "tiltEqDb", 10.0f); });
        const double tiltLoBright = measureWetRmsAtFreq (200.0,  [] (MegaDelayProcessor& pr) { setFloatParam (pr, "tiltEqDb", 10.0f); });
        EXPECT_TRUE (tiltHiBright > tiltLoBright * 1.8);

        // Stereo Ratio (61.8% Golden Ratio) + Spread offset test using single impulse
        MegaDelayProcessor ps;
        ps.prepareToPlay (kSr, 128);
        ps.setActiveTapCount (2);
        setFloatParam (ps, "timeMs", 100.0f); // 4800 samples L
        setChoiceParam (ps, "tap0subdiv", 8);
        setBoolParam (ps, "tap1mute", true);
        setFloatParam (ps, "feedback", 0.0f);
        setFloatParam (ps, "mix", 1.0f);
        setBoolParam (ps, "killDry", true);
        setFloatParam (ps, "stereoRatio", 0.618f); // ~2966 samples R

        int peakIdxL = -1, peakIdxR = -1;
        float peakL = 0.0f, peakR = 0.0f;
        for (int blk = 0; blk < 60; ++blk)
        {
            juce::AudioBuffer<float> buf (2, 128);
            buf.clear();
            if (blk == 0) { buf.setSample (0, 0, 0.8f); buf.setSample (1, 0, 0.8f); }
            ps.processBlock (buf, midi);
            for (int s = 0; s < 128; ++s)
            {
                const int idx = blk * 128 + s;
                if (std::abs (buf.getSample (0, s)) > peakL) { peakL = std::abs (buf.getSample (0, s)); peakIdxL = idx; }
                if (std::abs (buf.getSample (1, s)) > peakR) { peakR = std::abs (buf.getSample (1, s)); peakIdxR = idx; }
            }
        }
        EXPECT_NEAR (peakIdxL, 4800, 10);
        EXPECT_NEAR (peakIdxR, 2966, 12);

        // Bipolar stereo width (-100% swaps hard-left wet to right) + Dry+-Wet out-of-phase mix
        MegaDelayProcessor pw;
        pw.prepareToPlay (kSr, 128);
        pw.setActiveTapCount (2);
        setFloatParam (pw, "timeMs", 10.0f);
        setChoiceParam (pw, "tap0subdiv", 8);
        setFloatParam (pw, "tap0pan", -1.0f); // hard left
        setBoolParam (pw, "tap1mute", true);
        setFloatParam (pw, "feedback", 0.0f);
        setFloatParam (pw, "mix", 1.0f);
        setBoolParam (pw, "killDry", true);
        setFloatParam (pw, "stereoWidth", -1.0f); // cross-pan swap
        float maxWL = 0.0f, maxWR = 0.0f;
        for (int blk = 0; blk < 20; ++blk)
        {
            juce::AudioBuffer<float> buf (2, 128);
            buf.clear();
            if (blk == 0) { buf.setSample (0, 0, 0.7f); buf.setSample (1, 0, 0.7f); }
            pw.processBlock (buf, midi);
            for (int s = 0; s < 128; ++s)
            {
                maxWL = juce::jmax (maxWL, std::abs (buf.getSample (0, s)));
                maxWR = juce::jmax (maxWR, std::abs (buf.getSample (1, s)));
            }
        }
        EXPECT_TRUE (maxWR > 0.25f && maxWL < 0.01f);

        // Dry+-Wet (wetPhaseMode = 2): L impulse positive, R impulse negative
        MegaDelayProcessor pp;
        pp.prepareToPlay (kSr, 128);
        pp.setActiveTapCount (2);
        setFloatParam (pp, "timeMs", 10.0f);
        setChoiceParam (pp, "tap0subdiv", 8);
        setBoolParam (pp, "tap1mute", true);
        setFloatParam (pp, "feedback", 0.0f);
        setFloatParam (pp, "mix", 1.0f);
        setBoolParam (pp, "killDry", true);
        setChoiceParam (pp, "wetPhaseMode", 2);
        float signedL = 0.0f, signedR = 0.0f;
        for (int blk = 0; blk < 12; ++blk)
        {
            juce::AudioBuffer<float> buf (2, 128);
            buf.clear();
            if (blk == 0) { buf.setSample (0, 0, 0.7f); buf.setSample (1, 0, 0.7f); }
            pp.processBlock (buf, midi);
            for (int s = 0; s < 128; ++s)
            {
                if (std::abs (buf.getSample (0, s)) > std::abs (signedL)) signedL = buf.getSample (0, s);
                if (std::abs (buf.getSample (1, s)) > std::abs (signedR)) signedR = buf.getSample (1, s);
            }
        }
        EXPECT_TRUE (signedL > 0.2f && signedR < -0.2f);
    }

    // 3. Issue #3: DAW BPM Sync + fallback, Tap Tempo Global/Local, Strum capture, Quad Swell, Accents, WARP slew, Rubberneck slew, MASH
    {
        MegaDelayProcessor pt;
        pt.prepareToPlay (kSr, 128);
        pt.setActiveTapCount (4);
        setFloatParam (pt, "timeMs", 500.0f);
        setChoiceParam (pt, "tap0subdiv", 8); // 1/4
        setBoolParam (pt, "tempoSync", true);

        MockTempoPlayHead ph;
        ph.bpm = 150.0; // quarter note = 400.0 ms
        ph.reportBpm = true;
        pt.setPlayHead (&ph);
        juce::AudioBuffer<float> dummy (2, 128);
        dummy.clear();
        pt.processBlock (dummy, midi);
        EXPECT_TRUE (pt.hasValidHostBpm());
        EXPECT_NEAR (pt.getTapEffectiveDelayMs (0), 400.0f, 1.0);

        // Fallback to timeMs when host transport reports no BPM
        ph.reportBpm = false;
        pt.processBlock (dummy, midi);
        EXPECT_TRUE (! pt.hasValidHostBpm());
        EXPECT_NEAR (pt.getTapEffectiveDelayMs (0), 500.0f, 1.0);
        pt.setPlayHead (nullptr);
        setBoolParam (pt, "tempoSync", false);

        // Global Tap Tempo
        pt.resetTapTempoHistory();
        setChoiceParam (pt, "tapTempoMode", 0);
        pt.recordTapTempo (1.00);
        pt.recordTapTempo (1.35);
        pt.recordTapTempo (1.70);
        EXPECT_NEAR (getRawParam (pt, "timeMs"), 350.0f, 1.5);

        // Local Tap Tempo sets Tap 1 without changing global timeMs
        pt.resetTapTempoHistory();
        setChoiceParam (pt, "tapTempoMode", 1);
        pt.recordTapTempo (2.00, 1);
        pt.recordTapTempo (2.60, 1);
        EXPECT_NEAR (getRawParam (pt, "timeMs"), 350.0f, 1.5);
        EXPECT_NEAR (pt.getTapEffectiveDelayMs (1), 600.0f, 3.0);

        // Audio-strummed pattern capture
        MegaDelayProcessor pStrum;
        pStrum.prepareToPlay (kSr, 128);
        pStrum.setActiveTapCount (4);
        setFloatParam (pStrum, "timeMs", 500.0f);
        pStrum.armStrumCapture (true);
        const std::array<int, 4> hitSamples { 256, 256 + 9600, 256 + 21600, 256 + 36000 }; // 0, 200, 450, 750 ms
        for (int blk = 0; blk < 900; ++blk)
        {
            juce::AudioBuffer<float> buf (2, 128);
            buf.clear();
            for (int hs : hitSamples)
            {
                const int local = hs - blk * 128;
                if (local >= 0 && local < 128)
                {
                    buf.setSample (0, local, 0.85f);
                    buf.setSample (1, local, 0.85f);
                }
            }
            pStrum.processBlock (buf, midi);
        }
        EXPECT_TRUE (pStrum.commitPendingStrumCapture());
        EXPECT_NEAR (pStrum.getTapEffectiveDelayMs (0), 200.0f, 8.0);
        EXPECT_NEAR (pStrum.getTapEffectiveDelayMs (1), 450.0f, 8.0);
        EXPECT_NEAR (pStrum.getTapEffectiveDelayMs (2), 750.0f, 8.0);

        // Quad Swell spacing & Accent curves
        EXPECT_NEAR (Layer2Routing::computeSpacingMultiplier (4, 0, 4, 1.0f), 0.25f, 1e-4);
        EXPECT_NEAR (Layer2Routing::computeSpacingMultiplier (4, 1, 4, 1.0f), 0.56f, 1e-4);
        EXPECT_NEAR (Layer2Routing::computeSpacingMultiplier (4, 2, 4, 1.0f), 0.94f, 1e-4);
        EXPECT_NEAR (Layer2Routing::computeSpacingMultiplier (4, 3, 4, 1.0f), 1.42f, 1e-4);
        EXPECT_TRUE (Layer2Routing::computeAccentGain (1, 1.0f, 0, 4) > Layer2Routing::computeAccentGain (1, 1.0f, 1, 4));
        EXPECT_TRUE (Layer2Routing::computeAccentGain (2, 1.0f, 1, 4) > Layer2Routing::computeAccentGain (2, 1.0f, 0, 4));

        // Delay Slew timing (5 ms reaches target much faster than 800 ms)
        auto delayAfterJump = [&] (float slewMs)
        {
            MegaDelayProcessor pd;
            pd.prepareToPlay (kSr, 128);
            pd.setActiveTapCount (2);
            setChoiceParam (pd, "tap0subdiv", 8);
            setFloatParam (pd, "delaySlewMs", slewMs);
            setFloatParam (pd, "timeMs", 100.0f);
            juce::AudioBuffer<float> b (2, 128);
            b.clear();
            pd.processBlock (b, midi);
            setFloatParam (pd, "timeMs", 500.0f);
            for (int k = 0; k < 6; ++k) // ~16 ms
                pd.processBlock (b, midi);
            return pd.getTapCurrentDelaySamples (0);
        };
        EXPECT_TRUE (delayAfterJump (5.0f) > delayAfterJump (800.0f) + 12000.0f);

        // Rubberneck slew timing & MASH feedback swell boost
        auto mashTailEnergy = [&] (float mashVal)
        {
            MegaDelayProcessor pm;
            pm.prepareToPlay (kSr, 128);
            pm.setActiveTapCount (2);
            setFloatParam (pm, "timeMs", 15.0f);
            setChoiceParam (pm, "tap0subdiv", 8);
            setBoolParam (pm, "tap1mute", true);
            setFloatParam (pm, "feedback", 0.45f);
            setFloatParam (pm, "mix", 1.0f);
            setBoolParam (pm, "killDry", true);
            setFloatParam (pm, "mashAmount", mashVal);
            double sum = 0.0;
            for (int blk = 0; blk < 45; ++blk)
            {
                juce::AudioBuffer<float> buf (2, 128);
                buf.clear();
                if (blk == 0) { buf.setSample (0, 0, 0.8f); buf.setSample (1, 0, 0.8f); }
                pm.processBlock (buf, midi);
                if (blk >= 20)
                    for (int s = 0; s < 128; ++s)
                        sum += std::abs (buf.getSample (0, s));
            }
            return sum;
        };
        EXPECT_TRUE (mashTailEnergy (1.0f) > mashTailEnergy (0.0f) * 2.0);
    }

    // 4. Issue #11: Hybrid P/S patterns, Direct vs Repeats loop topology, S&H freeze, Post-FX looper, 18-Bit DAC, Tape Age, Drive Noise, Compander
    {
        MegaDelayProcessor p;
        p.prepareToPlay (kSr, 128);
        p.setActiveTapCount (8);
        p.applyRoutingPattern (2); // Pairs: odd taps serial, even taps parallel
        EXPECT_NEAR (p.getTapSerialBlend (1), 1.0f, 1e-3);
        EXPECT_NEAR (p.getTapSerialBlend (2), 0.0f, 1e-3);
        EXPECT_NEAR (p.getTapSerialBlend (3), 1.0f, 1e-3);
        p.applyRoutingPattern (3); // Quads: tap 4 parallel root, 1..3 serial
        EXPECT_NEAR (p.getTapSerialBlend (3), 1.0f, 1e-3);
        EXPECT_NEAR (p.getTapSerialBlend (4), 0.0f, 1e-3);
        p.randomizeSerialPattern (0x123456u);

        // Direct vs Repeats loop topology with SignFlipTestPlugin on Tap 0:
        // In Repeats (0), repeat 1 is -1, repeat 2 is +1 (plugin compounds in feedback loop).
        // In Direct (1), repeat 1 is -1, repeat 2 is STILL -1 (clean pre-VST signal feeds feedback loop!).
        auto secondRepeatSign = [&] (int topo)
        {
            MegaDelayProcessor pl;
            pl.prepareToPlay (kSr, 128);
            pl.setActiveTapCount (2);
            setFloatParam (pl, "timeMs", 20.0f); // 960 samples
            setChoiceParam (pl, "tap0subdiv", 8);
            setFloatParam (pl, "tap0gain", 1.0f);
            setBoolParam (pl, "tap1mute", true);
            setFloatParam (pl, "feedback", 0.7f);
            setFloatParam (pl, "mix", 1.0f);
            setBoolParam (pl, "killDry", true);
            setChoiceParam (pl, "loopTopology", topo);
            juce::PluginDescription d;
            auto plug = std::make_unique<SignFlipTestPlugin>();
            plug->fillInPluginDescription (d);
            pl.getSlot (0).loadPluginInstance (std::move (plug), d, kSr, 128, &pl.getDeletionPool());

            float peak2 = 0.0f;
            for (int blk = 0; blk < 24; ++blk)
            {
                juce::AudioBuffer<float> buf (2, 128);
                buf.clear();
                if (blk == 0) { buf.setSample (0, 0, 0.8f); buf.setSample (1, 0, 0.8f); }
                pl.processBlock (buf, midi);
                for (int s = 0; s < 128; ++s)
                {
                    const int idx = blk * 128 + s;
                    if (idx >= 1860 && idx <= 2000 && std::abs (buf.getSample (0, s)) > std::abs (peak2))
                        peak2 = buf.getSample (0, s);
                }
            }
            return peak2;
        };
        EXPECT_TRUE (secondRepeatSign (0) > 0.10f);  // Repeats: (-1)*(-1) = +1
        EXPECT_TRUE (secondRepeatSign (1) < -0.10f); // Direct: clean (+1) -> flipped once at output = -1

        // Note-triggered Sample & Hold freeze auto-captures on transient above threshold
        MegaDelayProcessor pSh;
        pSh.prepareToPlay (kSr, 128);
        pSh.setActiveTapCount (2);
        setFloatParam (pSh, "timeMs", 25.0f);
        setChoiceParam (pSh, "tap0subdiv", 8);
        setBoolParam (pSh, "tap1mute", true);
        setChoiceParam (pSh, "freezeMode", 3); // S&H
        setFloatParam (pSh, "shThreshold", 0.2f);
        setBoolParam (pSh, "freeze", true);
        setBoolParam (pSh, "killDry", true);
        setFloatParam (pSh, "mix", 1.0f);
        const int beforeCap = pSh.getShCaptureCount();
        for (int blk = 0; blk < 60; ++blk)
        {
            juce::AudioBuffer<float> buf (2, 128);
            buf.clear();
            if (blk >= 10 && blk < 20)
                for (int s = 0; s < 128; ++s)
                {
                    const float v = 0.7f * static_cast<float> (std::sin (0.15 * static_cast<double> (s)));
                    buf.setSample (0, s, v); buf.setSample (1, s, v);
                }
            pSh.processBlock (buf, midi);
        }
        EXPECT_TRUE (pSh.getShCaptureCount() > beforeCap);

        // Post-FX Looper captures and sustains post-tap wet audio after input goes silent
        MegaDelayProcessor pPost;
        pPost.prepareToPlay (kSr, 128);
        pPost.setActiveTapCount (2);
        setFloatParam (pPost, "timeMs", 15.0f);
        setChoiceParam (pPost, "tap0subdiv", 8);
        setBoolParam (pPost, "tap1mute", true);
        setFloatParam (pPost, "feedback", 0.0f);
        setFloatParam (pPost, "mix", 1.0f);
        setBoolParam (pPost, "killDry", true);
        setBoolParam (pPost, "looperPostFx", true);
        for (int blk = 0; blk < 20; ++blk)
        {
            juce::AudioBuffer<float> buf (2, 128);
            for (int s = 0; s < 128; ++s)
            {
                const float v = 0.55f * static_cast<float> (std::sin (0.14 * static_cast<double> (blk * 128 + s)));
                buf.setSample (0, s, v); buf.setSample (1, s, v);
            }
            pPost.processBlock (buf, midi);
        }
        setBoolParam (pPost, "freeze", true);
        float frozenPostPeak = 0.0f;
        for (int blk = 0; blk < 30; ++blk)
        {
            juce::AudioBuffer<float> buf (2, 128);
            buf.clear();
            pPost.processBlock (buf, midi);
            if (blk >= 20)
                for (int s = 0; s < 128; ++s)
                    frozenPostPeak = juce::jmax (frozenPostPeak, std::abs (buf.getSample (0, s)));
        }
        EXPECT_TRUE (frozenPostPeak > 0.15f);

        // Drive noise, 18-Bit DAC, Tape Age & Compander run cleanly and raise hiss floor when driveNoise > 0
        MegaDelayProcessor pWear;
        pWear.prepareToPlay (kSr, 128);
        pWear.setActiveTapCount (2);
        setFloatParam (pWear, "timeMs", 8.0f);
        setChoiceParam (pWear, "tap0subdiv", 8);
        setBoolParam (pWear, "tap1mute", true);
        setFloatParam (pWear, "mix", 1.0f);
        setBoolParam (pWear, "killDry", true);
        setChoiceParam (pWear, "dacModel", 6); // 18-Bit
        setFloatParam (pWear, "tapeAge", 0.6f);
        setFloatParam (pWear, "driveNoise", 0.8f);
        setBoolParam (pWear, "companderOn", true);
        float hissPeak = 0.0f;
        for (int blk = 0; blk < 20; ++blk)
        {
            juce::AudioBuffer<float> buf (2, 128);
            buf.clear();
            pWear.processBlock (buf, midi);
            for (int s = 0; s < 128; ++s)
                hissPeak = juce::jmax (hissPeak, std::abs (buf.getSample (0, s)));
        }
        EXPECT_TRUE (hissPeak > 1.0e-4f && hissPeak < 0.25f);
    }

    // 5. Issue #26: Tapographic velocity pad & banks, envelope followers, bipolar FB polarity, cross-FB, L/R clock div, Fade time mode, Meta-Scan + XML recall
    {
        MegaDelayProcessor p;
        p.prepareToPlay (kSr, 128);
        p.setActiveTapCount (4);
        setFloatParam (p, "timeMs", 500.0f);
        p.clearTapographicSession();
        p.recordTapographicHit (0.9f, 10.00);
        p.recordTapographicHit (0.25f, 10.16); // soft hit at 160 ms
        p.recordTapographicHit (0.95f, 10.42); // loud hit at 420 ms
        EXPECT_NEAR (p.getTapEffectiveDelayMs (0), 160.0f, 3.0);
        EXPECT_NEAR (p.getTapEffectiveDelayMs (1), 420.0f, 3.0);
        EXPECT_TRUE (getRawParam (p, "tap1gain") > getRawParam (p, "tap0gain") + 0.4f);
        EXPECT_TRUE (getRawParam (p, "tap1hiCut") > getRawParam (p, "tap0hiCut") + 4000.0f);
        p.storeTapographicBank (0);
        EXPECT_TRUE (p.hasTapographicBank (0));

        // Meta-Scan 4 slots + XML state round-trip
        p.populateDefaultMetaSnapshots();
        for (int s = 0; s < MegaDelayProcessor::kNumMetaSlots; ++s)
            EXPECT_TRUE (p.hasMetaSnapshot (s));
        p.applyMetaScanPosition (0.5f);

        juce::MemoryBlock state;
        p.getStateInformation (state);
        MegaDelayProcessor restored;
        restored.setStateInformation (state.getData(), static_cast<int> (state.getSize()));
        EXPECT_TRUE (restored.hasTapographicBank (0));
        EXPECT_TRUE (restored.hasMetaSnapshot (3));
        setFloatParam (restored, "tap0gain", 0.99f);
        EXPECT_TRUE (restored.recallTapographicBank (0));
        EXPECT_NEAR (restored.getTapEffectiveDelayMs (0), 160.0f, 4.0);

        // Bipolar feedback polarity (-1.0 inverts second repeat sign compared to +1.0)
        auto measureFbRepeat2 = [&] (float pol)
        {
            MegaDelayProcessor pf;
            pf.prepareToPlay (kSr, 128);
            pf.setActiveTapCount (2);
            setFloatParam (pf, "timeMs", 20.0f); // 960 samples
            setChoiceParam (pf, "tap0subdiv", 8);
            setFloatParam (pf, "tap0gain", 1.0f);
            setBoolParam (pf, "tap1mute", true);
            setFloatParam (pf, "feedback", 0.75f);
            setFloatParam (pf, "fbPolarity", pol);
            setFloatParam (pf, "mix", 1.0f);
            setBoolParam (pf, "killDry", true);
            float pk = 0.0f;
            for (int blk = 0; blk < 24; ++blk)
            {
                juce::AudioBuffer<float> buf (2, 128);
                buf.clear();
                if (blk == 0) { buf.setSample (0, 0, 0.8f); buf.setSample (1, 0, 0.8f); }
                pf.processBlock (buf, midi);
                for (int s = 0; s < 128; ++s)
                {
                    const int idx = blk * 128 + s;
                    if (idx >= 1860 && idx <= 2000 && std::abs (buf.getSample (0, s)) > std::abs (pk))
                        pk = buf.getSample (0, s);
                }
            }
            return pk;
        };
        EXPECT_TRUE (measureFbRepeat2 (1.0f) > 0.12f);
        EXPECT_TRUE (measureFbRepeat2 (-1.0f) < -0.12f);

        // Cross-feedback = 1.0 sends hard-left impulse feedback repeat into Right channel
        MegaDelayProcessor px;
        px.prepareToPlay (kSr, 128);
        px.setActiveTapCount (2);
        setFloatParam (px, "timeMs", 20.0f);
        setChoiceParam (px, "tap0subdiv", 8);
        setFloatParam (px, "tap0gain", 1.0f);
        setBoolParam (px, "tap1mute", true);
        setFloatParam (px, "feedback", 0.8f);
        setFloatParam (px, "crossFeedback", 1.0f);
        setFloatParam (px, "mix", 1.0f);
        setBoolParam (px, "killDry", true);
        float rightRep2 = 0.0f;
        for (int blk = 0; blk < 24; ++blk)
        {
            juce::AudioBuffer<float> buf (2, 128);
            buf.clear();
            if (blk == 0) buf.setSample (0, 0, 0.85f); // Left only
            px.processBlock (buf, midi);
            for (int s = 0; s < 128; ++s)
            {
                const int idx = blk * 128 + s;
                if (idx >= 1860 && idx <= 2000)
                    rightRep2 = juce::jmax (rightRep2, std::abs (buf.getSample (1, s)));
            }
        }
        EXPECT_TRUE (rightRep2 > 0.12f);

        // Independent L/R clock subdividers (/2 on L vs 2x on R => 4:1 sample offset)
        MegaDelayProcessor plr;
        plr.prepareToPlay (kSr, 128);
        plr.setActiveTapCount (2);
        setFloatParam (plr, "timeMs", 40.0f); // base = 1920 samples
        setChoiceParam (plr, "tap0subdiv", 8);
        setBoolParam (plr, "tap1mute", true);
        setFloatParam (plr, "feedback", 0.0f);
        setFloatParam (plr, "mix", 1.0f);
        setBoolParam (plr, "killDry", true);
        setChoiceParam (plr, "leftClockDiv", 0);  // /2 -> 80 ms = 3840 samples
        setChoiceParam (plr, "rightClockDiv", 6); // 2x -> 20 ms = 960 samples
        int pkL = -1, pkR = -1;
        float vL = 0.0f, vR = 0.0f;
        for (int blk = 0; blk < 45; ++blk)
        {
            juce::AudioBuffer<float> buf (2, 128);
            buf.clear();
            if (blk == 0) { buf.setSample (0, 0, 0.8f); buf.setSample (1, 0, 0.8f); }
            plr.processBlock (buf, midi);
            for (int s = 0; s < 128; ++s)
            {
                const int idx = blk * 128 + s;
                if (std::abs (buf.getSample (0, s)) > vL) { vL = std::abs (buf.getSample (0, s)); pkL = idx; }
                if (std::abs (buf.getSample (1, s)) > vR) { vR = std::abs (buf.getSample (1, s)); pkR = idx; }
            }
        }
        EXPECT_NEAR (pkL, 3840, 10);
        EXPECT_NEAR (pkR, 960, 10);

        // Crossfade ("Fade") time-change mode completes without NaNs or clicks
        setChoiceParam (plr, "leftClockDiv", 3);
        setChoiceParam (plr, "rightClockDiv", 3);
        setChoiceParam (plr, "timeChangeMode", 1); // Fade
        setFloatParam (plr, "timeMs", 15.0f);
        for (int blk = 0; blk < 20; ++blk)
        {
            if (blk == 5) setFloatParam (plr, "timeMs", 65.0f);
            juce::AudioBuffer<float> buf (2, 128);
            for (int s = 0; s < 128; ++s)
            {
                const float v = 0.4f * static_cast<float> (std::sin (0.09 * static_cast<double> (blk * 128 + s)));
                buf.setSample (0, s, v); buf.setSample (1, s, v);
            }
            plr.processBlock (buf, midi);
            for (int s = 0; s < 128; ++s)
                EXPECT_TRUE (std::isfinite (buf.getSample (0, s)) && std::abs (buf.getSample (0, s)) <= 1.0f);
        }

        // Per-tap envelope follower rises on input audio and modulates output pan
        setChoiceParam (plr, "envFollowTarget", 2); // Pan
        setFloatParam (plr, "envFollowDepth", 1.0f);
        for (int blk = 0; blk < 25; ++blk)
        {
            juce::AudioBuffer<float> buf (2, 128);
            for (int s = 0; s < 128; ++s)
            {
                const float v = 0.6f * static_cast<float> (std::sin (0.1 * static_cast<double> (blk * 128 + s)));
                buf.setSample (0, s, v); buf.setSample (1, s, v);
            }
            plr.processBlock (buf, midi);
        }
        EXPECT_TRUE (plr.getTap (0).getEnvelopeLevel() > 0.15f);

        // Tap envelope follower modulating VST Macro parameter (target = 4)
        auto macroPlug = std::make_unique<DummyMacroTestPlugin>();
        auto* rawMacro = macroPlug.get();
        juce::PluginDescription md;
        rawMacro->fillInPluginDescription (md);
        plr.getSlot (0).loadPluginInstance (std::move (macroPlug), md, kSr, 128, &plr.getDeletionPool());
        plr.setTapMacroParamIndex (0, 1); // Depth param (index 0 is Drive)
        setFloatParam (plr, "vstMacro", 0.0f);
        setChoiceParam (plr, "envFollowTarget", 4); // Macro
        setFloatParam (plr, "envFollowDepth", 1.0f);
        plr.pollVstMacroAutomation();
        EXPECT_TRUE (rawMacro->depthParam->get() > 0.15f);

        // Tap polarity matrix presets
        plr.setActiveTapCount (4);
        plr.applyTapPolarityPreset (1); // Alt +-+-
        EXPECT_TRUE (getRawParam (plr, "tap0phase") < 0.5f);
        EXPECT_TRUE (getRawParam (plr, "tap1phase") > 0.5f);
        EXPECT_TRUE (getRawParam (plr, "tap2phase") < 0.5f);
        EXPECT_TRUE (getRawParam (plr, "tap3phase") > 0.5f);
    }

    // 6. UI callout audit: launch all Zone B callouts, check tooltips <= 4 words, positive bounds & clean editor teardown
    {
        MegaDelayProcessor pUi;
        MegaDelayEditor ed (pUi);
        ed.toggleVoiceDrawer();
        ed.setSize (1200, 760);

        auto clickButtonNamed = [] (juce::Component& root, const juce::String& name) -> bool
        {
            std::function<juce::TextButton* (juce::Component&)> findBtn = [&] (juce::Component& c) -> juce::TextButton*
            {
                if (auto* tb = dynamic_cast<juce::TextButton*> (&c))
                    if (tb->isVisible() && tb->getButtonText() == name)
                        return tb;
                for (int i = 0; i < c.getNumChildComponents(); ++i)
                    if (auto* ch = c.getChildComponent (i))
                        if (auto* found = findBtn (*ch))
                            return found;
                return nullptr;
            };
            if (auto* b = findBtn (root))
            {
                if (b->onClick != nullptr) b->onClick();
                return true;
            }
            return false;
        };

        for (const char* btnName : { "Shape", "Loop", "Time", "Tone", "Wear", "Harm" })
        {
            EXPECT_TRUE (clickButtonNamed (ed, btnName));
            juce::StringArray lTxt, bTxt;
            for (int i = 0; i < ed.getNumChildComponents(); ++i)
                if (auto* cb = dynamic_cast<juce::CallOutBox*> (ed.getChildComponent (i)))
                    collectLabelsAndCheckControlsRecursive (*cb, true, lTxt, bTxt);
        }

        // Expand Tap 0 FX -> VOX -> click MOD callout
        EXPECT_TRUE (clickButtonNamed (ed, "FX"));
        EXPECT_TRUE (clickButtonNamed (ed, "VOX"));
        EXPECT_TRUE (clickButtonNamed (ed, "MOD"));
        juce::StringArray modL, modB;
        for (int i = 0; i < ed.getNumChildComponents(); ++i)
            if (auto* cb = dynamic_cast<juce::CallOutBox*> (ed.getChildComponent (i)))
                collectLabelsAndCheckControlsRecursive (*cb, true, modL, modB);
        EXPECT_TRUE (modL.contains ("DEGREE"));
        EXPECT_TRUE (modL.contains ("DETUNE"));
    }
}

void testZoneCWave1ClockDegradeAndSpectral()
{
    constexpr double kSr = 48000.0;
    juce::MidiBuffer midi;

    // 1. Issue #6: All clock modulation waveforms + 32X OverMod + Self-FM + VCO sweep stay bounded and NaN-free
    for (int wave = 1; wave <= 5; ++wave)
    {
        MegaDelayProcessor p;
        p.prepareToPlay (kSr, 128);
        p.setActiveTapCount (4);
        setFloatParam (p, "timeMs", 80.0f);
        setFloatParam (p, "feedback", 1.15f);
        setFloatParam (p, "mix", 1.0f);
        setBoolParam (p, "killDry", true);
        setChoiceParam (p, "clockModWave", wave);
        setFloatParam (p, "clockModRate", 14.0f);
        setFloatParam (p, "clockModDepth", 1.0f);
        setFloatParam (p, "clockModShape", 0.75f);
        setFloatParam (p, "clockModRand", 0.55f);
        setFloatParam (p, "clockModGlide", 12.0f);
        setChoiceParam (p, "overModScale", 4); // 32X OverMod
        setFloatParam (p, "vcoFactor", wave == 1 ? 0.25f : 1.25f);
        setFloatParam (p, "selfFmAmt", 1.0f);
        EXPECT_TRUE (p.hasActiveClockModSettings());

        float maxAbs = 0.0f;
        bool allFinite = true;
        for (int blk = 0; blk < 90; ++blk)
        {
            juce::AudioBuffer<float> buf (2, 128);
            for (int s = 0; s < 128; ++s)
            {
                const float v = (blk < 20) ? 0.85f * static_cast<float> (std::sin (0.11 * static_cast<double> (blk * 128 + s))) : 0.0f;
                buf.setSample (0, s, v); buf.setSample (1, s, v);
            }
            p.processBlock (buf, midi);
            for (int ch = 0; ch < 2; ++ch)
                for (int s = 0; s < 128; ++s)
                {
                    const float y = buf.getSample (ch, s);
                    if (! std::isfinite (y)) allFinite = false;
                    maxAbs = std::max (maxAbs, std::abs (y));
                }
        }
        EXPECT_TRUE (allFinite);
        EXPECT_TRUE (maxAbs > 0.02f);
        EXPECT_TRUE (maxAbs <= 1.0f);
    }

    // VCO clock factor scales performance time factor smoothly
    {
        MegaDelayProcessor pBase, pMod;
        pBase.prepareToPlay (kSr, 128);
        pMod.prepareToPlay (kSr, 128);
        setFloatParam (pBase, "timeMs", 20.0f); setFloatParam (pBase, "mix", 1.0f); setBoolParam (pBase, "killDry", true); setBoolParam (pBase, "tap1mute", true);
        setFloatParam (pMod,  "timeMs", 20.0f); setFloatParam (pMod,  "mix", 1.0f); setBoolParam (pMod,  "killDry", true); setBoolParam (pMod,  "tap1mute", true);
        pBase.setActiveTapCount (2); pMod.setActiveTapCount (2);
        setChoiceParam (pMod, "clockModWave", 3); // Chaos
        setFloatParam (pMod, "clockModDepth", 0.9f);
        setFloatParam (pMod, "clockModRate", 6.0f);
        setFloatParam (pMod, "vcoFactor", 0.5f);

        double diff = 0.0;
        for (int blk = 0; blk < 120; ++blk)
        {
            juce::AudioBuffer<float> b1 (2, 128), b2 (2, 128);
            for (int s = 0; s < 128; ++s)
            {
                const float v = 0.5f * static_cast<float> (std::sin (juce::MathConstants<double>::twoPi * 600.0 * static_cast<double> (blk * 128 + s) / kSr));
                b1.setSample (0, s, v); b1.setSample (1, s, v);
                b2.setSample (0, s, v); b2.setSample (1, s, v);
            }
            pBase.processBlock (b1, midi);
            pMod.processBlock (b2, midi);
            if (blk > 40)
                for (int s = 0; s < 128; ++s)
                    diff += std::abs (b1.getSample (0, s) - b2.getSample (0, s));
        }
        EXPECT_TRUE (diff > 50.0);
    }

    // 2. Issue #7: Envelope threshold warp, Calm vs Runaway, bit-crush, downsample degrade, VHS/Burn/RevTrem/Splice/FSR & DACs
    {
        MegaDelayProcessor p;
        p.prepareToPlay (kSr, 128);
        p.setActiveTapCount (2);
        setFloatParam (p, "timeMs", 25.0f);
        setFloatParam (p, "feedback", 0.25f);
        setFloatParam (p, "mix", 1.0f);
        setBoolParam (p, "killDry", true);
        setBoolParam (p, "tap1mute", true);
        setFloatParam (p, "envWarpAmt", 0.9f);
        setFloatParam (p, "envWarpThresh", 0.35f);
        EXPECT_TRUE (p.hasActiveWearSettings());

        // Quiet tone below threshold (0.12 < 0.35) does NOT trigger warp
        for (int blk = 0; blk < 30; ++blk)
        {
            juce::AudioBuffer<float> buf (2, 128);
            buf.clear();
            for (int s = 0; s < 128; ++s)
            {
                const float v = 0.12f * static_cast<float> (std::sin (0.08 * static_cast<double> (blk * 128 + s)));
                buf.setSample (0, s, v); buf.setSample (1, s, v);
            }
            p.processBlock (buf, midi);
        }
        EXPECT_TRUE (p.getEnvWarpLevel() < 0.02f);

        // Loud tone above threshold (0.78 > 0.35) triggers deterministic warp
        float peakCalm = 0.0f;
        for (int blk = 0; blk < 40; ++blk)
        {
            juce::AudioBuffer<float> buf (2, 128);
            for (int s = 0; s < 128; ++s)
            {
                const float v = 0.78f * static_cast<float> (std::sin (0.08 * static_cast<double> (blk * 128 + s)));
                buf.setSample (0, s, v); buf.setSample (1, s, v);
            }
            p.processBlock (buf, midi);
            peakCalm = std::max (peakCalm, p.getEnvWarpLevel());
        }
        EXPECT_TRUE (peakCalm > 0.25f);

        // Runaway mode pushes warp harder while staying within brickwall limit
        setBoolParam (p, "envWarpRunaway", true);
        float peakRun = 0.0f, maxOut = 0.0f;
        for (int blk = 0; blk < 45; ++blk)
        {
            juce::AudioBuffer<float> buf (2, 128);
            for (int s = 0; s < 128; ++s)
            {
                const float v = 0.85f * static_cast<float> (std::sin (0.08 * static_cast<double> (blk * 128 + s)));
                buf.setSample (0, s, v); buf.setSample (1, s, v);
            }
            p.processBlock (buf, midi);
            peakRun = std::max (peakRun, p.getEnvWarpLevel());
            for (int s = 0; s < 128; ++s)
                maxOut = std::max (maxOut, std::abs (buf.getSample (0, s)));
        }
        EXPECT_TRUE (peakRun > peakCalm);
        EXPECT_TRUE (maxOut <= 1.0f);
    }

    // Bit crush & downsample degrade determinism + Splice click period + FSR clock drop
    {
        MegaDelayProcessor pClean, pCrush;
        pClean.prepareToPlay (kSr, 128); pCrush.prepareToPlay (kSr, 128);
        pClean.setActiveTapCount (2);    pCrush.setActiveTapCount (2);
        for (auto* pp : { &pClean, &pCrush })
        {
            setFloatParam (*pp, "timeMs", 10.0f);
            setFloatParam (*pp, "feedback", 0.0f);
            setFloatParam (*pp, "mix", 1.0f);
            setBoolParam (*pp, "killDry", true);
            setBoolParam (*pp, "tap1mute", true);
            setFloatParam (*pp, "tap0gain", 1.0f);
            setChoiceParam (*pp, "tap0subdiv", 8);
        }
        setFloatParam (pCrush, "bitCrushBits", 4.0f);
        setFloatParam (pCrush, "degradeAmt", 0.75f);

        double quantDiff = 0.0;
        for (int blk = 0; blk < 40; ++blk)
        {
            juce::AudioBuffer<float> bc (2, 128), bq (2, 128);
            for (int s = 0; s < 128; ++s)
            {
                const float v = 0.55f * static_cast<float> (std::sin (juce::MathConstants<double>::twoPi * 440.0 * static_cast<double> (blk * 128 + s) / kSr));
                bc.setSample (0, s, v); bc.setSample (1, s, v);
                bq.setSample (0, s, v); bq.setSample (1, s, v);
            }
            pClean.processBlock (bc, midi);
            pCrush.processBlock (bq, midi);
            if (blk > 15)
                for (int s = 0; s < 128; ++s)
                    quantDiff += std::abs (bc.getSample (0, s) - bq.getSample (0, s));
        }
        EXPECT_TRUE (quantDiff > 80.0);

        // New DAC voicings (8-Bit=7, PT2399=8, OilCan=9) + VHS/Burn/RevTrem/Splice + FSR drop
        for (int dm : { 7, 8, 9 })
        {
            MegaDelayProcessor pd;
            pd.prepareToPlay (kSr, 128);
            pd.setActiveTapCount (2);
            setFloatParam (pd, "timeMs", 20.0f);
            setFloatParam (pd, "mix", 1.0f);
            setBoolParam (pd, "killDry", true);
            setBoolParam (pd, "tap1mute", true);
            setChoiceParam (pd, "dacModel", dm);
            setFloatParam (pd, "vhsScrape", 0.5f);
            setFloatParam (pd, "burnTape", 0.4f);
            setFloatParam (pd, "revTremAmt", 0.5f);
            setFloatParam (pd, "spliceClick", 0.8f);
            float maxAbs = 0.0f;
            bool finite = true;
            for (int blk = 0; blk < 40; ++blk)
            {
                juce::AudioBuffer<float> buf (2, 128);
                for (int s = 0; s < 128; ++s)
                {
                    const float v = 0.6f * static_cast<float> (std::sin (0.09 * static_cast<double> (blk * 128 + s)));
                    buf.setSample (0, s, v); buf.setSample (1, s, v);
                }
                pd.processBlock (buf, midi);
                for (int s = 0; s < 128; ++s)
                {
                    const float y = buf.getSample (0, s);
                    if (! std::isfinite (y)) finite = false;
                    maxAbs = std::max (maxAbs, std::abs (y));
                }
            }
            EXPECT_TRUE (finite);
            EXPECT_TRUE (maxAbs > 0.02f && maxAbs <= 1.0f);
            EXPECT_TRUE (pd.getSpliceClickCount() >= 3); // 40*128 = 5120 samples / 960 = 5 revolutions
        }

        // Momentary FSR clock drop starves output level down cleanly
        MegaDelayProcessor pFsr;
        pFsr.prepareToPlay (kSr, 128);
        pFsr.setActiveTapCount (2);
        setFloatParam (pFsr, "timeMs", 10.0f);
        setFloatParam (pFsr, "feedback", 0.0f);
        setFloatParam (pFsr, "mix", 1.0f);
        setBoolParam (pFsr, "killDry", true);
        setBoolParam (pFsr, "tap1mute", true);
        auto runTone = [&] (int blocks) -> double
        {
            double rms = 0.0;
            for (int blk = 0; blk < blocks; ++blk)
            {
                juce::AudioBuffer<float> buf (2, 128);
                for (int s = 0; s < 128; ++s)
                {
                    const float v = 0.5f * static_cast<float> (std::sin (0.07 * static_cast<double> (blk * 128 + s)));
                    buf.setSample (0, s, v); buf.setSample (1, s, v);
                }
                pFsr.processBlock (buf, midi);
                if (blk == blocks - 1)
                    for (int s = 0; s < 128; ++s) rms += buf.getSample (0, s) * buf.getSample (0, s);
            }
            return std::sqrt (rms / 128.0);
        };
        const double preRms = runTone (30);
        pFsr.setMomentaryFsrDrop (true);
        const double dropRms = runTone (180);
        pFsr.setMomentaryFsrDrop (false);
        EXPECT_TRUE (preRms > 0.12 && dropRms < preRms * 0.2);
    }

    // 3. Issue #8: Hilbert SSB linear Hz frequency shifter (> 40 dB sideband rejection), Spiral mode, Ghost, Barberpole, TZ flange & Magic
    {
        auto measureShift = [&] (float shiftHz, double wantedHz, double imageHz) -> double
        {
            MegaDelayProcessor ps;
            ps.prepareToPlay (kSr, 128);
            ps.setActiveTapCount (2);
            setFloatParam (ps, "timeMs", 8.0f);
            setFloatParam (ps, "feedback", 0.0f);
            setFloatParam (ps, "mix", 1.0f);
            setBoolParam (ps, "killDry", true);
            setBoolParam (ps, "tap1mute", true);
            setFloatParam (ps, "tap0gain", 1.0f);
            setChoiceParam (ps, "tap0subdiv", 8);
            setFloatParam (ps, "freqShiftHz", shiftHz);
            setChoiceParam (ps, "freqShiftMode", 0); // Once
            setFloatParam (ps, "freqShiftMix", 1.0f);
            EXPECT_TRUE (ps.hasActiveSpectralFxSettings());

            std::vector<float> cap;
            cap.reserve (24576);
            for (int blk = 0; blk < 192; ++blk)
            {
                juce::AudioBuffer<float> buf (2, 128);
                for (int s = 0; s < 128; ++s)
                {
                    const double ph = juce::MathConstants<double>::twoPi * 1000.0 * static_cast<double> (blk * 128 + s) / kSr;
                    const float v = 0.45f * static_cast<float> (std::sin (ph));
                    buf.setSample (0, s, v); buf.setSample (1, s, v);
                }
                ps.processBlock (buf, midi);
                for (int s = 0; s < 128; ++s)
                    cap.push_back (buf.getSample (0, s));
            }
            const double magWant = measureSingleBinMagnitude (cap, kSr, wantedHz, 8192);
            const double magImg  = std::max (1.0e-9, measureSingleBinMagnitude (cap, kSr, imageHz, 8192));
            EXPECT_TRUE (magWant > 0.12);
            return 20.0 * std::log10 (magWant / magImg);
        };

        const double upRejDb = measureShift (+350.0f, 1350.0, 650.0);
        const double dnRejDb = measureShift (-350.0f, 650.0, 1350.0);
        EXPECT_TRUE (upRejDb > 40.0);
        EXPECT_TRUE (dnRejDb > 40.0);

        // Continuous feedback spiral (+250 Hz) accumulates 1000 -> 1250 -> 1500 Hz across repeats
        auto measureSpiral1500 = [&] (int mode) -> double
        {
            MegaDelayProcessor ps;
            ps.prepareToPlay (kSr, 128);
            ps.setActiveTapCount (2);
            setFloatParam (ps, "timeMs", 15.0f);
            setFloatParam (ps, "feedback", 0.70f);
            setFloatParam (ps, "mix", 1.0f);
            setBoolParam (ps, "killDry", true);
            setBoolParam (ps, "fbAllTaps", true);
            setBoolParam (ps, "tap1mute", true);
            setFloatParam (ps, "tap0gain", 1.0f);
            setChoiceParam (ps, "tap0subdiv", 8);
            setFloatParam (ps, "freqShiftHz", 250.0f);
            setChoiceParam (ps, "freqShiftMode", mode);
            setFloatParam (ps, "freqShiftMix", 1.0f);

            std::vector<float> cap;
            cap.reserve (24576);
            for (int blk = 0; blk < 192; ++blk)
            {
                juce::AudioBuffer<float> buf (2, 128);
                for (int s = 0; s < 128; ++s)
                {
                    const double ph = juce::MathConstants<double>::twoPi * 1000.0 * static_cast<double> (blk * 128 + s) / kSr;
                    const float v = 0.25f * static_cast<float> (std::sin (ph));
                    buf.setSample (0, s, v); buf.setSample (1, s, v);
                }
                ps.processBlock (buf, midi);
                for (int s = 0; s < 128; ++s)
                    cap.push_back (buf.getSample (0, s));
            }
            return measureSingleBinMagnitude (cap, kSr, 1500.0, 8192);
        };
        const double once1500   = measureSpiral1500 (0);
        const double spiral1500 = measureSpiral1500 (1);
        EXPECT_TRUE (spiral1500 > once1500 * 10.0 + 0.015);

        // Ghost opposite-sign L/R detuned diffusion creates real stereo divergence from mono input
        MegaDelayProcessor pGh;
        pGh.prepareToPlay (kSr, 128);
        pGh.setActiveTapCount (2);
        setFloatParam (pGh, "timeMs", 12.0f); setFloatParam (pGh, "mix", 1.0f); setBoolParam (pGh, "killDry", true); setBoolParam (pGh, "tap1mute", true);
        setFloatParam (pGh, "ghostAmt", 0.85f);
        setFloatParam (pGh, "ghostDetuneHz", 12.0f);
        double ghLrDiff = 0.0;
        for (int blk = 0; blk < 50; ++blk)
        {
            juce::AudioBuffer<float> buf (2, 128);
            for (int s = 0; s < 128; ++s)
            {
                const float v = 0.4f * static_cast<float> (std::sin (0.08 * static_cast<double> (blk * 128 + s)));
                buf.setSample (0, s, v); buf.setSample (1, s, v);
            }
            pGh.processBlock (buf, midi);
            if (blk > 15)
                for (int s = 0; s < 128; ++s)
                    ghLrDiff += std::abs (buf.getSample (0, s) - buf.getSample (1, s));
        }
        EXPECT_TRUE (ghLrDiff > 40.0);

        // Barberpole (+/-), Dynamic Flanger, Through-Zero Flanger, Vertical BBD Flanger & Magic all stay bounded & finite
        for (int m = 1; m <= 4; ++m)
        {
            MegaDelayProcessor pm;
            pm.prepareToPlay (kSr, 128);
            pm.setActiveTapCount (2);
            setFloatParam (pm, "timeMs", 12.0f); setFloatParam (pm, "mix", 1.0f); setBoolParam (pm, "killDry", true); setBoolParam (pm, "tap1mute", true);
            setChoiceParam (pm, "spectralModMode", m);
            setFloatParam (pm, "spectralModRate", m == 1 ? -1.4f : 1.2f);
            setFloatParam (pm, "spectralModDepth", 1.0f);
            setFloatParam (pm, "spectralModFb", m == 3 ? -0.5f : 0.72f);
            setFloatParam (pm, "magicAmt", m == 4 ? 0.85f : 0.0f);
            float maxAbs = 0.0f;
            float minBlkRms = 999.0f, maxBlkRms = 0.0f;
            bool finite = true;
            for (int blk = 0; blk < 160; ++blk)
            {
                juce::AudioBuffer<float> buf (2, 128);
                for (int s = 0; s < 128; ++s)
                {
                    const float v = 0.45f * static_cast<float> (std::sin (juce::MathConstants<double>::twoPi * 800.0 * static_cast<double> (blk * 128 + s) / kSr));
                    buf.setSample (0, s, v); buf.setSample (1, s, v);
                }
                pm.processBlock (buf, midi);
                double sq = 0.0;
                for (int s = 0; s < 128; ++s)
                {
                    const float y = buf.getSample (0, s);
                    if (! std::isfinite (y)) finite = false;
                    maxAbs = std::max (maxAbs, std::abs (y));
                    sq += y * y;
                }
                if (blk > 20)
                {
                    const float r = static_cast<float> (std::sqrt (sq / 128.0));
                    minBlkRms = std::min (minBlkRms, r);
                    maxBlkRms = std::max (maxBlkRms, r);
                }
            }
            EXPECT_TRUE (finite);
            EXPECT_TRUE (maxAbs > 0.05f && maxAbs <= 1.0f);
            if (m == 3) // Through-zero inverted flanger creates a deep zero-crossing cancellation null
                EXPECT_TRUE (minBlkRms < maxBlkRms * 0.25f);
        }
    }

    // 4. XML state round-trip + UI callout audit for Mod, Shift, and expanded Wear
    {
        MegaDelayProcessor pSrc, pDst;
        setChoiceParam (pSrc, "dacModel", 9); // OilCan
        setChoiceParam (pSrc, "clockModWave", 3); // Chaos
        setChoiceParam (pSrc, "overModScale", 3); // 16X
        setFloatParam (pSrc, "vcoFactor", 0.65f);
        setFloatParam (pSrc, "selfFmAmt", 0.42f);
        setFloatParam (pSrc, "envWarpAmt", 0.71f);
        setBoolParam (pSrc, "envWarpRunaway", true);
        setFloatParam (pSrc, "bitCrushBits", 8.0f);
        setFloatParam (pSrc, "spliceClick", 0.55f);
        setFloatParam (pSrc, "freqShiftHz", -420.0f);
        setChoiceParam (pSrc, "freqShiftMode", 1); // Spiral
        setFloatParam (pSrc, "ghostAmt", 0.6f);
        setChoiceParam (pSrc, "spectralModMode", 3); // TZFlng
        setFloatParam (pSrc, "magicAmt", 0.48f);

        juce::MemoryBlock state;
        pSrc.getStateInformation (state);
        pDst.setStateInformation (state.getData(), static_cast<int> (state.getSize()));
        EXPECT_NEAR (getRawParam (pDst, "dacModel"), 9.0, 0.01);
        EXPECT_NEAR (getRawParam (pDst, "clockModWave"), 3.0, 0.01);
        EXPECT_NEAR (getRawParam (pDst, "overModScale"), 3.0, 0.01);
        EXPECT_NEAR (getRawParam (pDst, "vcoFactor"), 0.65, 0.01);
        EXPECT_NEAR (getRawParam (pDst, "selfFmAmt"), 0.42, 0.01);
        EXPECT_NEAR (getRawParam (pDst, "envWarpAmt"), 0.71, 0.01);
        EXPECT_TRUE (getRawParam (pDst, "envWarpRunaway") > 0.5f);
        EXPECT_NEAR (getRawParam (pDst, "bitCrushBits"), 8.0, 0.1);
        EXPECT_NEAR (getRawParam (pDst, "freqShiftHz"), -420.0, 0.5);
        EXPECT_NEAR (getRawParam (pDst, "freqShiftMode"), 1.0, 0.01);
        EXPECT_NEAR (getRawParam (pDst, "spectralModMode"), 3.0, 0.01);
        EXPECT_NEAR (getRawParam (pDst, "magicAmt"), 0.48, 0.01);

        MegaDelayEditor ed (pDst);
        ed.toggleVoiceDrawer();
        ed.setSize (1200, 760);
        auto clickBtn = [] (juce::Component& root, const juce::String& name) -> bool
        {
            std::function<juce::TextButton* (juce::Component&)> findB = [&] (juce::Component& c) -> juce::TextButton*
            {
                if (auto* tb = dynamic_cast<juce::TextButton*> (&c))
                    if (tb->isVisible() && tb->getButtonText() == name)
                        return tb;
                for (int i = 0; i < c.getNumChildComponents(); ++i)
                    if (auto* ch = c.getChildComponent (i))
                        if (auto* f = findB (*ch))
                            return f;
                return nullptr;
            };
            if (auto* b = findB (root)) { if (b->onClick) b->onClick(); return true; }
            return false;
        };
        for (const char* n : { "Mod", "Shift", "Wear" })
        {
            EXPECT_TRUE (clickBtn (ed, n));
            juce::StringArray lTxt, bTxt;
            for (int i = 0; i < ed.getNumChildComponents(); ++i)
                if (auto* cb = dynamic_cast<juce::CallOutBox*> (ed.getChildComponent (i)))
                    collectLabelsAndCheckControlsRecursive (*cb, true, lTxt, bTxt);
        }
    }
}

void testPedalRigsAndStereoModPhase()
{
    // 1. Stereo L/R clock modulation phase offset (clockModStereoPhase = 180 deg) creates L/R divergence from mono sine
    {
        auto measureLrDiff = [] (float phaseDeg) -> double
        {
            MegaDelayProcessor p;
            p.prepareToPlay (48000.0, 128);
            p.setActiveTapCount (2);
            setFloatParam (p, "timeMs", 80.0f);
            setFloatParam (p, "feedback", 0.0f);
            setFloatParam (p, "mix", 1.0f);
            setBoolParam  (p, "killDry", true);
            setFloatParam (p, "tap0pan", 0.0f);
            setFloatParam (p, "tap1gain", 0.0f);
            setChoiceParam (p, "clockModWave", 1); // Morph
            setFloatParam (p, "clockModRate", 3.5f);
            setFloatParam (p, "clockModDepth", 0.65f);
            setFloatParam (p, "clockModStereoPhase", phaseDeg);

            double diffSq = 0.0;
            juce::MidiBuffer m;
            for (int b = 0; b < 90; ++b)
            {
                juce::AudioBuffer<float> buf (2, 128);
                for (int s = 0; s < 128; ++s)
                {
                    const float v = 0.5f * std::sin (2.0f * juce::MathConstants<float>::pi * 440.0f
                                                     * static_cast<float> (b * 128 + s) / 48000.0f);
                    buf.setSample (0, s, v);
                    buf.setSample (1, s, v);
                }
                p.processBlock (buf, m);
                if (b >= 30)
                {
                    for (int s = 0; s < 128; ++s)
                    {
                        const double d = static_cast<double> (buf.getSample (0, s) - buf.getSample (1, s));
                        diffSq += d * d;
                    }
                }
            }
            return std::sqrt (diffSq / static_cast<double> (60 * 128));
        };

        const double monoDiff   = measureLrDiff (0.0f);
        const double stereoDiff = measureLrDiff (180.0f);
        EXPECT_TRUE (monoDiff < 1.0e-5);
        EXPECT_TRUE (stereoDiff > 0.05);
    }

    // 2. All built-in Pedal Rigs load cleanly, keep getNumPrograms() == 10, have valid param IDs, and process finite audio
    MegaDelayProcessor proc;
    proc.prepareToPlay (48000.0, 128);
    EXPECT_TRUE (proc.getNumPrograms() == 10);
    EXPECT_TRUE (proc.getNumPedalRigs() >= 70);
    EXPECT_TRUE (proc.getActiveRigIndex() == -1);

    auto isValidRigParamId = [&] (const juce::String& pid) -> bool
    {
        if (pid.startsWith ("tap*"))
        {
            const auto suf = pid.substring (4);
            if (suf == "revGrad" || suf == "panAlt" || suf == "detuneAlt" || suf == "serial2xN" || suf == "hiCutDarken")
                return true;
            return proc.getAPVTS().getParameter ("tap0" + suf) != nullptr;
        }
        return proc.getAPVTS().getParameter (pid) != nullptr;
    };

    for (int r = 0; r < proc.getNumPedalRigs(); ++r)
    {
        const auto def = proc.getPedalRigDefinition (r);
        EXPECT_TRUE (def.name.isNotEmpty());
        EXPECT_TRUE (def.subtitle.isNotEmpty());
        EXPECT_TRUE (def.category.isNotEmpty());
        for (const auto& pInit : def.params)
            EXPECT_TRUE (isValidRigParamId (pInit.paramId));
        for (int m = 0; m < MegaDelayProcessor::kNumRigMacros; ++m)
        {
            EXPECT_TRUE (def.macros[static_cast<size_t> (m)].name.isNotEmpty());
            EXPECT_TRUE (! def.macros[static_cast<size_t> (m)].targets.empty());
            for (const auto& tgt : def.macros[static_cast<size_t> (m)].targets)
                EXPECT_TRUE (isValidRigParamId (tgt.paramId));
        }

        proc.loadPedalRig (r);
        EXPECT_TRUE (proc.getActiveRigIndex() == r);
        EXPECT_TRUE (proc.hasActiveRig());
        EXPECT_TRUE (proc.getActivePresetDisplayName() == proc.getPedalRigName (r));

        juce::MidiBuffer m;
        bool finiteOk = true;
        double energy = 0.0;
        for (int b = 0; b < 24; ++b)
        {
            juce::AudioBuffer<float> buf (2, 128);
            for (int s = 0; s < 128; ++s)
            {
                const float v = (b < 6) ? 0.45f * std::sin (0.11f * static_cast<float> (b * 128 + s)) : 0.0f;
                buf.setSample (0, s, v);
                buf.setSample (1, s, v);
            }
            proc.processBlock (buf, m);
            for (int ch = 0; ch < 2; ++ch)
            {
                for (int s = 0; s < 128; ++s)
                {
                    const float x = buf.getSample (ch, s);
                    if (! std::isfinite (x))
                        finiteOk = false;
                    energy += static_cast<double> (x) * static_cast<double> (x);
                }
            }
        }
        EXPECT_TRUE (finiteOk);
        EXPECT_TRUE (energy > 0.02);
    }

    // 3. Verify presetLockCore preserves timeMs, mix, killDry, and numTaps when swapping rigs
    proc.loadPedalRig (0); // Dual MN3005 BBD (2 taps, 390 ms)
    setFloatParam (proc, "timeMs", 612.0f);
    setFloatParam (proc, "mix", 0.71f);
    setBoolParam  (proc, "killDry", true);
    proc.setActiveTapCount (5);
    proc.setPresetLockCore (true);

    proc.loadPedalRig (3); // Dark Oil Can (normally 3 taps, 410 ms, 48% mix)
    EXPECT_TRUE (proc.isPresetLockCoreEnabled());
    EXPECT_NEAR (getRawParam (proc, "timeMs"), 612.0f, 0.5);
    EXPECT_NEAR (getRawParam (proc, "mix"), 0.71f, 0.02);
    EXPECT_TRUE (getRawParam (proc, "killDry") > 0.5f);
    EXPECT_TRUE (proc.getActiveTapCount() == 5);
    EXPECT_TRUE (juce::roundToInt (getRawParam (proc, "dacModel")) == 9); // OilCan circuit still loaded!

    proc.setPresetLockCore (false);

    // 4. Level 2 headless macro automation updates underlying APVTS parameters without an editor open
    proc.loadPedalRig (0); // Phase is macro 1 -> clockModStereoPhase (0..180 deg)
    setFloatParam (proc, "rigMacro1", 0.25f);
    setFloatParam (proc, "rigMacro2", 0.90f); // Tone -> tap*hiCut wildcard
    proc.pollRigMacroAutomation();
    EXPECT_NEAR (getRawParam (proc, "clockModStereoPhase"), 45.0f, 1.5);
    EXPECT_TRUE (getRawParam (proc, "tap0hiCut") > 6500.0f);
    EXPECT_TRUE (getRawParam (proc, "tap1hiCut") > 6500.0f);

    // Quick routing toggle Par / Ping / Ser
    proc.setRigQuickRoutingMode (2);
    EXPECT_TRUE (proc.getRigQuickRoutingMode() == 2);
    proc.setRigQuickRoutingMode (0);
    EXPECT_TRUE (proc.getRigQuickRoutingMode() == 0);
    proc.setRigQuickRoutingMode (1);
    EXPECT_TRUE (proc.getRigQuickRoutingMode() == 1);

    // 5. XML getStateInformation / setStateInformation round-trips activeRigIndex, macros, lock, and custom <RigProfile>
    proc.loadPedalRig (4); // Multi-Tap Hazarai
    setFloatParam (proc, "rigMacro2", 0.85f); // Reverse gradient
    proc.pollRigMacroAutomation();
    EXPECT_TRUE (getRawParam (proc, "tap5reverse") > 0.5f);
    proc.setPresetLockCore (true);

    juce::MemoryBlock stateBlob;
    proc.getStateInformation (stateBlob);

    MegaDelayProcessor restored;
    restored.setStateInformation (stateBlob.getData(), static_cast<int> (stateBlob.getSize()));
    EXPECT_TRUE (restored.getActiveRigIndex() == 4);
    EXPECT_TRUE (restored.isPresetLockCoreEnabled());
    EXPECT_NEAR (getRawParam (restored, "rigMacro2"), 0.85f, 0.01);
    EXPECT_TRUE (restored.getActiveRigDefinition().name == "Multi-Tap Hazarai");

    // Switching back to a standard factory preset clears activeRigIndex
    restored.setPresetLockCore (false);
    restored.setCurrentProgram (1);
    EXPECT_TRUE (restored.getActiveRigIndex() == -1);
    EXPECT_TRUE (! restored.hasActiveRig());

    // Custom <RigProfile> round-trip
    RigDefinition custom = proc.getPedalRigDefinition (2);
    custom.name = "Studio Halo Mod";
    custom.subtitle = "Custom user rig profile";
    custom.macros[0].name = "Wash";
    restored.setCustomRigProfile (custom);
    juce::MemoryBlock customBlob;
    restored.getStateInformation (customBlob);
    MegaDelayProcessor restoredCustom;
    restoredCustom.setStateInformation (customBlob.getData(), static_cast<int> (customBlob.getSize()));
    EXPECT_TRUE (restoredCustom.hasActiveRig());
    EXPECT_TRUE (restoredCustom.getActiveRigDefinition().name == "Studio Halo Mod");
    EXPECT_TRUE (restoredCustom.getActiveRigDefinition().macros[0].name == "Wash");

    // 6. Level 3 RigFaceplateView audit (hidden by default, tooltips <= 4 words, scale == 1.0, unclipped across all 5 rigs)
    MegaDelayProcessor uiProc;
    MegaDelayEditor ed (uiProc);
    EXPECT_TRUE (! ed.isRigViewVisible());
    ed.setRigViewVisible (true);
    EXPECT_TRUE (ed.isRigViewVisible());
    EXPECT_TRUE (uiProc.getActiveRigIndex() == 0); // auto-loads Rig 0 when opening without active rig

    for (int r = 0; r < uiProc.getNumPedalRigs(); ++r)
    {
        uiProc.loadPedalRig (r);
        ed.refreshUiForTest();
        for (int w : { 1080, 940 })
        {
            ed.setSize (w, 446);
            ed.resized();
            juce::StringArray lTxt, bTxt;
            collectLabelsAndCheckControlsRecursive (ed, false, lTxt, bTxt);
        }
    }

    // Verify RigFaceplateView exposes 7 rotary pedal knobs (>= 78 px wide)
    int rotaryCount = 0;
    for (int i = 0; i < ed.getNumChildComponents(); ++i)
    {
        auto* child = ed.getChildComponent (i);
        if (child != nullptr && child->isVisible())
        {
            for (int j = 0; j < child->getNumChildComponents(); ++j)
                if (auto* s = dynamic_cast<juce::Slider*> (child->getChildComponent (j)))
                    if (s->isVisible() && s->isRotary() && s->getWidth() >= 78)
                        ++rotaryCount;
        }
    }
    EXPECT_TRUE (rotaryCount == 7);

    // Dive In returns to full rack editor
    ed.setRigViewVisible (false);
    EXPECT_TRUE (! ed.isRigViewVisible());
}

void testZoneCPhysicsAndMemoryLab()
{
    constexpr double kSr = 48000.0;
    juce::MidiBuffer emptyMidi;

    // 1. Issue #4: Eltro 4-head rotary drum & Publison/AMS Xing autocorrelation pitch modes
    for (int pMode = 1; pMode <= 2; ++pMode)
    {
        MegaDelayProcessor proc;
        proc.prepareToPlay (kSr, 128);
        proc.setActiveTapCount (2);
        setFloatParam (proc, "timeMs", 10.0f);
        setFloatParam (proc, "feedback", 0.0f);
        setFloatParam (proc, "mix", 1.0f);
        setBoolParam (proc, "killDry", true);
        setBoolParam (proc, "tap1mute", true);
        setFloatParam (proc, "tap0gain", 1.0f);
        setChoiceParam (proc, "tap0subdiv", 8);
        setChoiceParam (proc, "tap0pitch", 6); // +12 st
        setChoiceParam (proc, "playheadPitchMode", pMode);

        std::vector<float> cap;
        cap.reserve (24000);
        for (int blk = 0; blk < 180; ++blk)
        {
            juce::AudioBuffer<float> buf (2, 128);
            for (int s = 0; s < 128; ++s)
            {
                const float v = 0.45f * static_cast<float> (std::sin (juce::MathConstants<double>::twoPi * 440.0 * static_cast<double> (blk * 128 + s) / kSr));
                buf.setSample (0, s, v);
                buf.setSample (1, s, v);
            }
            proc.processBlock (buf, emptyMidi);
            for (int s = 0; s < 128; ++s)
            {
                EXPECT_TRUE (std::isfinite (buf.getSample (0, s)));
                cap.push_back (buf.getSample (0, s));
            }
        }
        const double mag880 = measurePeakBandMagnitude (cap, kSr, 880.0, 28.0, 4.0, 6000);
        EXPECT_TRUE (mag880 > 0.04);
    }

    // 2. Issue #4: Cooper Time Cube waveguide (Dual 14ms L / 16ms R)
    {
        MegaDelayProcessor proc;
        proc.prepareToPlay (kSr, 128);
        proc.setActiveTapCount (2);
        setBoolParam (proc, "delayOff", true);
        setFloatParam (proc, "feedback", 0.0f);
        setFloatParam (proc, "mix", 1.0f);
        setBoolParam (proc, "killDry", true);
        setBoolParam (proc, "tap1mute", true);
        setFloatParam (proc, "tap0gain", 1.0f);
        setChoiceParam (proc, "cooperMode", 4); // Dual 14ms L / 16ms R
        setFloatParam (proc, "cooperMix", 1.0f);

        int peakIdxL = -1, peakIdxR = -1;
        float peakValL = 0.0f, peakValR = 0.0f;
        for (int blk = 0; blk < 16; ++blk)
        {
            juce::AudioBuffer<float> buf (2, 128);
            buf.clear();
            if (blk == 0)
            {
                buf.setSample (0, 0, 0.9f);
                buf.setSample (1, 0, 0.9f);
            }
            proc.processBlock (buf, emptyMidi);
            for (int s = 0; s < 128; ++s)
            {
                const int gIdx = blk * 128 + s;
                if (gIdx > 400) // skip direct dry passthrough at sample 0
                {
                    if (std::abs (buf.getSample (0, s)) > peakValL) { peakValL = std::abs (buf.getSample (0, s)); peakIdxL = gIdx; }
                    if (std::abs (buf.getSample (1, s)) > peakValR) { peakValR = std::abs (buf.getSample (1, s)); peakIdxR = gIdx; }
                }
            }
        }
        // 14ms = 672 samples, 16ms = 768 samples (plus waveguide allpass dispersion)
        EXPECT_TRUE (peakValL > 0.08f && peakValR > 0.08f);
        EXPECT_TRUE (peakIdxL >= 650 && peakIdxL <= 740);
        EXPECT_TRUE (peakIdxR > peakIdxL + 70 && peakIdxR <= 840);
    }

    // 3. Issue #4: Abbey Road Negative-Delay ADT (25ms lookahead PDC) & S.T.E.E.D. RS127 EQ
    {
        MegaDelayProcessor proc;
        proc.prepareToPlay (kSr, 128);
        proc.setActiveTapCount (2);
        setFloatParam (proc, "timeMs", 600.0f);
        setFloatParam (proc, "feedback", 0.0f);
        setFloatParam (proc, "mix", 0.5f);
        setBoolParam (proc, "killDry", false);
        setBoolParam (proc, "tap0mute", true);
        setBoolParam (proc, "tap1mute", true);
        setBoolParam (proc, "adtEnable", true);
        setFloatParam (proc, "adtOffsetMs", -15.0f); // 15ms BEFORE dry!
        setFloatParam (proc, "adtDepth", 0.0f);
        setFloatParam (proc, "steedEqAmt", 0.5f);

        std::vector<float> outL;
        outL.reserve (2048);
        for (int blk = 0; blk < 16; ++blk)
        {
            juce::AudioBuffer<float> buf (2, 128);
            buf.clear();
            if (blk == 0)
            {
                buf.setSample (0, 0, 0.9f);
                buf.setSample (1, 0, 0.9f);
            }
            proc.processBlock (buf, emptyMidi);
            for (int s = 0; s < 128; ++s)
                outL.push_back (buf.getSample (0, s));
        }

        // PDC must report exact 25 ms lookahead (1200 samples at 48 kHz)
        EXPECT_TRUE (proc.getLatencySamples() >= 1200);
        // Find peak around 10 ms (480 samples, ADT negative-delay voice) and 25 ms (1200 samples, PDC-delayed dry)
        float earlyPeak = 0.0f;
        int earlyIdx = -1;
        for (int i = 420; i <= 540; ++i)
            if (std::abs (outL[static_cast<size_t> (i)]) > earlyPeak) { earlyPeak = std::abs (outL[static_cast<size_t> (i)]); earlyIdx = i; }
        float dryPeak = 0.0f;
        int dryIdx = -1;
        for (int i = 1160; i <= 1240; ++i)
            if (std::abs (outL[static_cast<size_t> (i)]) > dryPeak) { dryPeak = std::abs (outL[static_cast<size_t> (i)]); dryIdx = i; }
        EXPECT_TRUE (earlyPeak > 0.10f && dryPeak > 0.25f);
        EXPECT_TRUE (earlyIdx >= 460 && earlyIdx <= 510 && dryIdx == 1200);

        // Turning ADT off clears lookahead latency
        setBoolParam (proc, "adtEnable", false);
        juce::AudioBuffer<float> zb (2, 128);
        zb.clear();
        proc.processBlock (zb, emptyMidi);
        EXPECT_TRUE (proc.getLatencySamples() == 0);
    }

    // 4. Issue #4: u-he Satin Tape Mechanics (IPS HF rolloff, Crosstalk bleed, Dolby A exciter)
    {
        auto measureHfGain = [&] (int ipsMode, bool dolbyA, float crosstalk, float& outRightRms)
        {
            MegaDelayProcessor proc;
            proc.prepareToPlay (kSr, 128);
            proc.setActiveTapCount (2);
            setBoolParam (proc, "delayOff", true);
            setFloatParam (proc, "feedback", 0.0f);
            setFloatParam (proc, "mix", 1.0f);
            setBoolParam (proc, "killDry", true);
            setBoolParam (proc, "tap1mute", true);
            setFloatParam (proc, "tap0gain", 1.0f);
            setChoiceParam (proc, "satinIps", ipsMode);
            setFloatParam (proc, "satinCrosstalk", crosstalk);
            setBoolParam (proc, "satinDolbyA", dolbyA);

            double sumL = 0.0, sumR = 0.0;
            int cnt = 0;
            for (int blk = 0; blk < 24; ++blk)
            {
                juce::AudioBuffer<float> buf (2, 128);
                buf.clear();
                for (int s = 0; s < 128; ++s)
                {
                    const float v = 0.08f * static_cast<float> (std::sin (juce::MathConstants<double>::twoPi * 10000.0 * static_cast<double> (blk * 128 + s) / kSr));
                    buf.setSample (0, s, v);
                    buf.setSample (1, s, 0.0f); // Left-only to verify crosstalk bleed into Right
                }
                proc.processBlock (buf, emptyMidi);
                if (blk >= 8)
                {
                    for (int s = 0; s < 128; ++s)
                    {
                        sumL += static_cast<double> (buf.getSample (0, s)) * buf.getSample (0, s);
                        sumR += static_cast<double> (buf.getSample (1, s)) * buf.getSample (1, s);
                        ++cnt;
                    }
                }
            }
            outRightRms = static_cast<float> (std::sqrt (sumR / std::max (1, cnt)));
            return static_cast<float> (std::sqrt (sumL / std::max (1, cnt)));
        };

        float rightNoXt = 0.0f, rightWithXt = 0.0f, rightDolby = 0.0f, rightSlow = 0.0f;
        const float rms30Ips   = measureHfGain (1, false, 0.0f, rightNoXt);
        const float rms1875Ips = measureHfGain (5, false, 0.0f, rightSlow);
        const float rmsDolby   = measureHfGain (0, true, 0.0f, rightDolby);
        const float rmsBase    = measureHfGain (0, false, 0.25f, rightWithXt);
        EXPECT_TRUE (rms1875Ips < rms30Ips * 0.55f); // slow 1.875 IPS rolls off 10 kHz strongly vs 30 IPS
        EXPECT_TRUE (rmsDolby > rmsBase * 1.15f);    // Dolby A excites quiet 10 kHz air
        EXPECT_TRUE (rightNoXt < 0.0005f && rightWithXt > 0.005f); // Crosstalk bleeds L -> R
    }

    // 5. Issue #5: 3-Min Rolling Memory Scan (off-thread alloc + past audio recall)
    {
        MegaDelayProcessor proc;
        proc.setRollingMemoryMaxSecondsForTest (4.0f); // fast lightweight allocation for unit test
        proc.prepareToPlay (kSr, 128);
        proc.setActiveTapCount (2);
        setBoolParam (proc, "delayOff", true);
        setFloatParam (proc, "feedback", 0.0f);
        setFloatParam (proc, "mix", 1.0f);
        setBoolParam (proc, "killDry", true);
        setBoolParam (proc, "tap1mute", true);
        setFloatParam (proc, "tap0gain", 1.0f);
        setBoolParam (proc, "memScanEnable", true);
        setFloatParam (proc, "memScanPos", 0.75f);
        setFloatParam (proc, "memScanMix", 1.0f);
        proc.ensureMemoryScanReady();
        EXPECT_TRUE (proc.isMemoryScanAllocated());

        // Feed 0.3s burst of 500 Hz tone, then 0.9s silence; verify scanned memory recalls the earlier tone!
        for (int blk = 0; blk < 120; ++blk)
        {
            juce::AudioBuffer<float> buf (2, 128);
            for (int s = 0; s < 128; ++s)
            {
                const float v = 0.5f * static_cast<float> (std::sin (juce::MathConstants<double>::twoPi * 500.0 * static_cast<double> (blk * 128 + s) / kSr));
                buf.setSample (0, s, v);
                buf.setSample (1, s, v);
            }
            proc.processBlock (buf, emptyMidi);
        }
        float recalledPeak = 0.0f;
        for (int blk = 0; blk < 340; ++blk)
        {
            juce::AudioBuffer<float> buf (2, 128);
            buf.clear();
            proc.processBlock (buf, emptyMidi);
            if (blk >= 80)
                recalledPeak = std::max (recalledPeak, buf.getMagnitude (0, 0, 128));
        }
        EXPECT_TRUE (proc.getRollingMemoryValidSamples() > 40000);
        EXPECT_TRUE (recalledPeak > 0.10f);
    }

    // 6. Issue #5: MIDI 1V/Oct pitch tracking on frozen loop + 300ms Loop-Edit Window + Click-Free Buffer Jump
    {
        MegaDelayProcessor proc;
        proc.prepareToPlay (kSr, 128);
        proc.setActiveTapCount (2);
        setFloatParam (proc, "timeMs", 250.0f);
        setFloatParam (proc, "feedback", 0.0f);
        setFloatParam (proc, "mix", 1.0f);
        setBoolParam (proc, "killDry", true);
        setBoolParam (proc, "tap1mute", true);
        setFloatParam (proc, "tap0gain", 1.0f);
        setChoiceParam (proc, "tap0subdiv", 8);

        // Prime delay buffer with 440 Hz sine
        for (int blk = 0; blk < 140; ++blk)
        {
            juce::AudioBuffer<float> buf (2, 128);
            for (int s = 0; s < 128; ++s)
            {
                const float v = 0.5f * static_cast<float> (std::sin (juce::MathConstants<double>::twoPi * 440.0 * static_cast<double> (blk * 128 + s) / kSr));
                buf.setSample (0, s, v);
                buf.setSample (1, s, v);
            }
            proc.processBlock (buf, emptyMidi);
        }

        // Freeze + enable MIDI 1V/Oct and send NoteOn 72 (+12 st above root 60 -> 880 Hz!)
        setBoolParam (proc, "freeze", true);
        setBoolParam (proc, "midiPitchEnable", true);
        setFloatParam (proc, "midiPitchRoot", 60.0f);
        juce::MidiBuffer noteOnMidi;
        noteOnMidi.addEvent (juce::MidiMessage::noteOn (1, 72, static_cast<juce::uint8> (100)), 0);

        std::vector<float> cap;
        cap.reserve (32768);
        for (int blk = 0; blk < 220; ++blk)
        {
            juce::AudioBuffer<float> buf (2, 128);
            buf.clear();
            proc.processBlock (buf, blk == 0 ? noteOnMidi : emptyMidi);
            for (int s = 0; s < 128; ++s)
                cap.push_back (buf.getSample (0, s));
        }
        // Wait past 250 ms tap0 delay (12000 samples) so we measure the newly frozen 1V/Oct 880 Hz audio
        const double mag880 = measurePeakBandMagnitude (cap, kSr, 880.0, 24.0, 4.0, 12800);
        EXPECT_TRUE (mag880 > 0.08);

        // Enable 300ms Loop-Edit Window + trim + Quantized Buffer Jumps; verify click-free jumps fire cleanly
        setBoolParam (proc, "loopEditWindow", true);
        setFloatParam (proc, "loopStartTrimMs", 30.0f);
        setFloatParam (proc, "loopEndTrimMs", 30.0f);
        setChoiceParam (proc, "bufJumpMode", 1); // Quant
        setFloatParam (proc, "bufJumpRate", 12.0f);
        setFloatParam (proc, "bufJumpProb", 1.0f);

        // Flush past the 250ms tap0 delay so loopEditWindow + jump transitions are active in tap0 output
        float prevSample = 0.0f;
        float maxDelta = 0.0f;
        bool hasPrev = false;
        for (int blk = 0; blk < 220; ++blk)
        {
            juce::AudioBuffer<float> buf (2, 128);
            buf.clear();
            proc.processBlock (buf, emptyMidi);
            if (blk >= 110)
            {
                for (int s = 0; s < 128; ++s)
                {
                    const float cur = buf.getSample (0, s);
                    EXPECT_TRUE (std::isfinite (cur));
                    if (hasPrev)
                        maxDelta = std::max (maxDelta, std::abs (cur - prevSample));
                    prevSample = cur;
                    hasPrev = true;
                }
            }
        }
        EXPECT_TRUE (proc.getBufferJumpCount() >= 2);
        EXPECT_TRUE (maxDelta < 0.25f); // 6ms seam + 8ms raised-cosine jump splice keeps transitions click-free
    }
}

void testZoneCMicroLoopSequencerAndRobots()
{
    constexpr double kSr = 48000.0;
    juce::MidiBuffer emptyMidi;

    // 1. Issue #9: Micro-Loop Stutter (15-150ms), Dropper, Trimmer, Stretch Weave, 16-Step Slicer & Tap Scanner
    {
        MegaDelayProcessor proc;
        proc.prepareToPlay (kSr, 128);
        proc.setActiveTapCount (4);
        setFloatParam (proc, "timeMs", 80.0f);
        setFloatParam (proc, "feedback", 0.35f);
        setFloatParam (proc, "mix", 1.0f);
        setBoolParam (proc, "killDry", true);
        setFloatParam (proc, "microLoopMs", 45.0f);
        setFloatParam (proc, "microLoopMix", 0.75f);
        setFloatParam (proc, "stretchWeaveAmt", 0.65f);
        setChoiceParam (proc, "slicerMode", 1); // Pulse 16-step gate
        setFloatParam (proc, "slicerDepth", 0.85f);
        setFloatParam (proc, "slicerRateHz", 16.0f);
        setChoiceParam (proc, "tapScannerMode", 1); // Forward tap scanner
        setFloatParam (proc, "tapScannerRateHz", 10.0f);

        int maxSeenScanTap = 0;
        float peakOut = 0.0f;
        float minBlockRms = 1.0f;
        float maxBlockRms = 0.0f;
        for (int blk = 0; blk < 260; ++blk)
        {
            juce::AudioBuffer<float> buf (2, 128);
            for (int s = 0; s < 128; ++s)
            {
                const float v = 0.45f * static_cast<float> (std::sin (juce::MathConstants<double>::twoPi * 330.0 * static_cast<double> (blk * 128 + s) / kSr));
                buf.setSample (0, s, v);
                buf.setSample (1, s, v);
            }
            proc.processBlock (buf, emptyMidi);
            maxSeenScanTap = std::max (maxSeenScanTap, proc.getTapScannerCurrentTap());
            if (blk >= 60)
            {
                float rms = buf.getRMSLevel (0, 0, 128);
                minBlockRms = std::min (minBlockRms, rms);
                maxBlockRms = std::max (maxBlockRms, rms);
                peakOut = std::max (peakOut, buf.getMagnitude (0, 0, 128));
                for (int s = 0; s < 128; ++s)
                    EXPECT_TRUE (std::isfinite (buf.getSample (0, s)) && std::isfinite (buf.getSample (1, s)));
            }
        }
        // Scanner advanced across taps, slicer carved audible rhythmic contrast, output stayed bounded & finite
        EXPECT_TRUE (maxSeenScanTap >= 2);
        EXPECT_TRUE (peakOut > 0.08f && peakOut <= 1.0f);
        EXPECT_TRUE (maxBlockRms > minBlockRms * 2.5f);
    }

    // 2. Issue #10: Clocked 8-Snapshot Preset Sequencer + XML Persistence
    {
        MegaDelayProcessor proc;
        proc.prepareToPlay (kSr, 128);
        setFloatParam (proc, "timeMs", 200.0f);
        proc.captureSeqSnapshot (0);
        setFloatParam (proc, "timeMs", 700.0f);
        proc.captureSeqSnapshot (1);
        EXPECT_TRUE (proc.hasSeqSnapshot (0) && proc.hasSeqSnapshot (1));

        // Save/load state round-trip preserves SeqSnapshots & Robot custom targets
        proc.setRobotCustomParamId (0, "feedback");
        juce::MemoryBlock state;
        proc.getStateInformation (state);

        MegaDelayProcessor restored;
        restored.prepareToPlay (kSr, 128);
        restored.setStateInformation (state.getData(), static_cast<int> (state.getSize()));
        EXPECT_TRUE (restored.hasSeqSnapshot (0) && restored.hasSeqSnapshot (1));
        EXPECT_TRUE (restored.getRobotCustomParamId (0) == "feedback");

        // Clocked sequencer steps between Slot 0 (200ms) and Slot 1 (700ms)
        setChoiceParam (restored, "seqMode", 1); // Fwd
        setFloatParam (restored, "seqRateHz", 4.0f);
        setFloatParam (restored, "seqSmooth", 0.0f);
        restored.recallSeqSnapshot (0);
        EXPECT_NEAR (getRawParam (restored, "timeMs"), 200.0f, 2.0);
        restored.advanceSequencerSteps (1);
        EXPECT_TRUE (restored.getSeqCurrentStep() == 1);
        EXPECT_NEAR (getRawParam (restored, "timeMs"), 700.0f, 2.0);
    }

    // 3. Issue #10: Per-Knob "Robot" Modulators (LFO, Env, RevEnv, Ramp)
    {
        MegaDelayProcessor proc;
        proc.prepareToPlay (kSr, 128);
        setFloatParam (proc, "feedback", 0.50f);
        setChoiceParam (proc, "robot0Target", 2); // Feedback
        setChoiceParam (proc, "robot0Wave", 0);   // LFO
        setFloatParam (proc, "robot0Rate", 2.0f);
        setFloatParam (proc, "robot0Depth", 0.80f);

        float minFb = 2.0f, maxFb = -1.0f;
        for (int step = 0; step < 30; ++step)
        {
            proc.pollSequencerAndRobots (1.0 / 30.0);
            const float fb = getRawParam (proc, "feedback");
            minFb = std::min (minFb, fb);
            maxFb = std::max (maxFb, fb);
        }
        EXPECT_TRUE (maxFb - minFb > 0.25f);
    }

    // 4. Issue #10: Prime Drift, SST-282 16-tap cluster, Broken Tap aging, Supermassive NetWarp, Echorec Swell Bus & Master Fuzz
    {
        MegaDelayProcessor proc;
        proc.prepareToPlay (kSr, 128);
        proc.setActiveTapCount (8);
        setFloatParam (proc, "timeMs", 400.0f);

        // Prime Drift ratios strictly increasing & non-harmonic
        setChoiceParam (proc, "spacingMode", 5); // Prime
        const float p0 = proc.getTapEffectiveDelayMs (0);
        const float p1 = proc.getTapEffectiveDelayMs (1);
        const float p7 = proc.getTapEffectiveDelayMs (7);
        EXPECT_TRUE (p0 > 40.0f && p1 > p0 + 15.0f && p7 > 450.0f);

        // SST-282 early reflection cluster
        setChoiceParam (proc, "spacingMode", 6); // SST282
        const float s0 = proc.getTapEffectiveDelayMs (0);
        EXPECT_TRUE (s0 >= 15.0f && s0 <= 25.0f);

        // Supermassive Network Warp changes tap times cleanly
        setFloatParam (proc, "netWarpAmt", 0.85f);
        const float w7 = proc.getTapEffectiveDelayMs (7);
        EXPECT_TRUE (w7 > 750.0f);

        // Echorec Swell Bus + Broken Tap + Post-Sum Master Fuzz produce hot bounded harmonic output <= -0.3 dBFS
        setFloatParam (proc, "echorecSwellAmt", 0.75f);
        setFloatParam (proc, "brokenTapAmt", 0.65f);
        setFloatParam (proc, "masterFuzz", 0.90f);
        setFloatParam (proc, "feedback", 0.55f);
        setFloatParam (proc, "mix", 0.60f);

        float maxAbs = 0.0f;
        for (int blk = 0; blk < 120; ++blk)
        {
            juce::AudioBuffer<float> buf (2, 128);
            for (int s = 0; s < 128; ++s)
            {
                const float v = (blk < 40) ? (0.65f * static_cast<float> (std::sin (juce::MathConstants<double>::twoPi * 220.0 * static_cast<double> (blk * 128 + s) / kSr))) : 0.0f;
                buf.setSample (0, s, v);
                buf.setSample (1, s, v);
            }
            proc.processBlock (buf, emptyMidi);
            for (int s = 0; s < 128; ++s)
            {
                const float l = buf.getSample (0, s);
                const float r = buf.getSample (1, s);
                EXPECT_TRUE (std::isfinite (l) && std::isfinite (r));
                maxAbs = std::max (maxAbs, std::max (std::abs (l), std::abs (r)));
            }
        }
        EXPECT_TRUE (maxAbs > 0.35f && maxAbs <= 0.99f);
    }
}

void testZoneCCombCircuitAndPortals()
{
    constexpr double kSr = 48000.0;
    juce::MidiBuffer emptyMidi;

    // 1. Issue #27: Calibrated 1V/Oct Karplus-Strong (MIDI 69 -> 440 Hz, MIDI 81 -> 880 Hz) + Glimmer & Modal Comb
    {
        auto measureKarplusFundamental = [&] (int midiNote, double expectedHz)
        {
            MegaDelayProcessor proc;
            proc.prepareToPlay (kSr, 128);
            proc.setActiveTapCount (2);
            setBoolParam (proc, "delayOff", true);
            setFloatParam (proc, "feedback", 0.0f);
            setFloatParam (proc, "mix", 1.0f);
            setBoolParam (proc, "killDry", true);
            setBoolParam (proc, "tap1mute", true);
            setFloatParam (proc, "tap0gain", 1.0f);
            setBoolParam (proc, "combEnable", true);
            setFloatParam (proc, "combMidiNote", static_cast<float> (midiNote));
            setFloatParam (proc, "combDecay", 0.985f);
            setFloatParam (proc, "combColor", 0.92f);

            std::vector<float> cap;
            cap.reserve (8192);
            uint32_t seed = 0x12345678u;
            for (int blk = 0; blk < 44; ++blk)
            {
                juce::AudioBuffer<float> buf (2, 128);
                buf.clear();
                if (blk == 0) // short broadband pluck burst (120 samples)
                {
                    for (int s = 0; s < 120; ++s)
                    {
                        seed ^= seed << 13; seed ^= seed >> 17; seed ^= seed << 5;
                        const float v = (static_cast<float> (seed & 0xffffu) / 32768.0f - 1.0f) * 0.85f;
                        buf.setSample (0, s, v);
                        buf.setSample (1, s, v);
                    }
                }
                proc.processBlock (buf, emptyMidi);
                for (int s = 0; s < 128; ++s)
                    cap.push_back (buf.getSample (0, s));
            }
            const double magAtTarget = measurePeakBandMagnitude (cap, kSr, expectedHz, 5.0, 1.0, 256);
            const double magOffPitch = measurePeakBandMagnitude (cap, kSr, expectedHz * 1.18, 5.0, 2.0, 256);
            EXPECT_TRUE (magAtTarget > 0.015 && magAtTarget > magOffPitch * 4.0);
        };

        measureKarplusFundamental (69, 440.0); // A4
        measureKarplusFundamental (81, 880.0); // A5 (exact 1V/Oct octave tracking!)
    }

    // 2. Issue #27: Raw BBD Stages + AA Bypass + Clock Bleed + Spring Tank (Pre/Post) + Tube Ensemble
    {
        MegaDelayProcessor proc;
        proc.prepareToPlay (kSr, 128);
        proc.setActiveTapCount (2);
        setFloatParam (proc, "timeMs", 80.0f);
        setFloatParam (proc, "feedback", 0.25f);
        setFloatParam (proc, "mix", 1.0f);
        setBoolParam (proc, "killDry", true);
        setChoiceParam (proc, "bbdStages", 3); // 512 stages
        setBoolParam (proc, "bbdAaBypass", true);
        setFloatParam (proc, "bbdClockBleed", 0.85f);
        setChoiceParam (proc, "springMode", 2); // Post spring tank
        setFloatParam (proc, "springAmt", 0.65f);
        setFloatParam (proc, "tubeEnsembleAmt", 0.60f);

        // Even with silent input, clock bleed generates measurable finite high-frequency whine
        float idlePeak = 0.0f;
        for (int blk = 0; blk < 20; ++blk)
        {
            juce::AudioBuffer<float> buf (2, 128);
            buf.clear();
            proc.processBlock (buf, emptyMidi);
            idlePeak = std::max (idlePeak, buf.getMagnitude (0, 0, 128));
        }
        EXPECT_TRUE (idlePeak > 0.004f && idlePeak < 0.25f);

        // Impulse + tone produces finite dispersed spring & ensemble output
        float activePeak = 0.0f;
        for (int blk = 0; blk < 60; ++blk)
        {
            juce::AudioBuffer<float> buf (2, 128);
            for (int s = 0; s < 128; ++s)
            {
                const float v = (blk < 10) ? (0.5f * static_cast<float> (std::sin (juce::MathConstants<double>::twoPi * 260.0 * static_cast<double> (blk * 128 + s) / kSr))) : 0.0f;
                buf.setSample (0, s, v);
                buf.setSample (1, s, v);
            }
            proc.processBlock (buf, emptyMidi);
            for (int s = 0; s < 128; ++s)
                EXPECT_TRUE (std::isfinite (buf.getSample (0, s)) && std::isfinite (buf.getSample (1, s)));
            activePeak = std::max (activePeak, buf.getMagnitude (0, 0, 128));
        }
        EXPECT_TRUE (activePeak > 0.12f && activePeak <= 0.99f);
    }

    // 3. Issue #28: Circuit-Bent CD-Skip/CMOS, Reel Splices/Genes/Spar, A-Law RAM/Blur, Wear/Inertia & Dual-PT2399/Chroma
    {
        MegaDelayProcessor proc;
        proc.prepareToPlay (kSr, 128);
        proc.setActiveTapCount (4);
        setFloatParam (proc, "timeMs", 120.0f);
        setFloatParam (proc, "feedback", 0.55f);
        setFloatParam (proc, "mix", 1.0f);
        setBoolParam (proc, "killDry", true);
        setFloatParam (proc, "cdSkipAmt", 0.65f);
        setFloatParam (proc, "cdSkipRateHz", 14.0f);
        setFloatParam (proc, "cmosBendAmt", 0.45f);
        setFloatParam (proc, "reelSplices", 4.0f);
        setFloatParam (proc, "geneSize", 0.35f);
        setFloatParam (proc, "geneSlide", 0.30f);
        setFloatParam (proc, "sparScatter", 0.45f);
        setChoiceParam (proc, "ramMode", 2); // A-Law G.711
        setFloatParam (proc, "ramScrub", 0.25f);
        setFloatParam (proc, "ramBend", 0.35f);
        setFloatParam (proc, "halfSpeedBlur", 0.40f);
        setFloatParam (proc, "overdubWear", 0.60f);
        setFloatParam (proc, "motorInertia", 0.45f);
        setFloatParam (proc, "dualPtChaos", 0.55f);
        setFloatParam (proc, "chromaAmt", 0.50f);

        float maxAbs = 0.0f;
        for (int blk = 0; blk < 140; ++blk)
        {
            juce::AudioBuffer<float> buf (2, 128);
            for (int s = 0; s < 128; ++s)
            {
                const float v = (blk < 40) ? (0.5f * static_cast<float> (std::sin (juce::MathConstants<double>::twoPi * 310.0 * static_cast<double> (blk * 128 + s) / kSr))) : 0.0f;
                buf.setSample (0, s, v);
                buf.setSample (1, s, v);
            }
            proc.processBlock (buf, emptyMidi);
            for (int s = 0; s < 128; ++s)
            {
                const float l = buf.getSample (0, s);
                const float r = buf.getSample (1, s);
                EXPECT_TRUE (std::isfinite (l) && std::isfinite (r));
                maxAbs = std::max (maxAbs, std::max (std::abs (l), std::abs (r)));
            }
        }
        EXPECT_TRUE (maxAbs > 0.10f && maxAbs <= 0.99f);
    }

    // 4. Issue #29: Unified 5-Mode Note-Tuned Per-Tap Pitch Bank (verify all 5 modes + ToneGen note tuning)
    for (int pMode = 1; pMode <= 5; ++pMode)
    {
        MegaDelayProcessor proc;
        proc.prepareToPlay (kSr, 128);
        proc.setActiveTapCount (2);
        setBoolParam (proc, "delayOff", true);
        setFloatParam (proc, "feedback", 0.0f);
        setFloatParam (proc, "mix", 1.0f);
        setBoolParam (proc, "killDry", true);
        setBoolParam (proc, "tap1mute", true);
        setFloatParam (proc, "tap0gain", 1.0f);
        setChoiceParam (proc, "scaleMode", 1); // Major
        setChoiceParam (proc, "scaleRoot", 0); // C4 = 261.63 Hz
        setChoiceParam (proc, "tapPitchResMode", pMode);
        setFloatParam (proc, "tapPitchResMix", 1.0f);

        std::vector<float> cap;
        cap.reserve (8192);
        for (int blk = 0; blk < 60; ++blk)
        {
            juce::AudioBuffer<float> buf (2, 128);
            for (int s = 0; s < 128; ++s)
            {
                const float v = 0.45f * static_cast<float> (std::sin (juce::MathConstants<double>::twoPi * 261.63 * static_cast<double> (blk * 128 + s) / kSr));
                buf.setSample (0, s, v);
                buf.setSample (1, s, v);
            }
            proc.processBlock (buf, emptyMidi);
            for (int s = 0; s < 128; ++s)
            {
                EXPECT_TRUE (std::isfinite (buf.getSample (0, s)));
                cap.push_back (buf.getSample (0, s));
            }
        }
        const double magC4 = measurePeakBandMagnitude (cap, kSr, 261.63, 14.0, 2.0, 1024);
        EXPECT_TRUE (magC4 > 0.04);
    }

    // 5. Issue #29: Arbitrary / Nested Tap -> Tap Feedback Portals (recirculate even when global feedback == 0) + Panic clear
    {
        MegaDelayProcessor proc;
        proc.prepareToPlay (kSr, 128);
        proc.setActiveTapCount (4);
        setFloatParam (proc, "timeMs", 40.0f);
        setFloatParam (proc, "feedback", 0.0f); // global feedback OFF — only Portals recirculate!
        setFloatParam (proc, "mix", 1.0f);
        setBoolParam (proc, "killDry", true);
        for (int t = 0; t < 4; ++t)
        {
            setChoiceParam (proc, "tap" + juce::String (t) + "subdiv", 8); // 40 ms
            setFloatParam (proc, "tap" + juce::String (t) + "gain", 1.0f);
        }
        // Portal 0: Tap 2 (1) -> Tap 1 (0), Portal 1: Tap 1 (0) -> Tap 2 (1) nested cross-loop!
        setFloatParam (proc, "portal0Src", 1.0f);
        setFloatParam (proc, "portal0Dst", 0.0f);
        setFloatParam (proc, "portal0Lvl", 0.78f);
        setFloatParam (proc, "portal1Src", 0.0f);
        setFloatParam (proc, "portal1Dst", 1.0f);
        setFloatParam (proc, "portal1Lvl", 0.72f);

        float latePortalPeak = 0.0f;
        for (int blk = 0; blk < 70; ++blk)
        {
            juce::AudioBuffer<float> buf (2, 128);
            buf.clear();
            if (blk < 4)
            {
                for (int s = 0; s < 128; ++s)
                {
                    buf.setSample (0, s, 0.7f * std::sin (0.12f * static_cast<float> (s)));
                    buf.setSample (1, s, 0.7f * std::sin (0.12f * static_cast<float> (s)));
                }
            }
            proc.processBlock (buf, emptyMidi);
            if (blk >= 35) // well past 40ms tap delay (~15 blocks) -> must be sustained by nested Portals!
                latePortalPeak = std::max (latePortalPeak, buf.getMagnitude (0, 0, 128));
        }
        EXPECT_TRUE (latePortalPeak > 0.05f);

        proc.panic();
        juce::AudioBuffer<float> silence (2, 128);
        silence.clear();
        proc.processBlock (silence, emptyMidi);
        EXPECT_TRUE (silence.getMagnitude (0, 0, 128) < 1.0e-4f);
    }

    // 6. Issue #29: Feedback-Loop Noise Gate + Independent Return Delay (>= 20ms) + Dropouts/Dust + Global /2 & x2
    {
        auto runFbTail = [&] (float gateDb, float retDelayMs)
        {
            MegaDelayProcessor proc;
            proc.prepareToPlay (kSr, 128);
            proc.setActiveTapCount (2);
            setFloatParam (proc, "timeMs", 30.0f);
            setFloatParam (proc, "feedback", 0.82f);
            setFloatParam (proc, "mix", 1.0f);
            setBoolParam (proc, "killDry", true);
            setBoolParam (proc, "tap1mute", true);
            setChoiceParam (proc, "tap0subdiv", 8);
            setFloatParam (proc, "tap0gain", 1.0f);
            setFloatParam (proc, "fbGateThreshDb", gateDb);
            setFloatParam (proc, "fbGateHoldMs", 8.0f);
            setFloatParam (proc, "fbGateRelMs", 20.0f);
            setFloatParam (proc, "fbReturnDelayMs", retDelayMs);

            float tailRmsSum = 0.0f;
            for (int blk = 0; blk < 160; ++blk)
            {
                juce::AudioBuffer<float> buf (2, 128);
                buf.clear();
                if (blk == 0)
                {
                    for (int s = 0; s < 64; ++s)
                    {
                        const float v = 0.25f * static_cast<float> (std::sin (juce::MathConstants<double>::twoPi * 600.0 * static_cast<double> (s) / kSr));
                        buf.setSample (0, s, v);
                        buf.setSample (1, s, v);
                    }
                }
                proc.processBlock (buf, emptyMidi);
                if (blk >= 80)
                    tailRmsSum += buf.getRMSLevel (0, 0, 128);
            }
            return tailRmsSum;
        };

        const float ungatedTail = runFbTail (-72.0f, 0.0f);
        const float gatedTail   = runFbTail (-14.0f, 0.0f);
        const float retDelTail  = runFbTail (-72.0f, 90.0f);
        EXPECT_TRUE (ungatedTail > 0.15f);
        EXPECT_TRUE (gatedTail < ungatedTail * 0.35f); // noise gate cuts low-level feedback tail cleanly
        EXPECT_TRUE (retDelTail > 0.10f);              // independent return delay sustains finite echoes

        // Separate continuous Dropouts & Dust generate finite crackle/dropout modulation
        {
            MegaDelayProcessor pDust;
            pDust.prepareToPlay (kSr, 128);
            pDust.setActiveTapCount (2);
            setBoolParam (pDust, "delayOff", true);
            setFloatParam (pDust, "feedback", 0.0f);
            setBoolParam (pDust, "tap1mute", true);
            setFloatParam (pDust, "tap0gain", 1.0f);
            setFloatParam (pDust, "mix", 1.0f);
            setBoolParam (pDust, "killDry", true);
            setFloatParam (pDust, "tapeDropouts", 0.75f);
            setFloatParam (pDust, "tapeDust", 0.80f);
            float dustPeak = 0.0f;
            for (int blk = 0; blk < 40; ++blk)
            {
                juce::AudioBuffer<float> buf (2, 128);
                buf.clear();
                pDust.processBlock (buf, emptyMidi);
                dustPeak = std::max (dustPeak, buf.getMagnitude (0, 0, 128));
            }
            EXPECT_TRUE (dustPeak > 0.005f && dustPeak < 0.35f);
        }

        // One-click global /2 & x2 rhythmic density scaling
        MegaDelayProcessor pScale;
        pScale.prepareToPlay (kSr, 128);
        setFloatParam (pScale, "timeMs", 500.0f);
        pScale.scaleBaseTimeByFactor (0.5f);
        EXPECT_NEAR (getRawParam (pScale, "timeMs"), 250.0f, 0.5);
        pScale.scaleBaseTimeByFactor (2.0f);
        EXPECT_NEAR (getRawParam (pScale, "timeMs"), 500.0f, 0.5);
    }

    // 7. Zone C Lab Callout UI Audit: verify all 5 tabs (Phys, Mem, Micro, Seq, Comb) fit cleanly with valid tooltips
    {
        MegaDelayProcessor proc;
        proc.prepareToPlay (kSr, 128);
        MegaDelayEditor ed (proc);
        ed.toggleVoiceDrawer();
        ed.setSize (580, 680);
        ed.resized();
        ed.setSize (1064, 720);
        ed.resized();
        for (int tab = 0; tab < 5; ++tab)
        {
            auto labCallout = ed.createZoneCLabCalloutForTest (tab);
            EXPECT_TRUE (labCallout != nullptr);
            labCallout->resized();
            juce::StringArray labels, buttons;
            collectLabelsAndCheckControlsRecursive (*labCallout, true, labels, buttons);
            EXPECT_TRUE (labels.size() >= 12);
        }
    }
}

void testRealTimeSafetyAndRigLoudnessBounds()
{
    // 1. Prove zero heap allocations inside processBlock() under worst-case 16-tap Zone A+B+C load
    {
        MegaDelayProcessor p;
        p.prepareToPlay (48000.0, 128);
        p.setActiveTapCount (16);
        setFloatParam (p, "feedback", 0.55f);
        setBoolParam  (p, "fbAllTaps", true);
        setChoiceParam (p, "preampModel", 2);
        setFloatParam (p, "preampDrive", 0.50f);
        setChoiceParam (p, "dacModel", 3);
        setFloatParam (p, "clockModDepth", 0.45f);
        setFloatParam (p, "tapeDropouts", 0.30f);
        setFloatParam (p, "tapeDust", 0.20f);
        setFloatParam (p, "echoVerbDensity", 0.55f);
        setFloatParam (p, "shimmerOctUp", 0.30f);
        setFloatParam (p, "specDiffAmt", 0.45f);
        setChoiceParam (p, "pitchAlgo", 1);
        setChoiceParam (p, "cooperCubeMode", 4);
        setFloatParam (p, "cooperCubeMix", 0.40f);
        setFloatParam (p, "adtSteedMix", 0.35f);
        setChoiceParam (p, "satinIps", 3);
        setFloatParam (p, "satinDolbyAmt", 0.35f);
        setFloatParam (p, "microLoopMix", 0.35f);
        setFloatParam (p, "slicerDepth", 0.35f);
        setFloatParam (p, "echorecSwellAmt", 0.35f);
        setFloatParam (p, "masterFuzz", 0.35f);
        setChoiceParam (p, "combMode", 2);
        setFloatParam (p, "combMix", 0.35f);
        setChoiceParam (p, "rawBbdStages", 3);
        setFloatParam (p, "springMix", 0.35f);
        setChoiceParam (p, "circuitBentMode", 2);
        setFloatParam (p, "circuitBentAmt", 0.30f);
        setChoiceParam (p, "tapResMode", 3);
        setFloatParam (p, "tapResMix", 0.35f);
        setFloatParam (p, "portal0Amt", 0.30f);
        setFloatParam (p, "portal1Amt", 0.25f);
        setFloatParam (p, "portal2Amt", 0.20f);
        setFloatParam (p, "fbGateThreshDb", -48.0f);
        setFloatParam (p, "fbReturnDelayMs", 45.0f);
        for (int i = 0; i < 16; ++i)
        {
            setChoiceParam (p, "tap" + juce::String (i) + "fltMode", 1);
            setFloatParam (p, "tap" + juce::String (i) + "res", 0.35f);
            setFloatParam (p, "tap" + juce::String (i) + "disp", 0.45f);
            setFloatParam (p, "tap" + juce::String (i) + "attack", 0.30f);
            setChoiceParam (p, "tap" + juce::String (i) + "pitch", (i % 2 == 0) ? 7 : 3);
            setBoolParam (p, "tap" + juce::String (i) + "reverse", (i % 3 == 0));
        }

        juce::AudioBuffer<float> buf (2, 128);
        juce::MidiBuffer midi;
        midi.ensureSize (1024);

        // Warmup 16 blocks outside guard
        for (int b = 0; b < 16; ++b)
        {
            for (int s = 0; s < 128; ++s)
            {
                const float v = 0.25f * std::sin (0.09f * static_cast<float> (b * 128 + s));
                buf.setSample (0, s, v);
                buf.setSample (1, s, v);
            }
            p.processBlock (buf, midi);
        }

        gRtHeapAllocCount = 0;
        gTrackRtHeapAllocs = true;
        for (int b = 0; b < 160; ++b)
        {
            for (int s = 0; s < 128; ++s)
            {
                const float v = 0.25f * std::sin (0.09f * static_cast<float> (b * 128 + s));
                buf.setSample (0, s, v);
                buf.setSample (1, s, v);
            }
            p.processBlock (buf, midi);
        }
        gTrackRtHeapAllocs = false;
        EXPECT_TRUE (gRtHeapAllocCount == 0);
    }

    // 2. Verify all 70 Pedal Rigs stay within matched loudness bounds with zero runaway limiter slams
    {
        MegaDelayProcessor probe;
        const int nRigs = probe.getNumPedalRigs();
        for (int r = 0; r < nRigs; ++r)
        {
            MegaDelayProcessor p;
            p.loadPedalRig (r);
            p.prepareToPlay (48000.0, 128);
            juce::MidiBuffer midi;
            double sumSq = 0.0;
            float maxGr = 0.0f;
            bool finiteOk = true;
            const int blocks = 240; // ~0.64 s fast regression window
            for (int b = 0; b < blocks; ++b)
            {
                juce::AudioBuffer<float> buf (2, 128);
                for (int s = 0; s < 128; ++s)
                {
                    const int idx = b * 128 + s;
                    float v = 0.0f;
                    const int ph = idx % 14400;
                    if (b < 160 && ph < 2880)
                    {
                        const float env = std::sin (juce::MathConstants<float>::pi * static_cast<float> (ph) / 2880.0f);
                        const float t = static_cast<float> (idx) / 48000.0f;
                        v = 0.36f * env * (0.5f * std::sin (2.0f * juce::MathConstants<float>::pi * 220.0f * t)
                                         + 0.3f * std::sin (2.0f * juce::MathConstants<float>::pi * 554.37f * t));
                    }
                    buf.setSample (0, s, v);
                    buf.setSample (1, s, v);
                }
                p.processBlock (buf, midi);
                maxGr = juce::jmax (maxGr, p.consumeGainReductionDb());
                for (int ch = 0; ch < 2; ++ch)
                {
                    const auto* rd = buf.getReadPointer (ch);
                    for (int s = 0; s < 128; ++s)
                    {
                        if (! std::isfinite (rd[s])) finiteOk = false;
                        sumSq += static_cast<double> (rd[s]) * static_cast<double> (rd[s]);
                    }
                }
            }
            const double rmsDb = 20.0 * std::log10 (std::max (1.0e-7, std::sqrt (sumSq / static_cast<double> (blocks * 128 * 2))));
            EXPECT_TRUE (finiteOk);
            EXPECT_TRUE (maxGr < 1.5f);
            EXPECT_TRUE (rmsDb > -28.0 && rmsDb < -14.0);
        }
    }
}

void testExternalSidechainBus()
{
    MegaDelayProcessor p;
    EXPECT_TRUE (p.getBusCount (true) == 2);
    EXPECT_TRUE (p.getBusCount (false) == 1);

    // Verify bus layout compatibility (stereo/mono main + disabled/mono/stereo sidechain)
    auto makeLayout = [] (juce::AudioChannelSet mainCh, juce::AudioChannelSet scCh)
    {
        juce::AudioProcessor::BusesLayout l;
        l.inputBuses.add (mainCh);
        l.inputBuses.add (scCh);
        l.outputBuses.add (mainCh);
        return l;
    };
    EXPECT_TRUE (p.isBusesLayoutSupported (makeLayout (juce::AudioChannelSet::stereo(), juce::AudioChannelSet::disabled())));
    EXPECT_TRUE (p.isBusesLayoutSupported (makeLayout (juce::AudioChannelSet::stereo(), juce::AudioChannelSet::mono())));
    EXPECT_TRUE (p.isBusesLayoutSupported (makeLayout (juce::AudioChannelSet::stereo(), juce::AudioChannelSet::stereo())));
    EXPECT_TRUE (p.isBusesLayoutSupported (makeLayout (juce::AudioChannelSet::mono(), juce::AudioChannelSet::mono())));
    EXPECT_TRUE (! p.isBusesLayoutSupported (makeLayout (juce::AudioChannelSet::stereo(), juce::AudioChannelSet::quadraphonic())));

    // Enable stereo sidechain bus and run 4-channel AudioBuffer
    EXPECT_TRUE (p.setBusesLayout (makeLayout (juce::AudioChannelSet::stereo(), juce::AudioChannelSet::stereo())));
    p.prepareToPlay (48000.0, 128);
    p.setActiveTapCount (2);
    setFloatParam (p, "timeMs", 50.0f);
    setFloatParam (p, "feedback", 0.0f);
    setFloatParam (p, "mix", 1.0f);
    setBoolParam  (p, "killDry", true);
    setFloatParam (p, "duck", 0.90f);
    setFloatParam (p, "tap0gain", 1.0f);
    setFloatParam (p, "tap1gain", 0.0f);

    auto measureWetWithSidechain = [&] (bool extSc, float scAmp) -> double
    {
        setBoolParam (p, "sidechainExt", extSc);
        juce::MidiBuffer midi;
        double sumSq = 0.0;
        int cnt = 0;
        for (int b = 0; b < 80; ++b)
        {
            juce::AudioBuffer<float> buf (4, 128);
            for (int s = 0; s < 128; ++s)
            {
                const float t = static_cast<float> (b * 128 + s) / 48000.0f;
                // Main input: gentle tone for first 25 blocks then silence while wet echo rings (or continuous gentle tone)
                const float mainSig = 0.08f * std::sin (2.0f * juce::MathConstants<float>::pi * 440.0f * t);
                const float scSig   = scAmp * std::sin (2.0f * juce::MathConstants<float>::pi * 110.0f * t);
                buf.setSample (0, s, mainSig);
                buf.setSample (1, s, mainSig);
                buf.setSample (2, s, scSig);
                buf.setSample (3, s, scSig);
            }
            if (b == 40) { gRtHeapAllocCount = 0; gTrackRtHeapAllocs = true; }
            p.processBlock (buf, midi);
            if (b == 60) { gTrackRtHeapAllocs = false; EXPECT_TRUE (gRtHeapAllocCount == 0); }
            if (b >= 35)
            {
                for (int s = 0; s < 128; ++s)
                {
                    const float y = buf.getSample (0, s);
                    sumSq += static_cast<double> (y) * static_cast<double> (y);
                    ++cnt;
                }
            }
        }
        return std::sqrt (sumSq / std::max (1, cnt));
    };

    const double rmsIntLoudSc  = measureWetWithSidechain (false, 0.90f);
    const double rmsExtQuietSc = measureWetWithSidechain (true,  0.00f);
    const double rmsExtLoudSc  = measureWetWithSidechain (true,  0.90f);

    // With Int selected, loud external sidechain does NOT over-duck vs quiet external sidechain;
    // with Ext selected, loud external sidechain heavily ducks the wet signal (> 6 dB reduction).
    EXPECT_TRUE (rmsExtQuietSc > 0.03);
    EXPECT_TRUE (rmsIntLoudSc > rmsExtLoudSc * 2.5);
    EXPECT_TRUE (rmsExtLoudSc < rmsExtQuietSc * 0.35);

    // Verify Robot Env tracks external sidechain peak (loud SC drives liveInputEnvPeak high even on quiet main input)
    setChoiceParam (p, "robot0Target", 3); // Mix
    setChoiceParam (p, "robot0Wave", 1);   // Env
    setFloatParam  (p, "robot0Depth", 0.8f);
    setBoolParam   (p, "sidechainExt", true);
    setFloatParam  (p, "mix", 0.50f);
    {
        juce::MidiBuffer midi;
        for (int b = 0; b < 40; ++b)
        {
            juce::AudioBuffer<float> buf (4, 128);
            buf.clear();
            p.processBlock (buf, midi);
        }
    }
    p.pollSequencerAndRobots (1.0 / 30.0);
    const float baseMix = p.getAPVTS().getRawParameterValue ("mix")->load();
    {
        juce::MidiBuffer midi;
        for (int b = 0; b < 12; ++b)
        {
            juce::AudioBuffer<float> buf (4, 128);
            buf.clear();
            for (int s = 0; s < 128; ++s) { buf.setSample (2, s, 0.85f); buf.setSample (3, s, 0.85f); }
            p.processBlock (buf, midi);
        }
    }
    p.pollSequencerAndRobots (1.0 / 30.0);
    const float pushedMix = p.getAPVTS().getRawParameterValue ("mix")->load();
    EXPECT_TRUE (pushedMix > baseMix + 0.15f);
}

void testAbCompareAndUndoRedo()
{
    MegaDelayProcessor p;
    p.prepareToPlay (48000.0, 128);
    EXPECT_TRUE (p.getActiveCompareSlot() == 0);
    EXPECT_TRUE (! p.canUndo());
    EXPECT_TRUE (! p.canRedo());

    // Edit in Slot A and verify Undo / Redo works cleanly
    setFloatParam (p, "timeMs", 250.0f);
    p.recordUndoCheckpointNow();
    EXPECT_TRUE (p.canUndo());
    setFloatParam (p, "timeMs", 620.0f);
    p.recordUndoCheckpointNow();

    EXPECT_TRUE (p.performUndo());
    EXPECT_TRUE (std::abs (p.getAPVTS().getRawParameterValue ("timeMs")->load() - 250.0f) < 1.0f);
    EXPECT_TRUE (p.canRedo());
    EXPECT_TRUE (p.performRedo());
    EXPECT_TRUE (std::abs (p.getAPVTS().getRawParameterValue ("timeMs")->load() - 620.0f) < 1.0f);

    // Load a Pedal Rig (should be an atomic undoable step)
    p.loadPedalRig (3); // Dark Oil Can
    EXPECT_TRUE (p.getActiveRigIndex() == 3);
    EXPECT_TRUE (p.performUndo());
    EXPECT_TRUE (p.getActiveRigIndex() == -1);
    EXPECT_TRUE (std::abs (p.getAPVTS().getRawParameterValue ("timeMs")->load() - 620.0f) < 1.0f);
    EXPECT_TRUE (p.performRedo());
    EXPECT_TRUE (p.getActiveRigIndex() == 3);

    // Switch to Slot B (first time copies Slot A), diverge B, flip back to A & B cleanly
    p.switchCompareSlot (1);
    EXPECT_TRUE (p.getActiveCompareSlot() == 1);
    EXPECT_TRUE (p.getActiveRigIndex() == 3);
    setFloatParam (p, "timeMs", 140.0f);
    setFloatParam (p, "mix", 0.22f);

    p.switchCompareSlot (0);
    EXPECT_TRUE (p.getActiveCompareSlot() == 0);
    EXPECT_TRUE (std::abs (p.getAPVTS().getRawParameterValue ("timeMs")->load() - 140.0f) > 50.0f);

    p.switchCompareSlot (1);
    EXPECT_TRUE (std::abs (p.getAPVTS().getRawParameterValue ("timeMs")->load() - 140.0f) < 1.0f);
    EXPECT_TRUE (std::abs (p.getAPVTS().getRawParameterValue ("mix")->load() - 0.22f) < 0.02f);

    // Copy B -> A and verify Slot A now matches Slot B
    p.copyCompareSlotToOther();
    p.switchCompareSlot (0);
    EXPECT_TRUE (std::abs (p.getAPVTS().getRawParameterValue ("timeMs")->load() - 140.0f) < 1.0f);
    EXPECT_TRUE (std::abs (p.getAPVTS().getRawParameterValue ("mix")->load() - 0.22f) < 0.02f);

    // Verify top-bar UI renders without overlap in both wide and compact widths
    MegaDelayEditor ed (p);
    verifyTopBarNoOverlap (ed, 96);
    ed.setSize (620, 480);
    ed.resized();
    verifyTopBarNoOverlap (ed, 120);
}

void testMidiLearnAndExpressionMapping()
{
    MegaDelayProcessor p;
    EXPECT_TRUE (p.acceptsMidi());
    p.prepareToPlay (48000.0, 128);
    EXPECT_TRUE (! p.hasMidiMappings());

    // 1. MIDI Learn captures CC 11 (Expression) onto Feedback
    p.startMidiLearn ("feedback");
    EXPECT_TRUE (p.isMidiLearning());
    EXPECT_TRUE (p.getMidiLearnTargetId() == "feedback");
    {
        juce::AudioBuffer<float> buf (2, 128);
        buf.clear();
        juce::MidiBuffer midi;
        midi.addEvent (juce::MidiMessage::controllerEvent (1, 11, 64), 0);
        gRtHeapAllocCount = 0;
        gTrackRtHeapAllocs = true;
        p.processBlock (buf, midi);
        gTrackRtHeapAllocs = false;
        EXPECT_TRUE (gRtHeapAllocCount == 0);
    }
    p.pollMidiMappings();
    EXPECT_TRUE (! p.isMidiLearning());
    EXPECT_TRUE (p.hasMidiMappings());
    const auto maps = p.getMidiMappings();
    EXPECT_TRUE (maps.size() == 1 && maps[0].ccNumber == 11 && maps[0].targetId == "feedback");

    // 2. Expression CC 11 drives Feedback across custom range [0.20, 0.80] and inverted
    auto m = maps[0];
    m.minVal = 0.20f;
    m.maxVal = 0.80f;
    m.invert = true;
    p.addOrUpdateMidiMapping (m);
    {
        juce::AudioBuffer<float> buf (2, 128);
        buf.clear();
        juce::MidiBuffer midi;
        midi.addEvent (juce::MidiMessage::controllerEvent (1, 11, 127), 0); // inverted -> minVal (0.20)
        p.processBlock (buf, midi);
    }
    p.pollMidiMappings();
    const float fbLow = p.getAPVTS().getParameter ("feedback")->getValue();
    EXPECT_TRUE (std::abs (fbLow - 0.20f) < 0.02f);

    {
        juce::AudioBuffer<float> buf (2, 128);
        buf.clear();
        juce::MidiBuffer midi;
        midi.addEvent (juce::MidiMessage::controllerEvent (1, 11, 0), 0); // inverted -> maxVal (0.80)
        p.processBlock (buf, midi);
    }
    p.pollMidiMappings();
    const float fbHigh = p.getAPVTS().getParameter ("feedback")->getValue();
    EXPECT_TRUE (std::abs (fbHigh - 0.80f) < 0.02f);

    // 3. Momentary WARP bound to CC 64 triggers directly on audio thread with zero allocations
    MegaDelayProcessor::MidiCcMapping warpMap;
    warpMap.ccNumber = 64;
    warpMap.targetId = "__warp";
    p.addOrUpdateMidiMapping (warpMap);
    {
        juce::AudioBuffer<float> buf (2, 128);
        buf.clear();
        juce::MidiBuffer midi;
        midi.addEvent (juce::MidiMessage::controllerEvent (1, 64, 127), 0);
        gRtHeapAllocCount = 0;
        gTrackRtHeapAllocs = true;
        p.processBlock (buf, midi);
        gTrackRtHeapAllocs = false;
        EXPECT_TRUE (gRtHeapAllocCount == 0);
    }
    EXPECT_TRUE (p.isMomentaryWarp());

    // 4. State XML round-trip preserves MIDI mappings
    juce::MemoryBlock state;
    p.getStateInformation (state);
    MegaDelayProcessor p2;
    p2.setStateInformation (state.getData(), static_cast<int> (state.getSize()));
    const auto restored = p2.getMidiMappings();
    EXPECT_TRUE (restored.size() == 2);
    EXPECT_TRUE (restored[0].ccNumber == 11 && restored[0].targetId == "feedback" && restored[0].invert);
    EXPECT_TRUE (restored[1].ccNumber == 64 && restored[1].targetId == "__warp");

    // 5. Audit MidiMapCallout UI labels/tooltips & top bar
    MegaDelayEditor ed (p);
    verifyTopBarNoOverlap (ed, 96);
    if (auto callout = ed.createMidiMapCalloutForTest())
    {
        callout->resized();
        juce::StringArray lbls, btns;
        collectLabelsAndCheckControlsRecursive (*callout, true, lbls, btns);
        EXPECT_TRUE (lbls.contains ("TARGET"));
        EXPECT_TRUE (btns.contains ("Learn CC"));
    }
}

void testPresetBrowserAndFavorites()
{
    MegaDelayProcessor p;
    p.prepareToPlay (48000.0, 128);

    // 1. Toggle favorite persistence (remember & restore original state so local settings stay clean)
    const juce::String key = "rig:Dual MN3005 BBD";
    const bool wasFav = p.isPresetFavorite (key);
    p.togglePresetFavorite (key);
    EXPECT_TRUE (p.isPresetFavorite (key) == ! wasFav);
    p.togglePresetFavorite (key);
    EXPECT_TRUE (p.isPresetFavorite (key) == wasFav);

    // 2. Open PresetBrowserCallout, audit controls/labels/tooltips, and verify search & filter
    MegaDelayEditor ed (p);
    auto browser = ed.createPresetBrowserCalloutForTest();
    EXPECT_TRUE (browser != nullptr);
    browser->resized();
    juce::StringArray lbls, btns;
    collectLabelsAndCheckControlsRecursive (*browser, true, lbls, btns);
    EXPECT_TRUE (lbls.contains ("PRESET & RIG BROWSER"));
    EXPECT_TRUE (btns.contains ("Fav"));
    EXPECT_TRUE (btns.contains ("Lock"));
    EXPECT_TRUE (btns.contains ("Star"));

    // Verify search box filters down 70+ entries cleanly
    juce::TextEditor* searchEd = nullptr;
    juce::ListBox* lb = nullptr;
    for (int i = 0; i < browser->getNumChildComponents(); ++i)
    {
        if (auto* te = dynamic_cast<juce::TextEditor*> (browser->getChildComponent (i)))
            searchEd = te;
        if (auto* box = dynamic_cast<juce::ListBox*> (browser->getChildComponent (i)))
            lb = box;
    }
    EXPECT_TRUE (searchEd != nullptr && lb != nullptr && lb->getListBoxModel() != nullptr);
    if (searchEd != nullptr && lb != nullptr && lb->getListBoxModel() != nullptr)
    {
        auto* mdl = lb->getListBoxModel();
        EXPECT_TRUE (mdl->getNumRows() >= 80); // 70 Pedal Rigs + 10 Factory presets (+ any user presets)
        searchEd->setText ("meraki", false);
        if (searchEd->onTextChange) searchEd->onTextChange();
        EXPECT_TRUE (mdl->getNumRows() == 1);
        searchEd->setText ("oil can", false);
        if (searchEd->onTextChange) searchEd->onTextChange();
        EXPECT_TRUE (mdl->getNumRows() >= 1 && mdl->getNumRows() <= 4);
        searchEd->setText ("", false);
        if (searchEd->onTextChange) searchEd->onTextChange();
        EXPECT_TRUE (mdl->getNumRows() >= 80);
    }
}

void testV182ModVisualizersAndPolyMpe()
{
    constexpr double kSr = 48000.0;

    // 1. Per-tap assignable modulation across all targets (LPF, Pan, Gain, Pitch, Disp) & waveforms (Sine, Tri, Env, S&H) with 0 RT allocs
    {
        MegaDelayProcessor p;
        p.prepareToPlay (kSr, 128);
        p.setActiveTapCount (2);
        setFloatParam (p, "timeMs", 20.0f);
        setFloatParam (p, "feedback", 0.0f);
        setFloatParam (p, "mix", 1.0f);
        setBoolParam (p, "killDry", true);
        setBoolParam (p, "tap1mute", true);
        setFloatParam (p, "tap0gain", 1.0f);
        setChoiceParam (p, "tap0subdiv", 8);

        juce::AudioBuffer<float> buf (2, 128);
        juce::MidiBuffer midi;
        midi.ensureSize (256);

        // Warmup outside alloc guard
        for (int b = 0; b < 8; ++b)
        {
            buf.clear();
            p.processBlock (buf, midi);
        }

        // Pan modulation (target=2, Sine, 6 Hz, 100%) must create measurable L-R stereo difference
        setChoiceParam (p, "tap0modTarget", 2); // Pan
        setChoiceParam (p, "tap0modWave", 0);   // Sine
        setFloatParam (p, "tap0modRate", 6.0f);
        setFloatParam (p, "tap0modDepth", 1.0f);
        EXPECT_TRUE (p.hasActiveTapZoneBEffects (0));

        double maxLrDiff = 0.0;
        bool allFinite = true;
        gRtHeapAllocCount = 0;
        gTrackRtHeapAllocs = true;
        for (int b = 0; b < 48; ++b)
        {
            for (int s = 0; s < 128; ++s)
            {
                const float v = 0.35f * static_cast<float> (std::sin (juce::MathConstants<double>::twoPi * 440.0 * static_cast<double> (b * 128 + s) / kSr));
                buf.setSample (0, s, v);
                buf.setSample (1, s, v);
            }
            p.processBlock (buf, midi);
            for (int s = 0; s < 128; ++s)
            {
                const float l = buf.getSample (0, s);
                const float r = buf.getSample (1, s);
                if (! std::isfinite (l) || ! std::isfinite (r))
                    allFinite = false;
                maxLrDiff = juce::jmax (maxLrDiff, static_cast<double> (std::abs (l - r)));
            }
        }
        gTrackRtHeapAllocs = false;
        EXPECT_TRUE (allFinite);
        EXPECT_TRUE (gRtHeapAllocCount == 0);
        EXPECT_TRUE (maxLrDiff > 0.08);

        // Sweep every target (1..5) and wave (0..3) cleanly with 0 RT allocs
        for (int tgt = 1; tgt <= 5; ++tgt)
        {
            for (int w = 0; w < 4; ++w)
            {
                setChoiceParam (p, "tap0modTarget", tgt);
                setChoiceParam (p, "tap0modWave", w);
                gRtHeapAllocCount = 0;
                gTrackRtHeapAllocs = true;
                for (int b = 0; b < 6; ++b)
                {
                    for (int s = 0; s < 128; ++s)
                    {
                        const float v = 0.30f * static_cast<float> (std::sin (0.11 * static_cast<double> (b * 128 + s)));
                        buf.setSample (0, s, v);
                        buf.setSample (1, s, v);
                    }
                    p.processBlock (buf, midi);
                    for (int s = 0; s < 128; ++s)
                        EXPECT_TRUE (std::isfinite (buf.getSample (0, s)) && std::isfinite (buf.getSample (1, s)));
                }
                gTrackRtHeapAllocs = false;
                EXPECT_TRUE (gRtHeapAllocCount == 0);
            }
        }
    }

    // 2. Tap Strip Copy/Paste, Swap, Reorder, Reset & Undo
    {
        MegaDelayProcessor p;
        p.setActiveTapCount (4);
        EXPECT_TRUE (! p.hasTapStripClipboard());

        p.setTapCustomName (0, "LeadEcho");
        setFloatParam (p, "tap0hiCut", 2400.0f);
        setFloatParam (p, "tap0pan", -0.75f);
        setChoiceParam (p, "tap0modTarget", 1); // LPF
        setFloatParam (p, "tap0modDepth", 0.65f);
        p.recordUndoCheckpointNow();

        p.copyTapStrip (0);
        EXPECT_TRUE (p.hasTapStripClipboard());

        p.pasteTapStrip (2, false);
        EXPECT_TRUE (p.getTapCustomName (2) == "LeadEcho");
        EXPECT_NEAR (getRawParam (p, "tap2hiCut"), 2400.0f, 5.0);
        EXPECT_NEAR (getRawParam (p, "tap2pan"), -0.75f, 0.02);
        EXPECT_TRUE (juce::roundToInt (getRawParam (p, "tap2modTarget")) == 1);
        EXPECT_NEAR (getRawParam (p, "tap2modDepth"), 0.65f, 0.02);

        p.setTapCustomName (1, "Second");
        setFloatParam (p, "tap1pan", 0.80f);
        p.swapTapStrips (0, 1);
        EXPECT_TRUE (p.getTapCustomName (0) == "Second");
        EXPECT_TRUE (p.getTapCustomName (1) == "LeadEcho");
        EXPECT_NEAR (getRawParam (p, "tap0pan"), 0.80f, 0.02);
        EXPECT_NEAR (getRawParam (p, "tap1pan"), -0.75f, 0.02);

        p.moveTapStrip (2, 0);
        EXPECT_TRUE (p.getTapCustomName (0) == "LeadEcho");
        EXPECT_TRUE (p.getTapCustomName (1) == "Second");

        p.resetTapStrip (0);
        EXPECT_TRUE (p.getTapCustomName (0).isEmpty());
        EXPECT_TRUE (juce::roundToInt (getRawParam (p, "tap0modTarget")) == 0);
        EXPECT_NEAR (getRawParam (p, "tap0pan"), 0.0f, 0.02);

        // Undo restores Tap 0 before reset
        EXPECT_TRUE (p.canUndo());
        EXPECT_TRUE (p.performUndo());
        EXPECT_TRUE (p.getTapCustomName (0) == "LeadEcho");
    }

    // 3. Live DUCK Gain-Reduction Meter & Scrolling Copicat Tape-Signal History
    {
        MegaDelayProcessor p;
        p.prepareToPlay (kSr, 128);
        setFloatParam (p, "duck", 0.0f);
        setFloatParam (p, "feedback", 0.35f);

        juce::AudioBuffer<float> buf (2, 128);
        juce::MidiBuffer midi;
        for (int b = 0; b < 16; ++b)
        {
            for (int s = 0; s < 128; ++s)
            {
                const float v = 0.7f * std::sin (0.12f * static_cast<float> (b * 128 + s));
                buf.setSample (0, s, v);
                buf.setSample (1, s, v);
            }
            p.processBlock (buf, midi);
        }
        EXPECT_NEAR (p.consumeDuckGainReductionDb(), 0.0f, 0.05);

        setFloatParam (p, "duck", 0.80f);
        for (int b = 0; b < 24; ++b)
        {
            for (int s = 0; s < 128; ++s)
            {
                const float v = 0.75f * std::sin (0.12f * static_cast<float> (b * 128 + s));
                buf.setSample (0, s, v);
                buf.setSample (1, s, v);
            }
            p.processBlock (buf, midi);
        }
        const float duckGr = p.consumeDuckGainReductionDb();
        EXPECT_TRUE (duckGr > 3.0f && duckGr <= 24.0f);
        EXPECT_NEAR (p.consumeDuckGainReductionDb(), 0.0f, 0.01); // atomic exchange clears after read

        // Tape signal history populated at head (bin 0..10) and shifts right during silence
        float binsNow[MegaDelayProcessor::kTapeVisBins] {};
        p.copyTapeSignalHistory (binsNow, MegaDelayProcessor::kTapeVisBins);
        float nearRecPeak = 0.0f;
        for (int k = 0; k < 8; ++k)
            nearRecPeak = juce::jmax (nearRecPeak, binsNow[k]);
        EXPECT_TRUE (nearRecPeak > 0.25f);

        // Push 120 silent blocks (~0.32s -> ~19 bins scroll) with 0 feedback so bin 0 drops while mid-tape still holds signal
        setFloatParam (p, "feedback", 0.0f);
        for (int b = 0; b < 120; ++b)
        {
            buf.clear();
            p.processBlock (buf, midi);
        }
        float binsScrolled[MegaDelayProcessor::kTapeVisBins] {};
        p.copyTapeSignalHistory (binsScrolled, MegaDelayProcessor::kTapeVisBins);
        float midPeak = 0.0f;
        for (int k = 12; k < 48; ++k)
            midPeak = juce::jmax (midPeak, binsScrolled[k]);
        EXPECT_TRUE (binsScrolled[0] < 0.05f);
        EXPECT_TRUE (midPeak > 0.20f);

        p.releaseResources();
        p.copyTapeSignalHistory (binsNow, MegaDelayProcessor::kTapeVisBins);
        for (float v : binsNow)
            EXPECT_NEAR (v, 0.0f, 1.0e-5);
    }

    // 4. TapVoiceCallout + TapFilterCurvePreview UI layout & tooltip audit
    {
        MegaDelayProcessor p;
        setChoiceParam (p, "tap0fltMode", 1); // 24LP
        setFloatParam (p, "tap0hiCut", 3200.0f);
        setFloatParam (p, "tap0loCut", 180.0f);
        setFloatParam (p, "tap0res", 0.60f);
        setChoiceParam (p, "tap0modTarget", 1); // LPF
        setFloatParam (p, "tap0modDepth", 0.45f);
        MegaDelayEditor ed (p);
        auto callout = ed.createTapVoiceCalloutForTest (0);
        EXPECT_TRUE (callout != nullptr);
        callout->resized();
        juce::StringArray lbls, btns;
        collectLabelsAndCheckControlsRecursive (*callout, true, lbls, btns);
        EXPECT_TRUE (lbls.contains ("PER-TAP MODULATOR"));
        EXPECT_TRUE (lbls.contains ("TARGET"));
        EXPECT_TRUE (lbls.contains ("DEPTH"));
    }

    // 5. Polyphonic / MPE MIDI Playability (4-voice Karplus-Strong chord + TapPitchResBank chord + MPE bend/CC74/pressure + 0 RT allocs)
    {
        MegaDelayProcessor p;
        EXPECT_TRUE (p.supportsMPE());
        p.prepareToPlay (kSr, 128);
        p.setActiveTapCount (4);
        setBoolParam (p, "delayOff", true);
        setFloatParam (p, "feedback", 0.0f);
        setFloatParam (p, "mix", 1.0f);
        setBoolParam (p, "killDry", true);
        setBoolParam (p, "midiPitchEnable", true);
        setBoolParam (p, "combEnable", true);
        setFloatParam (p, "combDecay", 0.96f);
        setFloatParam (p, "combColor", 0.80f);
        setChoiceParam (p, "tapPitchResMode", 1); // WideBPF polyphonic chord spread
        setFloatParam (p, "tapPitchResMix", 0.50f);

        juce::AudioBuffer<float> buf (2, 128);
        juce::MidiBuffer chordMidi;
        chordMidi.ensureSize (512);
        // Send 3-note MPE chord on member channels 2, 3, 4: C4 (60), E4 (64), G4 (67) + MPE CC74 + pressure + bend
        chordMidi.addEvent (juce::MidiMessage::noteOn (2, 60, 0.9f), 0);
        chordMidi.addEvent (juce::MidiMessage::noteOn (3, 64, 0.9f), 0);
        chordMidi.addEvent (juce::MidiMessage::noteOn (4, 67, 0.9f), 0);
        chordMidi.addEvent (juce::MidiMessage::controllerEvent (3, 74, 100), 1);
        chordMidi.addEvent (juce::MidiMessage::channelPressureChange (4, 32), 2);
        chordMidi.addEvent (juce::MidiMessage::pitchWheel (2, 8192), 3);

        // Warmup chord trigger outside alloc guard (MidiBuffer itself is pre-reserved)
        buf.clear();
        buf.setSample (0, 0, 0.85f);
        buf.setSample (1, 0, 0.85f);
        p.processBlock (buf, chordMidi);
        EXPECT_TRUE (p.getActivePolyVoiceCount() == 3);
        EXPECT_TRUE (p.getActivePolyMidiNote (0) == 60);
        EXPECT_TRUE (p.getActivePolyMidiNote (1) == 64);
        EXPECT_TRUE (p.getActivePolyMidiNote (2) == 67);

        juce::MidiBuffer emptyMidi;
        std::vector<float> polyCap;
        polyCap.reserve (8192);

        gRtHeapAllocCount = 0;
        gTrackRtHeapAllocs = true;
        for (int b = 0; b < 48; ++b)
        {
            buf.clear();
            if (b < 2)
            {
                // Broadband pulse burst across chord + off-chord frequencies so resonator selectivity is measured directly
                for (int s = 0; s < 128; ++s)
                {
                    const double t = static_cast<double> (b * 128 + s) / kSr;
                    const float exc = 0.20f * static_cast<float> (
                        std::sin (juce::MathConstants<double>::twoPi * 261.63 * t)
                        + std::sin (juce::MathConstants<double>::twoPi * 329.63 * t)
                        + std::sin (juce::MathConstants<double>::twoPi * 392.00 * t)
                        + std::sin (juce::MathConstants<double>::twoPi * 370.00 * t));
                    buf.setSample (0, s, exc);
                    buf.setSample (1, s, exc);
                }
            }
            p.processBlock (buf, emptyMidi);
            for (int s = 0; s < 128; ++s)
            {
                const float x = buf.getSample (0, s);
                EXPECT_TRUE (std::isfinite (x));
                polyCap.push_back (x);
            }
        }
        gTrackRtHeapAllocs = false;
        EXPECT_TRUE (gRtHeapAllocCount == 0);

        // Verify polyphonic Karplus resonator strongly sustains all 3 held chord tones (C4, E4, G4) over the off-chord F#4 (370 Hz)
        const double magC4  = measurePeakBandMagnitude (polyCap, kSr, 261.63, 12.0, 2.0, 512);
        const double magE4  = measurePeakBandMagnitude (polyCap, kSr, 329.63, 12.0, 2.0, 512);
        const double magG4  = measurePeakBandMagnitude (polyCap, kSr, 392.00, 12.0, 2.0, 512);
        const double magFs4 = measurePeakBandMagnitude (polyCap, kSr, 370.00, 6.0,  2.0, 512);
        EXPECT_TRUE (magC4 > 0.015 && magC4 > magFs4 * 2.0);
        EXPECT_TRUE (magE4 > 0.015 && magE4 > magFs4 * 2.0);
        EXPECT_TRUE (magG4 > 0.015 && magG4 > magFs4 * 2.0);

        // Release one note (E4 on ch 3) -> 2 voices remain; AllNotesOff -> 0 voices
        juce::MidiBuffer relMidi;
        relMidi.addEvent (juce::MidiMessage::noteOff (3, 64), 0);
        buf.clear();
        p.processBlock (buf, relMidi);
        EXPECT_TRUE (p.getActivePolyVoiceCount() == 2);

        juce::MidiBuffer offMidi;
        offMidi.addEvent (juce::MidiMessage::allNotesOff (1), 0);
        buf.clear();
        p.processBlock (buf, offMidi);
        EXPECT_TRUE (p.getActivePolyVoiceCount() == 0);
    }
}

void testV190WorkflowZoomTheme()
{
    constexpr double kSr = 48000.0;

    // 1. Per-tap hosted plugin Wet/Dry Mix (tap{i}vstMix): param, copy/paste/reset, VOX UI audit, 0 RT allocs
    {
        MegaDelayProcessor p;
        p.prepareToPlay (kSr, 128);
        p.setActiveTapCount (4);
        EXPECT_NEAR (p.getAPVTS().getRawParameterValue ("tap0vstMix")->load(), 1.0f, 1.0e-4f);
        EXPECT_TRUE (! p.hasActiveTapZoneBEffects (0));

        setFloatParam (p, "tap0vstMix", 0.35f);
        EXPECT_NEAR (p.getAPVTS().getRawParameterValue ("tap0vstMix")->load(), 0.35f, 1.0e-3f);
        EXPECT_TRUE (p.hasActiveTapZoneBEffects (0));

        // Copy / paste preserves vstMix, reset restores to 1.0
        p.copyTapStrip (0);
        p.pasteTapStrip (2, false);
        EXPECT_NEAR (p.getAPVTS().getRawParameterValue ("tap2vstMix")->load(), 0.35f, 1.0e-3f);
        p.resetTapStrip (2);
        EXPECT_NEAR (p.getAPVTS().getRawParameterValue ("tap2vstMix")->load(), 1.0f, 1.0e-4f);

        // Zero RT heap allocations when processing with partial vstMix
        juce::AudioBuffer<float> buf (2, 128);
        juce::MidiBuffer midi;
        gRtHeapAllocCount = 0;
        gTrackRtHeapAllocs = true;
        for (int b = 0; b < 16; ++b)
        {
            buf.clear();
            buf.setSample (0, 0, b == 0 ? 0.8f : 0.0f);
            buf.setSample (1, 0, b == 0 ? 0.8f : 0.0f);
            p.processBlock (buf, midi);
            for (int s = 0; s < 128; ++s)
                EXPECT_TRUE (std::isfinite (buf.getSample (0, s)) && std::isfinite (buf.getSample (1, s)));
        }
        gTrackRtHeapAllocs = false;
        EXPECT_TRUE (gRtHeapAllocCount == 0);

        // Expanded VOX strip shows MIX control cleanly in both Row and Column modes
        MegaDelayEditor ed (p);
        auto expandTap0Vox = [&ed]
        {
            for (int i = 0; i < ed.getNumChildComponents(); ++i)
                if (auto* vp = dynamic_cast<juce::Viewport*> (ed.getChildComponent (i)))
                    if (auto* cont = vp->getViewedComponent())
                        if (cont->getNumChildComponents() > 0)
                        {
                            auto* s0 = cont->getChildComponent (0);
                            for (int c = 0; c < s0->getNumChildComponents(); ++c)
                                if (auto* b = dynamic_cast<juce::TextButton*> (s0->getChildComponent (c)))
                                    if (b->getButtonText() == "FX" && b->onClick)
                                        b->onClick();
                            for (int c = 0; c < s0->getNumChildComponents(); ++c)
                                if (auto* b = dynamic_cast<juce::TextButton*> (s0->getChildComponent (c)))
                                    if (b->getButtonText() == "VOX" && b->onClick)
                                        b->onClick();
                        }
        };
        expandTap0Vox();
        ed.resized();
        juce::StringArray rowLbls, rowBtns;
        collectLabelsAndCheckControlsRecursive (ed, true, rowLbls, rowBtns);
        EXPECT_TRUE (rowLbls.contains ("MIX"));

        p.setStackVerticalPref (false);
        ed.refreshUiForTest();
        ed.resized();
        juce::StringArray colLbls, colBtns;
        collectLabelsAndCheckControlsRecursive (ed, true, colLbls, colBtns);
        EXPECT_TRUE (colLbls.contains ("MIX"));
    }

    // 2. Tap strip move / reorder preserves custom name + vstMix + params and is undoable
    {
        MegaDelayProcessor p;
        p.setActiveTapCount (4);
        p.setTapCustomName (0, "Lead Echo");
        p.setTapCustomName (2, "Pad Wash");
        setFloatParam (p, "tap0vstMix", 0.42f);
        setFloatParam (p, "tap0pan", -0.75f);
        p.recordUndoCheckpointNow();

        p.moveTapStrip (0, 2);
        EXPECT_TRUE (p.getTapCustomName (2) == "Lead Echo");
        EXPECT_NEAR (p.getAPVTS().getRawParameterValue ("tap2vstMix")->load(), 0.42f, 1.0e-3f);
        EXPECT_NEAR (p.getAPVTS().getRawParameterValue ("tap2pan")->load(), -0.75f, 1.0e-3f);

        EXPECT_TRUE (p.performUndo());
        EXPECT_TRUE (p.getTapCustomName (0) == "Lead Echo");
        EXPECT_NEAR (p.getAPVTS().getRawParameterValue ("tap0vstMix")->load(), 0.42f, 1.0e-3f);
    }

    // 3. Custom Rig Macro Editor UI audit, live macro remapping, and state round-trip
    {
        MegaDelayProcessor p;
        p.loadPedalRig (0);
        MegaDelayEditor ed (p);
        ed.setRigViewVisible (true);
        ed.resized();

        auto callout = ed.createRigMacroEditorCalloutForTest();
        EXPECT_TRUE (callout != nullptr);
        callout->resized();
        juce::StringArray lbls, btns;
        collectLabelsAndCheckControlsRecursive (*callout, true, lbls, btns);
        EXPECT_TRUE (lbls.contains ("RIG MACRO EDITOR"));
        EXPECT_TRUE (btns.contains ("Apply"));
        EXPECT_TRUE (btns.contains ("Export..."));

        auto findByName = [&] (const juce::String& name) -> juce::Component*
        {
            for (int i = 0; i < callout->getNumChildComponents(); ++i)
                if (auto* c = callout->getChildComponent (i))
                    if (c->getName() == name)
                        return c;
            return nullptr;
        };

        auto* nameEd  = dynamic_cast<juce::TextEditor*> (findByName ("rigNameEditor"));
        auto* subEd   = dynamic_cast<juce::TextEditor*> (findByName ("rigSubtitleEditor"));
        auto* m0Name  = dynamic_cast<juce::TextEditor*> (findByName ("rigMacroName0"));
        auto* m0Tgt   = dynamic_cast<juce::ComboBox*> (findByName ("rigMacroTarget0"));
        auto* m0Min   = dynamic_cast<juce::Slider*> (findByName ("rigMacroMin0"));
        auto* m0Max   = dynamic_cast<juce::Slider*> (findByName ("rigMacroMax0"));
        auto* applyB  = dynamic_cast<juce::TextButton*> (findByName ("rigMacroApplyBtn"));
        EXPECT_TRUE (nameEd != nullptr && subEd != nullptr && m0Name != nullptr
                     && m0Tgt != nullptr && m0Min != nullptr && m0Max != nullptr && applyB != nullptr);

        if (nameEd && subEd && m0Name && m0Tgt && m0Min && m0Max && applyB)
        {
            nameEd->setText ("Custom Studio BBD", false);
            subEd->setText ("User 4-macro rig profile", false);
            m0Name->setText ("FILTER", false);
            // Select "All Taps LPF" (tap*hiCut)
            int lpfItemId = -1;
            for (int i = 0; i < m0Tgt->getNumItems(); ++i)
                if (m0Tgt->getItemText (i) == "All Taps LPF")
                    lpfItemId = m0Tgt->getItemId (i);
            EXPECT_TRUE (lpfItemId > 0);
            m0Tgt->setSelectedId (lpfItemId, juce::dontSendNotification);
            m0Min->setValue (0.10, juce::dontSendNotification);
            m0Max->setValue (0.90, juce::dontSendNotification);
            if (applyB->onClick)
                applyB->onClick();

            EXPECT_TRUE (p.isCustomRigProfileActive());
            const auto activeDef = p.getActiveRigDefinition();
            EXPECT_TRUE (activeDef.name == "Custom Studio BBD");
            EXPECT_TRUE (activeDef.macros[0].name == "FILTER");
            EXPECT_TRUE (! activeDef.macros[0].targets.empty());
            EXPECT_TRUE (activeDef.macros[0].targets[0].paramId == "tap*hiCut");

            setFloatParam (p, "rigMacro0", 0.0f);
            p.pollRigMacroAutomation();
            const float loHiCut = p.getAPVTS().getRawParameterValue ("tap0hiCut")->load();

            setFloatParam (p, "rigMacro0", 1.0f);
            p.pollRigMacroAutomation();
            const float hiHiCut = p.getAPVTS().getRawParameterValue ("tap0hiCut")->load();
            EXPECT_TRUE (hiHiCut > loHiCut + 8000.0f);

            // State round-trip preserves edited custom rig
            juce::MemoryBlock state;
            p.getStateInformation (state);
            MegaDelayProcessor p2;
            p2.setStateInformation (state.getData(), static_cast<int> (state.getSize()));
            EXPECT_TRUE (p2.isCustomRigProfileActive());
            EXPECT_TRUE (p2.getActiveRigDefinition().name == "Custom Studio BBD");
            EXPECT_TRUE (p2.getActiveRigDefinition().macros[0].name == "FILTER");
        }
    }

    // 4. DAW-safe UI Zoom (75%-150% + host DPI composition) & Braun Light Aluminum theme
    {
        MegaDelayProcessor p;
        p.loadPedalRig (0);
        MegaDelayEditor ed (p);

        ed.applyUiZoom (1.25f, false);
        EXPECT_NEAR (ed.getUiZoom(), 1.25f, 1.0e-4f);
        EXPECT_NEAR (ed.getTransform().mat00, 1.25f, 1.0e-3f);

        // Host DPI scale composes multiplicatively with user zoom
        ed.setScaleFactor (2.0f);
        EXPECT_NEAR (ed.getTransform().mat00, 2.50f, 1.0e-3f);

        ed.setScaleFactor (1.0f);
        ed.applyUiZoom (0.75f, false);
        EXPECT_NEAR (ed.getTransform().mat00, 0.75f, 1.0e-3f);
        ed.applyUiZoom (1.0f, false);

        // Braun Light Aluminum theme switches cleanly and passes full Rack + Rig UI audits
        ed.applyUiTheme (true, false);
        EXPECT_TRUE (ed.isUiLightThemeActive());
        EXPECT_TRUE (p.isLightThemeEnabled());
        ed.resized();
        {
            juce::StringArray rackLbls, rackBtns;
            collectLabelsAndCheckControlsRecursive (ed, true, rackLbls, rackBtns);
            EXPECT_TRUE (rackBtns.contains ("Preset"));
        }
        ed.setRigViewVisible (true);
        ed.resized();
        {
            juce::StringArray rigLbls, rigBtns;
            collectLabelsAndCheckControlsRecursive (ed, false, rigLbls, rigBtns);
            EXPECT_TRUE (rigBtns.contains ("Edit"));
            EXPECT_TRUE (rigBtns.contains ("Browse"));
        }

        // Restore default dark theme cleanly
        ed.applyUiTheme (false, false);
        EXPECT_TRUE (! ed.isUiLightThemeActive());
    }
}

class DummyMonoGainPlugin : public juce::AudioPluginInstance
{
public:
    explicit DummyMonoGainPlugin (float g = 0.5f)
        : AudioPluginInstance (BusesProperties()
                                   .withInput ("Input", juce::AudioChannelSet::mono(), true)
                                   .withOutput ("Output", juce::AudioChannelSet::mono(), true)),
          gain (g)
    {}

    const juce::String getName() const override { return "DummyMonoGainPlugin"; }
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override
    {
        return layouts.getMainInputChannelSet() == juce::AudioChannelSet::mono()
            && layouts.getMainOutputChannelSet() == juce::AudioChannelSet::mono();
    }
    void fillInPluginDescription (juce::PluginDescription& d) const override
    {
        d.name = "DummyMonoGainPlugin";
        d.pluginFormatName = "Internal";
        d.manufacturerName = "CWMFX";
        d.numInputChannels = 1;
        d.numOutputChannels = 1;
    }
    void prepareToPlay (double, int) override {}
    void releaseResources() override {}
    void processBlock (juce::AudioBuffer<float>& buf, juce::MidiBuffer&) override
    {
        EXPECT_TRUE (buf.getNumChannels() == 1);
        buf.applyGain (0, 0, buf.getNumSamples(), gain);
    }
    double getTailLengthSeconds() const override { return 0.0; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    juce::AudioProcessorEditor* createEditor() override { return nullptr; }
    bool hasEditor() const override { return false; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock&) override {}
    void setStateInformation (const void*, int) override {}

private:
    float gain = 0.5f;
};

void testV110AuditFixesAndDSeed()
{
    constexpr double kSr = 48000.0;
    juce::MidiBuffer emptyMidi;

    // 1. Mono 1-in/1-out hosted plugin sums stereo L+R and outputs dual-mono cleanly
    {
        HostedSlot slot;
        slot.prepare (kSr, 128);
        auto monoPlug = std::make_unique<DummyMonoGainPlugin> (0.5f);
        juce::PluginDescription desc;
        monoPlug->fillInPluginDescription (desc);
        slot.loadPluginInstance (std::move (monoPlug), desc, kSr, 128, nullptr);
        EXPECT_TRUE (slot.hasInstance());

        juce::AudioBuffer<float> buf (2, 128);
        for (int s = 0; s < 128; ++s)
        {
            buf.setSample (0, s, 0.8f);
            buf.setSample (1, s, 0.2f);
        }
        slot.processAudio (buf, emptyMidi, nullptr);
        // Mono sum = (0.8 + 0.2) * 0.5 = 0.5 -> * 0.5 gain = 0.25 on both L and R
        EXPECT_NEAR (buf.getSample (0, 64), 0.25f, 1.0e-4f);
        EXPECT_NEAR (buf.getSample (1, 64), 0.25f, 1.0e-4f);
    }

    // 2. HostedSlot::swapWith & swapTapStrips(0, 1) preserve live plugins and keep tap0serial == 0
    {
        MegaDelayProcessor p;
        p.prepareToPlay (kSr, 128);
        p.setActiveTapCount (4);
        p.setTapSerialBlendParam (1, 1.0f);

        auto p0 = std::make_unique<DummyLatencyTestPlugin> (0);
        juce::PluginDescription d0;
        p0->fillInPluginDescription (d0);
        p.getSlot (0).loadPluginInstance (std::move (p0), d0, kSr, 128, &p.getDeletionPool());

        auto p1 = std::make_unique<SignFlipTestPlugin>();
        juce::PluginDescription d1;
        p1->fillInPluginDescription (d1);
        p.getSlot (1).loadPluginInstance (std::move (p1), d1, kSr, 128, &p.getDeletionPool());

        p.swapTapStrips (0, 1);
        EXPECT_TRUE (p.getSlot (0).getPluginName() == "SignFlip");
        EXPECT_TRUE (p.getSlot (1).getPluginName() == "DummyLatencyTestPlugin");
        EXPECT_NEAR (p.getTapSerialBlend (0), 0.0f, 1.0e-4f);

        // populateDefaultMetaSnapshots & populateDefaultSeqSnapshots must preserve hosted plugins
        p.populateDefaultMetaSnapshots();
        p.populateDefaultSeqSnapshots();
        EXPECT_TRUE (p.getSlot (0).hasInstance() && p.getSlot (0).getPluginName() == "SignFlip");
        EXPECT_TRUE (p.getSlot (1).hasInstance() && p.getSlot (1).getPluginName() == "DummyLatencyTestPlugin");
    }

    // 3. setRigQuickRoutingMode(2) configures 2xN Series Cascade (not All Serial)
    {
        MegaDelayProcessor p;
        p.prepareToPlay (kSr, 128);
        p.setActiveTapCount (4);
        p.setRigQuickRoutingMode (2);
        EXPECT_TRUE (p.getTapSerialBlend (0) < 0.5f);
        EXPECT_TRUE (p.getTapSerialBlend (1) >= 0.5f);
        EXPECT_TRUE (p.getTapSerialBlend (2) < 0.5f);
        EXPECT_TRUE (p.getTapSerialBlend (3) >= 0.5f);
        EXPECT_TRUE (p.getRigQuickRoutingMode() == 2);
    }

    // 4. loadStateFromXml resets missing params to default & preserves isCustom on same-name edited rig
    {
        MegaDelayProcessor p1;
        p1.loadPedalRig (0);
        auto def = p1.getActiveRigDefinition();
        // Keep exact built-in name, but change macro 0 target!
        def.macros[0].targets.clear();
        RigMacroTarget t;
        t.paramId = "tap*loCut";
        t.minVal = 40.0f;
        t.maxVal = 800.0f;
        def.macros[0].targets.push_back (t);
        p1.setCustomRigProfile (def);
        EXPECT_TRUE (p1.isCustomRigProfileActive());

        juce::MemoryBlock state;
        p1.getStateInformation (state);

        // Strip "feedback" from serialized XML to verify missing params reset to defaults
        auto xml = juce::AudioProcessor::getXmlFromBinary (state.getData(), static_cast<int> (state.getSize()));
        EXPECT_TRUE (xml != nullptr);
        if (auto* apvtsXml = xml->getChildByName (p1.getAPVTS().state.getType()))
        {
            for (int i = apvtsXml->getNumChildElements() - 1; i >= 0; --i)
            {
                if (auto* ch = apvtsXml->getChildElement (i))
                    if (ch->getStringAttribute ("id") == "feedback")
                        apvtsXml->removeChildElement (ch, true);
            }
        }
        juce::MemoryBlock patched;
        juce::AudioProcessor::copyXmlToBinary (*xml, patched);

        MegaDelayProcessor p2;
        setFloatParam (p2, "feedback", 0.96f);
        p2.setStateInformation (patched.getData(), static_cast<int> (patched.getSize()));
        EXPECT_NEAR (getRawParam (p2, "feedback"), 0.35f, 0.02f); // reset to default 35%, not stale 96%
        EXPECT_TRUE (p2.isCustomRigProfileActive());
        EXPECT_TRUE (! p2.getActiveRigDefinition().macros[0].targets.empty());
        EXPECT_TRUE (p2.getActiveRigDefinition().macros[0].targets[0].paramId == "tap*loCut");
    }

    // 5. DSP regressions: RollingMemory O(1) clear, Master clean pass (<0.90), HPF Q resonance, StretchWeave & 150ms MicroLoop
    {
        RollingMemoryScanner mem;
        mem.setMaxSeconds (2.0f);
        mem.prepare (kSr);
        mem.ensureAllocatedOffThread();
        std::vector<float> inL (2048, 0.5f), inR (2048, -0.5f);
        std::vector<float> dstL (2048, 0.0f), dstR (2048, 0.0f);
        mem.processAudioThread (inL.data(), inR.data(), dstL.data(), dstR.data(), 2048, 0.5f, 0.0f, 1.0f);
        EXPECT_TRUE (mem.getValidSamples() == 2048);
        EXPECT_NEAR (dstL[2047], 0.5f, 0.05f);
        EXPECT_NEAR (dstR[2047], -0.5f, 0.05f);
        mem.clear();
        EXPECT_TRUE (mem.getValidSamples() == 0);
        std::fill (inL.begin(), inL.end(), 0.0f);
        std::fill (inR.begin(), inR.end(), 0.0f);
        std::fill (dstL.begin(), dstL.end(), 0.0f);
        std::fill (dstR.begin(), dstR.end(), 0.0f);
        mem.processAudioThread (inL.data(), inR.data(), dstL.data(), dstR.data(), 64, 0.5f, 0.0f, 1.0f);
        EXPECT_NEAR (dstL[32], 0.0f, 1.0e-5f);

        // Layer4Safety clean linear pass below soft-knee & limiter threshold (0% THD: exact superposition f(2x) == 2*f(x))
        Layer4Safety safeA, safeB;
        safeA.prepare (kSr, 256);
        safeB.prepare (kSr, 256);
        juce::AudioBuffer<float> dryA (2, 256), wetA (2, 256), outA (2, 256);
        juce::AudioBuffer<float> dryB (2, 256), wetB (2, 256), outB (2, 256);
        for (int s = 0; s < 256; ++s)
        {
            const float v = 0.14f * std::sin (2.0f * juce::MathConstants<float>::pi * 440.0f * static_cast<float> (s) / static_cast<float> (kSr));
            dryA.setSample (0, s, v);        dryA.setSample (1, s, v);
            wetA.setSample (0, s, v);        wetA.setSample (1, s, v);
            dryB.setSample (0, s, v * 2.0f); dryB.setSample (1, s, v * 2.0f);
            wetB.setSample (0, s, v * 2.0f); wetB.setSample (1, s, v * 2.0f);
        }
        safeA.processMasterOutput (outA, dryA, wetA, 256, 1.0f, true);
        safeB.processMasterOutput (outB, dryB, wetB, 256, 1.0f, true);
        float maxNonlin = 0.0f;
        for (int s = 0; s < 256; ++s)
            maxNonlin = std::max (maxNonlin, std::abs (outB.getSample (0, s) - 2.0f * outA.getSample (0, s)));
        EXPECT_TRUE (maxNonlin < 1.0e-5f);

        // InlineStereoTptSvf HPF resonance when LPF is off (hiCut = 20kHz, loCut = 800Hz)
        auto measureToneRms = [&] (float resAmt)
        {
            MegaDelayProcessor p;
            p.prepareToPlay (kSr, 128);
            p.setActiveTapCount (2);
            setBoolParam (p, "delayOff", true);
            setFloatParam (p, "feedback", 0.0f);
            setFloatParam (p, "mix", 1.0f);
            setBoolParam (p, "killDry", true);
            setBoolParam (p, "tap1mute", true);
            setFloatParam (p, "tap0gain", 1.0f);
            setChoiceParam (p, "tap0fltMode", 0);
            setFloatParam (p, "tap0hiCut", 20000.0f);
            setFloatParam (p, "tap0loCut", 800.0f);
            setFloatParam (p, "tap0res", resAmt);

            double sumSq = 0.0;
            int cnt = 0;
            for (int b = 0; b < 32; ++b)
            {
                juce::AudioBuffer<float> buf (2, 128);
                for (int s = 0; s < 128; ++s)
                {
                    const float v = 0.1f * std::sin (2.0f * juce::MathConstants<float>::pi * 800.0f * static_cast<float> (b * 128 + s) / static_cast<float> (kSr));
                    buf.setSample (0, s, v);
                    buf.setSample (1, s, v);
                }
                p.processBlock (buf, emptyMidi);
                if (b >= 16)
                {
                    for (int s = 0; s < 128; ++s)
                    {
                        const float x = buf.getSample (0, s);
                        sumSq += static_cast<double> (x) * x;
                        ++cnt;
                    }
                }
            }
            return std::sqrt (sumSq / std::max (1, cnt));
        };
        const double rmsFlat = measureToneRms (0.0f);
        const double rmsRes  = measureToneRms (0.80f);
        EXPECT_TRUE (rmsRes > rmsFlat * 2.5); // strong resonant peak on HPF when LPF is off

        // MicroLoop 150ms 3-repeat ring buffer & StretchWeave continuity
        MicroLoopAndSlicerEngine msEng;
        msEng.prepare (kSr);
        MicroLoopSlicerConfig mlCfg;
        mlCfg.microLoopMs = 150.0f;
        mlCfg.microLoopMix = 1.0f;
        float mlPeak = 0.0f;
        for (int b = 0; b < 360; ++b)
        {
            juce::AudioBuffer<float> mb (2, 128);
            for (int s = 0; s < 128; ++s)
            {
                const float v = 0.4f * std::sin (2.0f * juce::MathConstants<float>::pi * 300.0f * static_cast<float> (b * 128 + s) / static_cast<float> (kSr));
                mb.setSample (0, s, v);
                mb.setSample (1, s, v);
            }
            msEng.processWetBlock (mb, 128, mlCfg);
            for (int s = 0; s < 128; ++s)
                EXPECT_TRUE (std::isfinite (mb.getSample (0, s)) && std::isfinite (mb.getSample (1, s)));
            if (b >= 120)
                mlPeak = std::max (mlPeak, mb.getMagnitude (0, 0, 128));
        }
        EXPECT_TRUE (mlPeak > 0.15f);
    }

    // 6. Exact stable PDC & phase-aligned bypass when trails == false
    {
        MegaDelayProcessor p;
        p.prepareToPlay (kSr, 128);
        p.setActiveTapCount (2);
        setBoolParam (p, "delayOff", true);
        setBoolParam (p, "trails", false);
        setFloatParam (p, "mix", 0.5f);
        setFloatParam (p, "feedback", 0.0f);
        auto latPlug = std::make_unique<DummyLatencyTestPlugin> (256);
        juce::PluginDescription ld;
        latPlug->fillInPluginDescription (ld);
        p.getSlot (0).loadPluginInstance (std::move (latPlug), ld, kSr, 128, &p.getDeletionPool());
        p.syncReportedLatencyOnMessageThread();
        const int reportedLat = p.getLatencySamples();
        EXPECT_TRUE (reportedLat >= 256);

        // Bypassed block with an impulse at sample 0 must emerge at sample reportedLat (phase-aligned!)
        std::vector<float> bypOut;
        for (int b = 0; b < 6; ++b)
        {
            juce::AudioBuffer<float> buf (2, 128);
            buf.clear();
            if (b == 0)
            {
                buf.setSample (0, 0, 1.0f);
                buf.setSample (1, 0, 1.0f);
            }
            p.processBlockBypassed (buf, emptyMidi);
            for (int s = 0; s < 128; ++s)
                bypOut.push_back (buf.getSample (0, s));
        }
        int peakIdx = -1;
        float peakVal = 0.0f;
        for (int i = 0; i < static_cast<int> (bypOut.size()); ++i)
        {
            if (std::abs (bypOut[static_cast<size_t> (i)]) > peakVal)
            {
                peakVal = std::abs (bypOut[static_cast<size_t> (i)]);
                peakIdx = i;
            }
        }
        EXPECT_TRUE (peakVal > 0.9f && peakIdx == reportedLat);
    }

    // 7. D-SEED Parity: Pedal Rig #71 (Dual Channel Digital), __abToggle, __tapTempo, and packed momentary CC
    {
        MegaDelayProcessor p;
        p.prepareToPlay (kSr, 128);
        EXPECT_TRUE (p.getNumPedalRigs() >= 71);
        int dseedIdx = -1;
        for (int r = 0; r < p.getNumPedalRigs(); ++r)
            if (p.getPedalRigName (r) == "Dual Channel Digital")
                dseedIdx = r;
        EXPECT_TRUE (dseedIdx == 70);
        const auto dseedDef = p.getPedalRigDefinition (dseedIdx);
        EXPECT_TRUE (dseedDef.subtitle.containsIgnoreCase ("D-SEED"));
        p.loadPedalRig (dseedIdx);
        EXPECT_TRUE (p.getActiveRigIndex() == dseedIdx);
        EXPECT_TRUE (p.getMidiTargetDisplayName ("__abToggle") == "A/B Channel Switch");
        EXPECT_TRUE (p.getMidiTargetDisplayName ("__tapTempo") == "Tap Tempo");

        // MIDI CC __abToggle with channel filtering + rising-edge latch
        MegaDelayProcessor::MidiCcMapping abMap;
        abMap.ccNumber = 68;
        abMap.channel = 2;
        abMap.targetId = "__abToggle";
        p.addOrUpdateMidiMapping (abMap);

        MegaDelayProcessor::MidiCcMapping warpMap;
        warpMap.ccNumber = 64;
        warpMap.channel = 3;
        warpMap.invert = true;
        warpMap.targetId = "__warp";
        p.addOrUpdateMidiMapping (warpMap);

        MegaDelayProcessor::MidiCcMapping tapMap;
        tapMap.ccNumber = 69;
        tapMap.channel = 1;
        tapMap.targetId = "__tapTempo";
        p.addOrUpdateMidiMapping (tapMap);

        auto sendCc = [&] (int ch, int cc, int val)
        {
            juce::AudioBuffer<float> buf (2, 128);
            buf.clear();
            juce::MidiBuffer midi;
            midi.addEvent (juce::MidiMessage::controllerEvent (ch, cc, val), 0);
            p.processBlock (buf, midi);
            p.pollMidiMappings();
        };

        EXPECT_TRUE (p.getActiveCompareSlot() == 0);
        sendCc (1, 68, 127); // wrong channel -> ignored
        EXPECT_TRUE (p.getActiveCompareSlot() == 0);
        sendCc (2, 68, 127); // channel 2 rising edge -> A to B
        EXPECT_TRUE (p.getActiveCompareSlot() == 1);
        sendCc (2, 68, 127); // held high -> no double toggle
        EXPECT_TRUE (p.getActiveCompareSlot() == 1);
        sendCc (2, 68, 0);   // release
        EXPECT_TRUE (p.getActiveCompareSlot() == 1);
        sendCc (2, 68, 127); // second rising edge -> B back to A
        EXPECT_TRUE (p.getActiveCompareSlot() == 0);

        // Packed momentary CC channel & invert check on __warp
        sendCc (1, 64, 0);   // wrong channel -> ignored
        EXPECT_TRUE (! p.isMomentaryWarp());
        sendCc (3, 64, 0);   // channel 3 + invert -> value 0 engages warp!
        EXPECT_TRUE (p.isMomentaryWarp());
        sendCc (3, 64, 127); // inverted release
        EXPECT_TRUE (! p.isMomentaryWarp());

        // MIDI CC __tapTempo rising-edge timing sets base timeMs
        setFloatParam (p, "timeMs", 800.0f);
        p.resetTapTempoHistory();
        sendCc (1, 69, 127);
        sendCc (1, 69, 0);
        juce::Thread::sleep (175);
        sendCc (1, 69, 127);
        const float tappedMs = getRawParam (p, "timeMs");
        EXPECT_TRUE (tappedMs >= 110.0f && tappedMs <= 340.0f);
    }

    // 8. UI regressions: multi-instance theme sync, callout teardown, unedited delay edit preserves Subdiv, right-click WARP
    {
        MegaDelayProcessor p1, p2;
        p1.loadPedalRig (0);
        p2.loadPedalRig (1);

        {
            MegaDelayEditor ed1 (p1);
            MegaDelayEditor ed2 (p2);

            ed1.applyUiTheme (true, false);
            EXPECT_TRUE (ed1.isUiLightThemeActive());
            EXPECT_TRUE (ed2.isUiLightThemeActive());
            EXPECT_TRUE (p2.isLightThemeEnabled());

            ed1.applyUiTheme (false, false);
            EXPECT_TRUE (! ed1.isUiLightThemeActive());
            EXPECT_TRUE (! ed2.isUiLightThemeActive());
            EXPECT_TRUE (! p2.isLightThemeEnabled());

            // Launch MIDI Map & Preset Browser callouts and destroy editor immediately (no crash / dangling L&F)
            ed1.showMidiMapCallout();
            ed1.showPresetBrowserCallout();
            ed1.refreshUiForTest();
        }

        // Unedited delay blur on RoutingDiagram & TapStrip preserves Subdivision mode
        {
            MegaDelayProcessor pSub;
            pSub.setActiveTapCount (4);
            pSub.clearTapFreeTime (0);
            EXPECT_TRUE (! pSub.isTapUsingFreeTime (0));
            MegaDelayEditor ed (pSub);
            ed.setSize (1240, 620);
            ed.resized();

            // Open TapStrip 0 delay editor via double-click on its VFD delay readout label and commit unchanged
            for (int i = 0; i < ed.getNumChildComponents(); ++i)
            {
                if (auto* vp = dynamic_cast<juce::Viewport*> (ed.getChildComponent (i)))
                {
                    if (auto* cont = vp->getViewedComponent())
                    {
                        if (auto* strip0 = cont->getChildComponent (0))
                        {
                            // Find delayReadoutLabel ("MS" text) and double-click its center
                            for (int c = 0; c < strip0->getNumChildComponents(); ++c)
                            {
                                if (auto* lbl = dynamic_cast<juce::Label*> (strip0->getChildComponent (c)))
                                {
                                    if (lbl->getText().contains ("MS"))
                                    {
                                        auto pt = lbl->getBounds().getCentre().toFloat();
                                        auto src = juce::Desktop::getInstance().getMainMouseSource();
                                        juce::MouseEvent dbl (src, pt, juce::ModifierKeys::leftButtonModifier,
                                                              0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                                                              strip0, strip0, juce::Time::getCurrentTime(),
                                                              pt, juce::Time::getCurrentTime(), 2, false);
                                        strip0->mouseDoubleClick (dbl);
                                        // Press Return without changing text
                                        for (int k = 0; k < strip0->getNumChildComponents(); ++k)
                                            if (auto* te = dynamic_cast<juce::TextEditor*> (strip0->getChildComponent (k)))
                                                te->keyPressed (juce::KeyPress (juce::KeyPress::returnKey));
                                        break;
                                    }
                                }
                            }
                        }
                    }
                }
            }
            EXPECT_TRUE (! pSub.isTapUsingFreeTime (0));

            // Right-clicking WARP momentary chicklet in Rig View must NOT latch WARP ON
            ed.setRigViewVisible (true);
            ed.resized();
            std::function<juce::Button* (juce::Component&, const juce::String&)> findBtnByText =
                [&] (juce::Component& root, const juce::String& txt) -> juce::Button*
                {
                    for (int i = 0; i < root.getNumChildComponents(); ++i)
                    {
                        auto* ch = root.getChildComponent (i);
                        if (auto* b = dynamic_cast<juce::Button*> (ch))
                            if (b->getButtonText() == txt)
                                return b;
                        if (auto* nested = findBtnByText (*ch, txt))
                            return nested;
                    }
                    return nullptr;
                };
            if (auto* warpBtn = findBtnByText (ed, "WARP"))
            {
                auto src = juce::Desktop::getInstance().getMainMouseSource();
                const auto pt = warpBtn->getLocalBounds().getCentre().toFloat();
                juce::MouseEvent rclick (src, pt, juce::ModifierKeys::rightButtonModifier,
                                         0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                                         warpBtn, warpBtn, juce::Time::getCurrentTime(),
                                         pt, juce::Time::getCurrentTime(), 1, false);
                static_cast<juce::Component*> (warpBtn)->mouseDown (rclick);
                EXPECT_TRUE (! pSub.isMomentaryWarp());
            }
            else
            {
                EXPECT_TRUE (false);
            }
        }
    }
}

class DummyMultiBusInfTailPlugin : public juce::AudioPluginInstance
{
public:
    DummyMultiBusInfTailPlugin()
        : AudioPluginInstance (BusesProperties()
                                   .withInput  ("Input",     juce::AudioChannelSet::stereo(), true)
                                   .withInput  ("Sidechain", juce::AudioChannelSet::stereo(), false)
                                   .withOutput ("Output",    juce::AudioChannelSet::stereo(), true)
                                   .withOutput ("AuxOut",    juce::AudioChannelSet::stereo(), false))
    {}

    const juce::String getName() const override { return "DummyMultiBusInfTailPlugin"; }
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override
    {
        if (layouts.getMainInputChannelSet() != juce::AudioChannelSet::stereo()
            || layouts.getMainOutputChannelSet() != juce::AudioChannelSet::stereo())
            return false;
        if (layouts.inputBuses.size() > 1 && ! layouts.getChannelSet (true, 1).isDisabled())
            return false;
        if (layouts.outputBuses.size() > 1 && ! layouts.getChannelSet (false, 1).isDisabled())
            return false;
        return true;
    }
    void fillInPluginDescription (juce::PluginDescription& d) const override
    {
        d.name = "DummyMultiBusInfTailPlugin";
        d.pluginFormatName = "Internal";
        d.manufacturerName = "CWMFX";
        d.numInputChannels = 2;
        d.numOutputChannels = 2;
    }
    void prepareToPlay (double, int) override {}
    void releaseResources() override {}
    void processBlock (juce::AudioBuffer<float>& buf, juce::MidiBuffer&) override
    {
        EXPECT_TRUE (buf.getNumChannels() == 2);
        buf.applyGain (0.5f);
    }
    double getTailLengthSeconds() const override { return std::numeric_limits<double>::infinity(); }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    juce::AudioProcessorEditor* createEditor() override { return nullptr; }
    bool hasEditor() const override { return false; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock&) override {}
    void setStateInformation (const void*, int) override {}
};

void testPostV110DeepAuditFixes()
{
    constexpr double kSr = 48000.0;
    juce::MidiBuffer emptyMidi;
    auto bufAllFinite = [] (const juce::AudioBuffer<float>& b) -> bool
    {
        for (int ch = 0; ch < b.getNumChannels(); ++ch)
            for (int s = 0; s < b.getNumSamples(); ++s)
                if (! std::isfinite (b.getSample (ch, s)))
                    return false;
        return true;
    };

    // 1. CRIT-1: Delay modulation lag is NOT clamped at +/-16 samples (OverMod 16x shifts > 1000 samples)
    {
        auto measureImpulsePeak = [&] (bool enableOverMod) -> int
        {
            MegaDelayProcessor p;
            p.prepareToPlay (kSr, 128);
            p.setActiveTapCount (1);
            setFloatParam (p, "timeMs", 100.0f); // 4800 samples
            setFloatParam (p, "feedback", 0.0f);
            setFloatParam (p, "mix", 1.0f);
            setBoolParam  (p, "killDry", true);
            setChoiceParam (p, "tap0subdiv", 8); // 1/4 = 1.0x
            setFloatParam (p, "tap0gain", 1.0f);
            setFloatParam (p, "tap0pan", 0.0f);

            if (enableOverMod)
            {
                setChoiceParam (p, "clockModWave", 1);  // Tri/Sq morph
                setFloatParam  (p, "clockModShape", 1.0f); // Square (+1.0 during phase [0.25, 0.75))
                setFloatParam  (p, "clockModRate", 0.5f);  // 2.0 s period -> +1.0 plateau from 0.50 s to 1.50 s
                setFloatParam  (p, "clockModDepth", 1.0f);
                setFloatParam  (p, "clockModGlide", 1.0f);
                setChoiceParam (p, "overModScale", 3);     // 16x -> ~3456 samples lag
            }

            // Advance 0.55 s so the 0.5 Hz square LFO sits solidly inside its +1.0 plateau
            for (int b = 0; b < 206; ++b)
            {
                juce::AudioBuffer<float> z (2, 128);
                z.clear();
                p.processBlock (z, emptyMidi);
            }

            int bestIdx = -1;
            float bestAbs = 0.0f;
            for (int b = 0; b < 100; ++b)
            {
                juce::AudioBuffer<float> buf (2, 128);
                buf.clear();
                if (b == 0)
                {
                    buf.setSample (0, 0, 1.0f);
                    buf.setSample (1, 0, 1.0f);
                }
                p.processBlock (buf, emptyMidi);
                for (int s = 0; s < 128; ++s)
                {
                    const float a = std::abs (buf.getSample (0, s));
                    if (a > bestAbs)
                    {
                        bestAbs = a;
                        bestIdx = b * 128 + s;
                    }
                }
            }
            EXPECT_TRUE (bestAbs > 0.05f);
            return bestIdx;
        };

        const int cleanPeak = measureImpulsePeak (false);
        const int modPeak   = measureImpulsePeak (true);
        EXPECT_TRUE (modPeak - cleanPeak > 1000);
    }

    // 2. CRIT-2 & UI #1 / #8: Multi-instance shared theme, non-clobbering onPluginReplaced, off-thread destruction
    {
        MegaDelayProcessor p1;
        MegaDelayProcessor p2;
        p1.prepareToPlay (kSr, 128);
        p2.prepareToPlay (kSr, 128);
        auto ed1 = std::make_unique<MegaDelayEditor> (p1);
        auto ed2 = std::make_unique<MegaDelayEditor> (p2);

        ed1->applyUiTheme (true, false);
        EXPECT_TRUE (p1.isLightThemeEnabled());
        EXPECT_TRUE (p2.isLightThemeEnabled());
        ed1->applyUiTheme (false, false);
        EXPECT_TRUE (! p1.isLightThemeEnabled());
        EXPECT_TRUE (! p2.isLightThemeEnabled());

        ed2.reset();
        EXPECT_TRUE (p1.getSlot (0).onPluginReplaced != nullptr);
        EXPECT_TRUE (p2.getSlot (0).onPluginReplaced != nullptr);
        ed1.reset();

        std::thread offThread ([]
        {
            MegaDelayProcessor pBg;
            pBg.prepareToPlay (48000.0, 128);
            pBg.startDefaultPluginScanIfEmpty();
            juce::AudioBuffer<float> buf (2, 128);
            buf.clear();
            juce::MidiBuffer midi;
            pBg.processBlock (buf, midi);
        });
        offThread.join();
    }

    // 3. CRIT-3 & HIGH-7: Multi-bus hosted plugin with +Infinity tail loads cleanly & clamps tail to 60s
    {
        MegaDelayProcessor p;
        p.prepareToPlay (kSr, 128);
        auto plug = std::make_unique<DummyMultiBusInfTailPlugin>();
        juce::PluginDescription desc;
        plug->fillInPluginDescription (desc);
        p.getSlot (0).loadPluginInstance (std::move (plug), desc, kSr, 128, &p.getDeletionPool());
        EXPECT_TRUE (p.getSlot (0).hasInstance());
        const double slotTail = p.getSlot (0).getTailLengthSeconds();
        const double procTail = p.getTailLengthSeconds();
        EXPECT_TRUE (std::isfinite (slotTail) && slotTail <= 60.0);
        EXPECT_TRUE (std::isfinite (procTail) && procTail <= 60.0);

        juce::AudioBuffer<float> buf (2, 128);
        buf.clear();
        buf.setSample (0, 0, 0.5f);
        buf.setSample (1, 0, 0.5f);
        p.processBlock (buf, emptyMidi);
        EXPECT_TRUE (bufAllFinite (buf));
    }

    // 4. CRIT-4: Malicious Base64 length prefixes & base64:* param attrs do not OOM or crash
    {
        MegaDelayProcessor p;
        p.prepareToPlay (kSr, 128);
        const juce::String evilXmlStr =
            "<MegaDelayState version=\"2\">"
            "  <Params>"
            "    <PARAM id=\"timeMs\" value=\"base64:2147483647.AAAA\"/>"
            "    <PARAM id=\"feedback\" value=\"0.35\"/>"
            "  </Params>"
            "  <HostedPlugins>"
            "    <Tap index=\"0\">"
            "      <PLUGIN name=\"Fake\" format=\"VST3\" category=\"Effect\" manufacturer=\"Test\" version=\"1.0\""
            "              file=\"/nonexistent/fake.vst3\" uid=\"1\" isInstrument=\"0\" fileTime=\"0\""
            "              infoUpdateTime=\"0\" numInputs=\"2\" numOutputs=\"2\" isShell=\"0\"/>"
            "      <PluginState>-1.AAAA</PluginState>"
            "    </Tap>"
            "    <Tap index=\"1\">"
            "      <PLUGIN name=\"Fake2\" format=\"VST3\" category=\"Effect\" manufacturer=\"Test\" version=\"1.0\""
            "              file=\"/nonexistent/fake2.vst3\" uid=\"2\" isInstrument=\"0\" fileTime=\"0\""
            "              infoUpdateTime=\"0\" numInputs=\"2\" numOutputs=\"2\" isShell=\"0\"/>"
            "      <PluginState>2147483647.AAAA</PluginState>"
            "    </Tap>"
            "  </HostedPlugins>"
            "</MegaDelayState>";
        auto xml = juce::parseXML (evilXmlStr);
        EXPECT_TRUE (xml != nullptr);
        juce::MemoryBlock bin;
        juce::AudioProcessor::copyXmlToBinary (*xml, bin);
        p.setStateInformation (bin.getData(), static_cast<int> (bin.getSize()));

        const float tm = p.getAPVTS().getRawParameterValue ("timeMs")->load();
        const float fb = p.getAPVTS().getRawParameterValue ("feedback")->load();
        EXPECT_TRUE (std::isfinite (tm) && std::abs (tm - 500.0f) < 1.0f);
        EXPECT_TRUE (std::isfinite (fb) && std::abs (fb - 0.35f) < 0.01f);
    }

    // 5. CRIT-5: NaN / Inf / extreme floats in XML Params, RigProfile, and MorphSnapshots are sanitized
    {
        MegaDelayProcessor p;
        p.prepareToPlay (kSr, 128);
        const juce::String nanXmlStr =
            "<MegaDelayState version=\"2\">"
            "  <Params>"
            "    <PARAM id=\"timeMs\" value=\"NaN\"/>"
            "    <PARAM id=\"feedback\" value=\"inf\"/>"
            "    <PARAM id=\"mix\" value=\"-inf\"/>"
            "    <PARAM id=\"tap0hiCut\" value=\"1e38\"/>"
            "  </Params>"
            "  <RigProfile isCustom=\"1\" name=\"PoisonRig\" subtitle=\"Test\" category=\"Custom\""
            "              defaultRouteMode=\"0\" numTaps=\"4\" defaultTimeMs=\"380\" defaultFeedback=\"0.4\" defaultMix=\"0.5\">"
            "    <Macro index=\"0\" name=\"Boom\" unit=\"%\" default=\"0.5\">"
            "      <Target param=\"feedback\" min=\"-3e38\" max=\"3e38\" curve=\"1.0\"/>"
            "    </Macro>"
            "  </RigProfile>"
            "  <MorphSnapshots>"
            "    <SnapA><P id=\"timeMs\" val=\"nan\"/><P id=\"feedback\" val=\"1e38\"/></SnapA>"
            "    <SnapB><P id=\"timeMs\" val=\"inf\"/><P id=\"feedback\" val=\"-1e38\"/></SnapB>"
            "  </MorphSnapshots>"
            "</MegaDelayState>";
        auto xml = juce::parseXML (nanXmlStr);
        EXPECT_TRUE (xml != nullptr);
        juce::MemoryBlock bin;
        juce::AudioProcessor::copyXmlToBinary (*xml, bin);
        p.setStateInformation (bin.getData(), static_cast<int> (bin.getSize()));
        p.applyRigMacros();
        p.applyMorphPosition (0.5f);

        for (auto* param : p.getParameters())
        {
            if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (param))
            {
                const float norm = ranged->getValue();
                const float plain = ranged->convertFrom0to1 (norm);
                EXPECT_TRUE (std::isfinite (norm) && norm >= 0.0f && norm <= 1.0f);
                EXPECT_TRUE (std::isfinite (plain));
            }
        }
        juce::AudioBuffer<float> buf (2, 128);
        buf.clear();
        buf.setSample (0, 0, 0.5f);
        buf.setSample (1, 0, 0.5f);
        p.processBlock (buf, emptyMidi);
        EXPECT_TRUE (bufAllFinite (buf));
    }

    // 6. HIGH-1: Short-delay high-feedback audio is invariant across host block sizes 64 vs 1024
    {
        auto renderForBlockSize = [&] (int hostBlock) -> std::vector<float>
        {
            MegaDelayProcessor p;
            p.prepareToPlay (kSr, hostBlock);
            p.setActiveTapCount (1);
            setFloatParam (p, "timeMs", 2.0f); // 96 samples < kMaxInternalChunk (128)
            setFloatParam (p, "feedback", 0.92f);
            setFloatParam (p, "mix", 1.0f);
            setBoolParam  (p, "killDry", true);
            setBoolParam  (p, "fbAllTaps", true);
            setChoiceParam (p, "tap0subdiv", 8);
            setFloatParam (p, "tap0gain", 1.0f);
            setFloatParam (p, "tap0pan", 0.0f);

            std::vector<float> out (2048, 0.0f);
            for (int pos = 0; pos < 2048; pos += hostBlock)
            {
                const int n = juce::jmin (hostBlock, 2048 - pos);
                juce::AudioBuffer<float> buf (2, n);
                buf.clear();
                if (pos == 0)
                {
                    buf.setSample (0, 0, 0.5f);
                    buf.setSample (1, 0, 0.5f);
                }
                p.processBlock (buf, emptyMidi);
                for (int s = 0; s < n; ++s)
                    out[static_cast<size_t> (pos + s)] = buf.getSample (0, s);
            }
            return out;
        };

        const auto out64   = renderForBlockSize (64);
        const auto out1024 = renderForBlockSize (1024);
        float maxDiff = 0.0f;
        float energy = 0.0f;
        for (size_t i = 0; i < out64.size(); ++i)
        {
            maxDiff = juce::jmax (maxDiff, std::abs (out64[i] - out1024[i]));
            energy += out64[i] * out64[i];
        }
        EXPECT_TRUE (energy > 1.0e-3f);
        EXPECT_TRUE (maxDiff < 1.0e-5f);
    }

    // 7. HIGH-5: Hard-bypass preserves exact reported latency including ADT lookahead (no double-delay or drop to 0)
    {
        MegaDelayProcessor p;
        p.prepareToPlay (kSr, 128);
        setBoolParam  (p, "adtEnable", true);
        setBoolParam  (p, "trails", false);
        setFloatParam (p, "mix", 0.0f);
        p.syncReportedLatencyOnMessageThread();
        const int expectedLa = p.getLatencySamples();
        EXPECT_TRUE (expectedLa == 1200);

        auto measurePeak = [&] (bool bypassed) -> int
        {
            // Flush with silence first
            for (int b = 0; b < 24; ++b)
            {
                juce::AudioBuffer<float> z (2, 128);
                z.clear();
                if (bypassed) p.processBlockBypassed (z, emptyMidi);
                else          p.processBlock (z, emptyMidi);
            }
            int bestIdx = -1;
            float bestVal = 0.0f;
            for (int b = 0; b < 24; ++b)
            {
                juce::AudioBuffer<float> buf (2, 128);
                buf.clear();
                if (b == 0)
                {
                    buf.setSample (0, 0, 0.8f);
                    buf.setSample (1, 0, 0.8f);
                }
                if (bypassed) p.processBlockBypassed (buf, emptyMidi);
                else          p.processBlock (buf, emptyMidi);
                for (int s = 0; s < 128; ++s)
                {
                    const float v = std::abs (buf.getSample (0, s));
                    if (v > bestVal)
                    {
                        bestVal = v;
                        bestIdx = b * 128 + s;
                    }
                }
            }
            EXPECT_TRUE (bestVal > 0.5f);
            return bestIdx;
        };

        const int activePeak = measurePeak (false);
        const int bypassPeak = measurePeak (true);
        EXPECT_TRUE (std::abs (activePeak - expectedLa) <= 2);
        EXPECT_TRUE (std::abs (bypassPeak - expectedLa) <= 2);
    }

    // 8. HIGH-6: Serial-chain PDC aligns Tap 0 wet output with Tap 1's 256-sample hosted plugin latency
    {
        MegaDelayProcessor p;
        p.prepareToPlay (kSr, 128);
        p.setActiveTapCount (2);
        setFloatParam (p, "timeMs", 50.0f); // 2400 samples @ 48 kHz
        setFloatParam (p, "feedback", 0.0f);
        setFloatParam (p, "mix", 1.0f);
        setBoolParam  (p, "killDry", true);
        setChoiceParam (p, "tap0subdiv", 8);
        setChoiceParam (p, "tap1subdiv", 8);
        setFloatParam (p, "tap1serial", 1.0f);
        setFloatParam (p, "tap0gain", 1.0f);
        setFloatParam (p, "tap1gain", 1.0f);
        setFloatParam (p, "tap0pan",  0.0f); // Tap 0 -> equal L & R (feeds Tap 1 in series)
        setFloatParam (p, "tap1pan",  1.0f); // Tap 1 -> R only, so L=Tap0 and (R-L)=Tap1

        auto latPlug = std::make_unique<DummyLatencyTestPlugin> (256);
        juce::PluginDescription desc;
        latPlug->fillInPluginDescription (desc);
        p.getSlot (1).loadPluginInstance (std::move (latPlug), desc, kSr, 128, &p.getDeletionPool());

        // Warm up routing smoothers
        for (int b = 0; b < 32; ++b)
        {
            juce::AudioBuffer<float> z (2, 128);
            z.clear();
            p.processBlock (z, emptyMidi);
        }

        int peak0 = -1, peak1 = -1;
        float max0 = 0.0f, max1 = 0.0f;
        for (int b = 0; b < 40; ++b)
        {
            juce::AudioBuffer<float> buf (2, 128);
            buf.clear();
            if (b == 0)
            {
                buf.setSample (0, 0, 0.22f);
                buf.setSample (1, 0, 0.22f);
            }
            p.processBlock (buf, emptyMidi);
            for (int s = 0; s < 128; ++s)
            {
                const float l = buf.getSample (0, s);
                const float r = buf.getSample (1, s);
                const float t0 = std::abs (l);
                const float t1 = std::abs (r - l);
                if (t0 > max0) { max0 = t0; peak0 = b * 128 + s; }
                if (t1 > max1) { max1 = t1; peak1 = b * 128 + s; }
            }
        }
        EXPECT_TRUE (max0 > 0.1f && max1 > 0.1f);
        EXPECT_TRUE (std::abs (peak0 - peak1) <= 2);
    }

    // 9. HIGH-8: Soft-bypass (trails=true) decays ADT + masterFuzz out so dry signal passes cleanly
    {
        MegaDelayProcessor p;
        MegaDelayProcessor pRef;
        p.prepareToPlay (kSr, 128);
        pRef.prepareToPlay (kSr, 128);

        setBoolParam  (p, "trails", true);
        setBoolParam  (p, "adtEnable", true);
        setFloatParam (p, "masterFuzz", 1.0f);
        setFloatParam (p, "mix", 0.5f);
        setFloatParam (p, "feedback", 0.0f);
        setFloatParam (p, "timeMs", 20.0f);
        p.syncReportedLatencyOnMessageThread();

        setBoolParam  (pRef, "trails", true);
        setBoolParam  (pRef, "adtEnable", true);
        setFloatParam (pRef, "masterFuzz", 0.0f);
        setFloatParam (pRef, "mix", 0.0f);
        setFloatParam (pRef, "feedback", 0.0f);
        setFloatParam (pRef, "timeMs", 20.0f);
        pRef.syncReportedLatencyOnMessageThread();

        float activeDiff = 0.0f;
        for (int b = 0; b < 24; ++b)
        {
            juce::AudioBuffer<float> buf (2, 128);
            juce::AudioBuffer<float> bufRef (2, 128);
            for (int s = 0; s < 128; ++s)
            {
                const int idx = b * 128 + s;
                const float v = 0.15f * std::sin (0.08f * static_cast<float> (idx));
                buf.setSample (0, s, v);    buf.setSample (1, s, v);
                bufRef.setSample (0, s, v); bufRef.setSample (1, s, v);
            }
            p.processBlock (buf, emptyMidi);
            pRef.processBlock (bufRef, emptyMidi);
            if (b >= 14)
                for (int s = 0; s < 128; ++s)
                    activeDiff = juce::jmax (activeDiff, std::abs (buf.getSample (0, s) - bufRef.getSample (0, s)));
        }
        EXPECT_TRUE (activeDiff > 0.05f);

        float maxTailErr = 0.0f;
        for (int b = 0; b < 240; ++b)
        {
            juce::AudioBuffer<float> buf (2, 128);
            juce::AudioBuffer<float> bufRef (2, 128);
            for (int s = 0; s < 128; ++s)
            {
                const int idx = (24 + b) * 128 + s;
                const float v = 0.15f * std::sin (0.08f * static_cast<float> (idx));
                buf.setSample (0, s, v);    buf.setSample (1, s, v);
                bufRef.setSample (0, s, v); bufRef.setSample (1, s, v);
            }
            p.processBlockBypassed (buf, emptyMidi);
            pRef.processBlockBypassed (bufRef, emptyMidi);
            if (b >= 220)
                for (int s = 0; s < 128; ++s)
                    maxTailErr = juce::jmax (maxTailErr, std::abs (buf.getSample (0, s) - bufRef.getSample (0, s)));
        }
        EXPECT_TRUE (maxTailErr < 1.0e-3f);
    }

    // 10. UI #2, #3, #4, #5, #6 & MED-14
    {
        MegaDelayProcessor p;
        p.prepareToPlay (kSr, 128);
        p.setActiveTapCount (4);

        // UI #2: programmatic subdiv change preserves freeTime when editor is open
        p.setTapFreeDelayMs (0, 333.0f);
        EXPECT_TRUE (p.isTapUsingFreeTime (0));
        MegaDelayEditor ed (p);
        ed.setSize (1120, 620);
        ed.resized();
        setChoiceParam (p, "tap0subdiv", 2);
        EXPECT_TRUE (p.isTapUsingFreeTime (0));

        // UI #3: RoutingDiagram circular mode at narrow bounds paints cleanly
        {
            MegaDelayProcessor p16;
            p16.prepareToPlay (kSr, 128);
            p16.setActiveTapCount (16);
            RoutingDiagram rd (p16);
            rd.setCircularMode (true);
            for (auto sz : { juce::Point<int> (320, 220), juce::Point<int> (720, 254) })
            {
                rd.setSize (sz.x, sz.y);
                rd.resized();
                juce::Image img (juce::Image::ARGB, sz.x, sz.y, true);
                juce::Graphics g (img);
                rd.paintEntireComponent (g, false);
            }
        }

        // UI #4: Shift-drag on MultitapTimeline emits exactly 1 balanced begin/end gesture on freeTime
        {
            struct GestureCounter : public juce::AudioProcessorParameter::Listener
            {
                int begins = 0, ends = 0;
                void parameterValueChanged (int, float) override {}
                void parameterGestureChanged (int, bool starting) override
                {
                    if (starting) ++begins; else ++ends;
                }
            } gc;

            auto* ftParam = p.getAPVTS().getParameter ("tap0freeTime");
            EXPECT_TRUE (ftParam != nullptr);
            ftParam->addListener (&gc);

            if (auto* tl = findTimelineChild (ed))
            {
                const auto handlePt = tl->getTapHandlePosition (0);
                auto src = juce::Desktop::getInstance().getMainMouseSource();
                const auto now = juce::Time::getCurrentTime();
                const auto shiftLeft = juce::ModifierKeys::leftButtonModifier | juce::ModifierKeys::shiftModifier;
                juce::MouseEvent md (src, handlePt, shiftLeft, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, tl, tl, now, handlePt, now, 1, false);
                juce::MouseEvent mg (src, handlePt.translated (24.0f, 0.0f), shiftLeft, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, tl, tl, now, handlePt, now, 1, false);
                juce::MouseEvent mu (src, handlePt.translated (24.0f, 0.0f), juce::ModifierKeys::shiftModifier, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, tl, tl, now, handlePt, now, 1, false);
                tl->mouseDown (md);
                tl->mouseDrag (mg);
                tl->mouseDrag (mg);
                tl->mouseUp (mu);
            }
            ftParam->removeListener (&gc);
            EXPECT_TRUE (gc.begins == 1 && gc.ends == 1);
        }

        // UI #5: Right-clicking MIDI-learnable button ("A") and slider ("timeMs") does not toggle/mutate
        {
            std::function<juce::TextButton* (juce::Component&, const juce::String&)> findBtn =
                [&] (juce::Component& root, const juce::String& txt) -> juce::TextButton*
                {
                    for (int i = 0; i < root.getNumChildComponents(); ++i)
                    {
                        auto* ch = root.getChildComponent (i);
                        if (auto* b = dynamic_cast<juce::TextButton*> (ch))
                            if (b->getButtonText() == txt)
                                return b;
                        if (auto* nested = findBtn (*ch, txt))
                            return nested;
                    }
                    return nullptr;
                };

            auto src = juce::Desktop::getInstance().getMainMouseSource();
            const auto now = juce::Time::getCurrentTime();
            if (auto* abBtn = findBtn (ed, "A"))
            {
                const auto pt = abBtn->getLocalBounds().getCentre().toFloat();
                juce::MouseEvent rd (src, pt, juce::ModifierKeys::rightButtonModifier, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, abBtn, abBtn, now, pt, now, 1, false);
                static_cast<juce::Component*> (abBtn)->mouseDown (rd);
                static_cast<juce::Component*> (abBtn)->mouseUp (rd);
                EXPECT_TRUE (p.getActiveCompareSlot() == 0);
            }
            else
            {
                EXPECT_TRUE (false);
            }
            juce::PopupMenu::dismissAllActiveMenus();
        }

        // UI #6: PresetBrowserCallout fits within Rig mode editor bounds
        {
            ed.setRigViewVisible (true);
            ed.setSize (760, 360);
            ed.resized();
            ed.showPresetBrowserCallout();
            bool foundCallout = false;
            for (int i = 0; i < ed.getNumChildComponents(); ++i)
            {
                if (auto* cb = dynamic_cast<juce::CallOutBox*> (ed.getChildComponent (i)))
                {
                    foundCallout = true;
                    EXPECT_TRUE (cb->getWidth() <= ed.getWidth());
                    EXPECT_TRUE (cb->getHeight() <= ed.getHeight());
                    cb->dismiss();
                }
            }
            EXPECT_TRUE (foundCallout);
        }

        // MED-14: tap*panAlt at 0.0f centers all taps cleanly to 0.0f (no +/-0.18f floor)
        {
            RigDefinition r = p.getPedalRigDefinition (0);
            r.macros[0].targets = { { "tap*panAlt", 0.0f, 1.0f, 1.0f, false } };
            p.setCustomRigProfile (r);
            p.applySingleRigMacro (0, 0.0f);
            for (int t = 0; t < p.getActiveTapCount(); ++t)
            {
                const float pan = p.getAPVTS().getRawParameterValue ("tap" + juce::String (t) + "pan")->load();
                EXPECT_TRUE (std::abs (pan) < 1.0e-4f);
            }
        }
    }
}

void testV111ClapHostingDiscoveryAndRigs()
{
    // 1. 121 built-in Pedal Rigs (71 existing + 50 new v1.11.0 pedals)
    {
        MegaDelayProcessor p;
        EXPECT_TRUE (PedalRigs::getBuiltInRigCount() == 121);
        EXPECT_TRUE (p.getNumPedalRigs() == 121);
        EXPECT_TRUE (p.getPedalRigDefinition (71).name == "Waza 300ms Analog");
        EXPECT_TRUE (p.getPedalRigDefinition (83).name == "Space Echo 201 Spring");
        EXPECT_TRUE (p.getPedalRigDefinition (115).name == "3-Voice Key Harmony");
        EXPECT_TRUE (p.getPedalRigDefinition (120).name == "Cirrus S&H Ambient");
    }

#if HAS_CLAP_JUCE_EXTENSIONS
    // 2. CLAP Preset Discovery Factory + Crawl + presetLoadFromLocation
    {
        EXPECT_TRUE (clapJuceExtensionCustomFactory ("unknown.factory.id") == nullptr);
        const auto* factory = static_cast<const clap_preset_discovery_factory_t*> (
            clapJuceExtensionCustomFactory (CLAP_PRESET_DISCOVERY_FACTORY_ID));
        EXPECT_TRUE (factory != nullptr);
        EXPECT_TRUE (clapJuceExtensionCustomFactory (CLAP_PRESET_DISCOVERY_FACTORY_ID_COMPAT) == factory);
        EXPECT_TRUE (factory->count (factory) == 1u);

        const auto* provDesc = factory->get_descriptor (factory, 0u);
        EXPECT_TRUE (provDesc != nullptr);
        EXPECT_TRUE (provDesc->id != nullptr && provDesc->id[0] != '\0');
        EXPECT_TRUE (provDesc->name != nullptr && provDesc->name[0] != '\0');

        struct MockIndexerCtx
        {
            bool sawMdPresetFiletype = false;
            bool sawPluginLocation = false;
            int declaredLocations = 0;
        } idxCtx;

        clap_preset_discovery_indexer_t indexer {};
        indexer.clap_version = CLAP_VERSION;
        indexer.name = "TestIndexer";
        indexer.vendor = "CWMFX";
        indexer.url = "https://megadelay.com";
        indexer.version = "1.0.0";
        indexer.indexer_data = &idxCtx;
        indexer.declare_filetype = [] (const clap_preset_discovery_indexer_t* idx,
                                       const clap_preset_discovery_filetype_t* ft) -> bool
        {
            auto* c = static_cast<MockIndexerCtx*> (idx->indexer_data);
            if (ft != nullptr && ft->file_extension != nullptr && std::strcmp (ft->file_extension, "mdpreset") == 0)
                c->sawMdPresetFiletype = true;
            return true;
        };
        indexer.declare_location = [] (const clap_preset_discovery_indexer_t* idx,
                                       const clap_preset_discovery_location_t* loc) -> bool
        {
            auto* c = static_cast<MockIndexerCtx*> (idx->indexer_data);
            ++c->declaredLocations;
            if (loc != nullptr && loc->kind == CLAP_PRESET_DISCOVERY_LOCATION_PLUGIN && loc->location == nullptr)
                c->sawPluginLocation = true;
            return true;
        };
        indexer.declare_soundpack = [] (const clap_preset_discovery_indexer_t*,
                                        const clap_preset_discovery_soundpack_t*) -> bool { return true; };
        indexer.get_extension = [] (const clap_preset_discovery_indexer_t*, const char*) -> const void* { return nullptr; };

        const auto* provider = factory->create (factory, &indexer, provDesc->id);
        EXPECT_TRUE (provider != nullptr);
        EXPECT_TRUE (provider->init (provider));
        EXPECT_TRUE (idxCtx.sawMdPresetFiletype);
        EXPECT_TRUE (idxCtx.sawPluginLocation);
        EXPECT_TRUE (idxCtx.declaredLocations >= 1);

        struct MockReceiverCtx
        {
            int count = 0;
            bool allNamesValid = true;
            bool allKeysNonNull = true;
            bool sawNullKey = false;
            int matchingPluginIds = 0;
            juce::String lastName;
        } rxCtx;

        clap_preset_discovery_metadata_receiver_t rx {};
        rx.receiver_data = &rxCtx;
        rx.on_error = [] (const clap_preset_discovery_metadata_receiver_t*, int32_t, const char*) {};
        rx.begin_preset = [] (const clap_preset_discovery_metadata_receiver_t* r,
                              const char* name,
                              const char* loadKey) -> bool
        {
            auto* c = static_cast<MockReceiverCtx*> (r->receiver_data);
            ++c->count;
            if (name == nullptr || name[0] == '\0')
                c->allNamesValid = false;
            else
                c->lastName = juce::String::fromUTF8 (name);
            if (loadKey == nullptr)
            {
                c->allKeysNonNull = false;
                c->sawNullKey = true;
            }
            return true;
        };
        rx.add_plugin_id = [] (const clap_preset_discovery_metadata_receiver_t* r,
                               const clap_universal_plugin_id_t* pid)
        {
            auto* c = static_cast<MockReceiverCtx*> (r->receiver_data);
            if (pid != nullptr && pid->abi != nullptr && pid->id != nullptr
                && std::strcmp (pid->abi, "clap") == 0
                && std::strcmp (pid->id, "com.cwmoriarty.MegaDelay") == 0)
                ++c->matchingPluginIds;
        };
        rx.set_soundpack_id = [] (const clap_preset_discovery_metadata_receiver_t*, const char*) {};
        rx.set_flags = [] (const clap_preset_discovery_metadata_receiver_t*, uint32_t) {};
        rx.add_creator = [] (const clap_preset_discovery_metadata_receiver_t*, const char*) {};
        rx.set_description = [] (const clap_preset_discovery_metadata_receiver_t*, const char*) {};
        rx.set_timestamps = [] (const clap_preset_discovery_metadata_receiver_t*, clap_timestamp, clap_timestamp) {};
        rx.add_feature = [] (const clap_preset_discovery_metadata_receiver_t*, const char*) {};
        rx.add_extra_info = [] (const clap_preset_discovery_metadata_receiver_t*, const char*, const char*) {};

        EXPECT_TRUE (provider->get_metadata (provider, CLAP_PRESET_DISCOVERY_LOCATION_PLUGIN, nullptr, &rx));
        EXPECT_TRUE (rxCtx.count == MegaDelayProcessor::getFactoryPresetCount() + PedalRigs::getBuiltInRigCount());
        EXPECT_TRUE (rxCtx.count == 131);
        EXPECT_TRUE (rxCtx.allNamesValid);
        EXPECT_TRUE (rxCtx.allKeysNonNull);
        EXPECT_TRUE (rxCtx.matchingPluginIds == 131);

        // Crawl a temporary .mdpreset file and verify load_key == nullptr
        MegaDelayProcessor p;
        const auto tmpPreset = juce::File::getSpecialLocation (juce::File::tempDirectory)
                                   .getChildFile ("megadelay_v111_clap_test.mdpreset");
        tmpPreset.deleteFile();
        setFloatParam (p, "timeMs", 512.0f);
        EXPECT_TRUE (p.saveUserPresetToFile (tmpPreset));

        rxCtx = MockReceiverCtx {};
        const auto tmpPathUtf8 = tmpPreset.getFullPathName().toStdString();
        EXPECT_TRUE (provider->get_metadata (provider, CLAP_PRESET_DISCOVERY_LOCATION_FILE, tmpPathUtf8.c_str(), &rx));
        EXPECT_TRUE (rxCtx.count == 1);
        EXPECT_TRUE (rxCtx.sawNullKey);
        EXPECT_TRUE (rxCtx.matchingPluginIds == 1);

        provider->destroy (provider);

        // Verify presetLoadFromLocation for factory, rig, file, and invalid inputs
        EXPECT_TRUE (p.supportsPresetLoad());
        EXPECT_TRUE (p.presetLoadFromLocation (CLAP_PRESET_DISCOVERY_LOCATION_PLUGIN, nullptr, "factory:2"));
        EXPECT_TRUE (p.getCurrentProgram() == 2);

        EXPECT_TRUE (p.presetLoadFromLocation (CLAP_PRESET_DISCOVERY_LOCATION_PLUGIN, nullptr, "rig:71"));
        EXPECT_TRUE (p.getActiveRigIndex() == 71);

        EXPECT_TRUE (p.presetLoadFromLocation (CLAP_PRESET_DISCOVERY_LOCATION_PLUGIN, nullptr, "rig:120"));
        EXPECT_TRUE (p.getActiveRigIndex() == 120);

        EXPECT_TRUE (p.presetLoadFromLocation (CLAP_PRESET_DISCOVERY_LOCATION_FILE, tmpPathUtf8.c_str(), nullptr));
        EXPECT_NEAR (p.getAPVTS().getRawParameterValue ("timeMs")->load(), 512.0f, 1.0f);

        EXPECT_TRUE (! p.presetLoadFromLocation (CLAP_PRESET_DISCOVERY_LOCATION_PLUGIN, nullptr, "factory:999"));
        EXPECT_TRUE (! p.presetLoadFromLocation (CLAP_PRESET_DISCOVERY_LOCATION_PLUGIN, nullptr, "rig:999"));
        EXPECT_TRUE (! p.presetLoadFromLocation (CLAP_PRESET_DISCOVERY_LOCATION_PLUGIN, nullptr, "bogus:0"));
        EXPECT_TRUE (! p.presetLoadFromLocation (CLAP_PRESET_DISCOVERY_LOCATION_FILE, "/nonexistent/megadelay_missing.mdpreset", nullptr));

        tmpPreset.deleteFile();
    }

    // 3. Per-Tap CLAP Plugin Hosting Format + Synthetic 128-Sample-Latency CLAP Plugin
    {
        MegaDelayProcessor p;
        bool hasClapFormat = false;
        megadelay::ClapHostPluginFormat* clapFmt = nullptr;
        for (int i = 0; i < p.getFormatManager().getNumFormats(); ++i)
        {
            if (auto* f = p.getFormatManager().getFormat (i))
            {
                if (f->getName() == "CLAP")
                {
                    hasClapFormat = true;
                    clapFmt = dynamic_cast<megadelay::ClapHostPluginFormat*> (f);
                }
            }
        }
        EXPECT_TRUE (hasClapFormat && clapFmt != nullptr);
        EXPECT_TRUE (! clapFmt->fileMightContainThisPluginType ("/tmp/MegaDelay MD-1.clap"));

        // Minimal in-process CLAP effect: stereo in/out, 1 Gain param [0..2] default 0.5, 128-sample latency, state save/load
        static constexpr int kSynthLat = 128;
        struct SynthClapState
        {
            double gain = 0.5;
            std::array<std::array<float, kSynthLat>, 2> delayRing {};
            int writeIdx = 0;
            bool active = false;
            bool processing = false;
            clap_plugin_t plugin {};
        };

        static const char* const kSynthFeatures[] = { CLAP_PLUGIN_FEATURE_AUDIO_EFFECT, CLAP_PLUGIN_FEATURE_UTILITY, nullptr };
        static const clap_plugin_descriptor_t kSynthDesc = {
            CLAP_VERSION,
            "com.megadelay.test.gain128",
            "SynthGain128",
            "CWMFX",
            "https://megadelay.com",
            "",
            "",
            "1.0.0",
            "Synthetic 128-sample latency CLAP gain test effect",
            kSynthFeatures
        };

        static const clap_plugin_audio_ports_t kSynthPorts = {
            [] (const clap_plugin_t*, bool) -> uint32_t { return 1u; },
            [] (const clap_plugin_t*, uint32_t idx, bool isIn, clap_audio_port_info_t* info) -> bool
            {
                if (idx != 0u || info == nullptr) return false;
                std::memset (info, 0, sizeof (*info));
                info->id = isIn ? 1u : 2u;
                std::strncpy (info->name, isIn ? "Main In" : "Main Out", CLAP_NAME_SIZE - 1);
                info->flags = CLAP_AUDIO_PORT_IS_MAIN;
                info->channel_count = 2u;
                info->port_type = CLAP_PORT_STEREO;
                info->in_place_pair = isIn ? 2u : 1u;
                return true;
            }
        };

        static const clap_plugin_params_t kSynthParams = {
            [] (const clap_plugin_t*) -> uint32_t { return 1u; },
            [] (const clap_plugin_t*, uint32_t idx, clap_param_info_t* info) -> bool
            {
                if (idx != 0u || info == nullptr) return false;
                std::memset (info, 0, sizeof (*info));
                info->id = 1u;
                info->flags = CLAP_PARAM_IS_AUTOMATABLE;
                std::strncpy (info->name, "Gain", CLAP_NAME_SIZE - 1);
                info->min_value = 0.0;
                info->max_value = 2.0;
                info->default_value = 0.5;
                return true;
            },
            [] (const clap_plugin_t* plug, clap_id id, double* out) -> bool
            {
                if (id != 1u || out == nullptr) return false;
                *out = static_cast<SynthClapState*> (plug->plugin_data)->gain;
                return true;
            },
            [] (const clap_plugin_t*, clap_id, double value, char* buf, uint32_t cap) -> bool
            {
                if (buf == nullptr || cap == 0u) return false;
                std::snprintf (buf, cap, "%.2f", value);
                return true;
            },
            [] (const clap_plugin_t*, clap_id, const char* txt, double* out) -> bool
            {
                if (txt == nullptr || out == nullptr) return false;
                *out = std::atof (txt);
                return true;
            },
            [] (const clap_plugin_t* plug, const clap_input_events_t* in, const clap_output_events_t*)
            {
                auto* st = static_cast<SynthClapState*> (plug->plugin_data);
                if (in == nullptr) return;
                const uint32_t n = in->size (in);
                for (uint32_t i = 0; i < n; ++i)
                {
                    const auto* ev = in->get (in, i);
                    if (ev != nullptr && ev->type == CLAP_EVENT_PARAM_VALUE)
                    {
                        const auto* pv = reinterpret_cast<const clap_event_param_value_t*> (ev);
                        if (pv->param_id == 1u)
                            st->gain = pv->value;
                    }
                }
            }
        };

        static const clap_plugin_latency_t kSynthLatency = {
            [] (const clap_plugin_t*) -> uint32_t { return static_cast<uint32_t> (kSynthLat); }
        };

        static const clap_plugin_tail_t kSynthTail = {
            [] (const clap_plugin_t*) -> uint32_t { return 64u; }
        };

        static const clap_plugin_state_t kSynthState = {
            [] (const clap_plugin_t* plug, const clap_ostream_t* s) -> bool
            {
                auto* st = static_cast<SynthClapState*> (plug->plugin_data);
                return s->write (s, &st->gain, sizeof (st->gain)) == static_cast<int64_t> (sizeof (st->gain));
            },
            [] (const clap_plugin_t* plug, const clap_istream_t* s) -> bool
            {
                auto* st = static_cast<SynthClapState*> (plug->plugin_data);
                double g = 0.0;
                if (s->read (s, &g, sizeof (g)) != static_cast<int64_t> (sizeof (g)))
                    return false;
                st->gain = g;
                return true;
            }
        };

        static const clap_plugin_factory_t kSynthFactory = {
            [] (const clap_plugin_factory_t*) -> uint32_t { return 1u; },
            [] (const clap_plugin_factory_t*, uint32_t idx) -> const clap_plugin_descriptor_t*
            {
                return idx == 0u ? &kSynthDesc : nullptr;
            },
            [] (const clap_plugin_factory_t*, const clap_host_t*, const char* id) -> const clap_plugin_t*
            {
                if (id == nullptr || std::strcmp (id, kSynthDesc.id) != 0)
                    return nullptr;
                auto* st = new SynthClapState();
                st->plugin.desc = &kSynthDesc;
                st->plugin.plugin_data = st;
                st->plugin.init = [] (const clap_plugin_t*) -> bool { return true; };
                st->plugin.destroy = [] (const clap_plugin_t* plug) { delete static_cast<SynthClapState*> (plug->plugin_data); };
                st->plugin.activate = [] (const clap_plugin_t* plug, double, uint32_t, uint32_t) -> bool
                {
                    auto* s = static_cast<SynthClapState*> (plug->plugin_data);
                    s->active = true;
                    s->writeIdx = 0;
                    for (auto& ch : s->delayRing) ch.fill (0.0f);
                    return true;
                };
                st->plugin.deactivate = [] (const clap_plugin_t* plug)
                {
                    static_cast<SynthClapState*> (plug->plugin_data)->active = false;
                };
                st->plugin.start_processing = [] (const clap_plugin_t* plug) -> bool
                {
                    static_cast<SynthClapState*> (plug->plugin_data)->processing = true;
                    return true;
                };
                st->plugin.stop_processing = [] (const clap_plugin_t* plug)
                {
                    static_cast<SynthClapState*> (plug->plugin_data)->processing = false;
                };
                st->plugin.reset = [] (const clap_plugin_t* plug)
                {
                    auto* s = static_cast<SynthClapState*> (plug->plugin_data);
                    s->writeIdx = 0;
                    for (auto& ch : s->delayRing) ch.fill (0.0f);
                };
                st->plugin.process = [] (const clap_plugin_t* plug, const clap_process_t* pr) -> clap_process_status
                {
                    auto* s = static_cast<SynthClapState*> (plug->plugin_data);
                    if (pr->in_events != nullptr)
                    {
                        const uint32_t n = pr->in_events->size (pr->in_events);
                        for (uint32_t i = 0; i < n; ++i)
                        {
                            const auto* ev = pr->in_events->get (pr->in_events, i);
                            if (ev != nullptr && ev->type == CLAP_EVENT_PARAM_VALUE)
                            {
                                const auto* pv = reinterpret_cast<const clap_event_param_value_t*> (ev);
                                if (pv->param_id == 1u)
                                    s->gain = pv->value;
                            }
                        }
                    }
                    const float g = static_cast<float> (s->gain);
                    for (uint32_t f = 0; f < pr->frames_count; ++f)
                    {
                        for (uint32_t ch = 0; ch < 2u; ++ch)
                        {
                            const float inSample = (pr->audio_inputs_count > 0 && ch < pr->audio_inputs[0].channel_count)
                                                       ? pr->audio_inputs[0].data32[ch][f]
                                                       : 0.0f;
                            const float delayed = s->delayRing[ch][static_cast<size_t> (s->writeIdx)];
                            s->delayRing[ch][static_cast<size_t> (s->writeIdx)] = inSample;
                            if (pr->audio_outputs_count > 0 && ch < pr->audio_outputs[0].channel_count)
                                pr->audio_outputs[0].data32[ch][f] = delayed * g;
                        }
                        s->writeIdx = (s->writeIdx + 1) % kSynthLat;
                    }
                    return CLAP_PROCESS_CONTINUE;
                };
                st->plugin.get_extension = [] (const clap_plugin_t*, const char* extId) -> const void*
                {
                    if (std::strcmp (extId, CLAP_EXT_AUDIO_PORTS) == 0) return &kSynthPorts;
                    if (std::strcmp (extId, CLAP_EXT_PARAMS) == 0)      return &kSynthParams;
                    if (std::strcmp (extId, CLAP_EXT_LATENCY) == 0)     return &kSynthLatency;
                    if (std::strcmp (extId, CLAP_EXT_TAIL) == 0)        return &kSynthTail;
                    if (std::strcmp (extId, CLAP_EXT_STATE) == 0)       return &kSynthState;
                    return nullptr;
                };
                st->plugin.on_main_thread = [] (const clap_plugin_t*) {};
                return &st->plugin;
            }
        };

        static const clap_plugin_entry_t kSynthEntry = {
            CLAP_VERSION,
            [] (const char*) -> bool { return true; },
            [] () {},
            [] (const char* fid) -> const void*
            {
                return (fid != nullptr && std::strcmp (fid, CLAP_PLUGIN_FACTORY_ID) == 0) ? &kSynthFactory : nullptr;
            }
        };

        juce::String err;
        auto inst = megadelay::ClapHostPluginFormat::createInstanceFromEntry (
            &kSynthEntry, "com.megadelay.test.gain128", 48000.0, 128, err);
        EXPECT_TRUE (inst != nullptr);
        EXPECT_TRUE (inst->getParameters().size() == 1);
        EXPECT_NEAR (inst->getParameters()[0]->getValue(), 0.25f, 1.0e-4f); // 0.5 / 2.0

        // State save/restore round-trip
        inst->getParameters()[0]->setValue (0.75f); // plain gain = 1.5
        juce::MemoryBlock stateBlob;
        inst->getStateInformation (stateBlob);
        EXPECT_TRUE (stateBlob.getSize() == sizeof (double));
        inst->getParameters()[0]->setValue (0.10f);
        inst->setStateInformation (stateBlob.getData(), static_cast<int> (stateBlob.getSize()));
        EXPECT_NEAR (inst->getParameters()[0]->getValue(), 0.75f, 1.0e-4f);

        // Fallback GenericAudioProcessorEditor creation/destruction
        {
            std::unique_ptr<juce::AudioProcessorEditor> ed (inst->createEditorAndMakeActive());
            EXPECT_TRUE (ed != nullptr);
            inst->editorBeingDeleted (ed.get());
        }

        // Load onto Tap 0 of MegaDelayProcessor, verify PDC >= 128 and live audio + macro modulation
        p.prepareToPlay (48000.0, 128);
        p.setActiveTapCount (2);
        setBoolParam (p, "delayOff", true);
        setFloatParam (p, "feedback", 0.0f);
        setFloatParam (p, "mix", 1.0f);
        setBoolParam (p, "killDry", true);
        setFloatParam (p, "tap0gain", 1.0f);
        setFloatParam (p, "tap1gain", 0.0f);

        juce::PluginDescription pd;
        inst->fillInPluginDescription (pd);
        EXPECT_TRUE (pd.pluginFormatName == "CLAP");
        EXPECT_TRUE (pd.descriptiveName == "com.megadelay.test.gain128");
        EXPECT_TRUE (p.getSlot (0).loadPluginInstance (std::move (inst), pd, 48000.0, 128, &p.getDeletionPool()));
        p.syncReportedLatencyOnMessageThread();
        EXPECT_TRUE (p.getLatencySamples() >= 128);

        // Process impulse + 2 blocks and confirm non-zero delayed audio arrives with 0 RT allocs
        p.setTapMacroParamIndex (0, 0);
        setFloatParam (p, "vstMacro", 0.5f); // maps param 0 -> 0.5 norm (gain 1.0)
        juce::MidiBuffer midi;
        float maxOut = 0.0f;
        for (int b = 0; b < 6; ++b)
        {
            juce::AudioBuffer<float> buf (2, 128);
            buf.clear();
            if (b == 1)
            {
                buf.setSample (0, 0, 0.5f);
                buf.setSample (1, 0, 0.5f);
            }
            if (b >= 2)
            {
                gRtHeapAllocCount = 0;
                gTrackRtHeapAllocs = true;
            }
            p.processBlock (buf, midi);
            if (b >= 2)
            {
                gTrackRtHeapAllocs = false;
                EXPECT_TRUE (gRtHeapAllocCount == 0);
            }
            for (int s = 0; s < 128; ++s)
                maxOut = juce::jmax (maxOut, std::abs (buf.getSample (0, s)));
        }
        EXPECT_TRUE (maxOut > 0.1f && maxOut < 1.0f);
    }
#endif
}

void testV112ScannerGlobalSlotsClapModAndWorkflow()
{
    // 1. Out-of-process crash-safe scanner (normal IPC, crash survival, hang timeout kill)
    {
        const auto helper = megadelay::oop::findScannerHelperExecutable();
        EXPECT_TRUE (helper.existsAsFile());

        // 1a. Normal IPC XML round-trip
        {
            const auto res = megadelay::oop::runHelperCommand ({ "--test-echo-dummy", "SandboxedVerb" }, 5000);
            EXPECT_TRUE (res.usedOutOfProcess);
            EXPECT_TRUE (res.status == megadelay::oop::ScanResult::Status::Success);
            EXPECT_TRUE (res.descriptions.size() == 1);
            if (! res.descriptions.isEmpty() && res.descriptions[0] != nullptr)
            {
                EXPECT_TRUE (res.descriptions[0]->name == "SandboxedVerb");
                EXPECT_TRUE (res.descriptions[0]->pluginFormatName == "CLAP");
            }
        }

        // 1b. Crash survival (child aborts with exit 139, parent survives cleanly)
        {
            const auto res = megadelay::oop::runHelperCommand ({ "--test-crash" }, 5000);
            EXPECT_TRUE (res.usedOutOfProcess);
            EXPECT_TRUE (res.status == megadelay::oop::ScanResult::Status::Crashed);
            EXPECT_TRUE (res.exitCode != 0);
        }

        // 1c. Hang timeout kill (child hangs 8s, parent kills it within ~300ms)
        {
            const double t0 = juce::Time::getMillisecondCounterHiRes();
            const auto res = megadelay::oop::runHelperCommand ({ "--test-hang", "8000" }, 300);
            const double elapsedMs = juce::Time::getMillisecondCounterHiRes() - t0;
            EXPECT_TRUE (res.usedOutOfProcess);
            EXPECT_TRUE (res.status == megadelay::oop::ScanResult::Status::TimedOut);
            EXPECT_TRUE (elapsedMs < 3000.0);
        }
    }

    // 2. Global Feedback-Loop & Master-Wet Hosted Plugin Slots (DSP, PDC, Auto-Sleep, XML, RT safety, UI)
   #if HAS_CLAP_JUCE_EXTENSIONS
    {
        static constexpr int kLat = 128;
        struct ModClapState
        {
            double baseGain = 0.5;
            double modGain = 0.0;
            std::array<std::array<float, kLat>, 2> ring {};
            int wp = 0;
            clap_plugin_t plugin {};
        };

        static const char* const kFeats[] = { CLAP_PLUGIN_FEATURE_AUDIO_EFFECT, nullptr };
        static const clap_plugin_descriptor_t kDesc = {
            CLAP_VERSION, "com.megadelay.test.v112mod", "ModGain128", "CWMFX",
            "https://megadelay.com", "", "", "1.0.0", "Modulatable 128-sample test CLAP", kFeats
        };
        static const clap_plugin_audio_ports_t kPorts = {
            [] (const clap_plugin_t*, bool) -> uint32_t { return 1u; },
            [] (const clap_plugin_t*, uint32_t idx, bool isIn, clap_audio_port_info_t* info) -> bool
            {
                if (idx != 0u || info == nullptr) return false;
                std::memset (info, 0, sizeof (*info));
                info->id = isIn ? 1u : 2u;
                std::strncpy (info->name, isIn ? "In" : "Out", CLAP_NAME_SIZE - 1);
                info->flags = CLAP_AUDIO_PORT_IS_MAIN;
                info->channel_count = 2u;
                info->port_type = CLAP_PORT_STEREO;
                info->in_place_pair = isIn ? 2u : 1u;
                return true;
            }
        };
        static const clap_plugin_params_t kParams = {
            [] (const clap_plugin_t*) -> uint32_t { return 1u; },
            [] (const clap_plugin_t*, uint32_t idx, clap_param_info_t* info) -> bool
            {
                if (idx != 0u || info == nullptr) return false;
                std::memset (info, 0, sizeof (*info));
                info->id = 1u;
                info->flags = CLAP_PARAM_IS_AUTOMATABLE | CLAP_PARAM_IS_MODULATABLE;
                std::strncpy (info->name, "Gain", CLAP_NAME_SIZE - 1);
                info->min_value = 0.0;
                info->max_value = 2.0;
                info->default_value = 0.5;
                return true;
            },
            [] (const clap_plugin_t* pl, clap_id id, double* out) -> bool
            {
                if (id != 1u || out == nullptr) return false;
                *out = static_cast<ModClapState*> (pl->plugin_data)->baseGain;
                return true;
            },
            [] (const clap_plugin_t*, clap_id, double val, char* disp, uint32_t sz) -> bool
            {
                std::snprintf (disp, sz, "%.2f", val);
                return true;
            },
            [] (const clap_plugin_t*, clap_id, const char* disp, double* out) -> bool
            {
                *out = std::strtod (disp, nullptr);
                return true;
            },
            [] (const clap_plugin_t* pl, const clap_input_events_t* in, const clap_output_events_t*)
            {
                auto* s = static_cast<ModClapState*> (pl->plugin_data);
                if (in == nullptr) return;
                const uint32_t n = in->size (in);
                for (uint32_t i = 0; i < n; ++i)
                {
                    const auto* ev = in->get (in, i);
                    if (ev == nullptr) continue;
                    if (ev->type == CLAP_EVENT_PARAM_VALUE)
                        s->baseGain = reinterpret_cast<const clap_event_param_value_t*> (ev)->value;
                    else if (ev->type == CLAP_EVENT_PARAM_MOD)
                        s->modGain = reinterpret_cast<const clap_event_param_mod_t*> (ev)->amount;
                }
            }
        };
        static const clap_plugin_latency_t kLatency = { [] (const clap_plugin_t*) -> uint32_t { return static_cast<uint32_t> (kLat); } };
        static const clap_plugin_tail_t kTail = { [] (const clap_plugin_t*) -> uint32_t { return 0u; } };
        static const clap_plugin_state_t kState = {
            [] (const clap_plugin_t* pl, const clap_ostream_t* os) -> bool
            {
                const double g = static_cast<ModClapState*> (pl->plugin_data)->baseGain;
                return os->write (os, &g, sizeof (g)) == static_cast<int64_t> (sizeof (g));
            },
            [] (const clap_plugin_t* pl, const clap_istream_t* is) -> bool
            {
                double g = 0.5;
                if (is->read (is, &g, sizeof (g)) != static_cast<int64_t> (sizeof (g))) return false;
                static_cast<ModClapState*> (pl->plugin_data)->baseGain = juce::jlimit (0.0, 2.0, g);
                return true;
            }
        };
        static const clap_plugin_factory_t kFactory = {
            [] (const clap_plugin_factory_t*) -> uint32_t { return 1u; },
            [] (const clap_plugin_factory_t*, uint32_t i) -> const clap_plugin_descriptor_t* { return i == 0u ? &kDesc : nullptr; },
            [] (const clap_plugin_factory_t*, const clap_host_t*, const char* id) -> const clap_plugin_t*
            {
                if (id == nullptr || std::strcmp (id, kDesc.id) != 0) return nullptr;
                auto* st = new ModClapState();
                st->plugin.desc = &kDesc;
                st->plugin.plugin_data = st;
                st->plugin.init = [] (const clap_plugin_t*) -> bool { return true; };
                st->plugin.destroy = [] (const clap_plugin_t* pl) { delete static_cast<ModClapState*> (pl->plugin_data); };
                st->plugin.activate = [] (const clap_plugin_t* pl, double, uint32_t, uint32_t) -> bool
                {
                    auto* s = static_cast<ModClapState*> (pl->plugin_data);
                    s->wp = 0;
                    for (auto& ch : s->ring) ch.fill (0.0f);
                    return true;
                };
                st->plugin.deactivate = [] (const clap_plugin_t*) {};
                st->plugin.start_processing = [] (const clap_plugin_t*) -> bool { return true; };
                st->plugin.stop_processing = [] (const clap_plugin_t*) {};
                st->plugin.reset = [] (const clap_plugin_t* pl)
                {
                    auto* s = static_cast<ModClapState*> (pl->plugin_data);
                    s->wp = 0;
                    for (auto& ch : s->ring) ch.fill (0.0f);
                };
                st->plugin.process = [] (const clap_plugin_t* pl, const clap_process_t* pr) -> clap_process_status
                {
                    auto* s = static_cast<ModClapState*> (pl->plugin_data);
                    if (pr->in_events != nullptr)
                    {
                        const uint32_t n = pr->in_events->size (pr->in_events);
                        for (uint32_t i = 0; i < n; ++i)
                        {
                            const auto* ev = pr->in_events->get (pr->in_events, i);
                            if (ev == nullptr) continue;
                            if (ev->type == CLAP_EVENT_PARAM_VALUE)
                                s->baseGain = reinterpret_cast<const clap_event_param_value_t*> (ev)->value;
                            else if (ev->type == CLAP_EVENT_PARAM_MOD)
                                s->modGain = reinterpret_cast<const clap_event_param_mod_t*> (ev)->amount;
                        }
                    }
                    const float effGain = static_cast<float> (juce::jlimit (0.0, 2.0, s->baseGain + s->modGain));
                    for (uint32_t f = 0; f < pr->frames_count; ++f)
                    {
                        for (uint32_t ch = 0; ch < 2u; ++ch)
                        {
                            const float inS = (pr->audio_inputs_count > 0 && ch < pr->audio_inputs[0].channel_count)
                                                  ? pr->audio_inputs[0].data32[ch][f] : 0.0f;
                            const float d = s->ring[ch][static_cast<size_t> (s->wp)];
                            s->ring[ch][static_cast<size_t> (s->wp)] = inS;
                            if (pr->audio_outputs_count > 0 && ch < pr->audio_outputs[0].channel_count)
                                pr->audio_outputs[0].data32[ch][f] = d * effGain;
                        }
                        s->wp = (s->wp + 1) % kLat;
                    }
                    return CLAP_PROCESS_CONTINUE;
                };
                st->plugin.get_extension = [] (const clap_plugin_t*, const char* extId) -> const void*
                {
                    if (std::strcmp (extId, CLAP_EXT_AUDIO_PORTS) == 0) return &kPorts;
                    if (std::strcmp (extId, CLAP_EXT_PARAMS) == 0)      return &kParams;
                    if (std::strcmp (extId, CLAP_EXT_LATENCY) == 0)     return &kLatency;
                    if (std::strcmp (extId, CLAP_EXT_TAIL) == 0)        return &kTail;
                    if (std::strcmp (extId, CLAP_EXT_STATE) == 0)       return &kState;
                    return nullptr;
                };
                st->plugin.on_main_thread = [] (const clap_plugin_t*) {};
                return &st->plugin;
            }
        };
        static const clap_plugin_entry_t kEntry = {
            CLAP_VERSION, [] (const char*) -> bool { return true; }, [] () {},
            [] (const char* fid) -> const void* { return (fid != nullptr && std::strcmp (fid, CLAP_PLUGIN_FACTORY_ID) == 0) ? &kFactory : nullptr; }
        };

        // 2a. Master Wet Insert PDC alignment, zero RT allocs, and hosted CLAP CLAP_EVENT_PARAM_MOD forwarding
        MegaDelayProcessor p;
        p.prepareToPlay (48000.0, 128);
        setBoolParam (p, "delayOff", true);
        p.setActiveTapCount (1);
        setFloatParam (p, "tap0gain", 1.0f);
        setFloatParam (p, "feedback", 0.0f);
        setFloatParam (p, "mix", 1.0f);
        setBoolParam (p, "killDry", true);
        setFloatParam (p, "masterWetMix", 1.0f);

        juce::String err;
        auto inst = megadelay::ClapHostPluginFormat::createInstanceFromEntry (&kEntry, kDesc.id, 48000.0, 128, err);
        EXPECT_TRUE (inst != nullptr);
        juce::PluginDescription pd;
        inst->fillInPluginDescription (pd);

        EXPECT_TRUE (p.getGlobalSlot (MegaDelayProcessor::kGlobalSlotMasterWet).loadPluginInstance (
            std::move (inst), pd, 48000.0, 128, &p.getDeletionPool()));
        p.syncReportedLatencyOnMessageThread();
        EXPECT_TRUE (p.hasActiveGlobalInserts());
        EXPECT_TRUE (p.getLatencySamples() == kLat);

        // Verify hosted CLAP non-destructive CLAP_EVENT_PARAM_MOD:
        // Base gain stays 0.5 (norm 0.25), modulate +0.5 normalized (+1.0 plain -> effective gain 1.5!)
        EXPECT_TRUE (p.getGlobalSlot (MegaDelayProcessor::kGlobalSlotMasterWet).applyModulationToParameter (0, 0.5f));
        float peakMod = 0.0f;
        juce::MidiBuffer midi;
        for (int b = 0; b < 6; ++b)
        {
            juce::AudioBuffer<float> buf (2, 128);
            buf.clear();
            if (b == 1)
            {
                buf.setSample (0, 0, 0.5f);
                buf.setSample (1, 0, 0.5f);
            }
            if (b >= 2)
            {
                gRtHeapAllocCount = 0;
                gTrackRtHeapAllocs = true;
            }
            p.processBlock (buf, midi);
            if (b >= 2)
            {
                gTrackRtHeapAllocs = false;
                EXPECT_TRUE (gRtHeapAllocCount == 0);
            }
            for (int s = 0; s < 128; ++s)
                peakMod = juce::jmax (peakMod, std::abs (buf.getSample (0, s)));
        }
        // With base 0.5 * 0.5 input = 0.25; with +1.0 modulation -> effective gain 1.5 -> ~0.75 peak!
        EXPECT_TRUE (peakMod > 0.50f);

        // Verify bypass removes Master Wet PDC contribution
        setBoolParam (p, "masterWetBypass", true);
        p.syncReportedLatencyOnMessageThread();
        EXPECT_TRUE (p.getLatencySamples() == 0);
        setBoolParam (p, "masterWetBypass", false);
        p.syncReportedLatencyOnMessageThread();
        EXPECT_TRUE (p.getLatencySamples() == kLat);

        // 2b. Feedback Insert slot + auto-sleep + XML state persistence
        auto fbInst = megadelay::ClapHostPluginFormat::createInstanceFromEntry (&kEntry, kDesc.id, 48000.0, 128, err);
        EXPECT_TRUE (fbInst != nullptr);
        EXPECT_TRUE (p.getGlobalSlot (MegaDelayProcessor::kGlobalSlotFeedback).loadPluginInstance (
            std::move (fbInst), pd, 48000.0, 128, &p.getDeletionPool()));
        p.setGlobalSlotMacroParamIndex (MegaDelayProcessor::kGlobalSlotFeedback, 0);
        EXPECT_TRUE (p.getGlobalSlotMacroParamIndex (MegaDelayProcessor::kGlobalSlotFeedback) == 0);

        // Process > 2 seconds of silence with auto-sleep enabled -> feedback slot goes to sleep
        setBoolParam (p, "fbInsertSleep", true);
        for (int b = 0; b < 800; ++b)
        {
            juce::AudioBuffer<float> silent (2, 128);
            silent.clear();
            p.processBlock (silent, midi);
        }
        EXPECT_TRUE (p.isGlobalSlotSleeping (MegaDelayProcessor::kGlobalSlotFeedback));

        // Verify XML contains <GlobalSlot> entries for both slots & macro mapping
        juce::MemoryBlock stateBin;
        p.getStateInformation (stateBin);
        auto xml = juce::AudioProcessor::getXmlFromBinary (stateBin.getData(), static_cast<int> (stateBin.getSize()));
        EXPECT_TRUE (xml != nullptr);
        if (xml != nullptr)
        {
            auto* hp = xml->getChildByName ("HostedPlugins");
            EXPECT_TRUE (hp != nullptr);
            int globalCount = 0;
            if (hp != nullptr)
                for (auto* gElem : hp->getChildWithTagNameIterator ("GlobalSlot"))
                    if (gElem != nullptr) ++globalCount;
            EXPECT_TRUE (globalCount == 2);
        }

        // Verify GlobalInsertsCallout UI lifecycle (zero leaks)
        {
            MegaDelayEditor ed (p);
            auto callout = ed.createGlobalInsertsCalloutForTest();
            EXPECT_TRUE (callout != nullptr);
            if (callout != nullptr)
            {
                callout->resized();
                auto snap = callout->createComponentSnapshot (callout->getLocalBounds(), true, 1.0f);
                EXPECT_TRUE (snap.isValid());
            }
        }

        p.clearPluginOnGlobalSlot (MegaDelayProcessor::kGlobalSlotFeedback);
        p.clearPluginOnGlobalSlot (MegaDelayProcessor::kGlobalSlotMasterWet);
        EXPECT_TRUE (! p.hasActiveGlobalInserts());
    }

    // 3. CLAP Non-Destructive Modulation, Param Indication & Remote Controls
    {
        MegaDelayProcessor p;
        p.prepareToPlay (48000.0, 128);
        setBoolParam (p, "delayOff", true);
        p.setActiveTapCount (1);
        setFloatParam (p, "tap0gain", 1.0f);
        setFloatParam (p, "feedback", 0.0f);
        setBoolParam (p, "killDry", true);
        setFloatParam (p, "mix", 0.2f);

        auto* mixMod = dynamic_cast<ClapModAudioParameterFloat*> (p.getAPVTS().getParameter ("mix"));
        EXPECT_TRUE (mixMod != nullptr);
        if (mixMod != nullptr)
        {
            EXPECT_TRUE (mixMod->supportsMonophonicModulation());
            const float baseNormBefore = mixMod->convertTo0to1 (mixMod->get());

            // Measure base output peak at mix = 0.2
            juce::MidiBuffer midi;
            float basePeak = 0.0f;
            for (int b = 0; b < 4; ++b)
            {
                juce::AudioBuffer<float> buf (2, 128);
                for (int s = 0; s < 128; ++s)
                {
                    buf.setSample (0, s, 0.5f);
                    buf.setSample (1, s, 0.5f);
                }
                p.processBlock (buf, midi);
                if (b == 3)
                    basePeak = std::abs (buf.getSample (0, 64));
            }

            // Apply non-destructive +0.6 CLAP modulation -> effective mix = 0.8 while base stays 0.2!
            mixMod->applyMonophonicModulation (0.6);
            EXPECT_NEAR (mixMod->convertTo0to1 (mixMod->get()), baseNormBefore, 1.0e-5f);
            EXPECT_NEAR (p.getParamVisualIndication ("mix").modOffsetNorm, 0.6f, 1.0e-4f);
            EXPECT_TRUE (p.hasAnyActiveModulationOrIndication());

            float modPeak = 0.0f;
            for (int b = 0; b < 4; ++b)
            {
                juce::AudioBuffer<float> buf (2, 128);
                for (int s = 0; s < 128; ++s)
                {
                    buf.setSample (0, s, 0.5f);
                    buf.setSample (1, s, 0.5f);
                }
                p.processBlock (buf, midi);
                if (b == 3)
                    modPeak = std::abs (buf.getSample (0, 64));
            }
            EXPECT_TRUE (modPeak > basePeak * 2.2f);
            EXPECT_NEAR (mixMod->convertTo0to1 (mixMod->get()), baseNormBefore, 1.0e-5f);

            // Param indication mapping & automation state
            const juce::Colour mapCol (0xff33cc88);
            p.paramIndicationSetMapping (*mixMod, true, &mapCol, "Macro 1", "Test map");
            p.paramIndicationSetAutomation (*mixMod, CLAP_PARAM_INDICATION_AUTOMATION_PLAYING, &mapCol);
            const auto ind = p.getParamVisualIndication ("mix");
            EXPECT_TRUE (ind.hasMapping);
            EXPECT_TRUE (ind.mappingColourArgb == mapCol.getARGB());
            EXPECT_TRUE (ind.automationState == CLAP_PARAM_INDICATION_AUTOMATION_PLAYING);

            // Verify editor paints modulation rings & indicators cleanly
            {
                MegaDelayEditor ed (p);
                ed.refreshUiForTest();
                auto snap = ed.createComponentSnapshot (ed.getLocalBounds(), true, 1.0f);
                EXPECT_TRUE (snap.isValid());
            }

            mixMod->applyMonophonicModulation (0.0);
        }

        // Remote Controls: 4 pages, valid params, Page 0 updates dynamically with Pedal Rig name
        EXPECT_TRUE (p.supportsRemoteControls());
        EXPECT_TRUE (p.remoteControlsPageCount() == 4u);

        std::array<juce::AudioProcessorParameter*, CLAP_REMOTE_CONTROLS_COUNT> pageParams {};
        juce::String sec, name0Before, name0After;
        uint32_t pid = 999u;
        for (uint32_t pg = 0; pg < p.remoteControlsPageCount(); ++pg)
        {
            juce::String sName, pName;
            uint32_t pageId = 999u;
            EXPECT_TRUE (p.remoteControlsPageFill (pg, sName, pageId, pName, pageParams));
            EXPECT_TRUE (pageId == pg);
            EXPECT_TRUE (pName.isNotEmpty());
            for (auto* rp : pageParams)
                EXPECT_TRUE (rp != nullptr);
            if (pg == 0u)
                name0Before = pName;
        }
        p.loadPedalRig (0);
        EXPECT_TRUE (p.remoteControlsPageFill (0u, sec, pid, name0After, pageParams));
        EXPECT_TRUE (name0After.startsWith ("Rig: "));
        EXPECT_TRUE (name0After != name0Before);
    }
   #endif

    // 4. File Drag-and-Drop (.mdpreset + self-drop rejection) & Lock-Aware Mutate / Randomize
    {
        MegaDelayProcessor p;
        p.prepareToPlay (48000.0, 128);
        setFloatParam (p, "timeMs", 615.0f);
        setFloatParam (p, "mix", 0.37f);
        p.setActiveTapCount (5);

        const auto dropPreset = juce::File::getSpecialLocation (juce::File::tempDirectory)
                                    .getChildFile ("megadelay_v112_drop_test.mdpreset");
        dropPreset.deleteFile();
        EXPECT_TRUE (p.saveUserPresetToFile (dropPreset, "DropTestPreset"));

        // Change params, then drop the .mdpreset onto the editor
        setFloatParam (p, "timeMs", 180.0f);
        {
            MegaDelayEditor ed (p);
            EXPECT_TRUE (ed.isInterestedInFileDrag ({ dropPreset.getFullPathName() }));
            EXPECT_TRUE (! ed.isInterestedInFileDrag ({ "/tmp/MegaDelay MD-1.clap" }));
            EXPECT_TRUE (! ed.isInterestedInFileDrag ({ "/tmp/MegaDelay MD-1.vst3" }));
            EXPECT_TRUE (ed.handleDroppedFilesForTest ({ dropPreset.getFullPathName() }, { 240, 220 }));
            EXPECT_NEAR (p.getAPVTS().getRawParameterValue ("timeMs")->load(), 615.0f, 1.5f);
            EXPECT_TRUE (p.getActivePresetDisplayName() == "DropTestPreset");
        }
        dropPreset.deleteFile();

        // Lock-aware Mutate & Randomize + Undo restoration
        p.setPresetLockCore (true);
        const float lockedTime = p.getAPVTS().getRawParameterValue ("timeMs")->load();
        const float lockedMix  = p.getAPVTS().getRawParameterValue ("mix")->load();
        const int   lockedTaps = p.getActiveTapCount();
        const float fbBefore   = p.getAPVTS().getRawParameterValue ("feedback")->load();

        p.randomizeParameters (true, 42u); // Mutate
        EXPECT_NEAR (p.getAPVTS().getRawParameterValue ("timeMs")->load(), lockedTime, 0.5f);
        EXPECT_NEAR (p.getAPVTS().getRawParameterValue ("mix")->load(), lockedMix, 0.005f);
        EXPECT_TRUE (p.getActiveTapCount() == lockedTaps);

        p.randomizeParameters (false, 99u); // Full Randomize with Lock still enabled
        EXPECT_NEAR (p.getAPVTS().getRawParameterValue ("timeMs")->load(), lockedTime, 0.5f);
        EXPECT_NEAR (p.getAPVTS().getRawParameterValue ("mix")->load(), lockedMix, 0.005f);
        EXPECT_TRUE (p.getActiveTapCount() == lockedTaps);
        EXPECT_TRUE (std::abs (p.getAPVTS().getRawParameterValue ("feedback")->load() - fbBefore) > 1.0e-4f
                     || p.getAPVTS().getRawParameterValue ("dacModel")->load() != 0.0f);

        // Verify audio after randomize stays finite and clean
        juce::MidiBuffer midi;
        bool allFinite = true;
        for (int b = 0; b < 12; ++b)
        {
            juce::AudioBuffer<float> buf (2, 128);
            buf.clear();
            if (b == 0)
            {
                buf.setSample (0, 0, 0.8f);
                buf.setSample (1, 0, 0.8f);
            }
            p.processBlock (buf, midi);
            for (int ch = 0; ch < 2; ++ch)
                for (int s = 0; s < 128; ++s)
                    if (! std::isfinite (buf.getSample (ch, s)))
                        allFinite = false;
        }
        EXPECT_TRUE (allFinite);

        // Undo restores pre-randomize state
        EXPECT_TRUE (p.performUndo());
        EXPECT_TRUE (p.performUndo());
        EXPECT_NEAR (p.getAPVTS().getRawParameterValue ("feedback")->load(), fbBefore, 0.01f);
    }
}

void testV113SonicFidelityUpgrades()
{
    constexpr double kSr = 48000.0;
    constexpr int kBlock = 128;

    auto goertzelMag = [] (const std::vector<float>& samples, double freqHz, double sr) -> double
    {
        if (samples.empty())
            return 0.0;
        const double omega = juce::MathConstants<double>::twoPi * freqHz / sr;
        const double coeff = 2.0 * std::cos (omega);
        double s1 = 0.0, s2 = 0.0;
        for (float x : samples)
        {
            const double s0 = static_cast<double> (x) + coeff * s1 - s2;
            s2 = s1;
            s1 = s0;
        }
        const double power = s1 * s1 + s2 * s2 - coeff * s1 * s2;
        return std::sqrt (std::max (0.0, power)) * (2.0 / static_cast<double> (samples.size()));
    };

    // 1. ADAA1 vs naive clipping & HQ 2x oversampling alias suppression
    {
        constexpr int kN = 4096;
        constexpr double kTestHz = 5500.0; // 7th harmonic folds to 9500 Hz, 9th folds to 1500 Hz at 48 kHz
        std::vector<float> naiveOut (kN), adaaOut (kN);
        Adaa1Tanh adaa;
        for (int i = 0; i < kN; ++i)
        {
            const float x = 5.5f * std::sin (static_cast<float> (juce::MathConstants<double>::twoPi * kTestHz * i / kSr));
            naiveOut[static_cast<size_t> (i)] = std::tanh (x);
            adaaOut[static_cast<size_t> (i)]  = adaa.process (x);
        }
        // Skip first 64 samples so ADAA state settles
        std::vector<float> naiveSteady (naiveOut.begin() + 64, naiveOut.end());
        std::vector<float> adaaSteady  (adaaOut.begin() + 64, adaaOut.end());
        const double naiveAlias = goertzelMag (naiveSteady, 9500.0, kSr) + goertzelMag (naiveSteady, 1500.0, kSr);
        const double adaaAlias  = goertzelMag (adaaSteady,  9500.0, kSr) + goertzelMag (adaaSteady,  1500.0, kSr);
        EXPECT_TRUE (adaaAlias < naiveAlias * 0.45);

        // Full processor HQ 2x vs 1x ADAA with hot preamp + fuzz
        auto runDriveAlias = [&] (bool hqOn) -> double
        {
            MegaDelayProcessor p;
            p.prepareToPlay (kSr, kBlock);
            p.setActiveTapCount (1);
            setFloatParam (p, "mix", 1.0f);
            setBoolParam (p, "killDry", true);
            setBoolParam (p, "delayOff", true);
            setFloatParam (p, "feedback", 0.0f);
            setFloatParam (p, "tap0gain", 1.0f);
            setChoiceParam (p, "preampModel", 4); // Tape
            setFloatParam (p, "preampDrive", 1.0f);
            setFloatParam (p, "masterFuzz", 0.85f);
            setBoolParam (p, "hqMode", hqOn);

            juce::MidiBuffer midi;
            std::vector<float> captured;
            captured.reserve (kN);
            bool allFinite = true;
            for (int b = 0; b < 48; ++b)
            {
                juce::AudioBuffer<float> buf (2, kBlock);
                for (int s = 0; s < kBlock; ++s)
                {
                    const int idx = b * kBlock + s;
                    const float v = 0.85f * std::sin (static_cast<float> (juce::MathConstants<double>::twoPi * kTestHz * idx / kSr));
                    buf.setSample (0, s, v);
                    buf.setSample (1, s, v);
                }
                p.processBlock (buf, midi);
                for (int s = 0; s < kBlock; ++s)
                {
                    const float y = buf.getSample (0, s);
                    if (! std::isfinite (y)) allFinite = false;
                    if (b >= 16) captured.push_back (y);
                }
            }
            EXPECT_TRUE (allFinite);
            return goertzelMag (captured, 9500.0, kSr) + goertzelMag (captured, 1500.0, kSr);
        };
        const double alias1x = runDriveAlias (false);
        const double alias2x = runDriveAlias (true);
        EXPECT_TRUE (alias2x < alias1x * 0.75);
    }

    // 2. Bandlimited 4-grain Smooth (3) & PSOLA (4) per-tap pitch engines + global Shimmer +1/+2/-1
    {
        for (int pitchMode : { 3, 4 })
        {
            MegaDelayProcessor p;
            p.prepareToPlay (kSr, kBlock);
            p.setActiveTapCount (1);
            setFloatParam (p, "mix", 1.0f);
            setBoolParam (p, "killDry", true);
            setBoolParam (p, "delayOff", true);
            setFloatParam (p, "feedback", 0.0f);
            setFloatParam (p, "tap0gain", 1.0f);
            setBoolParam (p, "tap1mute", true);
            setChoiceParam (p, "tap0pitch", 6); // +12 st
            setChoiceParam (p, "playheadPitchMode", pitchMode);

            juce::MidiBuffer midi;
            std::vector<float> steady;
            bool allFinite = true;
            for (int b = 0; b < 160; ++b)
            {
                juce::AudioBuffer<float> buf (2, kBlock);
                for (int s = 0; s < kBlock; ++s)
                {
                    const int idx = b * kBlock + s;
                    const float v = 0.5f * std::sin (static_cast<float> (juce::MathConstants<double>::twoPi * 440.0 * idx / kSr));
                    buf.setSample (0, s, v);
                    buf.setSample (1, s, v);
                }
                p.processBlock (buf, midi);
                for (int s = 0; s < kBlock; ++s)
                {
                    const float y = buf.getSample (0, s);
                    if (! std::isfinite (y)) allFinite = false;
                    if (b >= 80) steady.push_back (y);
                }
            }
            EXPECT_TRUE (allFinite);
            const double mag880 = goertzelMag (steady, 880.0, kSr);
            const double mag440 = goertzelMag (steady, 440.0, kSr);
            EXPECT_TRUE (mag880 > 0.12);
            EXPECT_TRUE (mag880 > mag440 * 3.0);
        }

        // Global Shimmer (+1 oct and +2 oct)
        {
            MegaDelayProcessor p;
            p.prepareToPlay (kSr, kBlock);
            p.setActiveTapCount (1);
            setFloatParam (p, "mix", 1.0f);
            setBoolParam (p, "killDry", true);
            setBoolParam (p, "delayOff", true);
            setFloatParam (p, "feedback", 0.0f);
            setFloatParam (p, "tap0gain", 1.0f);
            setBoolParam (p, "tap1mute", true);
            setFloatParam (p, "octUp1Mix", 0.9f);
            setFloatParam (p, "octUp2Mix", 0.7f);
            setFloatParam (p, "octSubMix", 0.7f);

            juce::MidiBuffer midi;
            std::vector<float> steady;
            bool allFinite = true;
            for (int b = 0; b < 140; ++b)
            {
                juce::AudioBuffer<float> buf (2, kBlock);
                for (int s = 0; s < kBlock; ++s)
                {
                    const int idx = b * kBlock + s;
                    const float v = 0.45f * std::sin (static_cast<float> (juce::MathConstants<double>::twoPi * 440.0 * idx / kSr));
                    buf.setSample (0, s, v);
                    buf.setSample (1, s, v);
                }
                p.processBlock (buf, midi);
                for (int s = 0; s < kBlock; ++s)
                {
                    const float y = buf.getSample (0, s);
                    if (! std::isfinite (y)) allFinite = false;
                    if (b >= 70) steady.push_back (y);
                }
            }
            EXPECT_TRUE (allFinite);
            EXPECT_TRUE (goertzelMag (steady, 220.0, kSr) > 0.04);
            EXPECT_TRUE (goertzelMag (steady, 880.0, kSr) > 0.05);
            EXPECT_TRUE (goertzelMag (steady, 1760.0, kSr) > 0.025);
        }
    }

    // 3. 8-Line Modulated Hadamard FDN EchoVerb (stereo decorrelation + HF damping) & Dispersive Spring Chirp
    {
        MegaDelayProcessor p;
        p.prepareToPlay (kSr, kBlock);
        p.setActiveTapCount (1);
        setFloatParam (p, "mix", 1.0f);
        setBoolParam (p, "killDry", true);
        setBoolParam (p, "delayOff", true);
        setFloatParam (p, "feedback", 0.0f);
        setFloatParam (p, "tap0gain", 1.0f);
        setFloatParam (p, "echoDensity", 0.88f);

        juce::MidiBuffer midi;
        std::vector<float> earlyL, lateL;
        double tailMonoSq = 0.0, tailDiffSq = 0.0;
        bool allFinite = true;
        for (int b = 0; b < 240; ++b) // ~640 ms
        {
            juce::AudioBuffer<float> buf (2, kBlock);
            for (int s = 0; s < kBlock; ++s)
            {
                const int idx = b * kBlock + s;
                float v = 0.0f;
                if (idx < 480) // 10 ms dual-tone burst
                {
                    v = 0.35f * std::sin (static_cast<float> (juce::MathConstants<double>::twoPi * 600.0 * idx / kSr))
                      + 0.35f * std::sin (static_cast<float> (juce::MathConstants<double>::twoPi * 8000.0 * idx / kSr));
                }
                buf.setSample (0, s, v);
                buf.setSample (1, s, v);
            }
            p.processBlock (buf, midi);
            for (int s = 0; s < kBlock; ++s)
            {
                const float l = buf.getSample (0, s);
                const float r = buf.getSample (1, s);
                if (! std::isfinite (l) || ! std::isfinite (r)) allFinite = false;
                if (b >= 6 && b < 30) earlyL.push_back (l);
                if (b >= 90 && b < 170)
                {
                    lateL.push_back (l);
                    const float m = 0.5f * (l + r);
                    const float d = 0.5f * (l - r);
                    tailMonoSq += static_cast<double> (m * m);
                    tailDiffSq += static_cast<double> (d * d);
                }
            }
        }
        EXPECT_TRUE (allFinite);
        EXPECT_TRUE (std::sqrt (tailMonoSq / std::max<size_t> (1, lateL.size())) > 0.004);
        EXPECT_TRUE (std::sqrt (tailDiffSq / std::max<size_t> (1, lateL.size())) > 0.002); // genuine L/R FDN decorrelation
        const double earlyHfRatio = goertzelMag (earlyL, 8000.0, kSr) / std::max (1.0e-6, goertzelMag (earlyL, 600.0, kSr));
        const double lateHfRatio  = goertzelMag (lateL,  8000.0, kSr) / std::max (1.0e-6, goertzelMag (lateL,  600.0, kSr));
        EXPECT_TRUE (lateHfRatio < earlyHfRatio * 0.70); // in-loop HF damping

        // Dispersive Spring Tank chirp
        MegaDelayProcessor ps;
        ps.prepareToPlay (kSr, kBlock);
        ps.setActiveTapCount (1);
        setFloatParam (ps, "mix", 1.0f);
        setBoolParam (ps, "killDry", true);
        setBoolParam (ps, "delayOff", true);
        setFloatParam (ps, "feedback", 0.0f);
        setFloatParam (ps, "tap0gain", 1.0f);
        setChoiceParam (ps, "springMode", 2); // Post
        setFloatParam (ps, "springAmt", 0.90f);
        double springTailSq = 0.0;
        bool springFinite = true;
        for (int b = 0; b < 140; ++b)
        {
            juce::AudioBuffer<float> buf (2, kBlock);
            buf.clear();
            if (b == 0)
            {
                buf.setSample (0, 0, 0.95f);
                buf.setSample (1, 0, 0.95f);
            }
            ps.processBlock (buf, midi);
            for (int s = 0; s < kBlock; ++s)
            {
                const float l = buf.getSample (0, s);
                const float r = buf.getSample (1, s);
                if (! std::isfinite (l) || ! std::isfinite (r)) springFinite = false;
                if (b >= 40 && b < 100)
                    springTailSq += static_cast<double> (l * l + r * r);
            }
        }
        EXPECT_TRUE (springFinite);
        EXPECT_TRUE (std::sqrt (springTailSq / (60.0 * kBlock * 2.0)) > 0.002);
    }

    // 4. Time-Coupled 4-Pole BBD, Dynamic Tape Self-Erasure & Nonlinear 24 dB Tap Filter
    {
        auto measureBbd3500 = [&] (float timeMs) -> double
        {
            MegaDelayProcessor p;
            p.prepareToPlay (kSr, kBlock);
            p.setActiveTapCount (1);
            setFloatParam (p, "mix", 1.0f);
            setBoolParam (p, "killDry", true);
            setFloatParam (p, "timeMs", timeMs);
            setFloatParam (p, "feedback", 0.0f);
            setChoiceParam (p, "dacModel", 2); // BBD
            setChoiceParam (p, "tap0subdiv", 8); // 1/4 (1.0x)
            setFloatParam (p, "tap0gain", 1.0f);
            juce::MidiBuffer midi;
            const int totalBlocks = static_cast<int> (std::ceil ((timeMs * 0.001 + 0.30) * kSr / kBlock));
            double sq = 0.0;
            int cnt = 0;
            for (int b = 0; b < totalBlocks; ++b)
            {
                juce::AudioBuffer<float> buf (2, kBlock);
                for (int s = 0; s < kBlock; ++s)
                {
                    const int idx = b * kBlock + s;
                    const float v = 0.4f * std::sin (static_cast<float> (juce::MathConstants<double>::twoPi * 3500.0 * idx / kSr));
                    buf.setSample (0, s, v);
                    buf.setSample (1, s, v);
                }
                p.processBlock (buf, midi);
                if (b >= totalBlocks - 32)
                {
                    for (int s = 0; s < kBlock; ++s)
                    {
                        const float y = buf.getSample (0, s);
                        sq += static_cast<double> (y * y);
                        ++cnt;
                    }
                }
            }
            return std::sqrt (sq / std::max (1, cnt));
        };
        const double bbdShort = measureBbd3500 (60.0f);
        const double bbdLong  = measureBbd3500 (700.0f);
        EXPECT_TRUE (bbdShort > bbdLong * 2.0); // 4-pole Butterworth tracks clock rate

        // Dynamic Tape self-erasure: hot 6.5 kHz signal attenuates more than quiet 6.5 kHz signal
        auto measureTapeHfGain = [&] (float amp) -> double
        {
            MegaDelayProcessor p;
            p.prepareToPlay (kSr, kBlock);
            p.setActiveTapCount (1);
            setFloatParam (p, "mix", 1.0f);
            setBoolParam (p, "killDry", true);
            setBoolParam (p, "delayOff", true);
            setFloatParam (p, "feedback", 0.0f);
            setChoiceParam (p, "dacModel", 1); // Tape
            setFloatParam (p, "tap0gain", 1.0f);
            juce::MidiBuffer midi;
            double sq = 0.0;
            int cnt = 0;
            for (int b = 0; b < 80; ++b)
            {
                juce::AudioBuffer<float> buf (2, kBlock);
                for (int s = 0; s < kBlock; ++s)
                {
                    const int idx = b * kBlock + s;
                    const float v = amp * std::sin (static_cast<float> (juce::MathConstants<double>::twoPi * 6500.0 * idx / kSr));
                    buf.setSample (0, s, v);
                    buf.setSample (1, s, v);
                }
                p.processBlock (buf, midi);
                if (b >= 48)
                {
                    for (int s = 0; s < kBlock; ++s)
                    {
                        const float y = buf.getSample (0, s);
                        sq += static_cast<double> (y * y);
                        ++cnt;
                    }
                }
            }
            const double inRms = static_cast<double> (amp) * 0.70710678;
            return std::sqrt (sq / std::max (1, cnt)) / inRms;
        };
        const double tapeQuietRatio = measureTapeHfGain (0.06f);
        const double tapeHotRatio   = measureTapeHfGain (0.95f);
        EXPECT_TRUE (tapeHotRatio < tapeQuietRatio * 0.80);

        // Nonlinear 24 dB resonant tap filter stays bounded & finite at high resonance
        MegaDelayProcessor pf;
        pf.prepareToPlay (kSr, kBlock);
        pf.setActiveTapCount (1);
        setFloatParam (pf, "mix", 1.0f);
        setBoolParam (pf, "killDry", true);
        setBoolParam (pf, "delayOff", true);
        setFloatParam (pf, "feedback", 0.0f);
        setFloatParam (pf, "tap0gain", 1.0f);
        setChoiceParam (pf, "tap0fltMode", 1); // 24LP
        setFloatParam (pf, "tap0hiCut", 1200.0f);
        setFloatParam (pf, "tap0res", 0.90f);
        juce::MidiBuffer midi;
        float maxPeak = 0.0f;
        bool fin = true;
        for (int b = 0; b < 60; ++b)
        {
            juce::AudioBuffer<float> buf (2, kBlock);
            for (int s = 0; s < kBlock; ++s)
            {
                const int idx = b * kBlock + s;
                const float v = 0.8f * std::sin (static_cast<float> (juce::MathConstants<double>::twoPi * 1200.0 * idx / kSr));
                buf.setSample (0, s, v);
                buf.setSample (1, s, v);
            }
            pf.processBlock (buf, midi);
            for (int s = 0; s < kBlock; ++s)
            {
                const float y = buf.getSample (0, s);
                if (! std::isfinite (y)) fin = false;
                maxPeak = juce::jmax (maxPeak, std::abs (y));
            }
        }
        EXPECT_TRUE (fin);
        EXPECT_TRUE (maxPeak > 0.1f && maxPeak < 2.5f);
    }

    // 5. Mix-Ready Wet Dynamics: Bass Mono-Maker & Mid-Focused Dynamic Ducking
    {
        auto measureSideRms = [&] (double freqHz, float bassMonoHz) -> double
        {
            MegaDelayProcessor p;
            p.prepareToPlay (kSr, kBlock);
            p.setActiveTapCount (1);
            setFloatParam (p, "mix", 1.0f);
            setBoolParam (p, "killDry", true);
            setBoolParam (p, "delayOff", true);
            setFloatParam (p, "feedback", 0.0f);
            setFloatParam (p, "tap0gain", 1.0f);
            setBoolParam (p, "tap1mute", true);
            setFloatParam (p, "bassMonoHz", bassMonoHz);
            juce::MidiBuffer midi;
            double sideSq = 0.0;
            int cnt = 0;
            for (int b = 0; b < 80; ++b)
            {
                juce::AudioBuffer<float> buf (2, kBlock);
                for (int s = 0; s < kBlock; ++s)
                {
                    const int idx = b * kBlock + s;
                    const float v = 0.45f * std::sin (static_cast<float> (juce::MathConstants<double>::twoPi * freqHz * idx / kSr));
                    buf.setSample (0, s, v);
                    buf.setSample (1, s, -v); // pure Side signal
                }
                p.processBlock (buf, midi);
                if (b >= 40)
                {
                    for (int s = 0; s < kBlock; ++s)
                    {
                        const float side = 0.5f * (buf.getSample (0, s) - buf.getSample (1, s));
                        sideSq += static_cast<double> (side * side);
                        ++cnt;
                    }
                }
            }
            return std::sqrt (sideSq / std::max (1, cnt));
        };
        const double loOff = measureSideRms (75.0, 0.0f);
        const double loOn  = measureSideRms (75.0, 200.0f);
        const double hiOff = measureSideRms (2500.0, 0.0f);
        const double hiOn  = measureSideRms (2500.0, 200.0f);
        EXPECT_TRUE (loOn < loOff * 0.25);
        EXPECT_TRUE (hiOn > hiOff * 0.85);

        // Mid-focused dynamic ducking using external sidechain bus
        auto measureDuckedRatio = [&] (double wetFreqHz, bool midFocus, float duckAmt) -> double
        {
            MegaDelayProcessor p;
            auto layout = p.getBusesLayout();
            layout.inputBuses.getReference (1) = juce::AudioChannelSet::stereo();
            EXPECT_TRUE (p.setBusesLayout (layout));
            p.prepareToPlay (kSr, kBlock);
            p.setActiveTapCount (1);
            setFloatParam (p, "mix", 1.0f);
            setBoolParam (p, "killDry", true);
            setBoolParam (p, "delayOff", true);
            setFloatParam (p, "feedback", 0.0f);
            setFloatParam (p, "tap0gain", 1.0f);
            setBoolParam (p, "tap1mute", true);
            setBoolParam (p, "sidechainExt", true);
            setFloatParam (p, "duck", duckAmt);
            setBoolParam (p, "duckMidFocus", midFocus);
            juce::MidiBuffer midi;
            double sq = 0.0;
            int cnt = 0;
            for (int b = 0; b < 80; ++b)
            {
                juce::AudioBuffer<float> buf (4, kBlock);
                for (int s = 0; s < kBlock; ++s)
                {
                    const int idx = b * kBlock + s;
                    const float w = 0.45f * std::sin (static_cast<float> (juce::MathConstants<double>::twoPi * wetFreqHz * idx / kSr));
                    const float key = 0.85f * std::sin (static_cast<float> (juce::MathConstants<double>::twoPi * 300.0 * idx / kSr));
                    buf.setSample (0, s, w);
                    buf.setSample (1, s, w);
                    buf.setSample (2, s, key);
                    buf.setSample (3, s, key);
                }
                p.processBlock (buf, midi);
                if (b >= 45)
                {
                    for (int s = 0; s < kBlock; ++s)
                    {
                        const float y = buf.getSample (0, s);
                        sq += static_cast<double> (y * y);
                        ++cnt;
                    }
                }
            }
            return std::sqrt (sq / std::max (1, cnt));
        };
        const double midUnducked = measureDuckedRatio (1100.0, true, 0.0f);
        const double midDucked   = measureDuckedRatio (1100.0, true, 0.95f);
        const double hiUnducked  = measureDuckedRatio (8000.0, true, 0.0f);
        const double hiDucked    = measureDuckedRatio (8000.0, true, 0.95f);
        const double midSurvive = midDucked / std::max (1.0e-6, midUnducked);
        const double hiSurvive  = hiDucked  / std::max (1.0e-6, hiUnducked);
        EXPECT_TRUE (midSurvive < 0.45);
        EXPECT_TRUE (hiSurvive > midSurvive * 1.65);
    }

    // 6. Zero RT heap allocations + Tone LED indicator with all v1.13.0 engines active
    {
        MegaDelayProcessor p;
        p.prepareToPlay (kSr, kBlock);
        EXPECT_TRUE (! p.hasActiveToneSettings());
        setBoolParam (p, "hqMode", true);
        EXPECT_TRUE (p.hasActiveToneSettings());
        setBoolParam (p, "hqMode", false);
        setFloatParam (p, "bassMonoHz", 160.0f);
        EXPECT_TRUE (p.hasActiveToneSettings());
        setFloatParam (p, "bassMonoHz", 0.0f);
        setBoolParam (p, "duckMidFocus", true);
        EXPECT_TRUE (p.hasActiveToneSettings());

        p.setActiveTapCount (4);
        setBoolParam (p, "hqMode", true);
        setFloatParam (p, "bassMonoHz", 180.0f);
        setBoolParam (p, "duckMidFocus", true);
        setFloatParam (p, "duck", 0.65f);
        setChoiceParam (p, "preampModel", 3);
        setFloatParam (p, "preampDrive", 0.80f);
        setChoiceParam (p, "dacModel", 2); // BBD
        setChoiceParam (p, "playheadPitchMode", 4); // PSOLA
        setChoiceParam (p, "tap0pitch", 6);
        setChoiceParam (p, "tap0fltMode", 1);
        setFloatParam (p, "tap0res", 0.80f);
        setFloatParam (p, "octUp1Mix", 0.45f);
        setFloatParam (p, "octUp2Mix", 0.30f);
        setFloatParam (p, "echoDensity", 0.75f);
        setChoiceParam (p, "springMode", 2);
        setFloatParam (p, "springAmt", 0.55f);
        setFloatParam (p, "overdubWear", 0.45f);
        setFloatParam (p, "chromaAmt", 0.40f);
        setFloatParam (p, "masterFuzz", 0.55f);

        juce::MidiBuffer midi;
        juce::AudioBuffer<float> buf (2, kBlock);
        auto fill = [&] (int b)
        {
            for (int s = 0; s < kBlock; ++s)
            {
                const int idx = b * kBlock + s;
                const float v = 0.45f * std::sin (static_cast<float> (juce::MathConstants<double>::twoPi * 440.0 * idx / kSr));
                buf.setSample (0, s, v);
                buf.setSample (1, s, v * 0.8f);
            }
        };
        for (int b = 0; b < 4; ++b) { fill (b); p.processBlock (buf, midi); }

        gRtHeapAllocCount = 0;
        gTrackRtHeapAllocs = true;
        bool allFinite = true;
        for (int b = 4; b < 36; ++b)
        {
            fill (b);
            p.processBlock (buf, midi);
            for (int s = 0; s < kBlock; ++s)
                if (! std::isfinite (buf.getSample (0, s)) || ! std::isfinite (buf.getSample (1, s)))
                    allFinite = false;
        }
        gTrackRtHeapAllocs = false;
        EXPECT_TRUE (gRtHeapAllocCount == 0);
        EXPECT_TRUE (allFinite);

        // Verify bassMonoHz is CLAP-modulatable
        auto* bassParam = dynamic_cast<ClapModAudioParameterFloat*> (p.getAPVTS().getParameter ("bassMonoHz"));
        EXPECT_TRUE (bassParam != nullptr);
    }
}

void testOddEvenGlobalVstChannels()
{
    constexpr double kSr = 48000.0;
    constexpr int kBlock = 128;

    class DelayGainPlugin final : public juce::AudioPluginInstance
    {
    public:
        DelayGainPlugin (juce::String nameIn, float gainIn, int latencyIn)
            : AudioPluginInstance (BusesProperties()
                                       .withInput ("Input", juce::AudioChannelSet::stereo(), true)
                                       .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
              plugName (std::move (nameIn)),
              gainVal (gainIn),
              latSamples (latencyIn)
        {
            setLatencySamples (latSamples);
        }

        const juce::String getName() const override { return plugName; }
        void fillInPluginDescription (juce::PluginDescription& d) const override
        {
            d.name = plugName;
            d.pluginFormatName = "VST3";
            d.fileOrIdentifier = "/fake/" + plugName + ".vst3";
            d.uniqueId = plugName.hashCode();
            d.numInputChannels = 2;
            d.numOutputChannels = 2;
        }
        void prepareToPlay (double, int) override
        {
            ring.setSize (2, juce::jmax (1, latSamples + 4));
            ring.clear();
            wp = 0;
            setLatencySamples (latSamples);
        }
        void releaseResources() override {}
        void processBlock (juce::AudioBuffer<float>& buf, juce::MidiBuffer&) override
        {
            const int n = buf.getNumSamples();
            if (latSamples <= 0)
            {
                buf.applyGain (gainVal);
                return;
            }
            const int rLen = ring.getNumSamples();
            for (int ch = 0; ch < juce::jmin (2, buf.getNumChannels()); ++ch)
            {
                float* d = buf.getWritePointer (ch);
                float* r = ring.getWritePointer (ch);
                int pos = wp;
                for (int s = 0; s < n; ++s)
                {
                    const float inS = d[s];
                    int rd = pos - latSamples;
                    if (rd < 0) rd += rLen;
                    d[s] = r[rd] * gainVal;
                    r[pos] = inS;
                    if (++pos >= rLen) pos = 0;
                }
            }
            wp = (wp + n) % rLen;
        }
        double getTailLengthSeconds() const override { return 0.0; }
        bool acceptsMidi() const override { return false; }
        bool producesMidi() const override { return false; }
        juce::AudioProcessorEditor* createEditor() override { return nullptr; }
        bool hasEditor() const override { return false; }
        int getNumPrograms() override { return 1; }
        int getCurrentProgram() override { return 0; }
        void setCurrentProgram (int) override {}
        const juce::String getProgramName (int) override { return {}; }
        void changeProgramName (int, const juce::String&) override {}
        void getStateInformation (juce::MemoryBlock&) override {}
        void setStateInformation (const void*, int) override {}

    private:
        juce::String plugName;
        float gainVal = 1.0f;
        int latSamples = 0;
        juce::AudioBuffer<float> ring;
        int wp = 0;
    };

    auto makeDesc = [] (const juce::String& name)
    {
        juce::PluginDescription pd;
        pd.name = name;
        pd.pluginFormatName = "VST3";
        pd.fileOrIdentifier = "/fake/" + name + ".vst3";
        pd.uniqueId = name.hashCode();
        pd.numInputChannels = 2;
        pd.numOutputChannels = 2;
        return pd;
    };

    // 1. Strict Odd (T1, T3 -> indices 0, 2) vs Even (T2, T4 -> indices 1, 3) routing
    {
        MegaDelayProcessor p;
        p.prepareToPlay (kSr, kBlock);
        p.setActiveTapCount (4);
        setBoolParam (p, "delayOff", true);
        setFloatParam (p, "feedback", 0.0f);
        setFloatParam (p, "mix", 1.0f);
        setBoolParam (p, "killDry", true);
        for (int t = 0; t < 4; ++t)
        {
            setBoolParam (p, "tap" + juce::String (t) + "mute", true);
            setFloatParam (p, "tap" + juce::String (t) + "gain", 1.0f);
        }

        // Load Odd = -1.0x (invert), Even = +0.5x
        EXPECT_TRUE (p.getGlobalSlot (MegaDelayProcessor::kGlobalSlotOdd).loadPluginInstance (
            std::make_unique<DelayGainPlugin> ("OddInv", -1.0f, 0), makeDesc ("OddInv"), kSr, kBlock, &p.getDeletionPool()));
        EXPECT_TRUE (p.getGlobalSlot (MegaDelayProcessor::kGlobalSlotEven).loadPluginInstance (
            std::make_unique<DelayGainPlugin> ("EvenHalf", 0.5f, 0), makeDesc ("EvenHalf"), kSr, kBlock, &p.getDeletionPool()));

        // Use a 1 kHz sine (passes the 20 Hz DC blocker cleanly) and measure signed correlation ratio vs baseline (no Odd/Even plugins bypassed)
        auto measureTapSignedRatio = [&] (int tapIdx) -> double
        {
            for (int t = 0; t < 4; ++t)
                setBoolParam (p, "tap" + juce::String (t) + "mute", t != tapIdx);
            juce::MidiBuffer midi;
            double dot = 0.0, refSq = 0.0;
            for (int b = 0; b < 12; ++b)
            {
                juce::AudioBuffer<float> buf (2, kBlock);
                std::array<float, kBlock> ref {};
                for (int s = 0; s < kBlock; ++s)
                {
                    const int idx = b * kBlock + s;
                    const float v = 0.35f * std::sin (static_cast<float> (juce::MathConstants<double>::twoPi * 1000.0 * idx / kSr));
                    ref[static_cast<size_t> (s)] = v;
                    buf.setSample (0, s, v);
                    buf.setSample (1, s, v);
                }
                p.processBlock (buf, midi);
                if (b >= 8)
                {
                    for (int s = 0; s < kBlock; ++s)
                    {
                        const double r = static_cast<double> (ref[static_cast<size_t> (s)]);
                        dot += r * static_cast<double> (buf.getSample (0, s));
                        refSq += r * r;
                    }
                }
            }
            return dot / std::max (1.0e-9, refSq);
        };

        // Measure unity baseline for tap 0 with both Odd and Even bypassed
        setBoolParam (p, "oddInsertBypass", true);
        setBoolParam (p, "evenInsertBypass", true);
        const double baseGain = measureTapSignedRatio (0);
        EXPECT_TRUE (baseGain > 0.5);
        setBoolParam (p, "oddInsertBypass", false);
        setBoolParam (p, "evenInsertBypass", false);

        // T1 (0) and T3 (2) must go through Odd (-1.0x); T2 (1) and T4 (3) through Even (+0.5x)
        EXPECT_NEAR (measureTapSignedRatio (0) / baseGain, -1.0, 0.08);
        EXPECT_NEAR (measureTapSignedRatio (1) / baseGain,  0.5, 0.06);
        EXPECT_NEAR (measureTapSignedRatio (2) / baseGain, -1.0, 0.08);
        EXPECT_NEAR (measureTapSignedRatio (3) / baseGain,  0.5, 0.06);

        // Odd + Even mix CLAP-modulatable
        EXPECT_TRUE (dynamic_cast<ClapModAudioParameterFloat*> (p.getAPVTS().getParameter ("oddInsertMix")) != nullptr);
        EXPECT_TRUE (dynamic_cast<ClapModAudioParameterFloat*> (p.getAPVTS().getParameter ("evenInsertMix")) != nullptr);

        // Odd bypass leaves Even active and restores T1 to +1.0x
        setBoolParam (p, "oddInsertBypass", true);
        EXPECT_NEAR (measureTapSignedRatio (0) / baseGain, 1.0, 0.08);
        EXPECT_NEAR (measureTapSignedRatio (1) / baseGain, 0.5, 0.06);
        setBoolParam (p, "oddInsertBypass", false);

        // XML state persists all 4 <GlobalSlot> entries
        EXPECT_TRUE (p.getGlobalSlot (MegaDelayProcessor::kGlobalSlotFeedback).loadPluginInstance (
            std::make_unique<DelayGainPlugin> ("FbUnity", 1.0f, 0), makeDesc ("FbUnity"), kSr, kBlock, &p.getDeletionPool()));
        EXPECT_TRUE (p.getGlobalSlot (MegaDelayProcessor::kGlobalSlotMasterWet).loadPluginInstance (
            std::make_unique<DelayGainPlugin> ("MstrUnity", 1.0f, 0), makeDesc ("MstrUnity"), kSr, kBlock, &p.getDeletionPool()));
        juce::MemoryBlock stateBin;
        p.getStateInformation (stateBin);
        auto xml = juce::AudioProcessor::getXmlFromBinary (stateBin.getData(), static_cast<int> (stateBin.getSize()));
        EXPECT_TRUE (xml != nullptr);
        if (xml != nullptr)
        {
            auto* hp = xml->getChildByName ("HostedPlugins");
            int globalCount = 0;
            if (hp != nullptr)
                for (auto* ge : hp->getChildWithTagNameIterator ("GlobalSlot"))
                    if (ge != nullptr) ++globalCount;
            EXPECT_TRUE (globalCount == 4);
        }

        // GlobalInsertsCallout renders 4 rows cleanly with zero leaks
        {
            MegaDelayEditor ed (p);
            auto callout = ed.createGlobalInsertsCalloutForTest();
            EXPECT_TRUE (callout != nullptr);
            if (callout != nullptr)
            {
                callout->resized();
                auto snap = callout->createComponentSnapshot (callout->getLocalBounds(), true, 1.0f);
                EXPECT_TRUE (snap.isValid());
            }
        }

        for (int g = 0; g < MegaDelayProcessor::kNumGlobalSlots; ++g)
            p.clearPluginOnGlobalSlot (g);
        EXPECT_TRUE (! p.hasActiveGlobalInserts());
    }

    // 2. Asymmetric Odd/Even plugin latency alignment + Master Wet PDC + zero RT heap allocs
    {
        constexpr int kOddLat = 64;
        constexpr int kEvenLat = 16;
        constexpr int kMasterLat = 8;
        MegaDelayProcessor p;
        p.prepareToPlay (kSr, kBlock);
        p.setActiveTapCount (2);
        setBoolParam (p, "delayOff", true);
        setFloatParam (p, "feedback", 0.0f);
        setFloatParam (p, "mix", 1.0f);
        setBoolParam (p, "killDry", true);
        setFloatParam (p, "tap0gain", 1.0f);
        setFloatParam (p, "tap1gain", 1.0f);

        EXPECT_TRUE (p.getGlobalSlot (MegaDelayProcessor::kGlobalSlotOdd).loadPluginInstance (
            std::make_unique<DelayGainPlugin> ("OddLat", 0.5f, kOddLat), makeDesc ("OddLat"), kSr, kBlock, &p.getDeletionPool()));
        EXPECT_TRUE (p.getGlobalSlot (MegaDelayProcessor::kGlobalSlotEven).loadPluginInstance (
            std::make_unique<DelayGainPlugin> ("EvenLat", 0.5f, kEvenLat), makeDesc ("EvenLat"), kSr, kBlock, &p.getDeletionPool()));
        EXPECT_TRUE (p.getGlobalSlot (MegaDelayProcessor::kGlobalSlotMasterWet).loadPluginInstance (
            std::make_unique<DelayGainPlugin> ("MstrLat", 1.0f, kMasterLat), makeDesc ("MstrLat"), kSr, kBlock, &p.getDeletionPool()));

        p.syncReportedLatencyOnMessageThread();
        EXPECT_TRUE (p.getLatencySamples() == juce::jmax (kOddLat, kEvenLat) + kMasterLat);

        juce::MidiBuffer midi;
        int peakIdx = -1;
        float peakVal = 0.0f;
        for (int b = 0; b < 4; ++b)
        {
            juce::AudioBuffer<float> buf (2, kBlock);
            buf.clear();
            if (b == 1)
            {
                buf.setSample (0, 0, 0.8f);
                buf.setSample (1, 0, 0.8f);
            }
            if (b >= 2)
            {
                gRtHeapAllocCount = 0;
                gTrackRtHeapAllocs = true;
            }
            p.processBlock (buf, midi);
            if (b >= 2)
            {
                gTrackRtHeapAllocs = false;
                EXPECT_TRUE (gRtHeapAllocCount == 0);
            }
            for (int s = 0; s < kBlock; ++s)
            {
                const float v = std::abs (buf.getSample (0, s));
                if (v > peakVal)
                {
                    peakVal = v;
                    peakIdx = b * kBlock + s;
                }
            }
        }
        // Both T1 (64+8) and T2 (16+48+8) must arrive coherently at sample 128 + 72 = 200 with combined amp ~0.8!
        EXPECT_TRUE (peakIdx == 128 + kOddLat + kMasterLat);
        EXPECT_TRUE (peakVal > 0.65f);

        // Bypassing Odd removes kOddLat -> PDC drops to kEvenLat + kMasterLat
        setBoolParam (p, "oddInsertBypass", true);
        p.syncReportedLatencyOnMessageThread();
        EXPECT_TRUE (p.getLatencySamples() == kEvenLat + kMasterLat);

        for (int g = 0; g < MegaDelayProcessor::kNumGlobalSlots; ++g)
            p.clearPluginOnGlobalSlot (g);
    }
}

int main (int argc, char** argv)
{
#if defined(_WIN32)
    SetUnhandledExceptionFilter (winCrashFilter);
#endif
    juce::ScopedJuceInitialiser_GUI juceInit;

    if (argc >= 3 && juce::String (argv[1]) == "--export-rigs-json")
    {
        const juce::File outFile (argv[2]);
        juce::Array<juce::var> arr;
        const int count = PedalRigs::getBuiltInRigCount();
        for (int i = 0; i < count; ++i)
        {
            const auto def = PedalRigs::getBuiltInRig (i);
            auto* obj = new juce::DynamicObject();
            obj->setProperty ("id", i + 1);
            obj->setProperty ("name", def.name);
            obj->setProperty ("subtitle", def.subtitle);
            obj->setProperty ("category", def.category);
            obj->setProperty ("taps", def.numTaps);
            obj->setProperty ("timeMs", juce::roundToInt (def.defaultTimeMs));
            juce::Array<juce::var> macros;
            for (int m = 0; m < MegaDelayProcessor::kNumRigMacros; ++m)
                macros.add (def.macros[static_cast<size_t> (m)].name);
            obj->setProperty ("macros", macros);
            arr.add (juce::var (obj));
        }
        outFile.getParentDirectory().createDirectory();
        const bool ok = outFile.replaceWithText (juce::JSON::toString (juce::var (arr), true));
        std::cout << "Exported " << count << " rigs to " << outFile.getFullPathName() << std::endl;
        return ok ? 0 : 1;
    }

    if (argc >= 2 && juce::String (argv[1]) == "--audit-rigs")
    {
        auto runSignal = [] (MegaDelayProcessor& p, bool wetOnly, double& outRmsDb, double& outPeakDb, double& outTailEndDb, float& outMaxGrDb, bool& outFinite)
        {
            p.prepareToPlay (48000.0, 128);
            if (wetOnly)
            {
                setFloatParam (p, "mix", 1.0f);
                setBoolParam (p, "killDry", true);
            }
            juce::MidiBuffer midi;
            const int activeBlocks = 900; // ~2.4 s
            const int tailBlocks   = 450; // ~1.2 s
            double sumSq = 0.0;
            double tailSq = 0.0;
            int tailCount = 0;
            float peak = 0.0f;
            float maxGr = 0.0f;
            outFinite = true;
            for (int b = 0; b < activeBlocks + tailBlocks; ++b)
            {
                juce::AudioBuffer<float> buf (2, 128);
                for (int s = 0; s < 128; ++s)
                {
                    const int idx = b * 128 + s;
                    float v = 0.0f;
                    if (b < activeBlocks)
                    {
                        const int phaseInCycle = idx % 14400; // 300 ms burst interval
                        if (phaseInCycle < 2880)              // 60 ms burst
                        {
                            const float env = std::sin (juce::MathConstants<float>::pi * static_cast<float> (phaseInCycle) / 2880.0f);
                            const float t = static_cast<float> (idx) / 48000.0f;
                            const float chord = 0.35f * std::sin (2.0f * juce::MathConstants<float>::pi * 220.0f * t)
                                              + 0.28f * std::sin (2.0f * juce::MathConstants<float>::pi * 329.63f * t)
                                              + 0.22f * std::sin (2.0f * juce::MathConstants<float>::pi * 554.37f * t)
                                              + 0.15f * std::sin (2.0f * juce::MathConstants<float>::pi * 880.0f * t);
                            v = 0.36f * env * chord;
                        }
                    }
                    buf.setSample (0, s, v);
                    buf.setSample (1, s, v);
                }
                p.processBlock (buf, midi);
                maxGr = juce::jmax (maxGr, p.consumeGainReductionDb());
                for (int ch = 0; ch < 2; ++ch)
                {
                    const auto* rd = buf.getReadPointer (ch);
                    for (int s = 0; s < 128; ++s)
                    {
                        const float x = rd[s];
                        if (! std::isfinite (x)) outFinite = false;
                        const float ax = std::abs (x);
                        if (ax > peak) peak = ax;
                        sumSq += static_cast<double> (x) * static_cast<double> (x);
                        if (b >= activeBlocks + tailBlocks - 94)
                        {
                            tailSq += static_cast<double> (x) * static_cast<double> (x);
                            ++tailCount;
                        }
                    }
                }
            }
            const double totalSamples = static_cast<double> ((activeBlocks + tailBlocks) * 128 * 2);
            outRmsDb = 20.0 * std::log10 (std::max (1.0e-7, std::sqrt (sumSq / totalSamples)));
            outPeakDb = 20.0 * std::log10 (std::max (1.0e-7, static_cast<double> (peak)));
            outTailEndDb = 20.0 * std::log10 (std::max (1.0e-7, std::sqrt (tailSq / std::max (1, tailCount))));
            outMaxGrDb = maxGr;
        };

        MegaDelayProcessor probe;
        const int nRigs = probe.getNumPedalRigs();
        std::cout << "Idx | Name | MixRMS | WetRMS | Peak | TailEnd | LimGR | MacroOK\n";
        for (int r = 0; r < nRigs; ++r)
        {
            double mixRms = 0.0, mixPeak = 0.0, mixTail = 0.0;
            float mixGr = 0.0f;
            bool finMix = true;
            {
                MegaDelayProcessor p;
                p.loadPedalRig (r);
                runSignal (p, false, mixRms, mixPeak, mixTail, mixGr, finMix);
            }
            double wetRms = 0.0, wetPeak = 0.0, wetTail = 0.0;
            float wetGr = 0.0f;
            bool finWet = true;
            {
                MegaDelayProcessor p;
                p.loadPedalRig (r);
                runSignal (p, true, wetRms, wetPeak, wetTail, wetGr, finWet);
            }
            bool macroOk = true;
            {
                MegaDelayProcessor p;
                p.prepareToPlay (48000.0, 128);
                p.loadPedalRig (r);
                const auto def = p.getPedalRigDefinition (r);
                juce::MidiBuffer midi;
                for (int m = 0; m < MegaDelayProcessor::kNumRigMacros; ++m)
                {
                    const auto mid = "rigMacro" + juce::String (m);
                    setFloatParam (p, mid, 0.0f);
                    p.pollRigMacroAutomation();
                    std::vector<float> vals0;
                    for (const auto& t : def.macros[static_cast<size_t> (m)].targets)
                    {
                        const auto pid = t.paramId.startsWith ("tap*") ? ("tap0" + t.paramId.substring (4)) : t.paramId;
                        if (auto* rp = p.getAPVTS().getRawParameterValue (pid))
                            vals0.push_back (rp->load());
                    }
                    setFloatParam (p, mid, 1.0f);
                    p.pollRigMacroAutomation();
                    bool moved = false;
                    size_t vi = 0;
                    for (const auto& t : def.macros[static_cast<size_t> (m)].targets)
                    {
                        const auto pid = t.paramId.startsWith ("tap*") ? ("tap0" + t.paramId.substring (4)) : t.paramId;
                        if (auto* rp = p.getAPVTS().getRawParameterValue (pid))
                        {
                            if (vi < vals0.size() && std::abs (rp->load() - vals0[vi]) > 1.0e-4f)
                                moved = true;
                            ++vi;
                        }
                        else
                            moved = true; // wildcard like tap*hiCutDarken / tap*panAlt / tap*revGrad
                    }
                    if (! moved && ! vals0.empty())
                        macroOk = false;
                    juce::AudioBuffer<float> buf (2, 128);
                    buf.clear();
                    for (int s = 0; s < 128; ++s) { buf.setSample (0, s, 0.25f); buf.setSample (1, s, 0.25f); }
                    p.processBlock (buf, midi);
                    for (int s = 0; s < 128; ++s)
                        if (! std::isfinite (buf.getSample (0, s)) || ! std::isfinite (buf.getSample (1, s)))
                            macroOk = false;
                }
            }
            std::printf ("%2d | %-26s | %6.1f | %6.1f | %5.1f | %7.1f | %5.1f | %s%s\n",
                         r, probe.getPedalRigName (r).toRawUTF8(),
                         mixRms, wetRms, mixPeak, mixTail, mixGr,
                         (finMix && finWet && macroOk) ? "OK" : "FAIL",
                         (! finMix || ! finWet) ? " NAN" : (! macroOk ? " MACRO" : ""));
        }
        return 0;
    }

    if (argc >= 2 && juce::String (argv[1]) == "--bench-cpu")
    {
        auto benchScenario = [] (const char* label, int blkSize, std::function<void (MegaDelayProcessor&)> setup)
        {
            MegaDelayProcessor p;
            p.prepareToPlay (48000.0, blkSize);
            setup (p);
            juce::MidiBuffer midi;
            juce::AudioBuffer<float> buf (2, blkSize);
            // Warmup 100 blocks
            for (int b = 0; b < 100; ++b)
            {
                for (int s = 0; s < blkSize; ++s)
                {
                    const float v = 0.25f * std::sin (0.09f * static_cast<float> (b * blkSize + s));
                    buf.setSample (0, s, v);
                    buf.setSample (1, s, v);
                }
                p.processBlock (buf, midi);
            }
            const int blocks = 480000 / blkSize; // 10.0 seconds @ 48kHz
            const double budgetUs = (static_cast<double> (blkSize) / 48000.0) * 1.0e6;
            double maxBlockUs = 0.0;
            const auto t0 = std::chrono::steady_clock::now();
            for (int b = 0; b < blocks; ++b)
            {
                for (int s = 0; s < blkSize; ++s)
                {
                    const float v = 0.25f * std::sin (0.09f * static_cast<float> (b * blkSize + s));
                    buf.setSample (0, s, v);
                    buf.setSample (1, s, v);
                }
                const auto b0 = std::chrono::steady_clock::now();
                p.processBlock (buf, midi);
                const double us = std::chrono::duration<double, std::micro> (std::chrono::steady_clock::now() - b0).count();
                if (us > maxBlockUs) maxBlockUs = us;
            }
            const double totalMs = std::chrono::duration<double, std::milli> (std::chrono::steady_clock::now() - t0).count();
            const double cpuPct = (totalMs / 10000.0) * 100.0;
            std::printf ("%-36s [%3d] | total=%7.1f ms / 10000 ms | CPU=%5.2f%% | maxBlock=%6.1f us (budget %4.0f us)\n",
                         label, blkSize, totalMs, cpuPct, maxBlockUs, budgetUs);
        };

        auto setupClean = [] (MegaDelayProcessor& p) {
            p.setActiveTapCount (4);
            setFloatParam (p, "feedback", 0.45f);
        };
        auto setupZoneAB = [] (MegaDelayProcessor& p) {
            p.setActiveTapCount (16);
            setFloatParam (p, "feedback", 0.55f);
            setBoolParam (p, "fbAllTaps", true);
            setChoiceParam (p, "preampModel", 1);
            setFloatParam (p, "preampDrive", 0.5f);
            setChoiceParam (p, "dacModel", 2);
            setFloatParam (p, "clockModDepth", 0.45f);
            setFloatParam (p, "echoDensity", 0.6f);
            setFloatParam (p, "octUp1Mix", 0.35f);
            setFloatParam (p, "slurmAmt", 0.45f);
            for (int i = 0; i < 16; ++i)
            {
                setChoiceParam (p, "tap" + juce::String (i) + "fltMode", 1);
                setFloatParam (p, "tap" + juce::String (i) + "res", 0.4f);
                setFloatParam (p, "tap" + juce::String (i) + "disp", 0.5f);
                setFloatParam (p, "tap" + juce::String (i) + "attack", 0.35f);
                setChoiceParam (p, "tap" + juce::String (i) + "pitch", (i % 2 == 0) ? 6 : 3);
                setBoolParam (p, "tap" + juce::String (i) + "reverse", (i % 3 == 0));
            }
        };
        auto setupWorstCase = [] (MegaDelayProcessor& p) {
            p.setActiveTapCount (16);
            setFloatParam (p, "feedback", 0.55f);
            setBoolParam (p, "fbAllTaps", true);
            setChoiceParam (p, "preampModel", 2);
            setFloatParam (p, "preampDrive", 0.55f);
            setChoiceParam (p, "dacModel", 3);
            setFloatParam (p, "clockModDepth", 0.5f);
            setFloatParam (p, "tapeDropouts", 0.35f);
            setFloatParam (p, "tapeDust", 0.25f);
            setFloatParam (p, "echoDensity", 0.6f);
            setFloatParam (p, "octUp1Mix", 0.35f);
            setFloatParam (p, "slurmAmt", 0.45f);
            setChoiceParam (p, "playheadPitchMode", 1); // Eltro
            setChoiceParam (p, "cooperMode", 4);
            setFloatParam (p, "cooperMix", 0.45f);
            setBoolParam (p, "adtEnable", true);
            setChoiceParam (p, "satinIps", 3);
            setBoolParam (p, "satinDolbyA", true);
            setFloatParam (p, "microLoopMix", 0.35f);
            setChoiceParam (p, "slicerMode", 2);
            setFloatParam (p, "slicerDepth", 0.4f);
            setFloatParam (p, "echorecSwellAmt", 0.4f);
            setFloatParam (p, "masterFuzz", 0.35f);
            setChoiceParam (p, "combMode", 2); // Modal
            setFloatParam (p, "combMix", 0.4f);
            setChoiceParam (p, "bbdStages", 3);
            setChoiceParam (p, "springMode", 2);
            setFloatParam (p, "springAmt", 0.4f);
            setFloatParam (p, "overdubWear", 0.35f);
            setFloatParam (p, "chromaAmt", 0.35f);
            setChoiceParam (p, "tapPitchResMode", 3); // Comb
            setFloatParam (p, "tapPitchResMix", 0.4f);
            setFloatParam (p, "portal0Lvl", 0.35f);
            setFloatParam (p, "portal1Lvl", 0.3f);
            setFloatParam (p, "portal2Lvl", 0.25f);
            setFloatParam (p, "fbGateThreshDb", -48.0f);
            setFloatParam (p, "fbReturnDelayMs", 45.0f);
            for (int i = 0; i < 16; ++i)
            {
                setChoiceParam (p, "tap" + juce::String (i) + "fltMode", 1);
                setFloatParam (p, "tap" + juce::String (i) + "res", 0.4f);
                setFloatParam (p, "tap" + juce::String (i) + "disp", 0.5f);
                setFloatParam (p, "tap" + juce::String (i) + "attack", 0.35f);
                setChoiceParam (p, "tap" + juce::String (i) + "pitch", (i % 2 == 0) ? 6 : 3);
                setBoolParam (p, "tap" + juce::String (i) + "reverse", (i % 3 == 0));
            }
        };

        auto setupHqFidelity = [] (MegaDelayProcessor& p)
        {
            p.setActiveTapCount (8);
            setFloatParam (p, "timeMs", 380.0f);
            setFloatParam (p, "feedback", 0.55f);
            setBoolParam (p, "fbAllTaps", true);
            setBoolParam (p, "hqMode", true);
            setChoiceParam (p, "preampModel", 3);
            setFloatParam (p, "preampDrive", 0.70f);
            setChoiceParam (p, "dacModel", 1); // Dynamic Tape
            setFloatParam (p, "echoDensity", 0.70f);
            setFloatParam (p, "octUp1Mix", 0.35f);
            setChoiceParam (p, "playheadPitchMode", 3); // Smooth 4-grain
            setFloatParam (p, "bassMonoHz", 160.0f);
            setFloatParam (p, "duck", 0.45f);
            setBoolParam (p, "duckMidFocus", true);
            setChoiceParam (p, "springMode", 2);
            setFloatParam (p, "springAmt", 0.40f);
            setFloatParam (p, "masterFuzz", 0.30f);
            for (int i = 0; i < 8; ++i)
            {
                setChoiceParam (p, "tap" + juce::String (i) + "fltMode", 1);
                setFloatParam (p, "tap" + juce::String (i) + "res", 0.45f);
                setChoiceParam (p, "tap" + juce::String (i) + "pitch", (i % 2 == 0) ? 6 : 3);
            }
        };

        for (int bs : { 128, 64, 32 })
        {
            benchScenario ("Baseline 4-tap clean", bs, setupClean);
            benchScenario ("16-tap full Zone A+B", bs, setupZoneAB);
            benchScenario ("8-tap v1.13 HQ 2x + FDN + Smooth", bs, setupHqFidelity);
            benchScenario ("16-tap worst-case Zone A+B+C ALL ON", bs, setupWorstCase);
        }
        return 0;
    }

    auto runTest = [] (const char* name, void (*fn)())
    {
        gCurrentTest = name;
        fn();
    };

    runTest ("testPerTapSerialRouting", testPerTapSerialRouting);
    runTest ("testRemovedSyncAndInertParams", testRemovedSyncAndInertParams);
    runTest ("testSafetyMeterHotAndNaN", testSafetyMeterHotAndNaN);
    runTest ("testStateV2AndV1Migration", testStateV2AndV1Migration);
    runTest ("testMultitapTimeline", testMultitapTimeline);
    runTest ("testIdleViewsSkipRepaint", testIdleViewsSkipRepaint);
    runTest ("testAuditFixes", testAuditFixes);
    runTest ("testRemainingAuditFixes17To25", testRemainingAuditFixes17To25);
    runTest ("testCopicatBottomHeadsAndHeadTimeDrag", testCopicatBottomHeadsAndHeadTimeDrag);
    runTest ("testEditorDynamicShrinkLinearSlidersAndLabels", testEditorDynamicShrinkLinearSlidersAndLabels);
    runTest ("testNaNAndInfDoNotPoisonTapFilters", testNaNAndInfDoNotPoisonTapFilters);
    runTest ("testTimelineDragThresholdAndGestures", testTimelineDragThresholdAndGestures);
    runTest ("testRoutingViewToggleSchematicCircularAndInteraction", testRoutingViewToggleSchematicCircularAndInteraction);
    runTest ("testFeedbackSourceAndZoneB", testFeedbackSourceAndZoneB);
    runTest ("testVoiceDrawerAndPerTapFxUi", testVoiceDrawerAndPerTapFxUi);
    runTest ("testFactoryPresetsAndUiMenu", testFactoryPresetsAndUiMenu);
    runTest ("testMacroParameterPickerAndUserPresets", testMacroParameterPickerAndUserPresets);
    runTest ("testFrequencyCrossoverAndStereoMatrix", testFrequencyCrossoverAndStereoMatrix);
    runTest ("testGrooveSkewAndTapShaping", testGrooveSkewAndTapShaping);
    runTest ("testLooperOverdubHalfReverseAndMorph", testLooperOverdubHalfReverseAndMorph);
    runTest ("testEchoVerbDensityAndEraVoicing", testEchoVerbDensityAndEraVoicing);
    runTest ("testUiPolishAndPresetSizeGuard", testUiPolishAndPresetSizeGuard);
    runTest ("testZoneBCompleteAndCrashSafety", testZoneBCompleteAndCrashSafety);
    runTest ("testZoneCWave1ClockDegradeAndSpectral", testZoneCWave1ClockDegradeAndSpectral);
    runTest ("testPedalRigsAndStereoModPhase", testPedalRigsAndStereoModPhase);
    runTest ("testZoneCPhysicsAndMemoryLab", testZoneCPhysicsAndMemoryLab);
    runTest ("testZoneCMicroLoopSequencerAndRobots", testZoneCMicroLoopSequencerAndRobots);
    runTest ("testZoneCCombCircuitAndPortals", testZoneCCombCircuitAndPortals);
    runTest ("testRealTimeSafetyAndRigLoudnessBounds", testRealTimeSafetyAndRigLoudnessBounds);
    runTest ("testExternalSidechainBus", testExternalSidechainBus);
    runTest ("testAbCompareAndUndoRedo", testAbCompareAndUndoRedo);
    runTest ("testMidiLearnAndExpressionMapping", testMidiLearnAndExpressionMapping);
    runTest ("testPresetBrowserAndFavorites", testPresetBrowserAndFavorites);
    runTest ("testV182ModVisualizersAndPolyMpe", testV182ModVisualizersAndPolyMpe);
    runTest ("testV190WorkflowZoomTheme", testV190WorkflowZoomTheme);
    runTest ("testV110AuditFixesAndDSeed", testV110AuditFixesAndDSeed);
    runTest ("testPostV110DeepAuditFixes", testPostV110DeepAuditFixes);
    runTest ("testV111ClapHostingDiscoveryAndRigs", testV111ClapHostingDiscoveryAndRigs);
    runTest ("testV112ScannerGlobalSlotsClapModAndWorkflow", testV112ScannerGlobalSlotsClapModAndWorkflow);
    runTest ("testV113SonicFidelityUpgrades", testV113SonicFidelityUpgrades);
    runTest ("testOddEvenGlobalVstChannels", testOddEvenGlobalVstChannels);
    gCurrentTest = "shutdown";

    if (argc >= 3 && juce::String (argv[1]) == "--snapshots")
    {
        const juce::File outDir (argv[2]);
        outDir.createDirectory();

        MegaDelayProcessor pRow;
        pRow.prepareToPlay (48000.0, 256);
        pRow.setTapCustomName (0, "Space Echo");
        pRow.setTapSerialBlendParam (1, 1.0f);
        pRow.setTapSerialBlendParam (2, 1.0f);
        setBoolParam (pRow, "trails", true);
        setBoolParam (pRow, "tap3mute", true);
        {
            juce::MidiBuffer m;
            for (int b = 0; b < 80; ++b)
            {
                juce::AudioBuffer<float> sig (2, 256);
                for (int s = 0; s < 256; ++s)
                {
                    const float v = (b < 24) ? (0.75f * std::sin (0.16f * static_cast<float> (b * 256 + s))) : 0.0f;
                    sig.setSample (0, s, v);
                    sig.setSample (1, s, v);
                }
                pRow.processBlock (sig, m);
            }
        }
        MegaDelayEditor edRow (pRow);
        // Toggle FX ON for Tap 1 so screenshot shows both FX bay (Tap 1) and Delay/Ø/M/S bay (Taps 2..8)
        for (int i = 0; i < edRow.getNumChildComponents(); ++i)
            if (auto* vp = dynamic_cast<juce::Viewport*> (edRow.getChildComponent (i)))
                if (auto* cont = vp->getViewedComponent())
                    if (cont->getNumChildComponents() > 0)
                        for (int c = 0; c < cont->getChildComponent (0)->getNumChildComponents(); ++c)
                            if (auto* b = dynamic_cast<juce::TextButton*> (cont->getChildComponent (0)->getChildComponent (c)))
                                if (b->getButtonText() == "FX" && b->onClick)
                                    b->onClick();
        if (auto* tl = findTimelineChild (edRow))
            tl->advanceMeters (1.0f / 30.0f);
        auto imgRow = edRow.createComponentSnapshot (edRow.getLocalBounds(), true, 2.0f);
        juce::PNGImageFormat png;
        const auto rowFile = outDir.getChildFile ("editor_rows.png");
        rowFile.deleteFile();
        if (auto s = rowFile.createOutputStream())
            png.writeImageToStream (imgRow, *s);

        pRow.setStackVerticalPref (false);
        pRow.setActiveTapCount (4);
        MegaDelayEditor edCol (pRow);
        // Toggle FX ON for Col 2 so screenshot shows both Delay bay (Col 1) and FX bay (Col 2), rotary knobs + primary DB fader
        for (int i = 0; i < edCol.getNumChildComponents(); ++i)
            if (auto* vp = dynamic_cast<juce::Viewport*> (edCol.getChildComponent (i)))
                if (auto* cont = vp->getViewedComponent())
                    if (cont->getNumChildComponents() > 1)
                        for (int c = 0; c < cont->getChildComponent (1)->getNumChildComponents(); ++c)
                            if (auto* b = dynamic_cast<juce::TextButton*> (cont->getChildComponent (1)->getChildComponent (c)))
                                if (b->getButtonText() == "FX" && b->onClick)
                                    b->onClick();
        auto imgCol = edCol.createComponentSnapshot (edCol.getLocalBounds(), true, 2.0f);
        const auto colFile = outDir.getChildFile ("editor_cols.png");
        colFile.deleteFile();
        if (auto s = colFile.createOutputStream())
            png.writeImageToStream (imgCol, *s);

        // 8-tap all-parallel schematic snapshot (with live audio pulse on Tap 1)
        MegaDelayProcessor pPar8;
        pPar8.prepareToPlay (48000.0, 256);
        {
            juce::MidiBuffer m;
            for (int b = 0; b < 32; ++b)
            {
                juce::AudioBuffer<float> sig (2, 256);
                if (b == 0)
                {
                    for (int s = 0; s < 256; ++s)
                    {
                        const float v = 0.8f * std::sin (0.15f * static_cast<float> (s));
                        sig.setSample (0, s, v);
                        sig.setSample (1, s, v);
                    }
                }
                else
                {
                    sig.clear();
                }
                pPar8.processBlock (sig, m);
            }
        }
        MegaDelayEditor edPar8 (pPar8);
        edPar8.toggleRoutingView();
        for (int i = 0; i < edPar8.getNumChildComponents(); ++i)
            if (auto* rd = dynamic_cast<RoutingDiagram*> (edPar8.getChildComponent (i)))
                rd->advancePlayhead (1.0f / 30.0f);
        auto imgPar8 = edPar8.createComponentSnapshot (edPar8.getLocalBounds(), true, 2.0f);
        const auto par8File = outDir.getChildFile ("routing_parallel_8.png");
        par8File.deleteFile();
        if (auto s = par8File.createOutputStream())
            png.writeImageToStream (imgPar8, *s);

        setBoolParam (pRow, "tap3mute", false);
        setBoolParam (pRow, "tap4solo", false);
        pRow.setStackVerticalPref (true);
        pRow.setActiveTapCount (6);
        pRow.setTapCustomName (1, "Chorus");
        pRow.setTapCustomName (4, "Shimmer");
        pRow.setTapSerialBlendParam (4, 0.0f);
        pRow.setTapSerialBlendParam (5, 1.0f);
        MegaDelayEditor edRoute (pRow);
        edRoute.toggleRoutingView();
        auto imgSchem = edRoute.createComponentSnapshot (edRoute.getLocalBounds(), true, 2.0f);
        const auto schemFile = outDir.getChildFile ("routing_schematic.png");
        schemFile.deleteFile();
        if (auto s = schemFile.createOutputStream())
            png.writeImageToStream (imgSchem, *s);

        for (int i = 0; i < edRoute.getNumChildComponents(); ++i)
            if (auto* b = dynamic_cast<juce::Button*> (edRoute.getChildComponent (i)))
                if (dynamic_cast<juce::TextButton*> (b) == nullptr && b->onClick)
                    b->onClick();

        for (int i = 0; i < edPar8.getNumChildComponents(); ++i)
            if (auto* b = dynamic_cast<juce::Button*> (edPar8.getChildComponent (i)))
                if (dynamic_cast<juce::TextButton*> (b) == nullptr && b->onClick)
                    b->onClick();
        auto imgCirc8 = edPar8.createComponentSnapshot (edPar8.getLocalBounds(), true, 2.0f);
        const auto circ8File = outDir.getChildFile ("routing_circular_8.png");
        circ8File.deleteFile();
        if (auto s = circ8File.createOutputStream())
            png.writeImageToStream (imgCirc8, *s);

        auto imgCirc = edRoute.createComponentSnapshot (edRoute.getLocalBounds(), true, 2.0f);
        const auto circFile = outDir.getChildFile ("routing_circular.png");
        circFile.deleteFile();
        if (auto s = circFile.createOutputStream())
            png.writeImageToStream (imgCirc, *s);

        // 7-tap serial snake schematic snapshot (verifying generous vertical spacing between wrapped rows)
        MegaDelayProcessor pSnake7;
        pSnake7.setActiveTapCount (7);
        pSnake7.setAllTapsSerialBlend (1.0f);
        pSnake7.setTapCustomName (0, "Space Echo");
        pSnake7.setTapCustomName (5, "Chorus");
        MegaDelayEditor edSnake7 (pSnake7);
        edSnake7.toggleRoutingView();
        auto imgSnake7 = edSnake7.createComponentSnapshot (edSnake7.getLocalBounds(), true, 2.0f);
        const auto snake7File = outDir.getChildFile ("routing_snake_7.png");
        snake7File.deleteFile();
        if (auto s = snake7File.createOutputStream())
            png.writeImageToStream (imgSnake7, *s);

        // Snapshot with Voice drawer open + Tap 1 FX & DSP expanded + FB All & Preset lit
        MegaDelayProcessor pVoice;
        pVoice.setCurrentProgram (6); // Reverse Shimmer
        pVoice.setActiveTapCount (6);
        pVoice.setTapCustomName (0, "Shimmer");
        pVoice.setTapCustomName (1, "Reverse 5th");
        pVoice.setFeedbackAllTaps (true);
        setChoiceParam (pVoice, "spacingMode", 1); // Golden
        setFloatParam (pVoice, "taper", -0.35f);
        setChoiceParam (pVoice, "preampModel", 1); // EP-3
        setFloatParam (pVoice, "preampDrive", 0.45f);
        setChoiceParam (pVoice, "dacModel", 1);    // Tape
        setFloatParam (pVoice, "duck", 0.30f);
        setBoolParam (pVoice, "fbComp", true);
        setBoolParam (pVoice, "tap0reverse", true);
        setChoiceParam (pVoice, "tap0pitch", 5);   // +7
        setChoiceParam (pVoice, "tap0fltMode", 1); // 24LP
        setFloatParam (pVoice, "tap0res", 0.42f);
        setFloatParam (pVoice, "tap0disp", 0.65f);
        setFloatParam (pVoice, "tap0attack", 0.55f);
        setFloatParam (pVoice, "tap1attack", 0.72f);
        setFloatParam (pVoice, "tap2disp", 0.80f);
        MegaDelayEditor edVoice (pVoice);
        pVoice.prepareToPlay (48000.0, 256);
        {
            juce::MidiBuffer m;
            for (int b = 0; b < 60; ++b)
            {
                juce::AudioBuffer<float> sig (2, 256);
                for (int s = 0; s < 256; ++s)
                {
                    const float v = (b < 20) ? (0.8f * std::sin (0.14f * static_cast<float> (b * 256 + s))) : 0.0f;
                    sig.setSample (0, s, v);
                    sig.setSample (1, s, v);
                }
                pVoice.processBlock (sig, m);
            }
        }
        if (auto* tl = findTimelineChild (edVoice))
            tl->advanceMeters (1.0f / 30.0f);
        edVoice.toggleVoiceDrawer();
        edVoice.refreshUiForTest();
        for (int i = 0; i < edVoice.getNumChildComponents(); ++i)
            if (auto* vp = dynamic_cast<juce::Viewport*> (edVoice.getChildComponent (i)))
                if (auto* cont = vp->getViewedComponent())
                    if (cont->getNumChildComponents() > 0)
                    {
                        auto* s0 = cont->getChildComponent (0);
                        for (int c = 0; c < s0->getNumChildComponents(); ++c)
                            if (auto* b = dynamic_cast<juce::TextButton*> (s0->getChildComponent (c)))
                                if (b->getButtonText() == "FX" && b->onClick)
                                    b->onClick();
                        for (int c = 0; c < s0->getNumChildComponents(); ++c)
                            if (auto* b = dynamic_cast<juce::TextButton*> (s0->getChildComponent (c)))
                                if (b->getButtonText() == "VOX" && b->onClick)
                                    b->onClick();
                    }
        auto imgVoice = edVoice.createComponentSnapshot (edVoice.getLocalBounds(), true, 2.0f);
        const auto voiceFile = outDir.getChildFile ("editor_voice_fx.png");
        voiceFile.deleteFile();
        if (auto s = voiceFile.createOutputStream())
            png.writeImageToStream (imgVoice, *s);

        // Stompbox Pedal Rig faceplate snapshot (Dual MN3005 BBD)
        MegaDelayProcessor pRig;
        pRig.loadPedalRig (0);
        MegaDelayEditor edRig (pRig);
        edRig.setRigViewVisible (true);
        edRig.setSize (1120, 446);
        edRig.resized();
        auto imgRig = edRig.createComponentSnapshot (edRig.getLocalBounds(), true, 2.0f);
        const auto rigFile = outDir.getChildFile ("rig_faceplate.png");
        rigFile.deleteFile();
        if (auto s = rigFile.createOutputStream())
            png.writeImageToStream (imgRig, *s);

        // Second Pedal Rig faceplate snapshot (Dark Oil Can)
        pRig.loadPedalRig (3);
        edRig.refreshUiForTest();
        auto imgRigOil = edRig.createComponentSnapshot (edRig.getLocalBounds(), true, 2.0f);
        const auto rigOilFile = outDir.getChildFile ("rig_faceplate_oilcan.png");
        rigOilFile.deleteFile();
        if (auto s = rigOilFile.createOutputStream())
            png.writeImageToStream (imgRigOil, *s);

        // Zone C Lab Callout snapshot (Tab 4: Comb, BBD, Spring, Taps & Portals)
        if (auto labSnap = edVoice.createZoneCLabCalloutForTest (4))
        {
            labSnap->resized();
            auto imgLab = labSnap->createComponentSnapshot (labSnap->getLocalBounds(), true, 2.0f);
            const auto labFile = outDir.getChildFile ("zonec_lab.png");
            labFile.deleteFile();
            if (auto s = labFile.createOutputStream())
                png.writeImageToStream (imgLab, *s);
        }

        // Preset & Rig Browser snapshot
        if (auto browserSnap = edVoice.createPresetBrowserCalloutForTest())
        {
            browserSnap->resized();
            auto imgBrowser = browserSnap->createComponentSnapshot (browserSnap->getLocalBounds(), true, 2.0f);
            const auto browserFile = outDir.getChildFile ("preset_browser.png");
            browserFile.deleteFile();
            if (auto s = browserFile.createOutputStream())
                png.writeImageToStream (imgBrowser, *s);
        }

        // MIDI Map Callout snapshot
        {
            MegaDelayProcessor::MidiCcMapping ex;
            ex.ccNumber = 11; ex.targetId = "rigMacro0"; ex.minVal = 0.0f; ex.maxVal = 1.0f;
            pVoice.addOrUpdateMidiMapping (ex);
            MegaDelayProcessor::MidiCcMapping wp;
            wp.ccNumber = 64; wp.targetId = "__warp";
            pVoice.addOrUpdateMidiMapping (wp);
            if (auto midiSnap = edVoice.createMidiMapCalloutForTest())
            {
                midiSnap->resized();
                auto imgMidi = midiSnap->createComponentSnapshot (midiSnap->getLocalBounds(), true, 2.0f);
                const auto midiFile = outDir.getChildFile ("midi_map.png");
                midiFile.deleteFile();
                if (auto s = midiFile.createOutputStream())
                    png.writeImageToStream (imgMidi, *s);
            }
        }

        // Tap Voice & Per-Tap Modulator + Filter Curve snapshot
        {
            setChoiceParam (pVoice, "tap0modTarget", 1); // LPF
            setChoiceParam (pVoice, "tap0modWave", 0);   // Sine
            setFloatParam (pVoice, "tap0modRate", 1.8f);
            setFloatParam (pVoice, "tap0modDepth", 0.55f);
            setFloatParam (pVoice, "tap0hiCut", 3600.0f);
            setFloatParam (pVoice, "tap0loCut", 180.0f);
            setFloatParam (pVoice, "tap0res", 0.58f);
            if (auto tapVoiceSnap = edVoice.createTapVoiceCalloutForTest (0))
            {
                tapVoiceSnap->resized();
                auto imgTv = tapVoiceSnap->createComponentSnapshot (tapVoiceSnap->getLocalBounds(), true, 2.0f);
                const auto tvFile = outDir.getChildFile ("tap_voice_mod_filter.png");
                tvFile.deleteFile();
                if (auto s = tvFile.createOutputStream())
                    png.writeImageToStream (imgTv, *s);
            }
        }

        // Custom Rig Macro Editor snapshot
        {
            if (auto macroSnap = edRig.createRigMacroEditorCalloutForTest())
            {
                macroSnap->resized();
                auto imgMacro = macroSnap->createComponentSnapshot (macroSnap->getLocalBounds(), true, 2.0f);
                const auto macroFile = outDir.getChildFile ("rig_macro_editor.png");
                macroFile.deleteFile();
                if (auto s = macroFile.createOutputStream())
                    png.writeImageToStream (imgMacro, *s);
            }
        }

        // Braun Light Aluminum theme snapshots (Rack + Voice + VOX expanded, and Stompbox Rig)
        {
            edVoice.applyUiTheme (true, false);
            edVoice.resized();
            auto imgLightRack = edVoice.createComponentSnapshot (edVoice.getLocalBounds(), true, 2.0f);
            const auto lightRackFile = outDir.getChildFile ("editor_light_theme.png");
            lightRackFile.deleteFile();
            if (auto s = lightRackFile.createOutputStream())
                png.writeImageToStream (imgLightRack, *s);

            edRig.applyUiTheme (true, false);
            edRig.resized();
            auto imgLightRig = edRig.createComponentSnapshot (edRig.getLocalBounds(), true, 2.0f);
            const auto lightRigFile = outDir.getChildFile ("rig_light_theme.png");
            lightRigFile.deleteFile();
            if (auto s = lightRigFile.createOutputStream())
                png.writeImageToStream (imgLightRig, *s);

            edPar8.applyUiTheme (true, false);
            edPar8.resized();
            auto imgLightCirc = edPar8.createComponentSnapshot (edPar8.getLocalBounds(), true, 2.0f);
            const auto lightCircFile = outDir.getChildFile ("routing_circular_light.png");
            lightCircFile.deleteFile();
            if (auto s = lightCircFile.createOutputStream())
                png.writeImageToStream (imgLightCirc, *s);

            edPar8.applyUiTheme (false, false);
            edVoice.applyUiTheme (false, false);
            edRig.applyUiTheme (false, false);
        }
    }

    if (gFailures > 0)
    {
        std::cout << gFailures << " test assertion(s) failed." << std::endl;
        std::cerr << gFailures << " test assertion(s) failed." << std::endl;
        return 1;
    }

    std::cout << "All MegaDelayTests passed." << std::endl;
    return 0;
}
