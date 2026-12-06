#pragma once

#include "PluginProcessor.h"
#include "MultitapTimeline.h"
#include "RoutingDiagram.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <array>
#include <functional>
#include <memory>

class MegaDelayEditor : public juce::AudioProcessorEditor,
                        private juce::Timer
{
public:
    explicit MegaDelayEditor (MegaDelayProcessor& processor);
    ~MegaDelayEditor() override;

    void paint (juce::Graphics& g) override;
    void resized() override;

    bool isRoutingViewVisible() const noexcept { return routingViewOpen; }
    bool isRoutingCircularMode() const noexcept { return routingCircularMode; }
    void toggleRoutingView();

private:
    class MegaDelayLookAndFeel : public juce::LookAndFeel_V4
    {
    public:
        void drawButtonBackground (juce::Graphics& g, juce::Button& button,
                                   const juce::Colour& backgroundColour,
                                   bool shouldDrawButtonAsHighlighted,
                                   bool shouldDrawButtonAsDown) override;
        void drawButtonText (juce::Graphics& g, juce::TextButton& button,
                             bool shouldDrawButtonAsHighlighted, bool shouldDrawButtonAsDown) override;
        void drawLinearSlider (juce::Graphics& g, int x, int y, int width, int height,
                               float sliderPos, float minSliderPos, float maxSliderPos,
                               juce::Slider::SliderStyle style, juce::Slider& slider) override;
        int getSliderThumbRadius (juce::Slider& slider) override;
        void drawComboBox (juce::Graphics& g, int width, int height, bool isButtonDown,
                           int buttonX, int buttonY, int buttonW, int buttonH,
                           juce::ComboBox& box) override;
        void positionComboBoxText (juce::ComboBox& box, juce::Label& label) override;
        juce::Label* createSliderTextBox (juce::Slider& slider) override;
        void drawLabel (juce::Graphics& g, juce::Label& label) override;
    };

    class BossBrandBadge : public juce::Component,
                           public juce::SettableTooltipClient
    {
    public:
        BossBrandBadge();
        void setRoutingActive (bool active) noexcept;
        void paint (juce::Graphics& g) override;
        void mouseEnter (const juce::MouseEvent& e) override;
        void mouseExit (const juce::MouseEvent& e) override;
        void mouseUp (const juce::MouseEvent& e) override;

        std::function<void()> onClick;

    private:
        std::unique_ptr<juce::Drawable> badgeDefaultSvg;
        std::unique_ptr<juce::Drawable> badgeActiveSvg;
        bool routingActive = false;
        bool hovered = false;
    };

    class LayoutModeButton : public juce::Button
    {
    public:
        LayoutModeButton() : juce::Button ("LayoutMode") {}
        void setShowingRows (bool rows) noexcept;
        void setRoutingMode (bool inRoutingView, bool circularRouting) noexcept;
        void paintButton (juce::Graphics& g, bool shouldDrawButtonAsHighlighted, bool shouldDrawButtonAsDown) override;

    private:
        bool showingRows = true;
        bool routingMode = false;
        bool circularMode = false;
    };

    class LimiterLed : public juce::Component,
                       public juce::SettableTooltipClient
    {
    public:
        LimiterLed() = default;
        void updateGainReduction (float newGrDb) noexcept;
        void paint (juce::Graphics& g) override;

    private:
        float displayGrDb = 0.0f;
    };

    class TapStrip : public juce::Component
    {
    public:
        TapStrip (MegaDelayEditor& ownerEditor, MegaDelayProcessor& processor, int tapIndex);
        ~TapStrip() override = default;

        void paint (juce::Graphics& g) override;
        void resized() override;
        void setRowMode (bool isRowMode);
        void refreshDynamicState (bool guiWindowOpen);

    private:
        void showLoadMenu();

        MegaDelayEditor& editor;
        MegaDelayProcessor& proc;
        int index;

        juce::Label titleLabel;
        juce::TextButton sleepBtn { "AutoSleep" };
        juce::TextButton sourceBtn { "P" };
        juce::ComboBox subdivBox;
        juce::Label delayReadoutLabel;
        juce::Label pluginNameLabel;

        juce::TextButton loadBtn { "Load" };
        juce::TextButton clearBtn { "CLR" };
        juce::TextButton guiBtn { "GUI" };
        juce::TextButton bypassBtn { "BYP" };

        juce::TextButton phaseBtn { juce::CharPointer_UTF8 ("\xc3\x98") };
        juce::TextButton muteBtn { "M" };
        juce::TextButton soloBtn { "S" };

        juce::Label lpLabel { {}, "LPF" };
        juce::Slider lpSlider;
        juce::Label hpLabel { {}, "HPF" };
        juce::Slider hpSlider;
        juce::Label pnLabel { {}, "PAN" };
        juce::Slider pnSlider;
        juce::Label gainLabel { {}, "DB" };
        juce::Slider gainSlider;

        std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> subdivAtt;
        std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> bypassAtt;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> lpAtt;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> hpAtt;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> pnAtt;
        std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> phaseAtt;
        std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> muteAtt;
        std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> soloAtt;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> gainAtt;
        std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> sleepAtt;

        bool rowMode = true;
        bool sleepingState = false;
        bool mutedState = false;
        juce::Rectangle<float> badgeBounds;
        juce::Point<float> ledCentre;
        std::array<float, 4> stageArrowPos { 0.0f, 0.0f, 0.0f, 0.0f };

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (TapStrip)
    };

    void timerCallback() override;
    int getTopBarHeight() const noexcept;
    void applyDynamicWindowLimits (bool snapToIdealSize);
    void layoutTaps();
    void openHostWindow (int tapIndex);
    void closeHostWindow (int tapIndex);
    void closeAllHostWindows();
    void openScannerDialog();
    void closeScannerDialog();
    void launchFileChooserForTap (int tapIndex);

    MegaDelayProcessor& proc;
    MegaDelayLookAndFeel lookAndFeel;
    juce::TooltipWindow tooltipWindow { this, 350 };

    BossBrandBadge brandBadge;
    juce::Label bpmStatusLabel { {}, "" };

    juce::Label timeLabel { {}, "Time" };
    juce::Slider timeSlider;
    juce::TextButton serialModeBtn { "Parallel" };

    juce::Label feedbackLabel { {}, "Feedback" };
    juce::Slider feedbackSlider;
    juce::Label mixLabel { {}, "Mix" };
    juce::Slider mixSlider;

    juce::TextButton killDryBtn { "Kill Dry" };
    juce::TextButton trailsBtn { "Trails" };
    juce::TextButton removeTapBtn { "-" };
    juce::Label tapCountLabel { {}, "8 Taps" };
    juce::TextButton addTapBtn { "+" };
    LayoutModeButton layoutToggleBtn;
    juce::TextButton scanBtn { "Scan" };
    LimiterLed limiterLed;
    juce::TextButton panicBtn { "Panic" };

    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> timeAtt;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> feedbackAtt;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> mixAtt;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> killDryAtt;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> trailsAtt;

    MultitapTimeline timeline;
    RoutingDiagram routingDiagram;
    juce::Viewport tapViewport;
    juce::Component tapContainer;
    bool stackVertical = true;
    bool routingViewOpen = false;
    bool routingCircularMode = false;
    int lastDisplayedTaps = -1;
    bool updatingWindowLimits = false;

    std::array<std::unique_ptr<TapStrip>, kNumTaps> tapStrips;
    std::array<std::unique_ptr<juce::DocumentWindow>, kNumTaps> hostWindows;
    juce::Component::SafePointer<juce::DialogWindow> scannerWindow;
    std::unique_ptr<juce::FileChooser> activeFileChooser;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MegaDelayEditor)
};
