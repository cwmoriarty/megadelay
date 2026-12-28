#pragma once

#include "PluginProcessor.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <array>
#include <functional>
#include <memory>

class MegaDelayEditor;

// Unified Tone & Mod view replacing the cramped 4-row Voice drawer and 9 nested popups.
// Organizes every global sound-shaping, wear, modulation, pitch, memory, and routing control
// across 4 clean Braun/Rams hardware rack pages, each with live per-module active-stage LEDs.
class ToneModView : public juce::Component
{
public:
    enum class Tab { Core = 0, TapeSpace = 1, ModPitch = 2, MemoryLab = 3 };
    static constexpr int kNumTabs = 4;

    ToneModView (MegaDelayEditor& ownerEditor, MegaDelayProcessor& processor);
    ~ToneModView() override;

    void buildContent();
    void setActiveTab (int tabIndex);
    int getActiveTab() const noexcept { return activeTab; }

    void refreshLiveState();
    void refreshThemeColours();
    void releaseMomentarySwitches();

    bool isTabActiveInDsp (int tabIndex) const noexcept;
    bool isAnyStageActiveInDsp() const noexcept;

    void lookAndFeelChanged() override;
    void paint (juce::Graphics& g) override;
    void resized() override;

private:
    class RackCard;
    class PageCanvas;

    void buildCorePage (PageCanvas& page);
    void buildTapeSpacePage (PageCanvas& page);
    void buildModPitchPage (PageCanvas& page);
    void buildMemoryLabPage (PageCanvas& page);

    MegaDelayEditor& editor;
    MegaDelayProcessor& proc;

    int activeTab = 0;
    juce::Viewport viewport;
    std::array<std::unique_ptr<PageCanvas>, kNumTabs> pages;

    // References to live-updated elements inside pages (owned by pages)
    juce::Button* macroMapBtnPtr = nullptr;
    juce::Button* snapABtnPtr = nullptr;
    juce::Button* snapBBtnPtr = nullptr;
    juce::Button* globalInsBtnPtr = nullptr;
    std::function<void()> releaseMomentaryFn;
    std::function<void (float)> updateDuckGrFn;
    float lastDuckGrDb = 0.0f;
    uint64_t lastLiveStateRev = 0;
    int lastLiveTab = -1;
    bool liveBtnsInitialized = false;
    bool lastMacroLed = false;
    bool lastSnapALed = false;
    bool lastSnapBLed = false;
    bool lastGlobalInsLed = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ToneModView)
};
