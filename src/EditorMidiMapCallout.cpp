#include "PluginEditor.h"
#include "EditorUiHelpers.h"

namespace
{
struct MidiTargetOption
{
    const char* id;
    const char* label;
};

constexpr std::array<MidiTargetOption, 21> kMidiTargetOptions {{
    { "timeMs",        "Time (ms)" },
    { "feedback",      "Feedback" },
    { "mix",           "Mix" },
    { "rigMacro0",     "Rig Macro 1" },
    { "rigMacro1",     "Rig Macro 2" },
    { "rigMacro2",     "Rig Macro 3" },
    { "rigMacro3",     "Rig Macro 4" },
    { "__warp",        "WARP (Hold)" },
    { "__rubber",      "Rubber (Hold)" },
    { "__brake",       "Brake (Hold)" },
    { "__abToggle",    "A/B Channel Switch" },
    { "__tapTempo",    "Tap Tempo" },
    { "vstMacro",      "VST Macro" },
    { "abMorph",       "A/B Morph" },
    { "duck",          "Duck" },
    { "preampDrive",   "Preamp Drive" },
    { "echoDensity",   "Echo Density" },
    { "clockModDepth", "Clock Mod Depth" },
    { "freqShiftHz",   "Freq Shift Hz" },
    { "masterFuzz",    "Master Fuzz" },
    { "combDecay",     "Comb Decay" }
}};

class MidiMapCallout : public EditorOwnedCallout,
                       private juce::ListBoxModel,
                       private juce::Timer
{
public:
    MidiMapCallout (MegaDelayProcessor& processor, std::function<void()> onChangedCb)
        : proc (&processor), onChanged (std::move (onChangedCb))
    {
        setSize (516, 360);

        configureSmallLabel (titleLabel, juce::Justification::centredLeft, 12.0f, juce::Colour (kTextPrimary));
        titleLabel.setText ("MIDI CC & EXPRESSION MAP", juce::dontSendNotification);
        addAndMakeVisible (titleLabel);

        configureVfdLabel (lastCcLabel, juce::Justification::centredRight, 11.0f);
        lastCcLabel.setText ("LAST CC: --", juce::dontSendNotification);
        addAndMakeVisible (lastCcLabel);

        configureSmallLabel (targetLabel, juce::Justification::centredLeft, 10.5f, juce::Colour (kTextSecond));
        targetLabel.setText ("TARGET", juce::dontSendNotification);
        addAndMakeVisible (targetLabel);

        juce::StringArray targetNames;
        for (const auto& opt : kMidiTargetOptions)
            targetNames.add (opt.label);
        configureVfdComboBox (targetBox, targetNames, "MIDI mapping target");
        targetBox.setSelectedId (1, juce::dontSendNotification);
        addAndMakeVisible (targetBox);

        configureActionButton (learnBtn);
        learnBtn.setTooltip ("Learn next MIDI CC");
        learnBtn.getProperties().set ("chickletHasLed", true);
        learnBtn.getProperties().set ("chickletLedColour", static_cast<int> (kSoloAmber));
        learnBtn.onClick = [this]
        {
            if (proc == nullptr)
                return;
            if (proc->isMidiLearning())
            {
                proc->cancelMidiLearn();
            }
            else
            {
                const int sel = juce::jlimit (0, static_cast<int> (kMidiTargetOptions.size()) - 1, targetBox.getSelectedId() - 1);
                proc->startMidiLearn (kMidiTargetOptions[static_cast<size_t> (sel)].id);
            }
            refreshFromProcessor();
        };
        addAndMakeVisible (learnBtn);

        configureActionButton (addExprBtn);
        addExprBtn.setTooltip ("Bind Expression CC11");
        addExprBtn.onClick = [this]
        {
            if (proc == nullptr)
                return;
            const int sel = juce::jlimit (0, static_cast<int> (kMidiTargetOptions.size()) - 1, targetBox.getSelectedId() - 1);
            MegaDelayProcessor::MidiCcMapping m;
            m.ccNumber = 11; // Standard Expression Pedal
            m.channel = 0;
            m.targetId = kMidiTargetOptions[static_cast<size_t> (sel)].id;
            m.minVal = 0.0f;
            m.maxVal = 1.0f;
            m.invert = false;
            proc->addOrUpdateMidiMapping (m);
            refreshFromProcessor();
            if (onChanged != nullptr) onChanged();
        };
        addAndMakeVisible (addExprBtn);

        configureActionButton (clearAllBtn);
        clearAllBtn.setTooltip ("Clear all mappings");
        clearAllBtn.onClick = [this]
        {
            if (proc == nullptr)
                return;
            proc->clearMidiMappings();
            refreshFromProcessor();
            if (onChanged != nullptr) onChanged();
        };
        addAndMakeVisible (clearAllBtn);

        configureSmallLabel (hintLabel, juce::Justification::centredLeft, 10.5f, juce::Colour (kTextMuted));
        hintLabel.setText ("Right-click Time, Feedback, Mix, or Rig knobs for quick MIDI Learn.", juce::dontSendNotification);
        addAndMakeVisible (hintLabel);

        listBox.setModel (this);
        listBox.setRowHeight (28);
        listBox.setColour (juce::ListBox::backgroundColourId, juce::Colour (kBgVfdScreen));
        listBox.setColour (juce::ListBox::outlineColourId, juce::Colour (kVfdBezel));
        listBox.setOutlineThickness (1);
        addAndMakeVisible (listBox);

        configureActionButton (invertBtn);
        invertBtn.setTooltip ("Invert selected range");
        invertBtn.onClick = [this] { toggleSelectedInvert(); };
        addAndMakeVisible (invertBtn);

        configureActionButton (removeBtn);
        removeBtn.setTooltip ("Remove selected mapping");
        removeBtn.onClick = [this] { removeSelectedRow(); };
        addAndMakeVisible (removeBtn);

        configureSmallLabel (minLbl, juce::Justification::centredLeft, 10.5f, juce::Colour (kTextSecond));
        minLbl.setText ("MIN", juce::dontSendNotification);
        addAndMakeVisible (minLbl);
        configureLinearSlider (minSlider, juce::Slider::LinearHorizontal, 42, 18);
        minSlider.setRange (0.0, 1.0, 0.01);
        minSlider.setTooltip ("Mapping min value");
        configurePercentSliderFormatting (minSlider);
        minSlider.updateText();
        minSlider.onValueChange = [this] { updateSelectedRange(); };
        addAndMakeVisible (minSlider);

        configureSmallLabel (maxLbl, juce::Justification::centredLeft, 10.5f, juce::Colour (kTextSecond));
        maxLbl.setText ("MAX", juce::dontSendNotification);
        addAndMakeVisible (maxLbl);
        configureLinearSlider (maxSlider, juce::Slider::LinearHorizontal, 42, 18);
        maxSlider.setRange (0.0, 1.0, 0.01);
        maxSlider.setValue (1.0, juce::dontSendNotification);
        maxSlider.setTooltip ("Mapping max value");
        configurePercentSliderFormatting (maxSlider);
        maxSlider.updateText();
        maxSlider.onValueChange = [this] { updateSelectedRange(); };
        addAndMakeVisible (maxSlider);

        refreshFromProcessor();
        startTimerHz (15);
    }

    ~MidiMapCallout() override
    {
        stopTimer();
        listBox.setModel (nullptr);
        setLookAndFeel (nullptr);
        onChanged = nullptr;
    }

    void detachFromProcessor() override
    {
        stopTimer();
        listBox.setModel (nullptr);
        setLookAndFeel (nullptr);
        onChanged = nullptr;
        if (proc != nullptr)
            proc->cancelMidiLearn();
        proc = nullptr;
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (juce::Colour (kBgSurface));
        g.setColour (juce::Colour (kBorderHair));
        g.drawRect (getLocalBounds(), 1);
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (12, 10);
        auto hdr = r.removeFromTop (24);
        lastCcLabel.setBounds (hdr.removeFromRight (150));
        titleLabel.setBounds (hdr);
        r.removeFromTop (6);

        auto ctrlRow = r.removeFromTop (26);
        targetLabel.setBounds (ctrlRow.removeFromLeft (52));
        targetBox.setBounds (ctrlRow.removeFromLeft (148));
        ctrlRow.removeFromLeft (6);
        learnBtn.setBounds (ctrlRow.removeFromLeft (92));
        ctrlRow.removeFromLeft (6);
        addExprBtn.setBounds (ctrlRow.removeFromLeft (104));
        ctrlRow.removeFromLeft (6);
        clearAllBtn.setBounds (ctrlRow);

        r.removeFromTop (6);
        hintLabel.setBounds (r.removeFromTop (18));
        r.removeFromTop (6);

        auto foot = r.removeFromBottom (26);
        r.removeFromBottom (8);
        listBox.setBounds (r);

        minLbl.setBounds (foot.removeFromLeft (30));
        minSlider.setBounds (foot.removeFromLeft (130));
        foot.removeFromLeft (8);
        maxLbl.setBounds (foot.removeFromLeft (34));
        maxSlider.setBounds (foot.removeFromLeft (130));
        foot.removeFromLeft (8);
        invertBtn.setBounds (foot.removeFromLeft (64));
        foot.removeFromLeft (6);
        removeBtn.setBounds (foot);
    }

private:
    int getNumRows() override { return static_cast<int> (cachedMappings.size()); }

    void paintListBoxItem (int row, juce::Graphics& g, int width, int height, bool selected) override
    {
        if (row < 0 || row >= static_cast<int> (cachedMappings.size()))
            return;

        const auto& m = cachedMappings[static_cast<size_t> (row)];
        g.fillAll (selected ? juce::Colour (0x3074c69d)
                            : ((row % 2 == 0) ? juce::Colour (kBgVfdScreen) : juce::Colour (0xff101513)));

        g.setFont (juce::FontOptions ("Google Sans", 11.5f, juce::Font::plain));
        g.setColour (juce::Colour (kVfdAccent));
        const juce::String ccStr = "CC " + juce::String (m.ccNumber)
                                 + (m.channel > 0 ? (" Ch " + juce::String (m.channel)) : " Omni");
        g.drawText (ccStr, 8, 0, 108, height, juce::Justification::centredLeft, true);

        g.setColour (juce::Colour (kVfdText));
        g.drawText (MegaDelayProcessor::getMidiTargetDisplayName (m.targetId),
                    120, 0, width - 256, height, juce::Justification::centredLeft, true);

        g.setColour (juce::Colour (kVfdTextSecond));
        const juce::String rng = juce::String (juce::roundToInt (m.minVal * 100.0f)) + "%.."
                               + juce::String (juce::roundToInt (m.maxVal * 100.0f)) + "%"
                               + (m.invert ? " INV" : "");
        g.drawText (rng, width - 132, 0, 124, height, juce::Justification::centredRight, true);
    }

    void selectedRowsChanged (int lastRowSelected) override
    {
        syncSelectedEditors (lastRowSelected);
    }

    void syncSelectedEditors (int row)
    {
        const bool valid = row >= 0 && row < static_cast<int> (cachedMappings.size());
        minSlider.setEnabled (valid);
        maxSlider.setEnabled (valid);
        invertBtn.setEnabled (valid);
        removeBtn.setEnabled (valid);
        if (valid)
        {
            const auto& m = cachedMappings[static_cast<size_t> (row)];
            suppressSliderWrite = true;
            minSlider.setValue (m.minVal, juce::dontSendNotification);
            maxSlider.setValue (m.maxVal, juce::dontSendNotification);
            suppressSliderWrite = false;
            invertBtn.setButtonText (m.invert ? "Inv: ON" : "Invert");
        }
        else
        {
            invertBtn.setButtonText ("Invert");
        }
    }

    void updateSelectedRange()
    {
        if (suppressSliderWrite || proc == nullptr)
            return;
        const int row = listBox.getSelectedRow();
        if (row < 0 || row >= static_cast<int> (cachedMappings.size()))
            return;
        auto m = cachedMappings[static_cast<size_t> (row)];
        m.minVal = static_cast<float> (minSlider.getValue());
        m.maxVal = static_cast<float> (maxSlider.getValue());
        proc->addOrUpdateMidiMapping (m);
        refreshFromProcessor();
        if (onChanged != nullptr) onChanged();
    }

    void toggleSelectedInvert()
    {
        if (proc == nullptr)
            return;
        const int row = listBox.getSelectedRow();
        if (row < 0 || row >= static_cast<int> (cachedMappings.size()))
            return;
        auto m = cachedMappings[static_cast<size_t> (row)];
        m.invert = ! m.invert;
        proc->addOrUpdateMidiMapping (m);
        refreshFromProcessor();
        if (onChanged != nullptr) onChanged();
    }

    void removeSelectedRow()
    {
        if (proc == nullptr)
            return;
        const int row = listBox.getSelectedRow();
        if (row < 0 || row >= static_cast<int> (cachedMappings.size()))
            return;
        proc->removeMidiMappingAt (row);
        refreshFromProcessor();
        if (onChanged != nullptr) onChanged();
    }

    void refreshFromProcessor()
    {
        if (proc == nullptr)
            return;
        const int prevRow = listBox.getSelectedRow();
        cachedMappings = proc->getMidiMappings();
        listBox.updateContent();
        if (! cachedMappings.empty())
            listBox.selectRow (juce::jlimit (0, static_cast<int> (cachedMappings.size()) - 1, prevRow < 0 ? 0 : prevRow));
        else
            listBox.deselectAllRows();
        syncSelectedEditors (listBox.getSelectedRow());

        const bool learning = proc->isMidiLearning();
        learnBtn.setButtonText (learning ? "Move CC..." : "Learn CC");
        learnBtn.getProperties().set ("chickletLedOn", learning);
        learnBtn.repaint();

        const int lastCc = proc->getLastReceivedMidiCc();
        lastMidiMapVersion = proc->getMidiMapVersion();
        lastLearningState = learning;
        lastShownCc = lastCc;
        if (lastCc >= 0)
        {
            const int pct = juce::roundToInt (proc->getLastReceivedMidiCcValue() * 100.0f);
            lastShownPct = pct;
            lastCcLabel.setText ("LAST: CC" + juce::String (lastCc) + " (" + juce::String (pct) + "%)", juce::dontSendNotification);
        }
        else
        {
            lastShownPct = -1;
            lastCcLabel.setText ("LAST CC: --", juce::dontSendNotification);
        }
    }

    void timerCallback() override
    {
        if (proc == nullptr)
            return;
        const uint64_t mapVer = proc->getMidiMapVersion();
        const bool learning = proc->isMidiLearning();
        const int lastCc = proc->getLastReceivedMidiCc();
        const int pct = (lastCc >= 0) ? juce::roundToInt (proc->getLastReceivedMidiCcValue() * 100.0f) : -1;

        if (mapVer != lastMidiMapVersion || learning != lastLearningState)
        {
            refreshFromProcessor();
            if (onChanged != nullptr) onChanged();
            return;
        }
        if (lastCc != lastShownCc || pct != lastShownPct)
        {
            lastShownCc = lastCc;
            lastShownPct = pct;
            if (lastCc >= 0)
                lastCcLabel.setText ("LAST: CC" + juce::String (lastCc) + " (" + juce::String (pct) + "%)", juce::dontSendNotification);
            else
                lastCcLabel.setText ("LAST CC: --", juce::dontSendNotification);
        }
    }

    juce::WeakReference<MegaDelayProcessor> proc;
    std::function<void()> onChanged;
    std::vector<MegaDelayProcessor::MidiCcMapping> cachedMappings;
    uint64_t lastMidiMapVersion = 0;
    int lastShownCc = -2;
    int lastShownPct = -2;
    bool lastLearningState = false;
    bool suppressSliderWrite = false;

    juce::Label titleLabel;
    juce::Label lastCcLabel;
    juce::Label targetLabel;
    juce::ComboBox targetBox;
    juce::TextButton learnBtn { "Learn CC" };
    juce::TextButton addExprBtn { "+ Expr CC11" };
    juce::TextButton clearAllBtn { "Clear" };
    juce::Label hintLabel;
    juce::ListBox listBox { "MidiMappingsList" };
    juce::Label minLbl;
    juce::Slider minSlider;
    juce::Label maxLbl;
    juce::Slider maxSlider;
    juce::TextButton invertBtn { "Invert" };
    juce::TextButton removeBtn { "Remove" };
};
} // namespace

