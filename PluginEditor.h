#pragma once

#include "PluginProcessor.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <array>
#include <memory>

class MegaDelayEditor : public juce::AudioProcessorEditor,
                        private juce::Timer
{
public:
    explicit MegaDelayEditor (MegaDelayProcessor& processor);
    ~MegaDelayEditor() override;

    void paint (juce::Graphics& g) override;
    void resized() override;

private:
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
        juce::ComboBox subdivBox;
        juce::Label delayReadoutLabel;
        juce::Label pluginNameLabel;

        juce::TextButton loadBtn { "Load" };
        juce::TextButton clearBtn { "Clr" };
        juce::TextButton guiBtn { "GUI" };
        juce::TextButton bypassBtn { "Byp" };

        juce::Label loLabel { {}, "Lo" };
        juce::Label hiLabel { {}, "Hi" };
        juce::Slider loCutSlider;
        juce::Slider hiCutSlider;

        juce::Label panLabel { {}, "Pan" };
        juce::Slider panSlider;
        juce::TextButton phaseBtn { juce::CharPointer_UTF8 ("\xc3\x98") };

        juce::TextButton muteBtn { "M" };
        juce::TextButton soloBtn { "S" };

        juce::Label gainLabel { {}, "Gain" };
        juce::Slider gainSlider;

        std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> subdivAtt;
        std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> bypassAtt;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> loCutAtt;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> hiCutAtt;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> panAtt;
        std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> phaseAtt;
        std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> muteAtt;
        std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> soloAtt;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> gainAtt;
        std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> sleepAtt;

        bool rowMode = true;
        bool sleepingState = false;

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (TapStrip)
    };

    void timerCallback() override;
    void layoutTaps();
    void openHostWindow (int tapIndex);
    void closeHostWindow (int tapIndex);
    void closeAllHostWindows();
    void openScannerDialog();
    void closeScannerDialog();
    void launchFileChooserForTap (int tapIndex);

    MegaDelayProcessor& proc;
    juce::LookAndFeel_V4 lookAndFeel;

    juce::Label brandTitleLabel { {}, "MegaDelay" };
    juce::Label bpmStatusLabel { {}, "Free" };

    juce::Label timeLabel { {}, "Time" };
    juce::Slider timeSlider;
    juce::TextButton syncBtn { "Sync" };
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
    juce::TextButton layoutToggleBtn { "Rows" };
    juce::TextButton scanBtn { "Scan" };
    juce::TextButton panicBtn { "Panic" };

    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> timeAtt;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> syncAtt;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> serialAtt;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> feedbackAtt;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> mixAtt;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> killDryAtt;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> trailsAtt;

    juce::Viewport tapViewport;
    juce::Component tapContainer;
    bool stackVertical = true;
    int lastDisplayedTaps = -1;

    std::array<std::unique_ptr<TapStrip>, kNumTaps> tapStrips;
    std::array<std::unique_ptr<juce::DocumentWindow>, kNumTaps> hostWindows;
    juce::Component::SafePointer<juce::DialogWindow> scannerWindow;
    std::unique_ptr<juce::FileChooser> activeFileChooser;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MegaDelayEditor)
};
