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

    void advancePlayhead (float deltaSeconds) noexcept;
    void refresh();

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
        juce::Point<float> drumAnchor;
        float delayMs = 0.0f;
        float gainLinear = 0.75f;
        bool isSerial = false;
        bool audible = true;
        bool muted = false;
        bool soloed = false;
        bool sleeping = false;
        bool hasPlugin = false;
        int chainIndex = 0;
        int indexInChain = 0;
    };

    void computeLayout (std::array<TapLayoutInfo, kNumTaps>& outLayout,
                        int& outActiveCount,
                        int& outChainCount,
                        float& outMaxDelayMs) const noexcept;
    void paintSchematic (juce::Graphics& g,
                         const std::array<TapLayoutInfo, kNumTaps>& layout,
                         int activeCount,
                         int chainCount) const;
    void paintCircular (juce::Graphics& g,
                        const std::array<TapLayoutInfo, kNumTaps>& layout,
                        int activeCount,
                        float maxDelayMs) const;

    int hitTestTapNode (juce::Point<float> pt) const noexcept;
    void endActiveGesture() noexcept;

    MegaDelayProcessor& proc;
    bool circularMode = false;
    float playheadPhase = 0.08f;

    int hoveredTap = -1;
    int activeTap = -1;
    bool dragThresholdMet = false;
    float dragStartGain = 0.75f;
    juce::Point<float> mouseDownPos;
    juce::RangedAudioParameter* activeGainGestureParam = nullptr;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (RoutingDiagram)
};
