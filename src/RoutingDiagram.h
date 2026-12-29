#pragma once

#include "PluginProcessor.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <array>
#include <functional>

class RoutingDiagram : public juce::Component,
                       public juce::TooltipClient
{
public:
    explicit RoutingDiagram (MegaDelayProcessor& processor);
    ~RoutingDiagram() override;

    void setCircularMode (bool circular) noexcept;
    bool isCircularMode() const noexcept { return circularMode; }

    // Returns true while the playhead is animating (any tap pulse is lit or decaying).
    bool advancePlayhead (float deltaSeconds) noexcept;
    void refresh();
    // Repaints only if animating or the drawn state changed.
    bool refreshIfNeeded (bool animating);

    bool isEditingTapName() const noexcept { return nameEditor != nullptr && editingTap >= 0; }
    int getEditingTapIndex() const noexcept { return editingTap; }
    juce::TextEditor* getActiveNameEditor() noexcept { return nameEditor.get(); }
    void commitNameEdit();
    void cancelNameEdit();

    juce::Rectangle<float> getTapNodeBounds (int tapIndex) const noexcept;
    juce::Point<float> getTapHeadPosition (int tapIndex) const noexcept;
    int hitTestGlobalBusAt (juce::Point<float> pt, juce::Rectangle<float>* outRect = nullptr) const noexcept;
    int hitTestTapAt (juce::Point<float> pt) const noexcept;
    juce::String getTooltip() override;

    void paint (juce::Graphics& g) override;
    void resized() override;
    void mouseMove (const juce::MouseEvent& e) override;
    void mouseExit (const juce::MouseEvent& e) override;
    void mouseDown (const juce::MouseEvent& e) override;
    void mouseDrag (const juce::MouseEvent& e) override;
    void mouseUp (const juce::MouseEvent& e) override;
    void mouseDoubleClick (const juce::MouseEvent& e) override;

    std::function<void (int tapIndex)> onOpenTapGui;
    std::function<void (int globalSlotIndex)> onOpenGlobalSlot;

private:
    struct TapLayoutInfo
    {
        juce::Rectangle<float> box;
        juce::Point<float> connStart;
        juce::Point<float> connEnd;
        juce::Point<float> headTapePt;
        juce::Point<float> headNormal { 0.0f, -1.0f };
        float headAngle = 0.0f;
        float segmentMs = 0.0f;
        float segmentBaseMs = 0.0f; // delay already used by the previous parallel head
        float delayMs = 0.0f;
        float gainLinear = 0.75f;
        float cpuPercent = 0.0f;
        size_t ramBytes = 0;
        float pulse = 0.0f;
        bool isSerial = false;
        bool audible = true;
        bool muted = false;
        bool soloed = false;
        bool sleeping = false;
        bool hasPlugin = false;
        int chainIndex = 0;
        int indexInChain = 0;
        int loopRank = 0;
        int cardRow = 0;
    };

    struct SchematicMetrics
    {
        float busInX = 120.0f;
        float busOutX = 520.0f;
        float midY = 240.0f;
        float dryY = 28.0f;
        float fbY = 450.0f;
    };

    struct TapeLoopMetrics
    {
        float cx = 480.0f;
        float cy = 140.0f;
        float rx = 260.0f;
        float ry = 76.0f;
        float tapeTopY = 54.0f;
        float tapeBotY = 206.0f;
        float endR = 76.0f;
        float leftCx = 296.0f;
        float rightCx = 664.0f;
        float ersX = 300.0f;
        float recX = 326.0f;
        float headRailStartX = 360.0f;
        float headRailEndX = 690.0f;
        float axisMaxMs = 500.0f;
        int cardRows = 1;
        std::array<int, kNumTaps> order {};
    };

    const std::array<TapLayoutInfo, kNumTaps>& ensureLayoutCache() const noexcept;
    void computeLayout (std::array<TapLayoutInfo, kNumTaps>& outLayout,
                        int& outActiveCount,
                        int& outChainCount,
                        float& outMaxDelayMs,
                        SchematicMetrics* outSchem = nullptr,
                        TapeLoopMetrics* outLoop = nullptr) const noexcept;
    void paintSchematic (juce::Graphics& g,
                         const std::array<TapLayoutInfo, kNumTaps>& layout,
                         int activeCount,
                         const SchematicMetrics& schem) const;
    void paintCircular (juce::Graphics& g,
                        const std::array<TapLayoutInfo, kNumTaps>& layout,
                        int activeCount,
                        float maxDelayMs,
                        const TapeLoopMetrics& loop) const;

    int hitTestTapNode (juce::Point<float> pt) const noexcept;
    int hitTestTapeHead (juce::Point<float> pt) const noexcept;
    void updateHeadDragTime (juce::Point<float> pt, bool quantizeToSubdiv);

    // Clickable time pills (recorded while painting)
    struct PillHit
    {
        juce::Rectangle<float> rect;
        int tap = -1;
        float baseMs = 0.0f;  // added to the typed value to get the tap's absolute delay
        float valueMs = 0.0f; // value shown in the pill
    };
    struct BusPillHit
    {
        juce::Rectangle<float> rect;
        int globalSlotIndex = -1;
    };
    void addBusPill (juce::Rectangle<float> rect, int globalSlotIndex) const noexcept;
    int hitTestBusPill (juce::Point<float> pt) const noexcept;

    void addPill (juce::Rectangle<float> rect, int tap, float baseMs, float valueMs) const;
    int hitTestTimePill (juce::Point<float> pt) const noexcept;
    void beginTimeEdit (int pillIndex);
    void updateTimeEditorBounds();
    void commitTimeEdit();
    void cancelTimeEdit();
    void quantizeTapDelay (int tapIndex);
    void beginNameEdit (int tapIndex);
    void updateNameEditorBounds();
    void endActiveGesture() noexcept;

    MegaDelayProcessor& proc;
    bool circularMode = false;
    float playheadPhase = 0.08f;
    std::array<float, kNumTaps> tapPulseEnv {};
    uint64_t lastVisualHash = 0;

    mutable std::array<PillHit, kNumTaps> pillHits {};
    mutable int numPillHits = 0;
    mutable std::array<BusPillHit, 2> busPillHits {};
    mutable int numBusPillHits = 0;
    int hoveredPill = -1;
    int pressedPill = -1;
    int hoveredBusPill = -1;
    int pressedBusPill = -1;
    std::unique_ptr<juce::TextEditor> timeEditor;
    int editingTimeTap = -1;
    float editingTimeBaseMs = 0.0f;
    juce::String editingTimeInitialText;
    juce::uint32 editingTimeStartMs = 0;

    std::unique_ptr<juce::TextEditor> nameEditor;
    int editingTap = -1;
    juce::String editingOriginalName;
    juce::uint32 editingStartMs = 0;

    int hoveredTap = -1;
    int activeTap = -1;
    int hoveredHead = -1;
    int draggingHeadTap = -1;
    float dragLockedLoopMaxMs = 0.0f;
    float dragHeadGrabOffsetX = 0.0f;
    bool dragShiftHeld = false;
    bool dragThresholdMet = false;
    float dragStartGain = 0.75f;
    juce::Point<float> mouseDownPos;
    juce::RangedAudioParameter* activeGainGestureParam = nullptr;
    juce::RangedAudioParameter* activeSubdivGestureParam = nullptr;
    juce::RangedAudioParameter* activeFreeRatioGestureParam = nullptr;
    juce::RangedAudioParameter* activeFreeFlagGestureParam = nullptr;

    struct TapRawPtrs
    {
        std::atomic<float>* mute = nullptr;
        std::atomic<float>* solo = nullptr;
        std::atomic<float>* gain = nullptr;
        std::atomic<float>* subdiv = nullptr;
    };
    std::array<TapRawPtrs, kNumTaps> tapRaw {};
    std::atomic<float>* rawFeedback = nullptr;
    std::atomic<float>* rawMix = nullptr;
    std::atomic<float>* rawKillDry = nullptr;

    mutable std::array<TapLayoutInfo, kNumTaps> cachedLayout {};
    mutable std::array<juce::String, kNumTaps> cachedTapTitles {};
    mutable juce::Path cachedTapePath;
    mutable int cachedActiveCount = 0;
    mutable int cachedChainCount = 0;
    mutable float cachedMaxDelayMs = 500.0f;
    mutable SchematicMetrics cachedSchem {};
    mutable TapeLoopMetrics cachedLoop {};
    mutable uint64_t cachedLayoutHash = 0;
    mutable juce::Rectangle<int> cachedLayoutBounds {};
    mutable bool cachedLayoutCircular = false;
    mutable int cachedLayoutDragHead = -1;
    mutable float cachedLayoutDragMaxMs = 0.0f;
    mutable bool layoutCacheValid = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (RoutingDiagram)
};
