#pragma once

#include "PluginProcessor.h"
#include "MultitapTimeline.h"
#include "RoutingDiagram.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <array>
#include <functional>
#include <memory>

class MegaDelayEditor : public juce::AudioProcessorEditor,
                        public juce::FileDragAndDropTarget,
                        private juce::Timer
{
public:
    explicit MegaDelayEditor (MegaDelayProcessor& processor);
    ~MegaDelayEditor() override;

    void paint (juce::Graphics& g) override;
    void paintOverChildren (juce::Graphics& g) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress& key) override;
    void setScaleFactor (float newScale) override;

    // File drag-and-drop (.vst3 / .component / .clap / .mdpreset)
    bool isInterestedInFileDrag (const juce::StringArray& files) override;
    void fileDragEnter (const juce::StringArray& files, int x, int y) override;
    void fileDragMove (const juce::StringArray& files, int x, int y) override;
    void fileDragExit (const juce::StringArray& files) override;
    void filesDropped (const juce::StringArray& files, int x, int y) override;
    bool handleDroppedFilesForTest (const juce::StringArray& files, juce::Point<int> pos);

    void applyUiZoom (float zoom, bool persist = true);
    float getUiZoom() const noexcept { return uiZoomFactor; }
    void applyUiTheme (bool lightTheme, bool persist = true);
    bool isUiLightThemeActive() const noexcept;
    static void notifyTapPluginReplaced (const MegaDelayProcessor& ownerProc, int tapIndex);
    static void notifyGlobalSlotPluginReplaced (const MegaDelayProcessor& ownerProc, int globalSlotIndex);

    bool isRoutingViewVisible() const noexcept { return routingViewOpen; }
    bool isRoutingCircularMode() const noexcept { return routingCircularMode; }
    bool isVoiceDrawerVisible() const noexcept { return voiceDrawerOpen && ! routingViewOpen && ! rigViewOpen; }
    bool isRigViewVisible() const noexcept { return rigViewOpen; }
    void toggleRoutingView();
    void toggleVoiceDrawer();
    void setRigViewVisible (bool visible);
    void toggleRigView();
    void showPresetMenu();
    void refreshUiForTest() { timerCallback(); }
    std::unique_ptr<juce::Component> createZoneCLabCalloutForTest (int initialTab = 0);
    std::unique_ptr<juce::Component> createMidiMapCalloutForTest();
    std::unique_ptr<juce::Component> createPresetBrowserCalloutForTest();
    std::unique_ptr<juce::Component> createTapVoiceCalloutForTest (int tapIndex = 0);
    std::unique_ptr<juce::Component> createRigMacroEditorCalloutForTest();
    std::unique_ptr<juce::Component> createGlobalInsertsCalloutForTest();
    void showMidiMapCallout();
    void showPresetBrowserCallout();
    void showRigMacroEditorCallout();
    void showParamMidiLearnMenu (const juce::String& targetId, juce::Component& anchor);
    void registerMidiLearnTarget (juce::Component& comp, const juce::String& targetId);
    juce::DialogWindow* getScannerDialogWindow() const noexcept { return scannerWindow.getComponent(); }

    std::function<void (int tapIndex)> onShowLoadMenuForTest;
    std::function<void (int presetCount)> onShowPresetMenuForTest;