void MegaDelayEditor::showMidiMapCallout()
{
    juce::Component::SafePointer<MegaDelayEditor> safeEd (this);
    auto content = std::make_unique<MidiMapCallout> (proc, [safeEd]
    {
        if (safeEd != nullptr)
            safeEd->repaint();
    });
    const auto target = midiMapBtn.isShowing()
                            ? getLocalArea (&midiMapBtn, midiMapBtn.getLocalBounds())
                            : juce::Rectangle<int> (getWidth() - 100, 38, 48, 26);
    launchStyledCallout (*this, lookAndFeel, std::move (content), target);
}

std::unique_ptr<juce::Component> MegaDelayEditor::createMidiMapCalloutForTest()
{
    auto content = std::make_unique<MidiMapCallout> (proc, nullptr);
    content->setLookAndFeel (&lookAndFeel);
    applyCalloutLabelMetrics (*content);
    return content;
}

void MegaDelayEditor::showParamMidiLearnMenu (const juce::String& targetId, juce::Component& anchor)
{
    juce::PopupMenu menu;
    menu.setLookAndFeel (&lookAndFeel);
    const auto name = MegaDelayProcessor::getMidiTargetDisplayName (targetId);
    const bool learningThis = proc.isMidiLearning() && proc.getMidiLearnTargetId() == targetId;
    menu.addItem (1, learningThis ? ("Cancel MIDI Learn (" + name + ")") : ("MIDI Learn: " + name));
    menu.addItem (2, "Bind Expression Pedal (CC 11)");
    menu.addItem (3, "Clear MIDI CC for " + name);
    menu.addSeparator();
    menu.addItem (4, "Open MIDI Map...");

    juce::Component::SafePointer<MegaDelayEditor> safeEd (this);
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&anchor),
                        [safeEd, targetId, learningThis] (int id)
                        {
                            if (safeEd == nullptr || id <= 0)
                                return;
                            if (id == 1)
                            {
                                if (learningThis)
                                    safeEd->proc.cancelMidiLearn();
                                else
                                    safeEd->proc.startMidiLearn (targetId);
                            }
                            else if (id == 2)
                            {
                                MegaDelayProcessor::MidiCcMapping m;
                                m.ccNumber = 11;
                                m.channel = 0;
                                m.targetId = targetId;
                                safeEd->proc.addOrUpdateMidiMapping (m);
                            }
                            else if (id == 3)
                            {
                                safeEd->proc.removeMidiMappingsForTarget (targetId);
                            }
                            else if (id == 4)
                            {
                                safeEd->showMidiMapCallout();
                            }
                        });
}
