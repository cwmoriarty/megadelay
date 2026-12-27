#pragma once

#include "PluginProcessor.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <array>
#include <functional>
#include <memory>

class MultitapTimeline : public juce::Component,
                         public juce::TooltipClient
{
public:
    explicit MultitapTimeline (MegaDelayProcessor& processor);
    ~MultitapTimeline() override;

    std::function<void (int tapIndex)> onOpenTapGui;

    // Returns true while any meter is still lit or decaying.
    bool advanceMeters (float deltaSeconds) noexcept;
    void refresh();
    // Repaints only if meters moved, a tap is being dragged, or the drawn state changed.
    bool refreshIfNeeded (bool metersMoved);
    float getAxisMaxMs() const noexcept;
    float getTapVuLevel (int tapIndex) const noexcept;
    float getFeedbackVisualLevel() const noexcept;
    juce::Point<float> getTapHandlePosition (int tapIndex) const noexcept;
    juce::String getTooltip() override;

    bool isEditingTapName() const noexcept { return nameEditor != nullptr && editingTap >= 0; }
    juce::TextEditor* getActiveNameEditor() noexcept { return nameEditor.get(); }
    void commitNameEdit();
    void cancelNameEdit();

    void paint (juce::Graphics& g) override;
    void resized() override;
    void mouseMove (const juce::MouseEvent& e) override;
    void mouseExit (const juce::MouseEvent& e) override;
    void mouseDown (const juce::MouseEvent& e) override;
    void mouseDrag (const juce::MouseEvent& e) override;
    void mouseUp (const juce::MouseEvent& e) override;
    void mouseDoubleClick (const juce::MouseEvent& e) override;

private:
    juce::Rectangle<float> getPlotBounds() const noexcept;
    int hitTestTapHandle (juce::Point<float> pt) const noexcept;
    float getTapGain (int tapIndex) const noexcept;
    float getTapPan (int tapIndex) const noexcept;
    bool isTapAudible (int tapIndex, bool anySolo) const noexcept;
    void beginNameEdit (int tapIndex);
    void updateNameEditorBounds();
    void endActiveGestures() noexcept;
    void applyCurveBrushSegment (juce::Point<float> p0, juce::Point<float> p1);

    MegaDelayProcessor& proc;
    std::unique_ptr<juce::TextEditor> nameEditor;
    int editingTap = -1;
    juce::String editingOriginalName;
    juce::uint32 editingStartMs = 0;
    int hoveredTap = -1;
    int draggedTap = -1;
    bool dragThresholdMet = false;
    bool dragQuantizingShift = false;
    bool brushPainting = false;
    juce::Point<float> brushPrevPt {};
    juce::Point<float> brushCurrPt {};
    std::array<juce::RangedAudioParameter*, kNumTaps> brushGestureParams {};
    juce::Point<float> dragOrigin {};
    float dragLockedAxisMaxMs = 0.0f;
    juce::RangedAudioParameter* activeGainGestureParam = nullptr;
    juce::RangedAudioParameter* activeTimeGestureParam = nullptr;
    juce::RangedAudioParameter* activeFreeGestureParam = nullptr;
    juce::RangedAudioParameter* activeFreeFlagGestureParam = nullptr;
    std::array<float, kNumTaps> tapVuEnv {};
    std::array<float, kNumTaps> tapPeakHold {};
    uint64_t lastVisualHash = 0;

    struct TapRawPtrs
    {
        std::atomic<float>* pan = nullptr;
        std::atomic<float>* mute = nullptr;
        std::atomic<float>* solo = nullptr;
        std::atomic<float>* attack = nullptr;
        std::atomic<float>* disp = nullptr;
        std::atomic<float>* reverse = nullptr;
        std::atomic<float>* pitch = nullptr;
        std::atomic<float>* subdiv = nullptr;
    };
    std::array<TapRawPtrs, kNumTaps> tapRaw {};
    std::atomic<float>* rawFreeze = nullptr;
    std::atomic<float>* rawFeedback = nullptr;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MultitapTimeline)
};