private:
    class MegaDelayLookAndFeel : public juce::LookAndFeel_V4
    {
    public:
        void setProcessor (MegaDelayProcessor* p) noexcept { procPtr = p; }
        void drawButtonBackground (juce::Graphics& g, juce::Button& button,
                                   const juce::Colour& backgroundColour,
                                   bool shouldDrawButtonAsHighlighted,
                                   bool shouldDrawButtonAsDown) override;
        void drawButtonText (juce::Graphics& g, juce::TextButton& button,
                             bool shouldDrawButtonAsHighlighted, bool shouldDrawButtonAsDown) override;
        void drawLinearSlider (juce::Graphics& g, int x, int y, int width, int height,
                               float sliderPos, float minSliderPos, float maxSliderPos,
                               juce::Slider::SliderStyle style, juce::Slider& slider) override;
        void drawRotarySlider (juce::Graphics& g, int x, int y, int width, int height,
                               float sliderPosProportional, float rotaryStartAngle,
                               float rotaryEndAngle, juce::Slider& slider) override;
        int getSliderThumbRadius (juce::Slider& slider) override;
        void drawComboBox (juce::Graphics& g, int width, int height, bool isButtonDown,
                           int buttonX, int buttonY, int buttonW, int buttonH,
                           juce::ComboBox& box) override;
        void positionComboBoxText (juce::ComboBox& box, juce::Label& label) override;
        juce::Label* createSliderTextBox (juce::Slider& slider) override;
        void drawLabel (juce::Graphics& g, juce::Label& label) override;

    private:
        MegaDelayProcessor* procPtr = nullptr;
    };

    class BrandBadge : public juce::Component,
                       public juce::SettableTooltipClient
    {
    public:
        BrandBadge();
        void paint (juce::Graphics& g) override;
        void resized() override;
        void mouseUp (const juce::MouseEvent& e) override;

        std::function<void()> onClick;

    private:
        std::unique_ptr<juce::Drawable> badgeSvg;
        std::unique_ptr<juce::Drawable> lightBadgeSvg;
        juce::Label buildTimeLabel { {}, "" };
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

    class TapResourceMeter : public juce::Component,
                             public juce::SettableTooltipClient
    {
    public:
        TapResourceMeter() = default;
        void updateMetrics (int tapIndex, float cpuPercent, size_t ramBytes);
        float getCpuPercent() const noexcept { return cpuPct; }
        size_t getRamBytes() const noexcept { return ramUsed; }
        void paint (juce::Graphics& g) override;

    private:
        float cpuPct = 0.0f;
        size_t ramUsed = 0;
    };

    class MomentaryChickletButton : public juce::TextButton
    {
    public:
        explicit MomentaryChickletButton (const juce::String& text);
        ~MomentaryChickletButton() override;

        std::function<void (bool)> onHoldChanged;
        void setHeld (bool shouldBeHeld);
        bool isHeld() const noexcept { return held; }

        void mouseDown (const juce::MouseEvent& e) override;
        void mouseUp (const juce::MouseEvent& e) override;
        void visibilityChanged() override;

    private:
        bool held = false;
    };

    struct MidiLearnSlider : public juce::Slider
    {
        void mouseDown (const juce::MouseEvent& e) override
        {
            if (e.mods.isPopupMenu() || e.mods.isRightButtonDown())
                return;
            juce::Slider::mouseDown (e);
        }
        void mouseDrag (const juce::MouseEvent& e) override
        {
            if (e.mods.isPopupMenu() || e.mods.isRightButtonDown())
                return;
            juce::Slider::mouseDrag (e);
        }
        void mouseUp (const juce::MouseEvent& e) override
        {
            if (e.mods.isPopupMenu() || e.mods.isRightButtonDown())
                return;
            juce::Slider::mouseUp (e);
        }
    };

    struct MidiLearnButton : public juce::TextButton
    {
        using juce::TextButton::TextButton;
        void mouseDown (const juce::MouseEvent& e) override
        {
            if (e.mods.isPopupMenu() || e.mods.isRightButtonDown())
                return;
            juce::TextButton::mouseDown (e);
        }
        void mouseDrag (const juce::MouseEvent& e) override
        {
            if (e.mods.isPopupMenu() || e.mods.isRightButtonDown())
                return;
            juce::TextButton::mouseDrag (e);
        }
        void mouseUp (const juce::MouseEvent& e) override
        {
            if (e.mods.isPopupMenu() || e.mods.isRightButtonDown())
                return;
            juce::TextButton::mouseUp (e);
        }
    };

    class ZoneBDrawer : public juce::Component
    {
    public:
        ZoneBDrawer (MegaDelayEditor& ownerEditor, MegaDelayProcessor& processor);
        ~ZoneBDrawer() override;

        void paint (juce::Graphics& g) override;
        void resized() override;
        void releaseMomentarySwitches();
        void refreshMacroMapState();
        void showGlobalMacroMap();
        void showTapShapeCallout();
        void showLooperCallout();
        void showTempoSyncCallout();
        void showToneStereoCallout();
        void showTapeWearCallout();
        void showHarmonyModCallout();
        void showClockModCallout();
        void showSpectralFxCallout();
        void showZoneCLabCallout (int initialTab = 0);
        void showGlobalInsertsCallout();

    private:
        MegaDelayEditor& editor;
        MegaDelayProcessor& proc;

        juce::Label spacingLabel { {}, "GRID" };
        juce::ComboBox spacingBox;
        juce::TextButton shapeBtn { "Shape" };
        juce::Label taperLabel { {}, "TAPER" };
        juce::Slider taperSlider;
        juce::Label dragLabel { {}, "DRAG" };
        juce::Slider dragSlider;

        juce::Label preampLabel { {}, "PRE" };
        juce::ComboBox preampBox;
        juce::Label driveLabel { {}, "DRIVE" };
        juce::Slider driveSlider;
        juce::Label swellLabel { {}, "SWELL" };
        juce::Slider swellSlider;

        juce::Label dacLabel { {}, "DAC" };
        juce::ComboBox dacBox;
        juce::Label clockLabel { {}, "CLK" };
        juce::ComboBox clockBox;

        juce::Label duckLabel { {}, "DUCK" };
        juce::Slider duckSlider;
        juce::TextButton sidechainBtn { "SC" };
        juce::TextButton fbCompBtn { "FB Comp" };
        juce::TextButton freezeBtn { "Freeze" };
        juce::TextButton loopBtn { "Loop" };
        juce::TextButton delayOffBtn { "Dly Off" };

        juce::Label holdLabel { {}, "HOLD" };
        MomentaryChickletButton rubberBtn { "Rubber" };
        MomentaryChickletButton brakeBtn { "Brake" };
        MomentaryChickletButton warpBtn { "Warp" };

        juce::Label macroLabel { {}, "MACRO" };
        juce::Slider vstMacroSlider;
        juce::TextButton macroMapBtn { "Map" };

        juce::Label xoverLabel { {}, "XOVR" };
        juce::ComboBox xoverBox;
        juce::Label xoverFreqLabel { {}, "XHZ" };
        juce::Slider xoverFreqSlider;
        juce::Label stereoLabel { {}, "STEREO" };
        juce::ComboBox stereoBox;
        juce::Label widthLabel { {}, "WIDTH" };
        juce::Slider widthSlider;

        juce::Label eraLabel { {}, "ERA" };
        juce::ComboBox eraBox;
        juce::Label densityLabel { {}, "DENS" };
        juce::Slider densitySlider;
        juce::Label morphLabel { {}, "MORPH" };
        juce::TextButton snapABtn { "Set A" };
        juce::Slider abMorphSlider;
        juce::TextButton snapBBtn { "Set B" };

        juce::TextButton timeBtn { "Time" };
        juce::TextButton toneBtn { "Tone" };
        juce::TextButton modBtn { "Mod" };
        juce::TextButton wearBtn { "Wear" };
        juce::TextButton harmBtn { "Harm" };
        juce::TextButton shiftBtn { "Shift" };
        juce::TextButton labBtn { "Lab" };
        juce::TextButton insBtn { "Ins" };

        std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> spacingAtt;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> taperAtt;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> dragAtt;
        std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> preampAtt;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> driveAtt;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> swellAtt;
        std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> dacAtt;
        std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> clockAtt;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> duckAtt;
        std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> sidechainAtt;
        std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> fbCompAtt;
        std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> freezeAtt;
        std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> delayOffAtt;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> vstMacroAtt;
        std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> xoverModeAtt;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> xoverFreqAtt;
        std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> stereoModeAtt;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> stereoWidthAtt;
        std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> eraModeAtt;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> echoDensityAtt;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> abMorphAtt;

        std::array<float, 6> vertDividers { 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f };
        int numRows = 4;
        float liveDuckGrDb = 0.0f;

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ZoneBDrawer)
    };

    class RigFaceplateView : public juce::Component
    {
    public:
        RigFaceplateView (MegaDelayEditor& ownerEditor, MegaDelayProcessor& processor);
        ~RigFaceplateView() override;

        void syncFromProcessor();
        void tickAnimation();
        void releaseMomentarySwitches();
        void enforceLabelMetrics();
        void paint (juce::Graphics& g) override;
        void resized() override;

    private:
        void configureRotaryKnob (juce::Slider& s, const juce::String& tooltip);
        juce::Rectangle<float> getEnclosureBounds() const noexcept;

        MegaDelayEditor& editor;
        MegaDelayProcessor& proc;

        juce::TextButton prevRigBtn { "<" };
        juce::ComboBox rigSelectorBox;
        juce::TextButton nextRigBtn { ">" };
        juce::TextButton browseRigsBtn { "Browse" };
        juce::TextButton editRigBtn { "Edit" };
        juce::Label subtitleLabel;

        juce::TextButton routeParBtn  { "Par" };
        juce::TextButton routePingBtn { "Ping" };
        juce::TextButton routeSerBtn  { "Ser" };
        juce::TextButton lockCoreBtn  { "Lock" };
        juce::TextButton diveInBtn    { "Dive In" };

        juce::Label timeNameLbl { {}, "TIME" };
        juce::Label fbNameLbl   { {}, "FEEDBACK" };
        juce::Label mixNameLbl  { {}, "MIX" };
        MidiLearnSlider timeKnob;
        MidiLearnSlider fbKnob;
        MidiLearnSlider mixKnob;

        std::array<juce::Label, 4> macroNameLbls;
        std::array<MidiLearnSlider, 4> macroKnobs;

        MidiLearnButton tapTempoBtn { "TAP" };
        MomentaryChickletButton warpFootBtn { "WARP" };

        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> timeAtt;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> fbAtt;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> mixAtt;
        std::array<std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment>, 4> macroAtts;
        std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> lockCoreAtt;

        juce::Rectangle<float> vfdRect;
        float coreDividerX = 0.0f;
        float tapFlashEnv = 0.0f;
        int syncedRigIndex = -99;
        uint64_t syncedRigVersion = 0;
        uint64_t lastStatusFingerprint = 0;
        juce::String syncedRigSignature;
        bool suppressingCombo = false;

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (RigFaceplateView)
    };

    class TapStrip : public juce::Component,
                     public juce::TooltipClient
    {
    public:
        TapStrip (MegaDelayEditor& ownerEditor, MegaDelayProcessor& processor, int tapIndex);
        ~TapStrip() override;

        juce::String getTooltip() override;
        void paint (juce::Graphics& g) override;
        void resized() override;
        void mouseMove (const juce::MouseEvent& e) override;
        void mouseExit (const juce::MouseEvent& e) override;
        void mouseDown (const juce::MouseEvent& e) override;
        void mouseDrag (const juce::MouseEvent& e) override;
        void mouseUp (const juce::MouseEvent& e) override;
        void mouseDoubleClick (const juce::MouseEvent& e) override;

        void setRowMode (bool isRowMode);
        bool isFxBayActive() const noexcept { return fxBayActive; }
        void setFxBayActive (bool active);
        bool isFxExpanded() const noexcept { return fxExpanded; }
        void setFxExpanded (bool expanded);
        void refreshDynamicState (bool guiWindowOpen);
        void showLoadMenu();
        void showMacroPicker();
        void showTapVoiceCallout();
        void triggerLoadOrClear();
        juce::Rectangle<float> getBadgeBounds() const noexcept { return badgeBounds; }

        bool isEditingTapName() const noexcept { return nameEditor != nullptr; }
        juce::TextEditor* getActiveNameEditor() noexcept { return nameEditor.get(); }
        void beginNameEdit();
        void commitNameEdit();
        void cancelNameEdit();

        bool isEditingTapDelay() const noexcept { return delayEditor != nullptr; }
        juce::TextEditor* getActiveDelayEditor() noexcept { return delayEditor.get(); }
        void beginDelayEdit();
        void commitDelayEdit();
        void cancelDelayEdit();

    private:
        void updateNameEditorBounds();
        void updateDelayEditorBounds();
        void updateBayVisibility();

        MegaDelayEditor& editor;
        MegaDelayProcessor& proc;
        int index;

        juce::Label titleLabel;
        std::unique_ptr<juce::TextEditor> nameEditor;
        juce::String editingOriginalName;
        juce::uint32 editingStartMs = 0;

        std::unique_ptr<juce::TextEditor> delayEditor;
        juce::String editingDelayInitialText;
        juce::uint32 delayEditingStartMs = 0;

        juce::TextButton fxBtn { "FX" };
        juce::TextButton sleepBtn { "" };
        juce::TextButton sourceBtn { "" };
        juce::ComboBox subdivBox;
        juce::Label delayReadoutLabel;
        juce::Label pluginNameLabel;

        juce::TextButton pluginActionBtn { "Load" };
        juce::TextButton guiBtn { "GUI" };
        juce::TextButton bypassBtn { "BYP" };
        juce::TextButton dspBtn { "VOX" };
        TapResourceMeter resourceMeter;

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

        // Expandable Zone B per-tap playhead & voicing controls
        juce::TextButton revBtn { "REV" };
        juce::Label pitchLabel { {}, "PITCH" };
        juce::ComboBox pitchBox;
        juce::Label fltLabel { {}, "FLT" };
        juce::ComboBox fltModeBox;
        juce::Label bandLabel { {}, "BAND" };
        juce::ComboBox bandBox;
        juce::Label msLabel { {}, "CH" };
        juce::ComboBox msBox;
        juce::TextButton macBtn { "MAC" };
        juce::TextButton tapModBtn { "MOD" };
        juce::Label resLabel { {}, "RES" };
        juce::Slider resSlider;
        juce::Label dispLabel { {}, "DISP" };
        juce::Slider dispSlider;
        juce::Label atkLabel { {}, "ATK" };
        juce::Slider atkSlider;
        juce::Label vstMixLabel { {}, "MIX" };
        juce::Slider vstMixSlider;

        std::unique_ptr<juce::ParameterAttachment> subdivAtt;
        bool ignoreSubdivChange = false;
        std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> bypassAtt;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> lpAtt;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> hpAtt;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> pnAtt;
        std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> phaseAtt;
        std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> muteAtt;
        std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> soloAtt;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> gainAtt;
        std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> sleepAtt;

        std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> revAtt;
        std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> pitchAtt;
        std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> fltModeAtt;
        std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> bandAtt;
        std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> msAtt;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> resAtt;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> dispAtt;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> atkAtt;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> vstMixAtt;

        bool constructing = true;
        bool rowMode = true;
        bool fxBayActive = false;
        bool fxExpanded = false;
        bool badgeHovered = false;
        bool sleepingState = false;
        bool mutedState = false;
        bool lastHasPlugin = false;
        bool lastGuiOpen = false;
        int lastDelayTenths = -1;
        juce::String lastTitleDisplay;
        juce::uint32 lastTitleColourArgb = 0;
        std::atomic<float>* rawMute = nullptr;
        std::atomic<float>* rawScaleDeg = nullptr;
        std::atomic<float>* rawDetune = nullptr;
        std::atomic<float>* rawClkRate = nullptr;
        std::atomic<float>* rawTransRev = nullptr;
        std::atomic<float>* rawModTarget = nullptr;
        std::atomic<float>* rawModDepth = nullptr;
        bool reorderDragCandidate = false;
        bool reorderDragging = false;
        float fxDividerY = 0.0f;
        juce::Rectangle<float> badgeBounds;
        int badgeClickToken = 0;
        juce::Point<float> ledCentre;
        std::array<float, 4> stageArrowPos { 0.0f, 0.0f, 0.0f, 0.0f };

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (TapStrip)
    };

    void timerCallback() override;
    int getTopBarHeight() const noexcept;
    int getVoiceDrawerHeight() const noexcept;
    void onTapFxExpansionChanged();
    void updateTapStripDragReorder (int fromIndex, juce::Point<float> posInTapContainer);
    void commitTapStripDragReorder();
    void cancelTapStripDragReorder();
    void updateLookAndFeelColourScheme();
    void refreshThemeFromGlobal();
    void closeOutOfRangeHostWindows (int activeTaps);
    void applyDynamicWindowLimits (bool snapToIdealSize);
    void layoutTaps();
    void refreshAfterPresetLoaded();
    void showSavePresetCallout();
    void openTapGuiOrLoadMenu (int tapIndex);
    void openHostWindow (int tapIndex);
    void closeHostWindow (int tapIndex);
    void openGlobalHostWindow (int globalSlotIndex);
    void closeGlobalHostWindow (int globalSlotIndex);
    void closeAllHostWindows();
    void openScannerDialog();
    void closeScannerDialog();
    void launchFileChooserForTap (int tapIndex);
    void launchFileChooserForGlobalSlot (int globalSlotIndex);
    void showPluginQuickLoaderForGlobalSlot (int globalSlotIndex, juce::Rectangle<int> anchorInEditor);
    void updateFileDropVisual (const juce::StringArray& files, juce::Point<int> pos);
    bool processDroppedFiles (const juce::StringArray& files, juce::Point<int> pos);

    MegaDelayProcessor& proc;
    struct ThemeInitGuard
    {
        explicit ThemeInitGuard (bool light) noexcept;
    } themeInitGuard;
    struct MidiLearnMouseListener : public juce::MouseListener
    {
        MegaDelayEditor& owner;
        explicit MidiLearnMouseListener (MegaDelayEditor& ed) : owner (ed) {}
        void mouseDown (const juce::MouseEvent& e) override
        {
            if ((e.mods.isPopupMenu() || e.mods.isRightButtonDown()) && e.eventComponent != nullptr)
            {
                // Walk parent chain so right-clicking Slider child text-box Labels opens MIDI Learn too.
                for (auto* c = e.eventComponent; c != nullptr; c = c->getParentComponent())
                {
                    const auto tid = c->getProperties()["midiTargetId"].toString();
                    if (tid.isNotEmpty())
                    {
                        owner.showParamMidiLearnMenu (tid, *c);
                        break;
                    }
                    if (c == &owner)
                        break;
                }
            }
        }
    };
    MidiLearnMouseListener midiLearnMouseListener { *this };
    MegaDelayLookAndFeel lookAndFeel;
    juce::TooltipWindow tooltipWindow { this, 350 };

    BrandBadge brandBadge;

    juce::Label timeLabel { {}, "Time" };
    MidiLearnSlider timeSlider;
    juce::TextButton serialModeBtn { "Parallel" };

    juce::Label feedbackLabel { {}, "Feedback" };
    MidiLearnSlider feedbackSlider;
    juce::Label mixLabel { {}, "Mix" };
    MidiLearnSlider mixSlider;

    juce::TextButton killDryBtn { "Kill Dry" };
    juce::TextButton trailsBtn { "Trails" };
    juce::Label fbTapLabel { {}, "FB Tap:" };
    juce::TextButton fbSourceBtn { "Last" };
    juce::TextButton removeTapBtn { "-" };
    juce::Label tapCountLabel { {}, "8 Taps" };
    juce::TextButton addTapBtn { "+" };
    juce::TextButton voiceDrawerBtn { "Voice" };
    LayoutModeButton layoutToggleBtn;
    juce::TextButton presetBtn { "Preset" };
    juce::TextButton scanBtn { "Plugins" };
    LimiterLed limiterLed;
    juce::TextButton panicBtn { "Panic" };
    juce::TextButton undoBtn { "<" };
    juce::TextButton redoBtn { ">" };
    MidiLearnButton abCompareBtn { "A" };
    juce::TextButton abCopyBtn { "A>B" };
    juce::TextButton midiMapBtn { "MIDI" };

    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> timeAtt;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> feedbackAtt;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> mixAtt;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> killDryAtt;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> trailsAtt;

    ZoneBDrawer voiceDrawer;
    MultitapTimeline timeline;
    RoutingDiagram routingDiagram;
    RigFaceplateView rigFaceplate;
    juce::Viewport tapViewport;
    juce::Component tapContainer;
    bool stackVertical = true;
    bool routingViewOpen = false;
    bool routingCircularMode = false;
    bool voiceDrawerOpen = false;
    bool rigViewOpen = false;
    int lastDisplayedTaps = -1;
    int lastTopBarActiveTaps = -1;
    bool lastTopBarAutoScanning = false;
    bool lastTopBarCanUndo = false;
    bool lastTopBarCanRedo = false;
    bool lastTopBarHasMidiMaps = false;
    uint64_t lastTopBarStateRev = 0;
    uint64_t lastTopBarMidiVer = 0;
    uint64_t lastParamIndRev = 0;
    bool lastHadClapMod = false;
    int dragReorderFromIndex = -1;
    int dragReorderTargetIndex = -1;

    enum class FileDropKind { None, Preset, TapPlugin, GlobalPlugin };
    FileDropKind fileDropKind = FileDropKind::None;
    int fileDropTargetIndex = 0;
    juce::Rectangle<int> fileDropHighlightRect;
    juce::String fileDropLabel;
    float hostScaleFactor = 1.0f;
    float uiZoomFactor = 1.0f;
    bool updatingWindowLimits = false;
    bool constructing = true;

    std::array<std::unique_ptr<TapStrip>, kNumTaps> tapStrips;
    std::array<std::unique_ptr<juce::DocumentWindow>, kNumTaps> hostWindows;
    std::array<std::unique_ptr<juce::DocumentWindow>, MegaDelayProcessor::kNumGlobalSlots> globalHostWindows;
    juce::Component::SafePointer<juce::DialogWindow> scannerWindow;
    std::unique_ptr<juce::FileChooser> activeFileChooser;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MegaDelayEditor)
};
