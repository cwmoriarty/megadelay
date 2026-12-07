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
        float cy = 260.0f;
        float rx = 210.0f;
        float ry = 130.0f;
        float recAngle = -2.38f;
        std::array<int, kNumTaps> order {};
    };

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
    void beginNameEdit (int tapIndex);
    void updateNameEditorBounds();
    void endActiveGesture() noexcept;

    MegaDelayProcessor& proc;
    bool circularMode = false;
    float playheadPhase = 0.08f;
    std::array<float, kNumTaps> tapPulseEnv {};
    uint64_t lastVisualHash = 0;

    std::unique_ptr<juce::TextEditor> nameEditor;
    int editingTap = -1;
    juce::String editingOriginalName;
    juce::uint32 editingStartMs = 0;

    int hoveredTap = -1;
    int activeTap = -1;
    bool dragThresholdMet = false;
    float dragStartGain = 0.75f;
    juce::Point<float> mouseDownPos;
    juce::RangedAudioParameter* activeGainGestureParam = nullptr;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (RoutingDiagram)
};
