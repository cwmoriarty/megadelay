#include "PluginEditor.h"
#include "EditorUiHelpers.h"
#include <cmath>

namespace
{
class PluginQuickLoader : public EditorOwnedCallout,
                          private juce::ListBoxModel
{
public:
    PluginQuickLoader (MegaDelayProcessor& processor,
                       std::function<void (const juce::PluginDescription&)> onPickPlugin,
                       std::function<void()> onOpenManager,
                       std::function<void()> onLoadFile)
        : proc (&processor),
          pickCallback (std::move (onPickPlugin)),
          managerCallback (std::move (onOpenManager)),
          fileCallback (std::move (onLoadFile))
    {
        searchBox.setMultiLine (false);
        searchBox.setReturnKeyStartsNewLine (false);
        searchBox.setScrollbarsShown (false);
        searchBox.setWantsKeyboardFocus (true);
        searchBox.setFont (juce::FontOptions ("Google Sans", 12.0f, juce::Font::plain));
        searchBox.setIndents (6, 4);
        searchBox.setBorder (juce::BorderSize<int> (1));
        searchBox.setColour (juce::TextEditor::backgroundColourId, juce::Colour (kBgVfdScreen));
        searchBox.setColour (juce::TextEditor::textColourId, juce::Colour (kVfdAccent));
        searchBox.setColour (juce::TextEditor::highlightColourId, juce::Colour (0x4474c69d));
        searchBox.setColour (juce::TextEditor::highlightedTextColourId, juce::Colour (0xffffffff));
        searchBox.setColour (juce::TextEditor::outlineColourId, juce::Colour (kVfdBezel));
        searchBox.setColour (juce::TextEditor::focusedOutlineColourId, juce::Colour (kAccentGreen));
        searchBox.setTextToShowWhenEmpty ("Type to filter plugins...", juce::Colour (kTextMuted));
        searchBox.setTooltip ("Filter available plugins");
        searchBox.onTextChange = [this] { rebuildList(); };
        searchBox.onNavigationKey = [this] (const juce::KeyPress& key) -> bool
        {
            if (key == juce::KeyPress::downKey)
            {
                if (! filtered.isEmpty())
                    listBox.selectRow (juce::jlimit (0, filtered.size() - 1, listBox.getSelectedRow() + 1));
                return true;
            }
            if (key == juce::KeyPress::upKey)
            {
                if (! filtered.isEmpty())
                    listBox.selectRow (juce::jlimit (0, filtered.size() - 1, listBox.getSelectedRow() - 1));
                return true;
            }
            if (key == juce::KeyPress::returnKey)
            {
                const int sel = listBox.getSelectedRow();
                if (juce::isPositiveAndBelow (sel, filtered.size()))
                    chooseRow (sel);
                return true;
            }
            if (key == juce::KeyPress::escapeKey)
            {
                dismissParentCallOut();
                return true;
            }
            return false;
        };
        addAndMakeVisible (searchBox);

        listBox.setModel (this);
        listBox.setRowHeight (26);
        listBox.setColour (juce::ListBox::backgroundColourId, juce::Colour (kBgVfdScreen));
        listBox.setColour (juce::ListBox::outlineColourId, juce::Colour (kBorderHair));
        listBox.setOutlineThickness (1);
        addAndMakeVisible (listBox);

        configureSmallLabel (emptyLabel, juce::Justification::centred, 11.5f, juce::Colour (kTextMuted));
        emptyLabel.setInterceptsMouseClicks (false, false);
        addAndMakeVisible (emptyLabel);

        configureActionButton (manageBtn);
        manageBtn.setTooltip ("Open plugin manager");
        manageBtn.onClick = [this]
        {
            auto cb = managerCallback;
            dismissParentCallOut();
            if (cb != nullptr)
                cb();
        };
        addAndMakeVisible (manageBtn);

        configureActionButton (fileBtn);
        fileBtn.setTooltip ("Load plugin file");
        fileBtn.onClick = [this]
        {
            auto cb = fileCallback;
            dismissParentCallOut();
            if (cb != nullptr)
                cb();
        };
        addAndMakeVisible (fileBtn);

        setSize (336, 332);
        rebuildList();

        juce::Component::SafePointer<juce::TextEditor> safeSearch (&searchBox);
        juce::MessageManager::callAsync ([safeSearch]
        {
            if (safeSearch != nullptr && safeSearch->isShowing())
                safeSearch->grabKeyboardFocus();
        });
    }

    ~PluginQuickLoader() override
    {
        detachFromProcessor();
    }

    void detachFromProcessor() override
    {
        searchBox.onTextChange = nullptr;
        searchBox.onNavigationKey = nullptr;
        manageBtn.onClick = nullptr;
        fileBtn.onClick = nullptr;
        listBox.setModel (nullptr);
        pickCallback = nullptr;
        managerCallback = nullptr;
        fileCallback = nullptr;
        proc = nullptr;
        setLookAndFeel (nullptr);
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (juce::Colour (kBgSurface));
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (8);
        searchBox.setBounds (r.removeFromTop (28));
        r.removeFromTop (6);

        auto footer = r.removeFromBottom (26);
        const int halfW = (footer.getWidth() - 6) / 2;
        manageBtn.setBounds (footer.removeFromLeft (halfW));
        footer.removeFromLeft (6);
        fileBtn.setBounds (footer);

        r.removeFromBottom (6);
        listBox.setBounds (r);
        emptyLabel.setBounds (r.reduced (10));
    }

    int getNumRows() override
    {
        return filtered.size();
    }

    void paintListBoxItem (int rowNumber, juce::Graphics& g, int width, int height, bool rowIsSelected) override
    {
        if (! juce::isPositiveAndBelow (rowNumber, filtered.size()))
            return;

        const auto& desc = filtered.getReference (rowNumber);
        const auto rowRect = juce::Rectangle<float> (0.0f, 0.0f, static_cast<float> (width), static_cast<float> (height));

        if (rowIsSelected)
        {
            g.setColour (juce::Colour (kAccentGreen));
            g.fillRect (rowRect.reduced (1.0f, 0.5f));
        }

        const auto fmtShort = desc.pluginFormatName.containsIgnoreCase ("AudioUnit") ? juce::String ("AU")
                                                                                     : desc.pluginFormatName;
        const float badgeW = 38.0f;
        const juce::Rectangle<float> fmtBox (static_cast<float> (width) - badgeW - 6.0f, 4.0f, badgeW, static_cast<float> (height) - 8.0f);
        g.setColour (rowIsSelected ? juce::Colour (0x26000000) : juce::Colour (0xff202624));
        g.fillRoundedRectangle (fmtBox, 2.0f);
        g.setFont (juce::FontOptions ("Google Sans", 9.5f, juce::Font::bold));
        g.setColour (rowIsSelected ? juce::Colour (kAccentInk) : juce::Colour (kVfdAccent));
        g.drawText (fmtShort, fmtBox, juce::Justification::centred, false);

        const int textAvailW = juce::jmax (40, width - static_cast<int> (badgeW) - 18);
        const int nameW = (textAvailW * 62) / 100;
        g.setFont (juce::FontOptions ("Google Sans", 11.5f, juce::Font::bold));
        g.setColour (rowIsSelected ? juce::Colour (kAccentInk) : juce::Colour (kVfdText));
        g.drawFittedText (desc.name, 8, 0, nameW, height, juce::Justification::centredLeft, 1, 1.0f);

        g.setFont (juce::FontOptions ("Google Sans", 10.5f, juce::Font::plain));
        g.setColour (rowIsSelected ? juce::Colour (kAccentInk).withAlpha (0.8f) : juce::Colour (kVfdTextSecond));
        g.drawFittedText (desc.manufacturerName, 8 + nameW + 6, 0, textAvailW - nameW - 6, height, juce::Justification::centredRight, 1, 1.0f);
    }

    void listBoxItemClicked (int row, const juce::MouseEvent&) override
    {
        if (juce::isPositiveAndBelow (row, filtered.size()))
            chooseRow (row);
    }

    void returnKeyPressed (int lastRowSelected) override
    {
        if (juce::isPositiveAndBelow (lastRowSelected, filtered.size()))
            chooseRow (lastRowSelected);
    }

private:
    void rebuildList()
    {
        if (proc == nullptr)
            return;

        filtered = proc->getFilteredKnownPlugins (searchBox.getText(), true);
        listBox.updateContent();
        if (! filtered.isEmpty())
            listBox.selectRow (0);

        const bool noneScanned = proc->getKnownPlugins().getNumTypes() == 0;
        emptyLabel.setText (noneScanned ? "No scanned plugins yet — click Plugins..."
                                        : "No matching enabled plugins",
                            juce::dontSendNotification);
        emptyLabel.setVisible (filtered.isEmpty());
        listBox.repaint();
    }

    void chooseRow (int row)
    {
        if (! juce::isPositiveAndBelow (row, filtered.size()))
            return;

        const auto chosen = filtered[row];
        auto cb = pickCallback;
        dismissParentCallOut();
        if (cb != nullptr)
            cb (chosen);
    }

    void dismissParentCallOut()
    {
        if (auto* callOut = findParentComponentOfClass<juce::CallOutBox>())
            callOut->dismiss();
    }

    juce::WeakReference<MegaDelayProcessor> proc;
    std::function<void (const juce::PluginDescription&)> pickCallback;
    std::function<void()> managerCallback;
    std::function<void()> fileCallback;

    QuickFilterSearchBox searchBox { "QuickPluginFilter" };
    juce::ListBox listBox { "QuickPluginList" };
    juce::Label emptyLabel { {}, "" };
    juce::TextButton manageBtn { "Plugins..." };
    juce::TextButton fileBtn { "Load File..." };
    juce::Array<juce::PluginDescription> filtered;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PluginQuickLoader)
};

class TapMacroPickerCallout : public EditorOwnedCallout,
                              private juce::ListBoxModel
{
public:
    TapMacroPickerCallout (MegaDelayProcessor& processor, int tapIndex, std::function<void()> onChanged)
        : proc (&processor), tapIdx (tapIndex), changedCallback (std::move (onChanged))
    {
        auto& apvts = processor.getAPVTS();
        const auto& slot = processor.getSlot (tapIdx);
        const auto headerText = "Tap " + juce::String (tapIdx + 1).paddedLeft ('0', 2) + " \xc2\xb7 "
                              + (slot.hasInstance() ? slot.getPluginName() : juce::String ("No plugin loaded"));
        headerLabel.setText (headerText, juce::dontSendNotification);
        configureSmallLabel (headerLabel, juce::Justification::centredLeft, 11.5f,
                             slot.hasInstance() ? juce::Colour (kAccentGreen) : juce::Colour (kTextSecond));
        addAndMakeVisible (headerLabel);

        searchBox.setMultiLine (false);
        searchBox.setReturnKeyStartsNewLine (false);
        searchBox.setScrollbarsShown (false);
        searchBox.setWantsKeyboardFocus (true);
        searchBox.setFont (juce::FontOptions ("Google Sans", 11.5f, juce::Font::plain));
        searchBox.setIndents (6, 4);
        searchBox.setBorder (juce::BorderSize<int> (1));
        searchBox.setColour (juce::TextEditor::backgroundColourId, juce::Colour (kBgVfdScreen));
        searchBox.setColour (juce::TextEditor::textColourId, juce::Colour (kVfdAccent));
        searchBox.setColour (juce::TextEditor::highlightColourId, juce::Colour (0x4474c69d));
        searchBox.setColour (juce::TextEditor::highlightedTextColourId, juce::Colour (0xffffffff));
        searchBox.setColour (juce::TextEditor::outlineColourId, juce::Colour (kVfdBezel));
        searchBox.setColour (juce::TextEditor::focusedOutlineColourId, juce::Colour (kAccentGreen));
        searchBox.setTextToShowWhenEmpty ("Type to filter parameters...", juce::Colour (kTextMuted));
        searchBox.setTooltip ("Filter plugin parameters");
        searchBox.onTextChange = [this] { rebuildList(); };
        searchBox.onNavigationKey = [this] (const juce::KeyPress& key) -> bool
        {
            if (key == juce::KeyPress::downKey)
            {
                if (! entries.isEmpty())
                    listBox.selectRow (juce::jlimit (0, entries.size() - 1, listBox.getSelectedRow() + 1));
                return true;
            }
            if (key == juce::KeyPress::upKey)
            {
                if (! entries.isEmpty())
                    listBox.selectRow (juce::jlimit (0, entries.size() - 1, listBox.getSelectedRow() - 1));
                return true;
            }
            if (key == juce::KeyPress::returnKey)
            {
                const int sel = listBox.getSelectedRow();
                if (juce::isPositiveAndBelow (sel, entries.size()))
                    chooseRow (sel);
                return true;
            }
            if (key == juce::KeyPress::escapeKey)
            {
                if (auto* callOut = findParentComponentOfClass<juce::CallOutBox>())
                    callOut->dismiss();
                return true;
            }
            return false;
        };
        addAndMakeVisible (searchBox);

        listBox.setModel (this);
        listBox.setRowHeight (24);
        listBox.setColour (juce::ListBox::backgroundColourId, juce::Colour (kBgVfdScreen));
        listBox.setColour (juce::ListBox::outlineColourId, juce::Colour (kBorderHair));
        listBox.setOutlineThickness (1);
        addAndMakeVisible (listBox);

        const auto prefix = "tap" + juce::String (tapIdx);
        configureSmallLabel (minLabel, juce::Justification::centredLeft, 10.5f, juce::Colour (kTextSecond));
        addAndMakeVisible (minLabel);
        configureLinearSlider (minSlider, juce::Slider::LinearHorizontal, 44, 18);
        minSlider.setTooltip ("Macro minimum range");
        addAndMakeVisible (minSlider);
        minAtt = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (apvts, prefix + "macroMin", minSlider);
        configurePercentSliderFormatting (minSlider);
        minSlider.updateText();
        minSlider.onValueChange = [this] { reapplyMacroNow(); };

        configureSmallLabel (maxLabel, juce::Justification::centredLeft, 10.5f, juce::Colour (kTextSecond));
        addAndMakeVisible (maxLabel);
        configureLinearSlider (maxSlider, juce::Slider::LinearHorizontal, 44, 18);
        maxSlider.setTooltip ("Macro maximum range");
        addAndMakeVisible (maxSlider);
        maxAtt = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (apvts, prefix + "macroMax", maxSlider);
        configurePercentSliderFormatting (maxSlider);
        maxSlider.updateText();
        maxSlider.onValueChange = [this] { reapplyMacroNow(); };

        setSize (332, 308);
        rebuildList();

        juce::Component::SafePointer<juce::TextEditor> safeSearch (&searchBox);
        juce::MessageManager::callAsync ([safeSearch]
        {
            if (safeSearch != nullptr && safeSearch->isShowing())
                safeSearch->grabKeyboardFocus();
        });
    }

    ~TapMacroPickerCallout() override
    {
        detachFromProcessor();
    }

    void detachFromProcessor() override
    {
        searchBox.onTextChange = nullptr;
        searchBox.onNavigationKey = nullptr;
        minSlider.onValueChange = nullptr;
        maxSlider.onValueChange = nullptr;
        minAtt.reset();
        maxAtt.reset();
        listBox.setModel (nullptr);
        changedCallback = nullptr;
        proc = nullptr;
        setLookAndFeel (nullptr);
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (juce::Colour (kBgSurface));
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (8);
        headerLabel.setBounds (r.removeFromTop (18));
        r.removeFromTop (4);
        searchBox.setBounds (r.removeFromTop (26));
        r.removeFromTop (6);

        auto rangeArea = r.removeFromBottom (48);
        auto rowMin = rangeArea.removeFromTop (22);
        minLabel.setBounds (rowMin.removeFromLeft (32));
        minSlider.setBounds (rowMin);
        rangeArea.removeFromTop (4);
        auto rowMax = rangeArea;
        maxLabel.setBounds (rowMax.removeFromLeft (32));
        maxSlider.setBounds (rowMax);

        r.removeFromBottom (6);
        listBox.setBounds (r);
    }

    int getNumRows() override { return entries.size(); }

    void paintListBoxItem (int rowNumber, juce::Graphics& g, int width, int height, bool rowIsSelected) override
    {
        if (proc == nullptr || ! juce::isPositiveAndBelow (rowNumber, entries.size()))
            return;

        const auto& item = entries.getReference (rowNumber);
        const bool isActiveTarget = (item.index == proc->getTapMacroParamIndex (tapIdx));
        const auto rowRect = juce::Rectangle<float> (0.0f, 0.0f, static_cast<float> (width), static_cast<float> (height));

        if (isActiveTarget)
        {
            g.setColour (juce::Colour (kAccentGreen));
            g.fillRect (rowRect.reduced (1.0f, 0.5f));
        }
        else if (rowIsSelected)
        {
            g.setColour (juce::Colour (0xff232c28));
            g.fillRect (rowRect.reduced (1.0f, 0.5f));
        }

        g.setFont (juce::FontOptions ("Google Sans", 11.5f, isActiveTarget ? juce::Font::bold : juce::Font::plain));
        g.setColour (isActiveTarget ? juce::Colour (kAccentInk) : juce::Colour (kVfdText));
        g.drawFittedText (item.name, 8, 0, juce::jmax (24, width - 16), height, juce::Justification::centredLeft, 1, 1.0f);
    }

    void listBoxItemClicked (int row, const juce::MouseEvent&) override
    {
        if (juce::isPositiveAndBelow (row, entries.size()))
            chooseRow (row);
    }

    void returnKeyPressed (int lastRowSelected) override
    {
        if (juce::isPositiveAndBelow (lastRowSelected, entries.size()))
            chooseRow (lastRowSelected);
    }

private:
    void rebuildList()
    {
        if (proc == nullptr)
            return;

        entries.clear();
        const auto q = searchBox.getText().trim();
        if (q.isEmpty() || juce::String ("Auto (First Parameter)").containsIgnoreCase (q))
            entries.add ({ -1, "Auto (First Parameter)" });

        const auto allParams = proc->getSlot (tapIdx).getAutomatableParameters();
        for (const auto& p : allParams)
        {
            if (q.isEmpty() || p.name.containsIgnoreCase (q))
                entries.add (p);
        }

        listBox.updateContent();
        const int activeIdx = proc->getTapMacroParamIndex (tapIdx);
        int rowToSelect = 0;
        for (int i = 0; i < entries.size(); ++i)
        {
            if (entries[i].index == activeIdx)
            {
                rowToSelect = i;
                break;
            }
        }
        if (! entries.isEmpty())
            listBox.selectRow (rowToSelect);
        listBox.repaint();
    }

    void chooseRow (int row)
    {
        if (proc == nullptr || ! juce::isPositiveAndBelow (row, entries.size()))
            return;

        proc->setTapMacroParamIndex (tapIdx, entries[row].index);
        reapplyMacroNow();
        listBox.repaint();
    }

    void reapplyMacroNow()
    {
        if (proc == nullptr)
            return;
        if (const auto* macroPtr = proc->getAPVTS().getRawParameterValue ("vstMacro"))
            proc->applyVstMacroEscalation (macroPtr->load (std::memory_order_relaxed));
        if (changedCallback != nullptr)
            changedCallback();
    }

    juce::WeakReference<MegaDelayProcessor> proc;
    int tapIdx = 0;
    std::function<void()> changedCallback;

    juce::Label headerLabel;
    QuickFilterSearchBox searchBox { "MacroParamFilter" };
    juce::ListBox listBox { "MacroParamList" };
    juce::Label minLabel { {}, "MIN" };
    juce::Slider minSlider;
    juce::Label maxLabel { {}, "MAX" };
    juce::Slider maxSlider;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> minAtt;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> maxAtt;
    juce::Array<HostedSlot::HostedParamInfo> entries;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (TapMacroPickerCallout)
};

class GlobalMacroMapCallout : public EditorOwnedCallout
{
public:
    GlobalMacroMapCallout (MegaDelayProcessor& processor, std::function<void()> onChanged)
        : proc (&processor), changedCallback (std::move (onChanged))
    {
        headerLabel.setText ("MACRO PARAMETER MAPPING", juce::dontSendNotification);
        configureSmallLabel (headerLabel, juce::Justification::centredLeft, 11.0f, juce::Colour (kTextSecond));
        addAndMakeVisible (headerLabel);

        viewport.setViewedComponent (&container, false);
        viewport.setScrollBarsShown (true, false);
        addAndMakeVisible (viewport);

        auto& apvts = processor.getAPVTS();
        const int activeTaps = processor.getActiveTapCount();
        for (int i = 0; i < activeTaps; ++i)
        {
            auto row = std::make_unique<TapMapRow>();
            const auto& slot = processor.getSlot (i);
            const auto plugStr = slot.hasInstance() ? slot.getPluginName() : juce::String ("Empty");
            row->tapLabel.setText (juce::String (i + 1).paddedLeft ('0', 2) + " \xc2\xb7 " + plugStr, juce::dontSendNotification);
            configureSmallLabel (row->tapLabel, juce::Justification::centredLeft, 11.0f,
                                 slot.hasInstance() ? juce::Colour (kAccentGreen) : juce::Colour (kTextMuted));
            container.addAndMakeVisible (row->tapLabel);

            configureActionButton (row->targetBtn);
            row->targetBtn.setButtonText (slot.getMacroTargetLabel (processor.getTapMacroParamIndex (i)));
            row->targetBtn.setTooltip ("Choose macro parameter");
            const int capturedTap = i;
            auto* rawBtn = &row->targetBtn;
            row->targetBtn.onClick = [this, capturedTap, rawBtn]
            {
                showParamMenuForTap (capturedTap, *rawBtn);
            };
            container.addAndMakeVisible (row->targetBtn);

            const auto prefix = "tap" + juce::String (i);
            configureSmallLabel (row->minLabel, juce::Justification::centredRight, 10.0f, juce::Colour (kTextSecond));
            container.addAndMakeVisible (row->minLabel);
            configureLinearSlider (row->minSlider, juce::Slider::LinearHorizontal, 38, 18);
            row->minSlider.setTooltip ("Macro minimum range");
            container.addAndMakeVisible (row->minSlider);
            row->minAtt = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (apvts, prefix + "macroMin", row->minSlider);
            configurePercentSliderFormatting (row->minSlider);
            row->minSlider.updateText();
            row->minSlider.onValueChange = [this] { notifyChanged(); };

            configureSmallLabel (row->maxLabel, juce::Justification::centredRight, 10.0f, juce::Colour (kTextSecond));
            container.addAndMakeVisible (row->maxLabel);
            configureLinearSlider (row->maxSlider, juce::Slider::LinearHorizontal, 38, 18);
            row->maxSlider.setTooltip ("Macro maximum range");
            container.addAndMakeVisible (row->maxSlider);
            row->maxAtt = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (apvts, prefix + "macroMax", row->maxSlider);
            configurePercentSliderFormatting (row->maxSlider);
            row->maxSlider.updateText();
            row->maxSlider.onValueChange = [this] { notifyChanged(); };

            rows.push_back (std::move (row));
        }

        const std::array<const char*, MegaDelayProcessor::kNumGlobalSlots> gNames { "FB", "MSTR", "ODD", "EVEN" };
        const std::array<const char*, MegaDelayProcessor::kNumGlobalSlots> gPrefixes { "fbInsert", "masterWet", "oddInsert", "evenInsert" };
        for (int g = 0; g < MegaDelayProcessor::kNumGlobalSlots; ++g)
        {
            auto row = std::make_unique<TapMapRow>();
            row->isGlobalSlot = true;
            row->slotIndex = g;
            const auto& slot = processor.getGlobalSlot (g);
            const auto plugStr = slot.hasInstance() ? slot.getPluginName() : juce::String ("Empty");
            row->tapLabel.setText (juce::String (gNames[static_cast<size_t> (g)]) + " \xc2\xb7 " + plugStr, juce::dontSendNotification);
            configureSmallLabel (row->tapLabel, juce::Justification::centredLeft, 11.0f,
                                 slot.hasInstance() ? juce::Colour (kAccentGreen) : juce::Colour (kTextMuted));
            container.addAndMakeVisible (row->tapLabel);

            configureActionButton (row->targetBtn);
            row->targetBtn.setButtonText (slot.getMacroTargetLabel (processor.getGlobalSlotMacroParamIndex (g)));
            row->targetBtn.setTooltip ("Choose macro parameter");
            auto* rawBtn = &row->targetBtn;
            row->targetBtn.onClick = [this, g, rawBtn]
            {
                showParamMenuForGlobalSlot (g, *rawBtn);
            };
            container.addAndMakeVisible (row->targetBtn);

            const juce::String prefix (gPrefixes[static_cast<size_t> (g)]);
            configureSmallLabel (row->minLabel, juce::Justification::centredRight, 10.0f, juce::Colour (kTextSecond));
            container.addAndMakeVisible (row->minLabel);
            configureLinearSlider (row->minSlider, juce::Slider::LinearHorizontal, 38, 18);
            row->minSlider.setTooltip ("Macro minimum range");
            container.addAndMakeVisible (row->minSlider);
            row->minAtt = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (apvts, prefix + "MacroMin", row->minSlider);
            configurePercentSliderFormatting (row->minSlider);
            row->minSlider.updateText();
            row->minSlider.onValueChange = [this] { notifyChanged(); };

            configureSmallLabel (row->maxLabel, juce::Justification::centredRight, 10.0f, juce::Colour (kTextSecond));
            container.addAndMakeVisible (row->maxLabel);
            configureLinearSlider (row->maxSlider, juce::Slider::LinearHorizontal, 38, 18);
            row->maxSlider.setTooltip ("Macro maximum range");
            container.addAndMakeVisible (row->maxSlider);
            row->maxAtt = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (apvts, prefix + "MacroMax", row->maxSlider);
            configurePercentSliderFormatting (row->maxSlider);
            row->maxSlider.updateText();
            row->maxSlider.onValueChange = [this] { notifyChanged(); };

            rows.push_back (std::move (row));
        }

        const int idealH = juce::jlimit (140, 420, 42 + static_cast<int> (rows.size()) * 30);
        setSize (476, idealH);
    }

    ~GlobalMacroMapCallout() override
    {
        detachFromProcessor();
    }

    void detachFromProcessor() override
    {
        for (auto& r : rows)
        {
            if (r != nullptr)
            {
                r->targetBtn.onClick = nullptr;
                r->minSlider.onValueChange = nullptr;
                r->maxSlider.onValueChange = nullptr;
                r->minAtt.reset();
                r->maxAtt.reset();
            }
        }
        changedCallback = nullptr;
        proc = nullptr;
        setLookAndFeel (nullptr);
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (juce::Colour (kBgSurface));
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (8);
        headerLabel.setBounds (r.removeFromTop (18));
        r.removeFromTop (6);
        viewport.setBounds (r);

        const int rowH = 26;
        const int gap = 4;
        const int totalH = static_cast<int> (rows.size()) * rowH + juce::jmax (0, static_cast<int> (rows.size()) - 1) * gap;
        const int scrollW = totalH > r.getHeight() ? viewport.getScrollBarThickness() : 0;
        const int contentW = juce::jmax (380, r.getWidth() - scrollW);
        container.setSize (contentW, juce::jmax (r.getHeight(), totalH));

        int y = 0;
        for (auto& row : rows)
        {
            auto line = juce::Rectangle<int> (0, y, contentW, rowH);
            row->tapLabel.setBounds (line.removeFromLeft (98));
            line.removeFromLeft (4);
            row->targetBtn.setBounds (line.removeFromLeft (126).withSizeKeepingCentre (126, 22));
            line.removeFromLeft (6);

            const int sliderW = juce::jmax (72, (line.getWidth() - 26 - 6 - 28) / 2);
            row->minLabel.setBounds (line.removeFromLeft (26));
            row->minSlider.setBounds (line.removeFromLeft (sliderW));
            line.removeFromLeft (6);
            row->maxLabel.setBounds (line.removeFromLeft (28));
            row->maxSlider.setBounds (line);
            y += rowH + gap;
        }
    }

private:
    struct TapMapRow
    {
        bool isGlobalSlot = false;
        int slotIndex = 0;
        juce::Label tapLabel;
        juce::TextButton targetBtn;
        juce::Label minLabel { {}, "MIN" };
        juce::Slider minSlider;
        juce::Label maxLabel { {}, "MAX" };
        juce::Slider maxSlider;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> minAtt;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> maxAtt;
    };

    void showParamMenuForTap (int tapIdx, juce::TextButton& btn)
    {
        if (proc == nullptr)
            return;

        juce::PopupMenu menu;
        menu.setLookAndFeel (&getLookAndFeel());
        const int cur = proc->getTapMacroParamIndex (tapIdx);
        menu.addItem (1, "Auto (First Parameter)", true, cur < 0);

        const auto params = proc->getSlot (tapIdx).getAutomatableParameters();
        if (! params.empty())
        {
            menu.addSeparator();
            for (const auto& p : params)
                menu.addItem (100 + p.index, p.name, true, p.index == cur);
        }

        juce::Component::SafePointer<GlobalMacroMapCallout> safeThis (this);
        juce::Component::SafePointer<juce::TextButton> safeBtn (&btn);
        menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&btn),
                            [safeThis, safeBtn, tapIdx] (int chosenId)
                            {
                                if (safeThis == nullptr || safeThis->proc == nullptr || chosenId <= 0)
                                    return;

                                const int newIdx = (chosenId == 1) ? -1 : (chosenId - 100);
                                safeThis->proc->setTapMacroParamIndex (tapIdx, newIdx);
                                if (safeBtn != nullptr)
                                    safeBtn->setButtonText (safeThis->proc->getSlot (tapIdx).getMacroTargetLabel (newIdx));
                                safeThis->notifyChanged();
                            });
    }

    void showParamMenuForGlobalSlot (int gIdx, juce::TextButton& btn)
    {
        if (proc == nullptr)
            return;

        juce::PopupMenu menu;
        menu.setLookAndFeel (&getLookAndFeel());
        const int cur = proc->getGlobalSlotMacroParamIndex (gIdx);
        menu.addItem (1, "Auto (First Parameter)", true, cur < 0);

        const auto params = proc->getGlobalSlot (gIdx).getAutomatableParameters();
        if (! params.empty())
        {
            menu.addSeparator();
            for (const auto& p : params)
                menu.addItem (100 + p.index, p.name, true, p.index == cur);
        }

        juce::Component::SafePointer<GlobalMacroMapCallout> safeThis (this);
        juce::Component::SafePointer<juce::TextButton> safeBtn (&btn);
        menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&btn),
                            [safeThis, safeBtn, gIdx] (int chosenId)
                            {
                                if (safeThis == nullptr || safeThis->proc == nullptr || chosenId <= 0)
                                    return;

                                const int newIdx = (chosenId == 1) ? -1 : (chosenId - 100);
                                safeThis->proc->setGlobalSlotMacroParamIndex (gIdx, newIdx);
                                if (safeBtn != nullptr)
                                    safeBtn->setButtonText (safeThis->proc->getGlobalSlot (gIdx).getMacroTargetLabel (newIdx));
                                safeThis->notifyChanged();
                            });
    }

    void notifyChanged()
    {
        if (proc == nullptr)
            return;
        if (const auto* macroPtr = proc->getAPVTS().getRawParameterValue ("vstMacro"))
            proc->applyVstMacroEscalation (macroPtr->load (std::memory_order_relaxed));
        if (changedCallback != nullptr)
            changedCallback();
    }

    juce::WeakReference<MegaDelayProcessor> proc;
    std::function<void()> changedCallback;
    juce::Label headerLabel;
    juce::Viewport viewport;
    juce::Component container;
    std::vector<std::unique_ptr<TapMapRow>> rows;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (GlobalMacroMapCallout)
};

class PresetSaveCallout : public EditorOwnedCallout
{
public:
    PresetSaveCallout (MegaDelayProcessor& processor, std::function<void()> onSaved)
        : proc (&processor), savedCallback (std::move (onSaved))
    {
        headerLabel.setText ("Save User Preset", juce::dontSendNotification);
        configureSmallLabel (headerLabel, juce::Justification::centredLeft, 11.5f, juce::Colour (kTextSecond));
        addAndMakeVisible (headerLabel);

        nameBox.setMultiLine (false);
        nameBox.setReturnKeyStartsNewLine (false);
        nameBox.setScrollbarsShown (false);
        nameBox.setWantsKeyboardFocus (true);
        nameBox.setInputRestrictions (64);
        nameBox.setFont (juce::FontOptions ("Google Sans", 12.0f, juce::Font::plain));
        nameBox.setIndents (6, 4);
        nameBox.setBorder (juce::BorderSize<int> (1));
        nameBox.setColour (juce::TextEditor::backgroundColourId, juce::Colour (kBgVfdScreen));
        nameBox.setColour (juce::TextEditor::textColourId, juce::Colour (kVfdAccent));
        nameBox.setColour (juce::TextEditor::highlightColourId, juce::Colour (0x4474c69d));
        nameBox.setColour (juce::TextEditor::highlightedTextColourId, juce::Colour (0xffffffff));
        nameBox.setColour (juce::TextEditor::outlineColourId, juce::Colour (kVfdBezel));
        nameBox.setColour (juce::TextEditor::focusedOutlineColourId, juce::Colour (kAccentGreen));
        nameBox.setTooltip ("Enter preset name");
        const auto initial = processor.isUserPresetActive() ? processor.getActivePresetDisplayName() : juce::String ("Custom Preset");
        nameBox.setText (initial, false);
        nameBox.selectAll();
        nameBox.onNavigationKey = [this] (const juce::KeyPress& key) -> bool
        {
            if (key == juce::KeyPress::returnKey)
            {
                commitSave();
                return true;
            }
            if (key == juce::KeyPress::escapeKey)
            {
                if (auto* callOut = findParentComponentOfClass<juce::CallOutBox>())
                    callOut->dismiss();
                return true;
            }
            return false;
        };
        addAndMakeVisible (nameBox);

        configureActionButton (saveBtn);
        saveBtn.setTooltip ("Save user preset");
        saveBtn.onClick = [this] { commitSave(); };
        addAndMakeVisible (saveBtn);

        setSize (296, 72);

        juce::Component::SafePointer<juce::TextEditor> safeName (&nameBox);
        juce::MessageManager::callAsync ([safeName]
        {
            if (safeName != nullptr && safeName->isShowing())
            {
                safeName->grabKeyboardFocus();
                safeName->selectAll();
            }
        });
    }

    ~PresetSaveCallout() override
    {
        detachFromProcessor();
    }

    void detachFromProcessor() override
    {
        nameBox.onNavigationKey = nullptr;
        saveBtn.onClick = nullptr;
        savedCallback = nullptr;
        proc = nullptr;
        setLookAndFeel (nullptr);
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (juce::Colour (kBgSurface));
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (8);
        headerLabel.setBounds (r.removeFromTop (18));
        r.removeFromTop (6);
        saveBtn.setBounds (r.removeFromRight (56));
        r.removeFromRight (6);
        nameBox.setBounds (r);
    }

private:
    void commitSave()
    {
        if (proc == nullptr)
            return;

        const auto trimmed = nameBox.getText().trim();
        if (trimmed.isEmpty())
            return;

        if (proc->saveUserPreset (trimmed))
        {
            auto cb = savedCallback;
            if (auto* callOut = findParentComponentOfClass<juce::CallOutBox>())
                callOut->dismiss();
            if (cb != nullptr)
                cb();
        }
    }

    juce::WeakReference<MegaDelayProcessor> proc;
    std::function<void()> savedCallback;
    juce::Label headerLabel;
    QuickFilterSearchBox nameBox { "PresetSaveName" };
    juce::TextButton saveBtn { "Save" };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PresetSaveCallout)
};

class TapShapeCallout : public EditorOwnedCallout
{
public:
    TapShapeCallout (MegaDelayProcessor& processor, std::function<void()> onChanged)
        : proc (&processor), changedCallback (std::move (onChanged))
    {
        auto& apvts = processor.getAPVTS();

        headerLabel.setText ("GROOVE, ACCENTS & P/S ROUTING", juce::dontSendNotification);
        configureSmallLabel (headerLabel, juce::Justification::centredLeft, 10.5f, juce::Colour (kTextSecond));
        addAndMakeVisible (headerLabel);

        configureActionButton (resetBtn);
        resetBtn.setTooltip ("Reset tap shaping");
        resetBtn.onClick = [this]
        {
            if (proc == nullptr)
                return;
            auto resetParam = [this] (const char* id, float plainVal)
            {
                if (auto* p = proc->getAPVTS().getParameter (id))
                {
                    p->beginChangeGesture();
                    p->setValueNotifyingHost (p->convertTo0to1 (plainVal));
                    p->endChangeGesture();
                }
            };
            resetParam ("grooveSwing", 0.0f);
            resetParam ("grooveFeel", 0.0f);
            resetParam ("tapSpread", 1.0f);
            resetParam ("tapSkew", 0.0f);
            resetParam ("tapRandom", 0.0f);
            resetParam ("accentCurve", 0.0f);
            resetParam ("accentDepth", 0.5f);
            resetParam ("psModMode", 0.0f);
            resetParam ("psModRateHz", 0.4f);
            resetParam ("psModDepth", 0.0f);
            resetParam ("loopTopology", 0.0f);
            if (changedCallback != nullptr)
                changedCallback();
        };
        addAndMakeVisible (resetBtn);

        auto setupRow = [&] (juce::Label& lbl, juce::Slider& s, const char* paramId,
                             const char* tip, bool signedPct,
                             std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment>& att)
        {
            configureSmallLabel (lbl, juce::Justification::centredLeft, 10.0f, juce::Colour (kTextSecond));
            addAndMakeVisible (lbl);
            configureLinearSlider (s, juce::Slider::LinearHorizontal, 54, 18);
            s.setTooltip (tip);
            addAndMakeVisible (s);
            att = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (apvts, paramId, s);
            if (signedPct)
                configureSignedPercentSliderFormatting (s);
            else
                configurePercentSliderFormatting (s);
            s.updateText();
            s.onValueChange = [this] { if (changedCallback != nullptr) changedCallback(); };
        };

        setupRow (swingLabel,    swingSlider,    "grooveSwing", "Groove swing offset",   true,  swingAtt);
        setupRow (feelLabel,     feelSlider,     "grooveFeel",  "Rush or drag feel",     true,  feelAtt);
        setupRow (spreadLabel,   spreadSlider,   "tapSpread",   "Multi-tap time spread", false, spreadAtt);
        setupRow (skewLabel,     skewSlider,     "tapSkew",     "Early or late skew",    true,  skewAtt);
        setupRow (randomLabel,   randomSlider,   "tapRandom",   "Organic tap jitter",    false, randomAtt);

        configureSmallLabel (accentLabel, juce::Justification::centredLeft, 10.0f, juce::Colour (kTextSecond));
        addAndMakeVisible (accentLabel);
        configureVfdComboBox (accentBox, { "Flat", "Downbt", "Backbt", "RampUp", "RampDn", "Pulse3", "Syncop" }, "Tap accent curve");
        addAndMakeVisible (accentBox);
        accentAtt = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (apvts, "accentCurve", accentBox);
        accentBox.onChange = [this] { if (changedCallback != nullptr) changedCallback(); };
        setupRow (accentDepthLabel, accentDepthSlider, "accentDepth", "Accent curve depth", false, accentDepthAtt);

        configureSmallLabel (patLabel, juce::Justification::centredLeft, 10.0f, juce::Colour (kTextSecond));
        addAndMakeVisible (patLabel);
        const char* patNames[6] = { "Par", "Ser", "2xN", "4x4", "Pyr", "Rnd" };
        const char* patTips[6]  = { "All parallel routing", "All serial routing", "Paired serial cascades",
                                    "Quad serial cascades", "Pyramid serial cascades", "Randomize serial pattern" };
        for (int p = 0; p < 6; ++p)
        {
            auto& b = patBtns[static_cast<size_t> (p)];
            b.setButtonText (patNames[p]);
            configureActionButton (b);
            b.setTooltip (patTips[p]);
            b.onClick = [this, p]
            {
                if (proc == nullptr)
                    return;
                if (p == 5)
                    proc->randomizeSerialPattern();
                else
                    proc->applyRoutingPattern (p);
                if (changedCallback != nullptr)
                    changedCallback();
            };
            addAndMakeVisible (b);
        }

        configureSmallLabel (psModLabel, juce::Justification::centredLeft, 10.0f, juce::Colour (kTextSecond));
        addAndMakeVisible (psModLabel);
        configureVfdComboBox (psModBox, { "Off", "LFO", "Env" }, "Serial blend mod source");
        addAndMakeVisible (psModBox);
        psModAtt = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (apvts, "psModMode", psModBox);
        psModBox.onChange = [this] { if (changedCallback != nullptr) changedCallback(); };

        configureSmallLabel (psRateLabel, juce::Justification::centredLeft, 10.0f, juce::Colour (kTextSecond));
        addAndMakeVisible (psRateLabel);
        configureLinearSlider (psRateSlider, juce::Slider::LinearHorizontal, 56, 18);
        psRateSlider.setTooltip ("Serial mod rate");
        addAndMakeVisible (psRateSlider);
        psRateAtt = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (apvts, "psModRateHz", psRateSlider);
        psRateSlider.textFromValueFunction = [] (double v) { return juce::String (v, 2) + "Hz"; };
        psRateSlider.valueFromTextFunction = [] (const juce::String& t) { return juce::jlimit (0.05, 6.0, t.trimCharactersAtEnd ("Hzhz ").getDoubleValue()); };
        psRateSlider.updateText();
        setupRow (psDepthLabel, psDepthSlider, "psModDepth", "Serial mod depth", false, psDepthAtt);

        configureSmallLabel (topoLabel, juce::Justification::centredLeft, 10.0f, juce::Colour (kTextSecond));
        addAndMakeVisible (topoLabel);
        configureVfdComboBox (topoBox, { "Repeats", "Direct" }, "External feedback topology");
        addAndMakeVisible (topoBox);
        topoAtt = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (apvts, "loopTopology", topoBox);
        topoBox.onChange = [this] { if (changedCallback != nullptr) changedCallback(); };

        setSize (364, 336);
    }

    ~TapShapeCallout() override { detachFromProcessor(); }

    void detachFromProcessor() override
    {
        resetBtn.onClick = nullptr;
        for (auto& b : patBtns) b.onClick = nullptr;
        swingSlider.onValueChange = nullptr;
        feelSlider.onValueChange = nullptr;
        spreadSlider.onValueChange = nullptr;
        skewSlider.onValueChange = nullptr;
        randomSlider.onValueChange = nullptr;
        accentDepthSlider.onValueChange = nullptr;
        psDepthSlider.onValueChange = nullptr;
        accentBox.onChange = nullptr;
        psModBox.onChange = nullptr;
        topoBox.onChange = nullptr;
        swingAtt.reset(); feelAtt.reset(); spreadAtt.reset(); skewAtt.reset(); randomAtt.reset();
        accentAtt.reset(); accentDepthAtt.reset();
        psModAtt.reset(); psRateAtt.reset(); psDepthAtt.reset(); topoAtt.reset();
        changedCallback = nullptr;
        proc = nullptr;
        setLookAndFeel (nullptr);
    }

    void paint (juce::Graphics& g) override { g.fillAll (juce::Colour (kBgSurface)); }

    void resized() override
    {
        auto r = getLocalBounds().reduced (8);
        auto top = r.removeFromTop (20);
        resetBtn.setBounds (top.removeFromRight (48));
        headerLabel.setBounds (top);
        r.removeFromTop (5);

        auto placeRow = [&] (juce::Label& lbl, juce::Slider& s)
        {
            auto line = r.removeFromTop (22);
            r.removeFromTop (3);
            lbl.setBounds (line.removeFromLeft (54));
            s.setBounds (line);
        };

        placeRow (swingLabel, swingSlider);
        placeRow (feelLabel, feelSlider);
        placeRow (spreadLabel, spreadSlider);
        placeRow (skewLabel, skewSlider);
        placeRow (randomLabel, randomSlider);

        auto accLine = r.removeFromTop (22);
        r.removeFromTop (3);
        accentLabel.setBounds (accLine.removeFromLeft (54));
        accentBox.setBounds (accLine.removeFromLeft (86));
        accLine.removeFromLeft (6);
        accentDepthLabel.setBounds (accLine.removeFromLeft (32));
        accentDepthSlider.setBounds (accLine);

        auto patLine = r.removeFromTop (22);
        r.removeFromTop (4);
        patLabel.setBounds (patLine.removeFromLeft (54));
        const int bw = (patLine.getWidth() - 15) / 6;
        for (int p = 0; p < 6; ++p)
        {
            patBtns[static_cast<size_t> (p)].setBounds (patLine.removeFromLeft (bw));
            if (p < 5) patLine.removeFromLeft (3);
        }

        auto psLine = r.removeFromTop (22);
        r.removeFromTop (3);
        psModLabel.setBounds (psLine.removeFromLeft (54));
        psModBox.setBounds (psLine.removeFromLeft (64));
        psLine.removeFromLeft (6);
        topoLabel.setBounds (psLine.removeFromLeft (36));
        topoBox.setBounds (psLine);

        placeRow (psRateLabel, psRateSlider);
        placeRow (psDepthLabel, psDepthSlider);
    }

private:
    juce::WeakReference<MegaDelayProcessor> proc;
    std::function<void()> changedCallback;
    juce::Label headerLabel;
    juce::TextButton resetBtn { "Reset" };
    juce::Label swingLabel  { {}, "SWING" }, feelLabel { {}, "FEEL" }, spreadLabel { {}, "SPREAD" },
                skewLabel   { {}, "SKEW" }, randomLabel { {}, "RAND" }, accentLabel { {}, "ACCENT" },
                accentDepthLabel { {}, "AMT" }, patLabel { {}, "P/S PAT" }, psModLabel { {}, "P/S MOD" },
                psRateLabel { {}, "MOD HZ" }, psDepthLabel { {}, "MOD %" }, topoLabel { {}, "LOOP" };
    juce::Slider swingSlider, feelSlider, spreadSlider, skewSlider, randomSlider, accentDepthSlider, psRateSlider, psDepthSlider;
    juce::ComboBox accentBox, psModBox, topoBox;
    std::array<juce::TextButton, 6> patBtns;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> swingAtt, feelAtt, spreadAtt, skewAtt, randomAtt, accentDepthAtt, psRateAtt, psDepthAtt;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> accentAtt, psModAtt, topoAtt;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (TapShapeCallout)
};

class LooperCallout : public EditorOwnedCallout
{
public:
    LooperCallout (MegaDelayProcessor& processor, std::function<void()> onChanged)
        : proc (&processor), changedCallback (std::move (onChanged))
    {
        auto& apvts = processor.getAPVTS();

        headerLabel.setText ("FREEZE LOOPER CONTROLS", juce::dontSendNotification);
        configureSmallLabel (headerLabel, juce::Justification::centredLeft, 11.0f, juce::Colour (kTextSecond));
        addAndMakeVisible (headerLabel);

        configureSmallLabel (modeLabel, juce::Justification::centredLeft, 10.5f, juce::Colour (kTextSecond));
        addAndMakeVisible (modeLabel);
        configureVfdComboBox (modeBox, { "Lock", "Overdub", "Replace", "S&H" }, "Freeze loop mode");
        addAndMakeVisible (modeBox);
        modeAtt = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (apvts, "freezeMode", modeBox);
        modeBox.onChange = [this] { if (changedCallback != nullptr) changedCallback(); };

        configureSmallLabel (shLabel, juce::Justification::centredLeft, 10.0f, juce::Colour (kTextSecond));
        addAndMakeVisible (shLabel);
        configureLinearSlider (shSlider, juce::Slider::LinearHorizontal, 52, 18);
        shSlider.setTooltip ("Sample hold threshold");
        addAndMakeVisible (shSlider);
        shAtt = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (apvts, "shThreshold", shSlider);
        configurePercentSliderFormatting (shSlider);
        shSlider.updateText();

        configureToggleTextButton (halfBtn, juce::Colour (kSoloAmber), juce::Colour (kAccentInk));
        halfBtn.setTooltip ("Half speed loop");
        addAndMakeVisible (halfBtn);
        halfAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (apvts, "loopHalfSpeed", halfBtn);
        halfBtn.onClick = [this] { if (changedCallback != nullptr) changedCallback(); };

        configureToggleTextButton (revBtn, juce::Colour (kSoloAmber), juce::Colour (kAccentInk));
        revBtn.setTooltip ("Reverse frozen loop");
        addAndMakeVisible (revBtn);
        revAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (apvts, "loopReverse", revBtn);
        revBtn.onClick = [this] { if (changedCallback != nullptr) changedCallback(); };

        configureToggleTextButton (postFxBtn, juce::Colour (kAccentGreen), juce::Colour (kAccentInk));
        postFxBtn.setTooltip ("Post FX looper routing");
        addAndMakeVisible (postFxBtn);
        postFxAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (apvts, "looperPostFx", postFxBtn);
        postFxBtn.onClick = [this] { if (changedCallback != nullptr) changedCallback(); };

        setSize (296, 146);
    }

    ~LooperCallout() override { detachFromProcessor(); }

    void detachFromProcessor() override
    {
        modeBox.onChange = nullptr;
        halfBtn.onClick = nullptr;
        revBtn.onClick = nullptr;
        postFxBtn.onClick = nullptr;
        modeAtt.reset(); shAtt.reset(); halfAtt.reset(); revAtt.reset(); postFxAtt.reset();
        changedCallback = nullptr;
        proc = nullptr;
        setLookAndFeel (nullptr);
    }

    void paint (juce::Graphics& g) override { g.fillAll (juce::Colour (kBgSurface)); }

    void resized() override
    {
        auto r = getLocalBounds().reduced (8);
        headerLabel.setBounds (r.removeFromTop (18));
        r.removeFromTop (5);

        auto row1 = r.removeFromTop (22);
        modeLabel.setBounds (row1.removeFromLeft (48));
        modeBox.setBounds (row1);
        r.removeFromTop (5);

        auto row2 = r.removeFromTop (22);
        shLabel.setBounds (row2.removeFromLeft (48));
        shSlider.setBounds (row2);
        r.removeFromTop (6);

        auto row3 = r.removeFromTop (24);
        const int halfW = (row3.getWidth() - 6) / 2;
        halfBtn.setBounds (row3.removeFromLeft (halfW));
        row3.removeFromLeft (6);
        revBtn.setBounds (row3);
        r.removeFromTop (5);

        postFxBtn.setBounds (r.removeFromTop (22));
    }

private:
    juce::WeakReference<MegaDelayProcessor> proc;
    std::function<void()> changedCallback;
    juce::Label headerLabel;
    juce::Label modeLabel { {}, "MODE" }, shLabel { {}, "S&H THR" };
    juce::ComboBox modeBox;
    juce::Slider shSlider;
    juce::TextButton halfBtn { "1/2 Spd" }, revBtn { "Reverse" }, postFxBtn { "Post-FX Looper" };
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> modeAtt;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> shAtt;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> halfAtt, revAtt, postFxAtt;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LooperCallout)
};

class TapographicPad : public juce::Component,
                       public juce::SettableTooltipClient
{
public:
    std::function<void (float velocity01)> onHit;

    TapographicPad() { setTooltip ("Tap velocity rhythm pad"); }

    void setHitCount (int n) noexcept
    {
        if (hitCount != n)
        {
            hitCount = n;
            repaint();
        }
    }

    bool tickFlash() noexcept
    {
        if (lastFlash <= 0.01f)
            return false;
        lastFlash *= 0.65f;
        if (lastFlash <= 0.01f)
            lastFlash = 0.0f;
        repaint();
        return true;
    }

    void paint (juce::Graphics& g) override
    {
        auto b = getLocalBounds().toFloat();
        g.setColour (juce::Colour (kBgVfdScreen));
        g.fillRoundedRectangle (b, 3.0f);
        g.setColour (juce::Colour (lastFlash > 0.05f ? kAccentGreen : kVfdBezel));
        g.drawRoundedRectangle (b.reduced (0.5f), 3.0f, 1.2f);

        // Velocity band guide ticks (top = hard 100%, bottom = soft 15%)
        g.setColour (juce::Colour (0x2474c69d));
        for (int k = 1; k < 4; ++k)
            g.drawHorizontalLine (juce::roundToInt (b.getY() + b.getHeight() * (static_cast<float> (k) / 4.0f)), b.getX() + 6.0f, b.getRight() - 6.0f);

        if (lastVel > 0.0f)
        {
            const float barH = b.getHeight() * lastVel;
            g.setColour (juce::Colour (kVfdAccent).withAlpha (0.20f + 0.25f * lastFlash));
            g.fillRoundedRectangle (b.getX() + 2.0f, b.getBottom() - barH, b.getWidth() - 4.0f, barH - 2.0f, 2.0f);
        }

        g.setColour (juce::Colour (kVfdAccent));
        g.setFont (juce::FontOptions ("Google Sans", 10.5f, juce::Font::bold));
        const auto txt = (hitCount > 0)
                             ? ("TAPO PAD - " + juce::String (hitCount) + " HITS (TOP=LOUD)")
                             : juce::String ("TAPO VELOCITY PAD (TOP=LOUD)");
        g.drawText (txt, getLocalBounds(), juce::Justification::centred, false);
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        const float h = juce::jmax (1.0f, static_cast<float> (getHeight()));
        lastVel = juce::jlimit (0.15f, 1.0f, 1.0f - (e.position.y / h));
        lastFlash = 1.0f;
        if (onHit != nullptr)
            onHit (lastVel);
        repaint();
    }

private:
    float lastVel = 0.0f;
    float lastFlash = 0.0f;
    int hitCount = 0;
};

class TempoSyncCallout : public EditorOwnedCallout,
                         private juce::Timer
{
public:
    TempoSyncCallout (MegaDelayProcessor& processor, std::function<void()> onChanged)
        : proc (&processor), changedCallback (std::move (onChanged))
    {
        auto& apvts = processor.getAPVTS();

        headerLabel.setText ("TEMPO, SLEW & TAPOGRAPHY", juce::dontSendNotification);
        configureSmallLabel (headerLabel, juce::Justification::centredLeft, 10.5f, juce::Colour (kTextSecond));
        addAndMakeVisible (headerLabel);

        configureVfdLabel (bpmLabel, juce::Justification::centred, 10.0f);
        addAndMakeVisible (bpmLabel);

        configureToggleTextButton (syncBtn);
        syncBtn.setTooltip ("Sync to host BPM");
        addAndMakeVisible (syncBtn);
        syncAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (apvts, "tempoSync", syncBtn);
        syncBtn.onClick = [this] { refreshStatus(); if (changedCallback != nullptr) changedCallback(); };

        configureActionButton (tapBtn);
        tapBtn.setTooltip ("Tap delay tempo");
        tapBtn.onClick = [this]
        {
            if (proc == nullptr) return;
            proc->triggerTapTempo (proc->getSelectedTapForTempo());
            refreshStatus();
            if (changedCallback != nullptr) changedCallback();
        };
        addAndMakeVisible (tapBtn);

        configureVfdComboBox (tapModeBox, { "Global", "Tap" }, "Global or tap tempo");
        addAndMakeVisible (tapModeBox);
        tapModeAtt = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (apvts, "tapTempoMode", tapModeBox);

        configureActionButton (strumBtn);
        strumBtn.getProperties().set ("chickletHasLed", true);
        strumBtn.getProperties().set ("chickletLedColour", static_cast<int> (kSoloAmber));
        strumBtn.setTooltip ("Capture strummed rhythm");
        strumBtn.onClick = [this]
        {
            if (proc == nullptr) return;
            proc->armStrumCapture (! proc->isStrumCaptureArmed());
            refreshStatus();
            if (changedCallback != nullptr) changedCallback();
        };
        addAndMakeVisible (strumBtn);

        configureSmallLabel (timeModeLabel, juce::Justification::centredLeft, 10.0f, juce::Colour (kTextSecond));
        addAndMakeVisible (timeModeLabel);
        configureVfdComboBox (timeModeBox, { "Tape", "Fade" }, "Tape or crossfade mode");
        addAndMakeVisible (timeModeBox);
        timeModeAtt = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (apvts, "timeChangeMode", timeModeBox);
        timeModeBox.onChange = [this] { if (changedCallback != nullptr) changedCallback(); };

        configureSmallLabel (densityStepLabel, juce::Justification::centredLeft, 10.0f, juce::Colour (kTextSecond));
        addAndMakeVisible (densityStepLabel);
        configureActionButton (halfTimeBtn);
        halfTimeBtn.setTooltip ("Halve delay time");
        halfTimeBtn.onClick = [this]
        {
            if (proc == nullptr) return;
            proc->scaleBaseTimeByFactor (0.5f);
            refreshStatus();
            if (changedCallback != nullptr) changedCallback();
        };
        addAndMakeVisible (halfTimeBtn);

        configureActionButton (doubleTimeBtn);
        doubleTimeBtn.setTooltip ("Double delay time");
        doubleTimeBtn.onClick = [this]
        {
            if (proc == nullptr) return;
            proc->scaleBaseTimeByFactor (2.0f);
            refreshStatus();
            if (changedCallback != nullptr) changedCallback();
        };
        addAndMakeVisible (doubleTimeBtn);

        auto setupMsSlider = [&] (juce::Label& lbl, juce::Slider& s, const char* id, const char* tip,
                                  double lo, double hi,
                                  std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment>& att)
        {
            configureSmallLabel (lbl, juce::Justification::centredLeft, 10.0f, juce::Colour (kTextSecond));
            addAndMakeVisible (lbl);
            configureLinearSlider (s, juce::Slider::LinearHorizontal, 54, 18);
            s.setTooltip (tip);
            addAndMakeVisible (s);
            att = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (apvts, id, s);
            s.textFromValueFunction = [] (double v) { return juce::String (juce::roundToInt (v)) + "ms"; };
            s.valueFromTextFunction = [lo, hi] (const juce::String& t) { return juce::jlimit (lo, hi, t.trimCharactersAtEnd ("msMS ").getDoubleValue()); };
            s.updateText();
            s.onValueChange = [this] { if (changedCallback != nullptr) changedCallback(); };
        };

        setupMsSlider (slewLabel, slewSlider, "delaySlewMs", "Delay time glide rate", 5.0, 1000.0, slewAtt);
        setupMsSlider (rubLabel,  rubSlider,  "rubberSlewMs", "Rubberneck glide rate", 20.0, 800.0, rubAtt);

        configureSmallLabel (mashLabel, juce::Justification::centredLeft, 10.0f, juce::Colour (kTextSecond));
        addAndMakeVisible (mashLabel);
        configureLinearSlider (mashSlider, juce::Slider::LinearHorizontal, 50, 18);
        mashSlider.setTooltip ("MASH expression macro");
        addAndMakeVisible (mashSlider);
        mashAtt = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (apvts, "mashAmount", mashSlider);
        configurePercentSliderFormatting (mashSlider);
        mashSlider.updateText();
        mashSlider.onValueChange = [this] { if (changedCallback != nullptr) changedCallback(); };

        tapoPad.onHit = [this] (float vel)
        {
            if (proc == nullptr) return;
            proc->recordTapographicHit (vel, juce::Time::getMillisecondCounterHiRes() * 0.001);
            tapoPad.setHitCount (proc->getTapographicHitCount());
            if (changedCallback != nullptr) changedCallback();
        };
        addAndMakeVisible (tapoPad);

        configureActionButton (tapoClearBtn);
        tapoClearBtn.setTooltip ("Clear tapped pattern");
        tapoClearBtn.onClick = [this]
        {
            if (proc == nullptr) return;
            proc->clearTapographicSession();
            tapoPad.setHitCount (0);
        };
        addAndMakeVisible (tapoClearBtn);

        for (int b = 0; b < MegaDelayProcessor::kNumTapoBanks; ++b)
        {
            auto& btn = bankBtns[static_cast<size_t> (b)];
            btn.setButtonText ("B" + juce::String (b + 1));
            configureActionButton (btn);
            btn.getProperties().set ("chickletHasLed", true);
            btn.getProperties().set ("chickletLedColour", static_cast<int> (kAccentGreen));
            btn.setTooltip ("Click recall shift save");
            btn.onClick = [this, b]
            {
                if (proc == nullptr) return;
                if (juce::ModifierKeys::currentModifiers.isShiftDown() || ! proc->hasTapographicBank (b))
                    proc->storeTapographicBank (b);
                else
                    proc->recallTapographicBank (b);
                refreshStatus();
                if (changedCallback != nullptr) changedCallback();
            };
            addAndMakeVisible (btn);
        }

        refreshStatus();
        startTimerHz (10);
        setSize (344, 258);
    }

    ~TempoSyncCallout() override { detachFromProcessor(); }

    void detachFromProcessor() override
    {
        stopTimer();
        syncBtn.onClick = nullptr;
        tapBtn.onClick = nullptr;
        strumBtn.onClick = nullptr;
        halfTimeBtn.onClick = nullptr;
        doubleTimeBtn.onClick = nullptr;
        timeModeBox.onChange = nullptr;
        slewSlider.onValueChange = nullptr;
        rubSlider.onValueChange = nullptr;
        mashSlider.onValueChange = nullptr;
        tapoPad.onHit = nullptr;
        tapoClearBtn.onClick = nullptr;
        for (auto& b : bankBtns) b.onClick = nullptr;
        syncAtt.reset(); tapModeAtt.reset(); timeModeAtt.reset();
        slewAtt.reset(); rubAtt.reset(); mashAtt.reset();
        changedCallback = nullptr;
        proc = nullptr;
        setLookAndFeel (nullptr);
    }

    void paint (juce::Graphics& g) override { g.fillAll (juce::Colour (kBgSurface)); }

    void resized() override
    {
        auto r = getLocalBounds().reduced (8);
        auto top = r.removeFromTop (20);
        bpmLabel.setBounds (top.removeFromRight (92));
        headerLabel.setBounds (top);
        r.removeFromTop (5);

        auto row1 = r.removeFromTop (24);
        syncBtn.setBounds (row1.removeFromLeft (60));
        row1.removeFromLeft (4);
        tapBtn.setBounds (row1.removeFromLeft (54));
        row1.removeFromLeft (4);
        tapModeBox.setBounds (row1.removeFromLeft (66));
        row1.removeFromLeft (4);
        strumBtn.setBounds (row1);
        r.removeFromTop (5);

        auto row2 = r.removeFromTop (22);
        timeModeLabel.setBounds (row2.removeFromLeft (60));
        timeModeBox.setBounds (row2.removeFromLeft (86));
        row2.removeFromLeft (10);
        densityStepLabel.setBounds (row2.removeFromLeft (46));
        halfTimeBtn.setBounds (row2.removeFromLeft (46));
        row2.removeFromLeft (4);
        doubleTimeBtn.setBounds (row2.removeFromLeft (46));
        r.removeFromTop (4);

        auto placeSl = [&] (juce::Label& l, juce::Slider& s)
        {
            auto line = r.removeFromTop (22);
            r.removeFromTop (3);
            l.setBounds (line.removeFromLeft (60));
            s.setBounds (line);
        };
        placeSl (slewLabel, slewSlider);
        placeSl (rubLabel,  rubSlider);
        placeSl (mashLabel, mashSlider);

        r.removeFromTop (3);
        tapoPad.setBounds (r.removeFromTop (46));
        r.removeFromTop (4);

        auto bankRow = r.removeFromTop (22);
        tapoClearBtn.setBounds (bankRow.removeFromRight (52));
        bankRow.removeFromRight (6);
        const int bw = (bankRow.getWidth() - 9) / 4;
        for (int b = 0; b < MegaDelayProcessor::kNumTapoBanks; ++b)
        {
            bankBtns[static_cast<size_t> (b)].setBounds (bankRow.removeFromLeft (bw));
            if (b < 3) bankRow.removeFromLeft (3);
        }
    }

private:
    void timerCallback() override
    {
        tapoPad.tickFlash();
        refreshStatus();
    }

    void refreshStatus()
    {
        if (proc == nullptr) return;
        const float ms = proc->getEffectiveBaseTimeMs();
        const double bpm = 60000.0 / juce::jmax (1.0, static_cast<double> (ms));
        const juce::String src = (proc->isTempoSyncEnabled() && proc->hasValidHostBpm()) ? "HOST " : "";
        const juce::String nextBpm = src + juce::String (bpm, 1) + " BPM";
        if (! statusInitialized || nextBpm != lastBpmText)
        {
            lastBpmText = nextBpm;
            bpmLabel.setText (nextBpm, juce::dontSendNotification);
        }

        const bool armed = proc->isStrumCaptureArmed();
        const int strumCnt = armed ? proc->getStrumCapturedCount() : 0;
        if (! statusInitialized || armed != lastStrumArmed || strumCnt != lastStrumCount)
        {
            lastStrumArmed = armed;
            lastStrumCount = strumCnt;
            strumBtn.getProperties().set ("chickletLedOn", armed);
            strumBtn.setButtonText (armed ? ("Strum " + juce::String (strumCnt)) : "Strum");
            strumBtn.repaint();
        }

        tapoPad.setHitCount (proc->getTapographicHitCount());
        for (int b = 0; b < MegaDelayProcessor::kNumTapoBanks; ++b)
        {
            const bool hasBank = proc->hasTapographicBank (b);
            if (! statusInitialized || hasBank != lastBankValid[static_cast<size_t> (b)])
            {
                lastBankValid[static_cast<size_t> (b)] = hasBank;
                auto& btn = bankBtns[static_cast<size_t> (b)];
                btn.getProperties().set ("chickletLedOn", hasBank);
                btn.repaint();
            }
        }
        statusInitialized = true;
    }

    juce::WeakReference<MegaDelayProcessor> proc;
    std::function<void()> changedCallback;
    bool statusInitialized = false;
    juce::String lastBpmText;
    bool lastStrumArmed = false;
    int lastStrumCount = -1;
    std::array<bool, MegaDelayProcessor::kNumTapoBanks> lastBankValid {};
    juce::Label headerLabel, bpmLabel;
    juce::TextButton syncBtn { "Sync" }, tapBtn { "Tap" }, strumBtn { "Strum" }, tapoClearBtn { "Reset" };
    juce::TextButton halfTimeBtn { "/2" }, doubleTimeBtn { "2x" };
    juce::ComboBox tapModeBox, timeModeBox;
    juce::Label timeModeLabel { {}, "SLEW MD" }, densityStepLabel { {}, "SCALE" },
                slewLabel { {}, "WARP MS" }, rubLabel { {}, "RUBR MS" }, mashLabel { {}, "MASH" };
    juce::Slider slewSlider, rubSlider, mashSlider;
    TapographicPad tapoPad;
    std::array<juce::TextButton, MegaDelayProcessor::kNumTapoBanks> bankBtns;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> syncAtt;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> tapModeAtt, timeModeAtt;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> slewAtt, rubAtt, mashAtt;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (TempoSyncCallout)
};

class ToneStereoCallout : public EditorOwnedCallout
{
public:
    ToneStereoCallout (MegaDelayProcessor& processor, std::function<void()> onChanged)
        : proc (&processor), changedCallback (std::move (onChanged))
    {
        auto& apvts = processor.getAPVTS();

        headerLabel.setText ("EQ, SWEEP & STEREO MATRIX", juce::dontSendNotification);
        configureSmallLabel (headerLabel, juce::Justification::centredLeft, 10.5f, juce::Colour (kTextSecond));
        addAndMakeVisible (headerLabel);

        configureActionButton (resetBtn);
        resetBtn.setTooltip ("Reset EQ and stereo");
        resetBtn.onClick = [this]
        {
            if (proc == nullptr) return;
            auto rst = [this] (const char* id, float val)
            {
                if (auto* p = proc->getAPVTS().getParameter (id))
                {
                    p->beginChangeGesture();
                    p->setValueNotifyingHost (p->convertTo0to1 (val));
                    p->endChangeGesture();
                }
            };
            rst ("fbEqFreq", 1000.0f); rst ("fbEqQ", 1.0f); rst ("fbEqGainDb", 0.0f);
            rst ("tiltEqDb", 0.0f); rst ("sweepRateHz", 0.8f); rst ("sweepDepth", 0.0f);
            rst ("autopanRateHz", 0.6f); rst ("autopanDepth", 0.0f);
            rst ("stereoRatio", 1.0f); rst ("stereoSpreadMs", 0.0f); rst ("wetPhaseMode", 0.0f);
            rst ("fbPolarity", 1.0f); rst ("crossFeedback", 0.0f);
            rst ("leftClockDiv", 3.0f); rst ("rightClockDiv", 3.0f);
            rst ("bassMonoHz", 0.0f); rst ("duckMidFocus", 0.0f); rst ("hqMode", 0.0f);
            if (changedCallback != nullptr) changedCallback();
        };
        addAndMakeVisible (resetBtn);

        auto bindSl = [&] (juce::Label& l, juce::Slider& s, const char* id, const char* tip,
                           std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment>& att)
        {
            configureSmallLabel (l, juce::Justification::centredLeft, 10.0f, juce::Colour (kTextSecond));
            addAndMakeVisible (l);
            configureLinearSlider (s, juce::Slider::LinearHorizontal, 58, 18);
            s.setTooltip (tip);
            addAndMakeVisible (s);
            att = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (apvts, id, s);
            s.onValueChange = [this] { if (changedCallback != nullptr) changedCallback(); };
        };

        bindSl (eqFreqLbl, eqFreqSl, "fbEqFreq", "Parametric EQ frequency", eqFreqAtt);
        configureFreqSliderFormatting (eqFreqSl); eqFreqSl.updateText();

        bindSl (eqQLbl, eqQSl, "fbEqQ", "Parametric EQ bandwidth", eqQAtt);
        eqQSl.textFromValueFunction = [] (double v) { return juce::String (v, v >= 10.0 ? 1 : 2); };
        eqQSl.valueFromTextFunction = [] (const juce::String& t) { return juce::jlimit (0.27, 34.6, t.trim().getDoubleValue()); };
        eqQSl.updateText();

        bindSl (eqGainLbl, eqGainSl, "fbEqGainDb", "Parametric EQ gain", eqGainAtt);
        eqGainSl.textFromValueFunction = [] (double v) { return (v > 0.05 ? "+" : "") + juce::String (v, 1) + "dB"; };
        eqGainSl.valueFromTextFunction = [] (const juce::String& t) { return juce::jlimit (-15.0, 15.0, t.trimCharactersAtEnd ("dBDB ").getDoubleValue()); };
        eqGainSl.updateText();

        bindSl (tiltLbl, tiltSl, "tiltEqDb", "Spectral tilt EQ", tiltAtt);
        tiltSl.textFromValueFunction = [] (double v) { return (v > 0.05 ? "+" : "") + juce::String (v, 1) + "dB"; };
        tiltSl.valueFromTextFunction = [] (const juce::String& t) { return juce::jlimit (-12.0, 12.0, t.trimCharactersAtEnd ("dBDB ").getDoubleValue()); };
        tiltSl.updateText();

        bindSl (swRateLbl, swRateSl, "sweepRateHz", "Sweep filter rate", swRateAtt);
        swRateSl.textFromValueFunction = [] (double v) { return juce::String (v, 2) + "Hz"; };
        swRateSl.valueFromTextFunction = [] (const juce::String& t) { return juce::jlimit (0.05, 8.0, t.trimCharactersAtEnd ("Hzhz ").getDoubleValue()); };
        swRateSl.updateText();

        bindSl (swDepthLbl, swDepthSl, "sweepDepth", "Sweep filter depth", swDepthAtt);
        configurePercentSliderFormatting (swDepthSl); swDepthSl.updateText();

        bindSl (apRateLbl, apRateSl, "autopanRateHz", "Stereo autopan rate", apRateAtt);
        apRateSl.textFromValueFunction = [] (double v) { return juce::String (v, 2) + "Hz"; };
        apRateSl.valueFromTextFunction = [] (const juce::String& t) { return juce::jlimit (0.05, 8.0, t.trimCharactersAtEnd ("Hzhz ").getDoubleValue()); };
        apRateSl.updateText();

        bindSl (apDepthLbl, apDepthSl, "autopanDepth", "Stereo autopan depth", apDepthAtt);
        configurePercentSliderFormatting (apDepthSl); apDepthSl.updateText();

        bindSl (ratioLbl, ratioSl, "stereoRatio", "Right channel delay ratio", ratioAtt);
        ratioSl.textFromValueFunction = [] (double v) { return juce::String (v * 100.0, 1) + "%"; };
        ratioSl.valueFromTextFunction = [] (const juce::String& t) { return juce::jlimit (0.25, 1.75, t.trimCharactersAtEnd ("% ").getDoubleValue() * 0.01); };
        ratioSl.updateText();

        configureActionButton (phiBtn);
        phiBtn.setTooltip ("Set golden ratio");
        phiBtn.onClick = [this]
        {
            if (proc == nullptr) return;
            if (auto* p = proc->getAPVTS().getParameter ("stereoRatio"))
            {
                p->beginChangeGesture();
                p->setValueNotifyingHost (p->convertTo0to1 (0.618f));
                p->endChangeGesture();
            }
            if (changedCallback != nullptr) changedCallback();
        };
        addAndMakeVisible (phiBtn);

        bindSl (spreadLbl, spreadSl, "stereoSpreadMs", "Symmetrical stereo offset", spreadAtt);
        spreadSl.textFromValueFunction = [] (double v) { return (v > 0.05 ? "+" : "") + juce::String (v, 1) + "ms"; };
        spreadSl.valueFromTextFunction = [] (const juce::String& t) { return juce::jlimit (-40.0, 40.0, t.trimCharactersAtEnd ("msMS ").getDoubleValue()); };
        spreadSl.updateText();

        bindSl (xfbLbl, xfbSl, "crossFeedback", "Stereo cross feedback", xfbAtt);
        configurePercentSliderFormatting (xfbSl); xfbSl.updateText();

        bindSl (fbPolLbl, fbPolSl, "fbPolarity", "Bipolar feedback polarity", fbPolAtt);
        configureSignedPercentSliderFormatting (fbPolSl); fbPolSl.updateText();

        bindSl (bassMonoLbl, bassMonoSl, "bassMonoHz", "Mono wet bass", bassMonoAtt);
        bassMonoSl.getProperties().set ("clapParamId", "bassMonoHz");
        bassMonoSl.textFromValueFunction = [] (double v) { return (v < 15.0) ? juce::String ("Off") : (juce::String (juce::roundToInt (v)) + "Hz"); };
        bassMonoSl.valueFromTextFunction = [] (const juce::String& t)
        {
            if (t.trim().equalsIgnoreCase ("off")) return 0.0;
            return juce::jlimit (0.0, 300.0, t.trimCharactersAtEnd ("Hzhz ").getDoubleValue());
        };
        bassMonoSl.updateText();

        configureToggleTextButton (midDuckBtn);
        midDuckBtn.setTooltip ("Focus ducking on midrange");
        addAndMakeVisible (midDuckBtn);
        midDuckAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (apvts, "duckMidFocus", midDuckBtn);
        midDuckBtn.onClick = [this] { if (changedCallback != nullptr) changedCallback(); };

        configureToggleTextButton (hqModeBtn);
        hqModeBtn.setTooltip ("2x saturation oversampling");
        addAndMakeVisible (hqModeBtn);
        hqModeAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (apvts, "hqMode", hqModeBtn);
        hqModeBtn.onClick = [this] { if (changedCallback != nullptr) changedCallback(); };

        juce::StringArray lrItems;
        for (const auto& entry : kLrClockDivTable) lrItems.add (entry.label);
        configureSmallLabel (lDivLbl, juce::Justification::centredLeft, 10.0f, juce::Colour (kTextSecond));
        addAndMakeVisible (lDivLbl);
        configureVfdComboBox (lDivBox, lrItems, "Left clock multiplier");
        addAndMakeVisible (lDivBox);
        lDivAtt = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (apvts, "leftClockDiv", lDivBox);
        lDivBox.onChange = [this] { if (changedCallback != nullptr) changedCallback(); };

        configureSmallLabel (rDivLbl, juce::Justification::centredLeft, 10.0f, juce::Colour (kTextSecond));
        addAndMakeVisible (rDivLbl);
        configureVfdComboBox (rDivBox, lrItems, "Right clock multiplier");
        addAndMakeVisible (rDivBox);
        rDivAtt = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (apvts, "rightClockDiv", rDivBox);
        rDivBox.onChange = [this] { if (changedCallback != nullptr) changedCallback(); };

        configureSmallLabel (phaseLbl, juce::Justification::centredLeft, 10.0f, juce::Colour (kTextSecond));
        addAndMakeVisible (phaseLbl);
        configureVfdComboBox (phaseBox, { "Normal", "InvBoth", "Dry+-Wet" }, "Wet output polarity");
        addAndMakeVisible (phaseBox);
        phaseAtt = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (apvts, "wetPhaseMode", phaseBox);
        phaseBox.onChange = [this] { if (changedCallback != nullptr) changedCallback(); };

        configureSmallLabel (polPatLbl, juce::Justification::centredLeft, 10.0f, juce::Colour (kTextSecond));
        addAndMakeVisible (polPatLbl);
        const char* pTxt[4] = { "All+", "Alt", "++--", "Inv" };
        const char* pTip[4] = { "All positive phase", "Alternating tap phase", "Paired tap phase", "Invert all taps" };
        const int pIdx[4]   = { 0, 1, 2, 4 };
        for (int k = 0; k < 4; ++k)
        {
            auto& b = polBtns[static_cast<size_t> (k)];
            b.setButtonText (pTxt[k]);
            configureActionButton (b);
            b.setTooltip (pTip[k]);
            const int preset = pIdx[k];
            b.onClick = [this, preset]
            {
                if (proc == nullptr) return;
                proc->applyTapPolarityPreset (preset);
                if (changedCallback != nullptr) changedCallback();
            };
            addAndMakeVisible (b);
        }

        setSize (378, 412);
    }

    ~ToneStereoCallout() override { detachFromProcessor(); }

    void detachFromProcessor() override
    {
        resetBtn.onClick = nullptr;
        phiBtn.onClick = nullptr;
        midDuckBtn.onClick = nullptr;
        hqModeBtn.onClick = nullptr;
        for (auto& b : polBtns) b.onClick = nullptr;
        lDivBox.onChange = nullptr; rDivBox.onChange = nullptr; phaseBox.onChange = nullptr;
        eqFreqSl.onValueChange = nullptr; eqQSl.onValueChange = nullptr; eqGainSl.onValueChange = nullptr;
        tiltSl.onValueChange = nullptr; swRateSl.onValueChange = nullptr; swDepthSl.onValueChange = nullptr;
        apRateSl.onValueChange = nullptr; apDepthSl.onValueChange = nullptr; ratioSl.onValueChange = nullptr;
        spreadSl.onValueChange = nullptr; xfbSl.onValueChange = nullptr; fbPolSl.onValueChange = nullptr;
        bassMonoSl.onValueChange = nullptr;
        eqFreqAtt.reset(); eqQAtt.reset(); eqGainAtt.reset(); tiltAtt.reset();
        swRateAtt.reset(); swDepthAtt.reset(); apRateAtt.reset(); apDepthAtt.reset();
        ratioAtt.reset(); spreadAtt.reset(); xfbAtt.reset(); fbPolAtt.reset(); bassMonoAtt.reset();
        midDuckAtt.reset(); hqModeAtt.reset();
        lDivAtt.reset(); rDivAtt.reset(); phaseAtt.reset();
        changedCallback = nullptr; proc = nullptr; setLookAndFeel (nullptr);
    }

    void paint (juce::Graphics& g) override { g.fillAll (juce::Colour (kBgSurface)); }

    void resized() override
    {
        auto r = getLocalBounds().reduced (8);
        auto top = r.removeFromTop (20);
        resetBtn.setBounds (top.removeFromRight (52));
        headerLabel.setBounds (top);
        r.removeFromTop (4);

        auto rowSl = [&] (juce::Label& l, juce::Slider& s)
        {
            auto line = r.removeFromTop (21);
            r.removeFromTop (2);
            l.setBounds (line.removeFromLeft (60));
            s.setBounds (line);
        };

        rowSl (eqFreqLbl, eqFreqSl);
        rowSl (eqQLbl, eqQSl);
        rowSl (eqGainLbl, eqGainSl);
        rowSl (tiltLbl, tiltSl);
        rowSl (swRateLbl, swRateSl);
        rowSl (swDepthLbl, swDepthSl);
        rowSl (apRateLbl, apRateSl);
        rowSl (apDepthLbl, apDepthSl);

        auto ratLine = r.removeFromTop (21);
        r.removeFromTop (2);
        ratioLbl.setBounds (ratLine.removeFromLeft (60));
        phiBtn.setBounds (ratLine.removeFromRight (56));
        ratLine.removeFromRight (4);
        ratioSl.setBounds (ratLine);

        rowSl (spreadLbl, spreadSl);
        rowSl (xfbLbl, xfbSl);
        rowSl (fbPolLbl, fbPolSl);
        rowSl (bassMonoLbl, bassMonoSl);

        auto divLine = r.removeFromTop (22);
        r.removeFromTop (3);
        lDivLbl.setBounds (divLine.removeFromLeft (38));
        lDivBox.setBounds (divLine.removeFromLeft (56));
        divLine.removeFromLeft (6);
        rDivLbl.setBounds (divLine.removeFromLeft (38));
        rDivBox.setBounds (divLine.removeFromLeft (56));
        divLine.removeFromLeft (6);
        phaseLbl.setBounds (divLine.removeFromLeft (38));
        phaseBox.setBounds (divLine);

        auto polLine = r.removeFromTop (22);
        r.removeFromTop (4);
        polPatLbl.setBounds (polLine.removeFromLeft (60));
        const int bw = (polLine.getWidth() - 9) / 4;
        for (int k = 0; k < 4; ++k)
        {
            polBtns[static_cast<size_t> (k)].setBounds (polLine.removeFromLeft (bw));
            if (k < 3) polLine.removeFromLeft (3);
        }

        auto optLine = r.removeFromTop (22);
        const int ow = (optLine.getWidth() - 6) / 2;
        midDuckBtn.setBounds (optLine.removeFromLeft (ow));
        optLine.removeFromLeft (6);
        hqModeBtn.setBounds (optLine);
    }

private:
    juce::WeakReference<MegaDelayProcessor> proc;
    std::function<void()> changedCallback;
    juce::Label headerLabel;
    juce::TextButton resetBtn { "Reset" }, phiBtn { "61.8%" };
    juce::TextButton midDuckBtn { "Mid Duck" }, hqModeBtn { "HQ 2x" };
    juce::Label eqFreqLbl { {}, "EQ FREQ" }, eqQLbl { {}, "EQ Q" }, eqGainLbl { {}, "EQ GAIN" },
                tiltLbl { {}, "TILT EQ" }, swRateLbl { {}, "SWP HZ" }, swDepthLbl { {}, "SWP %" },
                apRateLbl { {}, "PAN HZ" }, apDepthLbl { {}, "PAN %" }, ratioLbl { {}, "R/L RAT" },
                spreadLbl { {}, "SPREAD" }, xfbLbl { {}, "X-FB" }, fbPolLbl { {}, "FB POL" },
                bassMonoLbl { {}, "LO MONO" },
                lDivLbl { {}, "L CLK" }, rDivLbl { {}, "R CLK" }, phaseLbl { {}, "PHASE" }, polPatLbl { {}, "TAP POL" };
    juce::Slider eqFreqSl, eqQSl, eqGainSl, tiltSl, swRateSl, swDepthSl, apRateSl, apDepthSl, ratioSl, spreadSl, xfbSl, fbPolSl, bassMonoSl;
    juce::ComboBox lDivBox, rDivBox, phaseBox;
    std::array<juce::TextButton, 4> polBtns;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> eqFreqAtt, eqQAtt, eqGainAtt, tiltAtt, swRateAtt, swDepthAtt, apRateAtt, apDepthAtt, ratioAtt, spreadAtt, xfbAtt, fbPolAtt, bassMonoAtt;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> midDuckAtt, hqModeAtt;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> lDivAtt, rDivAtt, phaseAtt;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ToneStereoCallout)
};

class TapeWearCallout : public EditorOwnedCallout
{
public:
    TapeWearCallout (MegaDelayProcessor& processor, std::function<void()> onChanged)
        : proc (&processor), changedCallback (std::move (onChanged))
    {
        auto& apvts = processor.getAPVTS();

        headerLabel.setText ("TAPE WEAR & DISTRESS", juce::dontSendNotification);
        configureSmallLabel (headerLabel, juce::Justification::centredLeft, 10.5f, juce::Colour (kTextSecond));
        addAndMakeVisible (headerLabel);

        configureActionButton (resetBtn);
        resetBtn.setTooltip ("Reset wear and degrade");
        resetBtn.onClick = [this]
        {
            if (proc == nullptr) return;
            auto& st = proc->getAPVTS();
            for (const char* pid : { "tapeAge", "driveNoise", "companderOn",
                                     "envWarpAmt", "envWarpThresh", "envWarpRunaway",
                                     "degradeAmt", "bitCrushBits", "vhsScrape",
                                     "burnTape", "revTremAmt", "spliceClick" })
            {
                if (auto* p = st.getParameter (pid))
                {
                    p->beginChangeGesture();
                    p->setValueNotifyingHost (p->getDefaultValue());
                    p->endChangeGesture();
                }
            }
            if (changedCallback != nullptr) changedCallback();
        };
        addAndMakeVisible (resetBtn);

        auto bindPct = [&] (juce::Label& l, juce::Slider& s, const char* id, const char* tip,
                            std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment>& att)
        {
            configureSmallLabel (l, juce::Justification::centredLeft, 10.0f, juce::Colour (kTextSecond));
            addAndMakeVisible (l);
            configureLinearSlider (s, juce::Slider::LinearHorizontal, 58, 18);
            s.setTooltip (tip);
            addAndMakeVisible (s);
            att = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (apvts, id, s);
            configurePercentSliderFormatting (s);
            s.updateText();
            s.onValueChange = [this] { if (changedCallback != nullptr) changedCallback(); };
        };

        bindPct (ageLbl, ageSl, "tapeAge", "Tape age and crinkle", ageAtt);
        bindPct (noiseLbl, noiseSl, "driveNoise", "Analog tape hiss floor", noiseAtt);
        bindPct (warpLbl, warpSl, "envWarpAmt", "Envelope tape warp depth", warpAtt);
        bindPct (threshLbl, threshSl, "envWarpThresh", "Envelope warp trigger level", threshAtt);
        bindPct (degLbl, degSl, "degradeAmt", "Pre delay downsample static", degAtt);

        configureSmallLabel (bitsLbl, juce::Justification::centredLeft, 10.0f, juce::Colour (kTextSecond));
        addAndMakeVisible (bitsLbl);
        configureLinearSlider (bitsSl, juce::Slider::LinearHorizontal, 58, 18);
        bitsSl.setTooltip ("Bit crush resolution");
        addAndMakeVisible (bitsSl);
        bitsAtt = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (apvts, "bitCrushBits", bitsSl);
        bitsSl.textFromValueFunction = [] (double v) { return v >= 23.5 ? juce::String ("Off") : (juce::String (v, 1) + "b"); };
        bitsSl.valueFromTextFunction = [] (const juce::String& t)
        {
            if (t.trim().equalsIgnoreCase ("off")) return 24.0;
            return juce::jlimit (4.0, 24.0, t.trimCharactersAtEnd ("bB ").getDoubleValue());
        };
        bitsSl.updateText();
        bitsSl.onValueChange = [this] { if (changedCallback != nullptr) changedCallback(); };

        bindPct (vhsLbl, vhsSl, "vhsScrape", "VHS extremity bandwidth scrape", vhsAtt);
        bindPct (burnLbl, burnSl, "burnTape", "Gated burned oxide crackle", burnAtt);
        bindPct (revTremLbl, revTremSl, "revTremAmt", "Reverse saw gain tremolo", revTremAtt);
        bindPct (spliceLbl, spliceSl, "spliceClick", "Loop revolution splice thump", spliceAtt);

        configureToggleTextButton (compBtn);
        compBtn.setTooltip ("Toggle vintage compander");
        addAndMakeVisible (compBtn);
        compAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (apvts, "companderOn", compBtn);
        compBtn.onClick = [this] { if (changedCallback != nullptr) changedCallback(); };

        configureToggleTextButton (runawayBtn, juce::Colour (kSoloAmber), juce::Colour (kAccentInk));
        runawayBtn.setTooltip ("Calm or runaway warp");
        addAndMakeVisible (runawayBtn);
        runawayAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (apvts, "envWarpRunaway", runawayBtn);
        runawayBtn.onClick = [this] { if (changedCallback != nullptr) changedCallback(); };

        configureActionButton (fsrBtn);
        fsrBtn.getProperties().set ("chickletHasLed", true);
        fsrBtn.getProperties().set ("chickletLedColour", static_cast<int> (kSoloAmber));
        fsrBtn.setTooltip ("Hold clock drop cutout");
        fsrBtn.onStateChange = [this]
        {
            if (proc == nullptr) return;
            const bool held = fsrBtn.isDown();
            if (held == fsrHeld)
                return;
            fsrHeld = held;
            proc->setMomentaryFsrDrop (held);
            fsrBtn.getProperties().set ("chickletLedOn", held);
            fsrBtn.repaint();
            if (changedCallback != nullptr) changedCallback();
        };
        addAndMakeVisible (fsrBtn);

        setSize (348, 304);
    }

    ~TapeWearCallout() override { detachFromProcessor(); }

    void detachFromProcessor() override
    {
        fsrHeld = false;
        if (proc != nullptr)
            proc->setMomentaryFsrDrop (false);
        resetBtn.onClick = nullptr;
        ageSl.onValueChange = nullptr; noiseSl.onValueChange = nullptr;
        warpSl.onValueChange = nullptr; threshSl.onValueChange = nullptr;
        degSl.onValueChange = nullptr; bitsSl.onValueChange = nullptr;
        vhsSl.onValueChange = nullptr; burnSl.onValueChange = nullptr;
        revTremSl.onValueChange = nullptr; spliceSl.onValueChange = nullptr;
        compBtn.onClick = nullptr; runawayBtn.onClick = nullptr; fsrBtn.onStateChange = nullptr;
        ageAtt.reset(); noiseAtt.reset(); warpAtt.reset(); threshAtt.reset();
        degAtt.reset(); bitsAtt.reset(); vhsAtt.reset(); burnAtt.reset();
        revTremAtt.reset(); spliceAtt.reset(); compAtt.reset(); runawayAtt.reset();
        changedCallback = nullptr; proc = nullptr; setLookAndFeel (nullptr);
    }

    void paint (juce::Graphics& g) override { g.fillAll (juce::Colour (kBgSurface)); }

    void resized() override
    {
        auto r = getLocalBounds().reduced (8);
        auto top = r.removeFromTop (20);
        resetBtn.setBounds (top.removeFromRight (54));
        headerLabel.setBounds (top);
        r.removeFromTop (4);

        auto row = [&] (juce::Label& l, juce::Slider& s)
        {
            auto line = r.removeFromTop (21);
            r.removeFromTop (2);
            l.setBounds (line.removeFromLeft (56));
            s.setBounds (line);
        };

        row (ageLbl, ageSl);
        row (noiseLbl, noiseSl);
        row (warpLbl, warpSl);
        row (threshLbl, threshSl);
        row (degLbl, degSl);
        row (bitsLbl, bitsSl);
        row (vhsLbl, vhsSl);
        row (burnLbl, burnSl);
        row (revTremLbl, revTremSl);
        row (spliceLbl, spliceSl);

        r.removeFromTop (4);
        auto bot = r.removeFromTop (24);
        const int bw = (bot.getWidth() - 8) / 3;
        compBtn.setBounds (bot.removeFromLeft (bw));
        bot.removeFromLeft (4);
        runawayBtn.setBounds (bot.removeFromLeft (bw));
        bot.removeFromLeft (4);
        fsrBtn.setBounds (bot);
    }

private:
    juce::WeakReference<MegaDelayProcessor> proc;
    std::function<void()> changedCallback;
    juce::Label headerLabel;
    bool fsrHeld = false;
    juce::TextButton resetBtn { "Reset" };
    juce::Label ageLbl { {}, "AGE" }, noiseLbl { {}, "HISS" },
                warpLbl { {}, "WARP" }, threshLbl { {}, "THRESH" },
                degLbl { {}, "DEGRD" }, bitsLbl { {}, "BITS" },
                vhsLbl { {}, "VHS" }, burnLbl { {}, "BURN" },
                revTremLbl { {}, "RVTRM" }, spliceLbl { {}, "SPLICE" };
    juce::Slider ageSl, noiseSl, warpSl, threshSl, degSl, bitsSl, vhsSl, burnSl, revTremSl, spliceSl;
    juce::TextButton compBtn { "Comp" }, runawayBtn { "Runaway" }, fsrBtn { "FSR Drop" };
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment>
        ageAtt, noiseAtt, warpAtt, threshAtt, degAtt, bitsAtt, vhsAtt, burnAtt, revTremAtt, spliceAtt;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> compAtt, runawayAtt;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (TapeWearCallout)
};

class ClockModCallout : public EditorOwnedCallout
{
public:
    ClockModCallout (MegaDelayProcessor& processor, std::function<void()> onChanged)
        : proc (&processor), changedCallback (std::move (onChanged))
    {
        auto& apvts = processor.getAPVTS();

        headerLabel.setText ("CLOCK MOD & CHAOS LAB", juce::dontSendNotification);
        configureSmallLabel (headerLabel, juce::Justification::centredLeft, 10.5f, juce::Colour (kTextSecond));
        addAndMakeVisible (headerLabel);

        configureActionButton (resetBtn);
        resetBtn.setTooltip ("Reset clock modulation");
        resetBtn.onClick = [this]
        {
            if (proc == nullptr) return;
            auto& st = proc->getAPVTS();
            for (const char* pid : { "clockModWave", "clockModRate", "clockModDepth",
                                     "clockModShape", "clockModRand", "clockModGlide",
                                     "clockModStereoPhase", "overModScale", "vcoFactor", "selfFmAmt" })
            {
                if (auto* p = st.getParameter (pid))
                {
                    p->beginChangeGesture();
                    p->setValueNotifyingHost (p->getDefaultValue());
                    p->endChangeGesture();
                }
            }
            if (changedCallback != nullptr) changedCallback();
        };
        addAndMakeVisible (resetBtn);

        configureSmallLabel (waveLbl, juce::Justification::centredLeft, 10.0f, juce::Colour (kTextSecond));
        addAndMakeVisible (waveLbl);
        configureVfdComboBox (waveBox, { "Off", "Morph", "RandWalk", "Chaos", "CrossLFO", "OilCan" }, "Clock modulation waveform");
        addAndMakeVisible (waveBox);
        waveAtt = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (apvts, "clockModWave", waveBox);
        waveBox.onChange = [this] { if (changedCallback != nullptr) changedCallback(); };

        configureSmallLabel (overLbl, juce::Justification::centredLeft, 10.0f, juce::Colour (kTextSecond));
        addAndMakeVisible (overLbl);
        configureVfdComboBox (overBox, { "1X", "4X", "8X", "16X", "32X" }, "OverMod depth multiplier");
        addAndMakeVisible (overBox);
        overAtt = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (apvts, "overModScale", overBox);
        overBox.onChange = [this] { if (changedCallback != nullptr) changedCallback(); };

        auto bindSl = [&] (juce::Label& l, juce::Slider& s, const char* id, const char* tip,
                           std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment>& att)
        {
            configureSmallLabel (l, juce::Justification::centredLeft, 10.0f, juce::Colour (kTextSecond));
            addAndMakeVisible (l);
            configureLinearSlider (s, juce::Slider::LinearHorizontal, 58, 18);
            s.setTooltip (tip);
            addAndMakeVisible (s);
            att = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (apvts, id, s);
            s.onValueChange = [this] { if (changedCallback != nullptr) changedCallback(); };
        };

        bindSl (rateLbl, rateSl, "clockModRate", "Clock modulation rate", rateAtt);
        rateSl.textFromValueFunction = [] (double v) { return juce::String (v, v >= 10.0 ? 1 : 2) + "Hz"; };
        rateSl.valueFromTextFunction = [] (const juce::String& t) { return juce::jlimit (0.05, 20.0, t.trimCharactersAtEnd ("Hzhz ").getDoubleValue()); };
        rateSl.updateText();

        bindSl (depthLbl, depthSl, "clockModDepth", "Clock modulation depth", depthAtt);
        configurePercentSliderFormatting (depthSl); depthSl.updateText();

        bindSl (shapeLbl, shapeSl, "clockModShape", "Wave shape or viscosity", shapeAtt);
        configurePercentSliderFormatting (shapeSl); shapeSl.updateText();

        bindSl (randLbl, randSl, "clockModRand", "Periodic to random blend", randAtt);
        configurePercentSliderFormatting (randSl); randSl.updateText();

        bindSl (glideLbl, glideSl, "clockModGlide", "Step edge slew glide", glideAtt);
        glideSl.textFromValueFunction = [] (double v) { return juce::String (juce::roundToInt (v)) + "ms"; };
        glideSl.valueFromTextFunction = [] (const juce::String& t) { return juce::jlimit (1.0, 400.0, t.trimCharactersAtEnd ("msMS ").getDoubleValue()); };
        glideSl.updateText();

        bindSl (vcoLbl, vcoSl, "vcoFactor", "VCO clock factor sweep", vcoAtt);
        vcoSl.textFromValueFunction = [] (double v) { return juce::String (v, 2) + "x"; };
        vcoSl.valueFromTextFunction = [] (const juce::String& t) { return juce::jlimit (0.25, 1.25, t.trimCharactersAtEnd ("xX ").getDoubleValue()); };
        vcoSl.updateText();

        bindSl (selfFmLbl, selfFmSl, "selfFmAmt", "Audio rate self FM", selfFmAtt);
        configurePercentSliderFormatting (selfFmSl); selfFmSl.updateText();

        bindSl (phaseLbl, phaseSl, "clockModStereoPhase", "L/R mod phase offset", phaseAtt);
        phaseSl.textFromValueFunction = [] (double v) { return juce::String (juce::roundToInt (v)) + " deg"; };
        phaseSl.valueFromTextFunction = [] (const juce::String& t) { return juce::jlimit (0.0, 180.0, t.trimCharactersAtEnd ("degDEG° ").getDoubleValue()); };
        phaseSl.updateText();

        setSize (364, 274);
    }

    ~ClockModCallout() override { detachFromProcessor(); }

    void detachFromProcessor() override
    {
        resetBtn.onClick = nullptr; waveBox.onChange = nullptr; overBox.onChange = nullptr;
        rateSl.onValueChange = nullptr; depthSl.onValueChange = nullptr; shapeSl.onValueChange = nullptr;
        randSl.onValueChange = nullptr; glideSl.onValueChange = nullptr; vcoSl.onValueChange = nullptr;
        selfFmSl.onValueChange = nullptr; phaseSl.onValueChange = nullptr;
        waveAtt.reset(); overAtt.reset(); rateAtt.reset(); depthAtt.reset();
        shapeAtt.reset(); randAtt.reset(); glideAtt.reset(); vcoAtt.reset(); selfFmAtt.reset(); phaseAtt.reset();
        changedCallback = nullptr; proc = nullptr; setLookAndFeel (nullptr);
    }

    void paint (juce::Graphics& g) override { g.fillAll (juce::Colour (kBgSurface)); }

    void resized() override
    {
        auto r = getLocalBounds().reduced (8);
        auto top = r.removeFromTop (20);
        resetBtn.setBounds (top.removeFromRight (54));
        headerLabel.setBounds (top);
        r.removeFromTop (5);

        auto modeRow = r.removeFromTop (22);
        r.removeFromTop (4);
        waveLbl.setBounds (modeRow.removeFromLeft (58));
        waveBox.setBounds (modeRow.removeFromLeft (112));
        modeRow.removeFromLeft (8);
        overLbl.setBounds (modeRow.removeFromLeft (46));
        overBox.setBounds (modeRow);

        auto row = [&] (juce::Label& l, juce::Slider& s)
        {
            auto line = r.removeFromTop (22);
            r.removeFromTop (3);
            l.setBounds (line.removeFromLeft (58));
            s.setBounds (line);
        };
        row (rateLbl, rateSl);
        row (depthLbl, depthSl);
        row (shapeLbl, shapeSl);
        row (randLbl, randSl);
        row (glideLbl, glideSl);
        row (vcoLbl, vcoSl);
        row (selfFmLbl, selfFmSl);
        row (phaseLbl, phaseSl);
    }

private:
    juce::WeakReference<MegaDelayProcessor> proc;
    std::function<void()> changedCallback;
    juce::Label headerLabel;
    juce::TextButton resetBtn { "Reset" };
    juce::Label waveLbl { {}, "WAVE" }, overLbl { {}, "OVER" },
                rateLbl { {}, "RATE" }, depthLbl { {}, "DEPTH" }, shapeLbl { {}, "SHAPE" },
                randLbl { {}, "RAND" }, glideLbl { {}, "GLIDE" }, vcoLbl { {}, "VCO" },
                selfFmLbl { {}, "SELF FM" }, phaseLbl { {}, "PHASE" };
    juce::ComboBox waveBox, overBox;
    juce::Slider rateSl, depthSl, shapeSl, randSl, glideSl, vcoSl, selfFmSl, phaseSl;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> waveAtt, overAtt;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment>
        rateAtt, depthAtt, shapeAtt, randAtt, glideAtt, vcoAtt, selfFmAtt, phaseAtt;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ClockModCallout)
};

class SpectralFxCallout : public EditorOwnedCallout
{
public:
    SpectralFxCallout (MegaDelayProcessor& processor, std::function<void()> onChanged)
        : proc (&processor), changedCallback (std::move (onChanged))
    {
        auto& apvts = processor.getAPVTS();

        headerLabel.setText ("FREQ SHIFT, GHOST & FLANGE", juce::dontSendNotification);
        configureSmallLabel (headerLabel, juce::Justification::centredLeft, 10.5f, juce::Colour (kTextSecond));
        addAndMakeVisible (headerLabel);

        configureActionButton (resetBtn);
        resetBtn.setTooltip ("Reset spectral effects");
        resetBtn.onClick = [this]
        {
            if (proc == nullptr) return;
            auto& st = proc->getAPVTS();
            for (const char* pid : { "freqShiftHz", "freqShiftMode", "freqShiftMix",
                                     "ghostAmt", "ghostDetuneHz", "spectralModMode",
                                     "spectralModRate", "spectralModDepth", "spectralModFb", "magicAmt" })
            {
                if (auto* p = st.getParameter (pid))
                {
                    p->beginChangeGesture();
                    p->setValueNotifyingHost (p->getDefaultValue());
                    p->endChangeGesture();
                }
            }
            if (changedCallback != nullptr) changedCallback();
        };
        addAndMakeVisible (resetBtn);

        auto bindSl = [&] (juce::Label& l, juce::Slider& s, const char* id, const char* tip, int boxW,
                           std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment>& att)
        {
            configureSmallLabel (l, juce::Justification::centredLeft, 10.0f, juce::Colour (kTextSecond));
            addAndMakeVisible (l);
            configureLinearSlider (s, juce::Slider::LinearHorizontal, boxW, 18);
            s.setTooltip (tip);
            addAndMakeVisible (s);
            att = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (apvts, id, s);
            s.onValueChange = [this] { if (changedCallback != nullptr) changedCallback(); };
        };

        bindSl (shiftLbl, shiftSl, "freqShiftHz", "Linear Hz frequency shift", 70, shiftAtt);
        shiftSl.textFromValueFunction = [] (double v)
        {
            const juce::String pfx = (v > 0.05) ? "+" : "";
            return pfx + juce::String (v, std::abs (v) >= 100.0 ? 0 : 1) + "Hz";
        };
        shiftSl.valueFromTextFunction = [] (const juce::String& t) { return juce::jlimit (-2000.0, 2000.0, t.trimCharactersAtEnd ("Hzhz ").getDoubleValue()); };
        shiftSl.updateText();

        configureSmallLabel (modeLbl, juce::Justification::centredLeft, 10.0f, juce::Colour (kTextSecond));
        addAndMakeVisible (modeLbl);
        configureVfdComboBox (modeBox, { "Once", "Spiral" }, "Once or spiral feedback");
        addAndMakeVisible (modeBox);
        modeAtt = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (apvts, "freqShiftMode", modeBox);
        modeBox.onChange = [this] { if (changedCallback != nullptr) changedCallback(); };

        bindSl (mixLbl, mixSl, "freqShiftMix", "Frequency shifter wet mix", 56, mixAtt);
        configurePercentSliderFormatting (mixSl); mixSl.updateText();

        bindSl (ghostLbl, ghostSl, "ghostAmt", "Ghost detuned diffusion mix", 58, ghostAtt);
        configurePercentSliderFormatting (ghostSl); ghostSl.updateText();

        bindSl (ghostHzLbl, ghostHzSl, "ghostDetuneHz", "Ghost stereo detune Hz", 58, ghostHzAtt);
        ghostHzSl.textFromValueFunction = [] (double v) { return juce::String (v, 1) + "Hz"; };
        ghostHzSl.valueFromTextFunction = [] (const juce::String& t) { return juce::jlimit (0.1, 40.0, t.trimCharactersAtEnd ("Hzhz ").getDoubleValue()); };
        ghostHzSl.updateText();

        configureSmallLabel (modModeLbl, juce::Justification::centredLeft, 10.0f, juce::Colour (kTextSecond));
        addAndMakeVisible (modModeLbl);
        configureVfdComboBox (modModeBox, { "Off", "Barber", "DynFlng", "TZFlng", "VrtBBD" }, "Phaser or flanger mode");
        addAndMakeVisible (modModeBox);
        modModeAtt = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (apvts, "spectralModMode", modModeBox);
        modModeBox.onChange = [this] { if (changedCallback != nullptr) changedCallback(); };

        bindSl (modRateLbl, modRateSl, "spectralModRate", "Signed sweep rate Hz", 62, modRateAtt);
        modRateSl.textFromValueFunction = [] (double v) { return (v > 0.005 ? "+" : "") + juce::String (v, 2) + "Hz"; };
        modRateSl.valueFromTextFunction = [] (const juce::String& t) { return juce::jlimit (-5.0, 5.0, t.trimCharactersAtEnd ("Hzhz ").getDoubleValue()); };
        modRateSl.updateText();

        bindSl (modDepthLbl, modDepthSl, "spectralModDepth", "Phaser or flanger depth", 58, modDepthAtt);
        configurePercentSliderFormatting (modDepthSl); modDepthSl.updateText();

        bindSl (modFbLbl, modFbSl, "spectralModFb", "Bipolar modulation feedback", 58, modFbAtt);
        configureSignedPercentSliderFormatting (modFbSl); modFbSl.updateText();

        bindSl (magicLbl, magicSl, "magicAmt", "Rainbow Magic shimmer halo", 58, magicAtt);
        configurePercentSliderFormatting (magicSl); magicSl.updateText();

        setSize (378, 276);
    }

    ~SpectralFxCallout() override { detachFromProcessor(); }

    void detachFromProcessor() override
    {
        resetBtn.onClick = nullptr; modeBox.onChange = nullptr; modModeBox.onChange = nullptr;
        shiftSl.onValueChange = nullptr; mixSl.onValueChange = nullptr;
        ghostSl.onValueChange = nullptr; ghostHzSl.onValueChange = nullptr;
        modRateSl.onValueChange = nullptr; modDepthSl.onValueChange = nullptr;
        modFbSl.onValueChange = nullptr; magicSl.onValueChange = nullptr;
        shiftAtt.reset(); modeAtt.reset(); mixAtt.reset(); ghostAtt.reset(); ghostHzAtt.reset();
        modModeAtt.reset(); modRateAtt.reset(); modDepthAtt.reset(); modFbAtt.reset(); magicAtt.reset();
        changedCallback = nullptr; proc = nullptr; setLookAndFeel (nullptr);
    }

    void paint (juce::Graphics& g) override { g.fillAll (juce::Colour (kBgSurface)); }

    void resized() override
    {
        auto r = getLocalBounds().reduced (8);
        auto top = r.removeFromTop (20);
        resetBtn.setBounds (top.removeFromRight (54));
        headerLabel.setBounds (top);
        r.removeFromTop (5);

        auto row = [&] (juce::Label& l, juce::Slider& s)
        {
            auto line = r.removeFromTop (22);
            r.removeFromTop (3);
            l.setBounds (line.removeFromLeft (60));
            s.setBounds (line);
        };

        row (shiftLbl, shiftSl);

        auto mRow = r.removeFromTop (22);
        r.removeFromTop (3);
        modeLbl.setBounds (mRow.removeFromLeft (60));
        modeBox.setBounds (mRow.removeFromLeft (86));
        mRow.removeFromLeft (8);
        mixLbl.setBounds (mRow.removeFromLeft (32));
        mixSl.setBounds (mRow);

        row (ghostLbl, ghostSl);
        row (ghostHzLbl, ghostHzSl);

        auto mmRow = r.removeFromTop (22);
        r.removeFromTop (3);
        modModeLbl.setBounds (mmRow.removeFromLeft (60));
        modModeBox.setBounds (mmRow.removeFromLeft (112));

        row (modRateLbl, modRateSl);
        row (modDepthLbl, modDepthSl);
        row (modFbLbl, modFbSl);
        row (magicLbl, magicSl);
    }

private:
    juce::WeakReference<MegaDelayProcessor> proc;
    std::function<void()> changedCallback;
    juce::Label headerLabel;
    juce::TextButton resetBtn { "Reset" };
    juce::Label shiftLbl { {}, "SHIFT" }, modeLbl { {}, "MODE" }, mixLbl { {}, "MIX" },
                ghostLbl { {}, "GHOST" }, ghostHzLbl { {}, "DETUNE" },
                modModeLbl { {}, "EFFECT" }, modRateLbl { {}, "RATE" },
                modDepthLbl { {}, "DEPTH" }, modFbLbl { {}, "FB" }, magicLbl { {}, "MAGIC" };
    juce::ComboBox modeBox, modModeBox;
    juce::Slider shiftSl, mixSl, ghostSl, ghostHzSl, modRateSl, modDepthSl, modFbSl, magicSl;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> modeAtt, modModeAtt;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment>
        shiftAtt, mixAtt, ghostAtt, ghostHzAtt, modRateAtt, modDepthAtt, modFbAtt, magicAtt;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SpectralFxCallout)
};

class ZoneCLabCallout : public EditorOwnedCallout
{
public:
    ZoneCLabCallout (MegaDelayProcessor& processor, std::function<void()> onChanged, int initialTab = 0)
        : proc (&processor), changedCallback (std::move (onChanged))
    {
        auto& apvts = processor.getAPVTS();

        headerLabel.setText ("ZONE C LABS", juce::dontSendNotification);
        configureSmallLabel (headerLabel, juce::Justification::centredLeft, 10.5f, juce::Colour (kTextSecond));
        addAndMakeVisible (headerLabel);

        configureActionButton (resetBtn);
        resetBtn.setTooltip ("Reset Zone C labs");
        resetBtn.onClick = [this]
        {
            if (proc == nullptr) return;
            auto& st = proc->getAPVTS();
            for (const char* pid : {
                     "playheadPitchMode", "cooperMode", "cooperMix", "adtEnable", "adtOffsetMs", "adtRateHz", "adtDepth", "steedEqAmt",
                     "satinIps", "satinAzimuthMs", "satinCrosstalk", "satinDolbyA",
                     "memScanEnable", "memScanPos", "memScanWander", "memScanMix", "loopEditWindow", "loopStartTrimMs", "loopEndTrimMs",
                     "midiPitchEnable", "midiPitchNote", "midiPitchRoot", "bufJumpMode", "bufJumpRate", "bufJumpProb",
                     "microLoopMs", "microLoopMix", "dropperProb", "trimmerAmt", "stretchWeaveAmt",
                     "slicerMode", "slicerDepth", "slicerRateHz", "tapScannerMode", "tapScannerRateHz",
                     "seqMode", "seqRateHz", "seqSmooth",
                     "robot0Target", "robot0Wave", "robot0Rate", "robot0Depth",
                     "robot1Target", "robot1Wave", "robot1Rate", "robot1Depth",
                     "netWarpAmt", "echorecSwellAmt", "brokenTapAmt", "masterFuzz",
                     "combEnable", "combMidiNote", "combDecay", "combColor", "combGlimmer", "combModalAmt",
                     "bbdStages", "bbdAaBypass", "bbdClockBleed", "springMode", "springAmt", "tubeEnsembleAmt",
                     "cdSkipAmt", "cdSkipRateHz", "cmosBendAmt", "reelSplices", "geneSize", "geneSlide", "sparScatter",
                     "ramMode", "ramScrub", "ramBend", "halfSpeedBlur", "overdubWear", "motorInertia", "dualPtChaos", "chromaAmt",
                     "tapPitchResMode", "tapPitchResMix",
                     "portal0Src", "portal0Dst", "portal0Lvl", "portal1Src", "portal1Dst", "portal1Lvl", "portal2Src", "portal2Dst", "portal2Lvl",
                     "fbGateThreshDb", "fbGateHoldMs", "fbGateRelMs", "fbReturnDelayMs", "fbReturnFeel", "tapeDropouts", "tapeDust" })
            {
                if (auto* p = st.getParameter (pid))
                {
                    p->beginChangeGesture();
                    p->setValueNotifyingHost (p->getDefaultValue());
                    p->endChangeGesture();
                }
            }
            if (changedCallback != nullptr) changedCallback();
        };
        addAndMakeVisible (resetBtn);

        static constexpr std::array<const char*, 5> kTabNames { "Phys", "Mem", "Micro", "Seq", "Comb" };
        static constexpr std::array<const char*, 5> kTabTips {
            "Physics and tape lab", "Memory and jump lab", "Micro-loops and circuit bend",
            "Sequencer robots and fuzz", "Comb BBD and portals"
        };
        for (int t = 0; t < 5; ++t)
        {
            auto& tb = tabBtns[static_cast<size_t> (t)];
            tb.setButtonText (kTabNames[static_cast<size_t> (t)]);
            configureToggleTextButton (tb);
            tb.setClickingTogglesState (false);
            tb.setTooltip (kTabTips[static_cast<size_t> (t)]);
            tb.onClick = [this, t] { selectTab (t); };
            addAndMakeVisible (tb);
            addChildComponent (pages[static_cast<size_t> (t)]);
        }

        auto parseNum = [] (const juce::String& t)
        {
            return t.trim().trimCharactersAtStart ("+").trimCharactersAtEnd ("msMShzHZdbDB ").getDoubleValue();
        };
        auto parseTap1 = [] (const juce::String& t)
        {
            auto s = t.trim().toUpperCase();
            if (s.startsWithChar ('T')) s = s.substring (1);
            return juce::jlimit (0.0, 15.0, s.getDoubleValue() - 1.0);
        };
        auto parseSignP = [] (const juce::String& t)
        {
            return juce::jlimit (-1.0, 1.0, t.trim().trimCharactersAtStart ("+").trimCharactersAtEnd ("% ").getDoubleValue() * 0.01);
        };
        auto parseDb = [] (const juce::String& t)
        {
            auto s = t.trim().toUpperCase();
            if (s == "OFF") return -72.0;
            return s.trimCharactersAtEnd ("DB ").getDoubleValue();
        };
        auto parseNote = [] (const juce::String& t) -> double
        {
            auto s = t.trim().toUpperCase();
            if (s.isEmpty()) return 60.0;
            if (s[0] >= '0' && s[0] <= '9')
                return juce::jlimit (24.0, 96.0, s.getDoubleValue());
            int semi = -1;
            switch (s[0])
            {
                case 'C': semi = 0; break;
                case 'D': semi = 2; break;
                case 'E': semi = 4; break;
                case 'F': semi = 5; break;
                case 'G': semi = 7; break;
                case 'A': semi = 9; break;
                case 'B': semi = 11; break;
                default: return 60.0;
            }
            int idx = 1;
            if (idx < s.length() && s[idx] == '#') { ++semi; ++idx; }
            else if (idx < s.length() && s[idx] == 'B') { --semi; ++idx; }
            const int oct = s.substring (idx).getIntValue();
            return juce::jlimit (24.0, 96.0, static_cast<double> ((oct + 1) * 12 + semi));
        };

        // Helpers to add rows neatly into a 2-column grid on any tab page
        auto addSl = [&] (int tab, int col, int rowIdx, const char* lblText, const char* paramId,
                          const char* tip, std::function<juce::String (double)> fmt = {},
                          std::function<double (const juce::String&)> parse = {})
        {
            auto& page = pages[static_cast<size_t> (tab)];
            auto lbl = std::make_unique<juce::Label> (juce::String(), lblText);
            configureSmallLabel (*lbl, juce::Justification::centredLeft, 10.0f, juce::Colour (kTextSecond));
            page.addAndMakeVisible (*lbl);

            auto sl = std::make_unique<juce::Slider>();
            configureLinearSlider (*sl, juce::Slider::LinearHorizontal, 62, 18);
            sl->setTooltip (tip);
            page.addAndMakeVisible (*sl);
            auto att = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (apvts, paramId, *sl);
            if (fmt != nullptr)
            {
                sl->textFromValueFunction = std::move (fmt);
                sl->valueFromTextFunction = (parse != nullptr) ? std::move (parse) : parseNum;
            }
            else
            {
                configurePercentSliderFormatting (*sl);
            }
            sl->updateText();
            sl->onValueChange = [this] { if (changedCallback != nullptr) changedCallback(); };

            entries.push_back ({ tab, col, rowIdx, EntryKind::Slider, lbl.get(), sl.get(), nullptr, nullptr });
            ownedLabels.push_back (std::move (lbl));
            ownedSliders.push_back (std::move (sl));
            sliderAtts.push_back (std::move (att));
        };

        auto addBox = [&] (int tab, int col, int rowIdx, const char* lblText, const char* paramId,
                           const juce::StringArray& items, const char* tip)
        {
            auto& page = pages[static_cast<size_t> (tab)];
            auto lbl = std::make_unique<juce::Label> (juce::String(), lblText);
            configureSmallLabel (*lbl, juce::Justification::centredLeft, 10.0f, juce::Colour (kTextSecond));
            page.addAndMakeVisible (*lbl);

            auto box = std::make_unique<juce::ComboBox>();
            configureVfdComboBox (*box, items, tip);
            page.addAndMakeVisible (*box);
            auto att = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (apvts, paramId, *box);
            box->onChange = [this] { if (changedCallback != nullptr) changedCallback(); };

            entries.push_back ({ tab, col, rowIdx, EntryKind::Combo, lbl.get(), nullptr, box.get(), nullptr });
            ownedLabels.push_back (std::move (lbl));
            ownedBoxes.push_back (std::move (box));
            boxAtts.push_back (std::move (att));
        };

        auto addTog = [&] (int tab, int col, int rowIdx, const char* lblText, const char* btnText,
                           const char* paramId, const char* tip)
        {
            auto& page = pages[static_cast<size_t> (tab)];
            auto lbl = std::make_unique<juce::Label> (juce::String(), lblText);
            configureSmallLabel (*lbl, juce::Justification::centredLeft, 10.0f, juce::Colour (kTextSecond));
            page.addAndMakeVisible (*lbl);

            auto btn = std::make_unique<juce::TextButton> (btnText);
            configureToggleTextButton (*btn);
            btn->setTooltip (tip);
            page.addAndMakeVisible (*btn);
            auto att = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (apvts, paramId, *btn);
            btn->onClick = [this]
            {
                if (proc != nullptr && proc->isMemoryScanEnabled() && ! proc->isMemoryScanAllocated())
                    proc->ensureMemoryScanReady();
                if (changedCallback != nullptr) changedCallback();
            };

            entries.push_back ({ tab, col, rowIdx, EntryKind::Toggle, lbl.get(), nullptr, nullptr, btn.get() });
            ownedLabels.push_back (std::move (lbl));
            ownedBtns.push_back (std::move (btn));
            btnAtts.push_back (std::move (att));
        };

        auto fmtMs1   = [] (double v) { return juce::String (v, 1) + "ms"; };
        auto fmtMsInt = [] (double v) { return juce::String (juce::roundToInt (v)) + "ms"; };
        auto fmtSignMs= [] (double v) { return (v > 0.05 ? "+" : "") + juce::String (v, 1) + "ms"; };
        auto fmtHz    = [] (double v) { return juce::String (v, 2) + "Hz"; };
        auto fmtInt   = [] (double v) { return juce::String (juce::roundToInt (v)); };
        auto fmtTap1  = [] (double v) { return "T" + juce::String (juce::roundToInt (v) + 1); };
        auto fmtSignP = [] (double v) { const int p = juce::roundToInt (v * 100.0); return (p > 0 ? "+" : "") + juce::String (p) + "%"; };
        auto fmtDb    = [] (double v) { return (v <= -71.5) ? juce::String ("Off") : (juce::String (juce::roundToInt (v)) + "dB"); };
        auto fmtNote  = [] (double v)
        {
            static constexpr const char* kNames[12] { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
            const int n = juce::jlimit (24, 96, juce::roundToInt (v));
            return juce::String (kNames[n % 12]) + juce::String ((n / 12) - 1);
        };

        // Tab 0: Phys (#4 Experimental Physics Lab)
        addBox (0, 0, 0, "PITCH MD", "playheadPitchMode", { "Grain", "Eltro", "Xing", "Smooth", "PSOLA" }, "Playhead pitch algorithm");
        addBox (0, 0, 1, "COOPER",   "cooperMode",        { "Off", "14ms", "16ms", "30ms", "Dual" }, "Cooper waveguide length");
        addSl  (0, 0, 2, "TUBE MIX", "cooperMix",         "Cooper waveguide wet mix");
        addTog (0, 0, 3, "ADT PDC",  "ADT On",            "adtEnable", "Abbey Road negative ADT");
        addSl  (0, 0, 4, "ADT OFF",  "adtOffsetMs",       "ADT delay offset ms", fmtSignMs);
        addSl  (0, 0, 5, "ADT RATE", "adtRateHz",         "ADT varispeed rate Hz", fmtHz);
        addSl  (0, 1, 0, "ADT DEP",  "adtDepth",          "ADT varispeed depth");
        addSl  (0, 1, 1, "STEED EQ", "steedEqAmt",        "EMI RS127 presence EQ");
        addBox (0, 1, 2, "TAPE IPS", "satinIps",          { "Off", "30", "15", "7.5", "3.75", "1.875" }, "Tape speed IPS");
        addSl  (0, 1, 3, "AZIMUTH",  "satinAzimuthMs",    "Tape head azimuth ms", fmtSignMs);
        addSl  (0, 1, 4, "XTALK",    "satinCrosstalk",    "Stereo tape crosstalk");
        addTog (0, 1, 5, "DOLBY A",  "Exciter",           "satinDolbyA", "Dolby A HF exciter");

        // Tab 1: Mem (#5 Memory & Buffer Lab)
        addTog (1, 0, 0, "3M SCAN",  "Mem Scan",          "memScanEnable", "3-minute rolling memory");
        addSl  (1, 0, 1, "SCAN POS", "memScanPos",        "Past memory scan position");
        addSl  (1, 0, 2, "WANDER",   "memScanWander",     "Autonomous memory wander");
        addSl  (1, 0, 3, "SCAN MIX", "memScanMix",        "Scanned memory blend");
        addTog (1, 0, 4, "EDIT 300", "300ms Win",         "loopEditWindow", "Audition 300ms loop splice");
        addSl  (1, 0, 5, "START MS", "loopStartTrimMs",   "Trim loop start ms", fmtMsInt);
        addSl  (1, 1, 0, "END MS",   "loopEndTrimMs",     "Trim loop end ms", fmtMsInt);
        addTog (1, 1, 1, "1V/OCT",   "MIDI Pitch",        "midiPitchEnable", "MIDI 1V/Oct loop pitch");
        addSl  (1, 1, 2, "NOTE",     "midiPitchNote",     "MIDI pitch target note", fmtNote, parseNote);
        addSl  (1, 1, 3, "ROOT",     "midiPitchRoot",     "MIDI pitch root note", fmtNote, parseNote);
        addBox (1, 1, 4, "JMP MODE", "bufJumpMode",       { "Off", "Quant", "Rand", "RevJmp" }, "Click-free buffer jumps");
        addSl  (1, 1, 5, "JMP RATE", "bufJumpRate",       "Buffer jump rate Hz", fmtHz);
        addSl  (1, 1, 6, "JMP PROB", "bufJumpProb",       "Buffer jump probability");

        // Tab 2: Micro (#9 Micro-Loops/Slicer & #28 Circuit-Bent/Reel/RAM)
        addSl  (2, 0, 0, "MICRO MS", "microLoopMs",       "Micro-loop grain size ms", fmtMs1);
        addSl  (2, 0, 1, "MICRO MX", "microLoopMix",      "Micro-loop stutter mix");
        addSl  (2, 0, 2, "DROPPER",  "dropperProb",       "Stochastic grain dropout");
        addSl  (2, 0, 3, "TRIMMER",  "trimmerAmt",        "Echo tail envelope trim");
        addSl  (2, 0, 4, "WEAVE",    "stretchWeaveAmt",   "Cross-tap stretch weaving");
        addBox (2, 0, 5, "SLICER",   "slicerMode",        { "Off", "Pulse", "Trance", "Syncop", "Triplet", "Altern", "Ramp", "Random" }, "16-step gated slicer");
        addSl  (2, 0, 6, "SLICE DP", "slicerDepth",       "16-step slicer depth");
        addSl  (2, 0, 7, "SLICE HZ", "slicerRateHz",      "16-step slicer rate Hz", fmtHz);
        addBox (2, 0, 8, "SCANNER",  "tapScannerMode",    { "Off", "Fwd", "Pend", "Rand" }, "Sequential tap scanner");
        addSl  (2, 0, 9, "SCAN HZ",  "tapScannerRateHz",  "Tap scanner rate Hz", fmtHz);

        addSl  (2, 1, 0, "CD SKIP",  "cdSkipAmt",         "Clocked CD skip stutter");
        addSl  (2, 1, 1, "CMOS BND", "cmosBendAmt",       "CMOS circuit bend hash");
        addSl  (2, 1, 2, "SPLICES",  "reelSplices",       "Reel splice marker count", fmtInt);
        addSl  (2, 1, 3, "GENE SZ",  "geneSize",          "Reel microsound gene size");
        addSl  (2, 1, 4, "SLIDE",    "geneSlide",         "Reel splice slide position");
        addSl  (2, 1, 5, "SPAR",     "sparScatter",       "Bidirectional grain scatter");
        addBox (2, 1, 6, "RAM MODE", "ramMode",           { "Off", "8-Bit", "A-Law" }, "Companded RAM quantizer");
        addSl  (2, 1, 7, "RAM BEND", "ramBend",           "RAM bit-flip corruption");
        addSl  (2, 1, 8, "2X BLUR",  "halfSpeedBlur",     "Unfiltered half-speed blur");
        addSl  (2, 1, 9, "WEAR/PT",  "dualPtChaos",       "Dual-PT2399 feedback chaos");
        addSl  (2, 0, 10, "OD WEAR", "overdubWear",       "Progressive overdub wear");
        addSl  (2, 1, 10, "CHROMA",  "chromaAmt",         "Feedback wavefold chroma");
        addSl  (2, 0, 11, "INERTIA", "motorInertia",      "Reel motor stall inertia");
        addSl  (2, 1, 11, "SCRUB",   "ramScrub",          "RAM address scrub offset");

        // Tab 3: Seq (#10 8-Snapshot Sequencer, 2 Per-Knob Robots, Warp, Swell, Broken Tap & Fuzz)
        addBox (3, 0, 0, "SEQ MODE", "seqMode",           { "Off", "Fwd", "Pend", "Rand" }, "8-snapshot sequencer mode");
        addSl  (3, 0, 1, "SEQ RATE", "seqRateHz",         "Snapshot step rate Hz", fmtHz);
        addSl  (3, 0, 2, "GLIDE",    "seqSmooth",         "Snapshot step glide");
        const juce::StringArray robotTargets { "Off", "Time", "Feedback", "Mix", "Drive", "Density", "Width", "ModDepth", "FreqShft", "Fuzz", "Tap1Cut", "NetWarp" };
        const juce::StringArray robotWaves   { "LFO", "Env", "RevEnv", "Ramp" };
        addBox (3, 0, 4, "ROBOT 1",  "robot0Target",      robotTargets, "Robot 1 target knob");
        addBox (3, 0, 5, "R1 WAVE",  "robot0Wave",        robotWaves,   "Robot 1 modulator wave");
        addSl  (3, 0, 6, "R1 RATE",  "robot0Rate",        "Robot 1 rate Hz", fmtHz);
        addSl  (3, 0, 7, "R1 DEPTH", "robot0Depth",       "Robot 1 modulation depth", fmtSignP, parseSignP);

        addBox (3, 1, 0, "ROBOT 2",  "robot1Target",      robotTargets, "Robot 2 target knob");
        addBox (3, 1, 1, "R2 WAVE",  "robot1Wave",        robotWaves,   "Robot 2 modulator wave");
        addSl  (3, 1, 2, "R2 RATE",  "robot1Rate",        "Robot 2 rate Hz", fmtHz);
        addSl  (3, 1, 3, "R2 DEPTH", "robot1Depth",       "Robot 2 modulation depth", fmtSignP, parseSignP);
        addSl  (3, 1, 4, "NET WARP", "netWarpAmt",        "Supermassive network warp");
        addSl  (3, 1, 5, "SWELL BS", "echorecSwellAmt",   "Echorec multi-head swell");
        addSl  (3, 1, 6, "BRK TAP",  "brokenTapAmt",      "SST-282 broken tap aging");
        addSl  (3, 1, 7, "FUZZ",     "masterFuzz",        "Post-sum master fuzz");

        // 8 Snapshot capture/recall buttons on Seq tab (Row 3 left column + full bottom row)
        auto& seqPage = pages[3];
        for (int s = 0; s < MegaDelayProcessor::kNumSeqSlots; ++s)
        {
            auto& sb = seqSlotBtns[static_cast<size_t> (s)];
            sb.setButtonText ("S" + juce::String (s + 1));
            configureActionButton (sb);
            sb.getProperties().set ("chickletHasLed", true);
            sb.getProperties().set ("chickletLedColour", static_cast<int> (kAccentGreen));
            sb.setTooltip ("Click recall shift save");
            sb.onClick = [this, s]
            {
                if (proc == nullptr) return;
                if (juce::ModifierKeys::currentModifiers.isShiftDown() || ! proc->hasSeqSnapshot (s))
                    proc->captureSeqSnapshot (s);
                else
                    proc->recallSeqSnapshot (s);
                refreshSeqSlotLeds();
                if (changedCallback != nullptr) changedCallback();
            };
            seqPage.addAndMakeVisible (sb);
        }
        configureActionButton (seqFillBtn);
        seqFillBtn.setTooltip ("Fill 8 default snapshots");
        seqFillBtn.onClick = [this]
        {
            if (proc == nullptr) return;
            proc->populateDefaultSeqSnapshots();
            refreshSeqSlotLeds();
            if (changedCallback != nullptr) changedCallback();
        };
        seqPage.addAndMakeVisible (seqFillBtn);

        // Tab 4: Comb (#27 Karplus/BBD/Spring/Ensemble & #29 Taps & Portals)
        addTog (4, 0, 0, "KARPLUS",  "Comb On",           "combEnable", "1V/Oct Karplus comb");
        addSl  (4, 0, 1, "COMB NT",  "combMidiNote",      "Karplus MIDI pitch note", fmtNote, parseNote);
        addSl  (4, 0, 2, "DECAY",    "combDecay",         "Karplus comb decay");
        addSl  (4, 0, 3, "COLOR",    "combColor",         "Karplus string damping");
        addSl  (4, 0, 4, "GLIMMER",  "combGlimmer",       "Octave harmonic glimmer");
        addSl  (4, 0, 5, "MODAL",    "combModalAmt",      "16-tap modal comb bank");
        addBox (4, 0, 6, "BBD STG",  "bbdStages",         { "Off", "128", "256", "512", "1024", "2048", "4096" }, "Raw BBD bucket stages");
        addTog (4, 0, 7, "BBD AA",   "Bypass AA",         "bbdAaBypass", "Bypass BBD anti-alias");
        addSl  (4, 0, 8, "CLK BLD",  "bbdClockBleed",     "BBD clock whine bleed");
        addBox (4, 0, 9, "SPRING",   "springMode",        { "Off", "Pre", "Post" }, "Spring tank routing");
        addSl  (4, 0, 10, "SPR MIX", "springAmt",         "Spring tank dispersion");
        addSl  (4, 0, 11, "TUBE EN", "tubeEnsembleAmt",   "Tube sub-osc ensemble");

        addBox (4, 1, 0, "TAP RES",  "tapPitchResMode",   { "Off", "WideBPF", "NarrowBPF", "Comb", "FreqShft", "ToneGen" }, "Per-tap pitch bank");
        addSl  (4, 1, 1, "RES MIX",  "tapPitchResMix",    "Per-tap pitch bank mix");
        addSl  (4, 1, 2, "P1 SRC",   "portal0Src",        "Portal 1 source tap", fmtTap1, parseTap1);
        addSl  (4, 1, 3, "P1 DST",   "portal0Dst",        "Portal 1 dest tap", fmtTap1, parseTap1);
        addSl  (4, 1, 4, "P1 LVL",   "portal0Lvl",        "Portal 1 feedback level");
        addSl  (4, 1, 5, "P2 LVL",   "portal1Lvl",        "Portal 2 feedback level");
        addSl  (4, 1, 6, "P3 LVL",   "portal2Lvl",        "Portal 3 feedback level");
        addSl  (4, 1, 7, "FB GATE",  "fbGateThreshDb",    "Feedback loop noise gate", fmtDb, parseDb);
        addSl  (4, 1, 8, "RET MS",   "fbReturnDelayMs",   "Return path delay ms", fmtMsInt);
        addSl  (4, 1, 9, "RET FL",   "fbReturnFeel",      "Return delay pocket feel", fmtSignP, parseSignP);
        addSl  (4, 1, 10, "DROPOUT", "tapeDropouts",      "Continuous tape dropouts");
        addSl  (4, 1, 11, "DUST",    "tapeDust",          "Continuous tape dust");

        refreshSeqSlotLeds();
        selectTab (juce::jlimit (0, 4, initialTab));
        setSize (552, 408);
    }

    ~ZoneCLabCallout() override { detachFromProcessor(); }

    void detachFromProcessor() override
    {
        resetBtn.onClick = nullptr;
        seqFillBtn.onClick = nullptr;
        for (auto& tb : tabBtns) tb.onClick = nullptr;
        for (auto& sb : seqSlotBtns) sb.onClick = nullptr;
        for (auto& s : ownedSliders) s->onValueChange = nullptr;
        for (auto& b : ownedBoxes) b->onChange = nullptr;
        for (auto& btn : ownedBtns) btn->onClick = nullptr;
        sliderAtts.clear();
        boxAtts.clear();
        btnAtts.clear();
        changedCallback = nullptr;
        proc = nullptr;
        setLookAndFeel (nullptr);
    }

    void selectTab (int tabIndex)
    {
        activeTab = juce::jlimit (0, 4, tabIndex);
        for (int t = 0; t < 5; ++t)
        {
            tabBtns[static_cast<size_t> (t)].setToggleState (t == activeTab, juce::dontSendNotification);
            pages[static_cast<size_t> (t)].setVisible (t == activeTab);
        }
        resized();
        repaint();
    }

    void paint (juce::Graphics& g) override { g.fillAll (juce::Colour (kBgSurface)); }

    void resized() override
    {
        auto r = getLocalBounds().reduced (8);
        auto top = r.removeFromTop (20);
        resetBtn.setBounds (top.removeFromRight (56));
        headerLabel.setBounds (top);
        r.removeFromTop (5);

        auto tabBar = r.removeFromTop (24);
        const int tw = (tabBar.getWidth() - 16) / 5;
        for (int t = 0; t < 5; ++t)
        {
            tabBtns[static_cast<size_t> (t)].setBounds (tabBar.removeFromLeft (t == 4 ? tabBar.getWidth() : tw));
            if (t < 4) tabBar.removeFromLeft (4);
        }
        r.removeFromTop (6);

        for (int t = 0; t < 5; ++t)
            pages[static_cast<size_t> (t)].setBounds (r);

        const int colGap = 12;
        const int colW = (r.getWidth() - colGap) / 2;
        constexpr int kLblW = 72;
        constexpr int kRowH = 22;
        constexpr int kRowStep = 27;

        for (const auto& e : entries)
        {
            const int x0 = (e.col == 0) ? 0 : (colW + colGap);
            const int y0 = e.row * kRowStep;
            juce::Rectangle<int> cell (x0, y0, colW, kRowH);
            if (e.lbl != nullptr)
                e.lbl->setBounds (cell.removeFromLeft (kLblW));
            if (e.kind == EntryKind::Slider && e.sl != nullptr)
                e.sl->setBounds (cell);
            else if (e.kind == EntryKind::Combo && e.box != nullptr)
                e.box->setBounds (cell);
            else if (e.kind == EntryKind::Toggle && e.btn != nullptr)
                e.btn->setBounds (cell);
        }

        // Seq tab: 8 snapshot buttons + Fill button on bottom row (y = 9 * kRowStep)
        juce::Rectangle<int> snapRow (0, 9 * kRowStep, r.getWidth(), 24);
        seqFillBtn.setBounds (snapRow.removeFromRight (54));
        snapRow.removeFromRight (6);
        const int sw = (snapRow.getWidth() - 21) / MegaDelayProcessor::kNumSeqSlots;
        for (int s = 0; s < MegaDelayProcessor::kNumSeqSlots; ++s)
        {
            seqSlotBtns[static_cast<size_t> (s)].setBounds (snapRow.removeFromLeft (s == MegaDelayProcessor::kNumSeqSlots - 1 ? snapRow.getWidth() : sw));
            if (s < MegaDelayProcessor::kNumSeqSlots - 1) snapRow.removeFromLeft (3);
        }
    }

private:
    enum class EntryKind { Slider, Combo, Toggle };
    struct Entry
    {
        int tab = 0, col = 0, row = 0;
        EntryKind kind = EntryKind::Slider;
        juce::Label* lbl = nullptr;
        juce::Slider* sl = nullptr;
        juce::ComboBox* box = nullptr;
        juce::TextButton* btn = nullptr;
    };

    void refreshSeqSlotLeds()
    {
        if (proc == nullptr) return;
        for (int s = 0; s < MegaDelayProcessor::kNumSeqSlots; ++s)
        {
            auto& sb = seqSlotBtns[static_cast<size_t> (s)];
            sb.getProperties().set ("chickletLedOn", proc->hasSeqSnapshot (s));
            sb.repaint();
        }
    }

    juce::WeakReference<MegaDelayProcessor> proc;
    std::function<void()> changedCallback;
    int activeTab = 0;
    juce::Label headerLabel;
    juce::TextButton resetBtn { "Reset" };
    std::array<juce::TextButton, 5> tabBtns;
    std::array<juce::Component, 5> pages;
    std::array<juce::TextButton, MegaDelayProcessor::kNumSeqSlots> seqSlotBtns;
    juce::TextButton seqFillBtn { "Fill 8" };
    std::vector<Entry> entries;
    std::vector<std::unique_ptr<juce::Label>> ownedLabels;
    std::vector<std::unique_ptr<juce::Slider>> ownedSliders;
    std::vector<std::unique_ptr<juce::ComboBox>> ownedBoxes;
    std::vector<std::unique_ptr<juce::TextButton>> ownedBtns;
    std::vector<std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment>> sliderAtts;
    std::vector<std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment>> boxAtts;
    std::vector<std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment>> btnAtts;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ZoneCLabCallout)
};

class HarmonyModCallout : public EditorOwnedCallout
{
public:
    HarmonyModCallout (MegaDelayProcessor& processor, std::function<void()> onChanged)
        : proc (&processor), changedCallback (std::move (onChanged))
    {
        auto& apvts = processor.getAPVTS();

        headerLabel.setText ("HARMONY, DIFFUSION & META-SCAN", juce::dontSendNotification);
        configureSmallLabel (headerLabel, juce::Justification::centredLeft, 10.5f, juce::Colour (kTextSecond));
        addAndMakeVisible (headerLabel);

        configureSmallLabel (scaleLbl, juce::Justification::centredLeft, 10.0f, juce::Colour (kTextSecond));
        addAndMakeVisible (scaleLbl);
        configureVfdComboBox (scaleBox, { "Chrom", "Major", "Minor", "Dorian", "Phryg", "Lydian", "Mixolyd", "PentaM", "Pentam" }, "Diatonic harmony scale");
        addAndMakeVisible (scaleBox);
        scaleAtt = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (apvts, "scaleMode", scaleBox);
        scaleBox.onChange = [this] { if (changedCallback != nullptr) changedCallback(); };

        configureSmallLabel (rootLbl, juce::Justification::centredLeft, 10.0f, juce::Colour (kTextSecond));
        addAndMakeVisible (rootLbl);
        configureVfdComboBox (rootBox, { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" }, "Harmony root key");
        addAndMakeVisible (rootBox);
        rootAtt = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (apvts, "scaleRoot", rootBox);

        auto bindSl = [&] (juce::Label& l, juce::Slider& s, const char* id, const char* tip, bool signedPct,
                           std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment>& att)
        {
            configureSmallLabel (l, juce::Justification::centredLeft, 10.0f, juce::Colour (kTextSecond));
            addAndMakeVisible (l);
            configureLinearSlider (s, juce::Slider::LinearHorizontal, 56, 18);
            s.setTooltip (tip);
            addAndMakeVisible (s);
            att = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (apvts, id, s);
            if (signedPct) configureSignedPercentSliderFormatting (s);
            else           configurePercentSliderFormatting (s);
            s.updateText();
            s.onValueChange = [this] { if (changedCallback != nullptr) changedCallback(); };
        };

        bindSl (octSubLbl, octSubSl, "octSubMix", "Minus one octave blend", false, octSubAtt);
        bindSl (octUp1Lbl, octUp1Sl, "octUp1Mix", "Plus one octave shimmer", false, octUp1Att);
        bindSl (octUp2Lbl, octUp2Sl, "octUp2Mix", "Plus two octave shimmer", false, octUp2Att);

        bindSl (dSzLbl, dSzSl, "diffSize", "EchoVerb diffusion size", false, dSzAtt);
        dSzSl.textFromValueFunction = [] (double v) { return juce::String (juce::roundToInt (v * 100.0)) + "%"; };
        dSzSl.valueFromTextFunction = [] (const juce::String& t) { return juce::jlimit (0.25, 2.0, t.trimCharactersAtEnd ("% ").getDoubleValue() * 0.01); };
        dSzSl.updateText();

        bindSl (dRateLbl, dRateSl, "diffModRate", "Diffusion modulation rate", false, dRateAtt);
        dRateSl.textFromValueFunction = [] (double v) { return juce::String (v, 2) + "Hz"; };
        dRateSl.valueFromTextFunction = [] (const juce::String& t) { return juce::jlimit (0.05, 5.0, t.trimCharactersAtEnd ("Hzhz ").getDoubleValue()); };
        dRateSl.updateText();

        bindSl (dDepthLbl, dDepthSl, "diffModDepth", "Diffusion modulation depth", false, dDepthAtt);
        bindSl (slurmLbl, slurmSl, "slurmAmt", "Multi-tap chorus smear", false, slurmAtt);
        bindSl (recPanLbl, recPanSl, "recPanAmt", "Recursive feedback pan", true, recPanAtt);

        configureSmallLabel (envLbl, juce::Justification::centredLeft, 10.0f, juce::Colour (kTextSecond));
        addAndMakeVisible (envLbl);
        configureVfdComboBox (envBox, { "Off", "Filter", "Pan", "FbSend", "Macro" }, "Envelope follower target");
        addAndMakeVisible (envBox);
        envTargetAtt = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (apvts, "envFollowTarget", envBox);
        envBox.onChange = [this] { if (changedCallback != nullptr) changedCallback(); };

        bindSl (envDepthLbl, envDepthSl, "envFollowDepth", "Envelope follower depth", true, envDepthAtt);

        configureSmallLabel (metaLbl, juce::Justification::centredLeft, 10.0f, juce::Colour (kTextSecond));
        addAndMakeVisible (metaLbl);
        for (int s = 0; s < MegaDelayProcessor::kNumMetaSlots; ++s)
        {
            auto& b = metaBtns[static_cast<size_t> (s)];
            b.setButtonText ("M" + juce::String (s + 1));
            configureActionButton (b);
            b.getProperties().set ("chickletHasLed", true);
            b.getProperties().set ("chickletLedColour", static_cast<int> (kAccentGreen));
            b.setTooltip ("Capture meta slot");
            b.onClick = [this, s]
            {
                if (proc == nullptr) return;
                proc->captureMetaSnapshot (s);
                refreshMetaLeds();
                if (changedCallback != nullptr) changedCallback();
            };
            addAndMakeVisible (b);
        }

        configureActionButton (metaInitBtn);
        metaInitBtn.setTooltip ("Fill default scan slots");
        metaInitBtn.onClick = [this]
        {
            if (proc == nullptr) return;
            proc->populateDefaultMetaSnapshots();
            refreshMetaLeds();
            if (changedCallback != nullptr) changedCallback();
        };
        addAndMakeVisible (metaInitBtn);

        bindSl (scanLbl, scanSl, "metaScan", "Scan meta preset slots", false, scanAtt);
        scanSl.onValueChange = [this]
        {
            if (proc != nullptr)
                proc->pollMetaScanAutomation();
            if (changedCallback != nullptr) changedCallback();
        };

        refreshMetaLeds();
        setSize (372, 336);
    }

    ~HarmonyModCallout() override { detachFromProcessor(); }

    void detachFromProcessor() override
    {
        scaleBox.onChange = nullptr; envBox.onChange = nullptr; metaInitBtn.onClick = nullptr;
        for (auto& b : metaBtns) b.onClick = nullptr;
        octSubSl.onValueChange = nullptr; octUp1Sl.onValueChange = nullptr; octUp2Sl.onValueChange = nullptr;
        dSzSl.onValueChange = nullptr; dRateSl.onValueChange = nullptr; dDepthSl.onValueChange = nullptr;
        slurmSl.onValueChange = nullptr; recPanSl.onValueChange = nullptr;
        envDepthSl.onValueChange = nullptr; scanSl.onValueChange = nullptr;
        scaleAtt.reset(); rootAtt.reset(); envTargetAtt.reset();
        octSubAtt.reset(); octUp1Att.reset(); octUp2Att.reset();
        dSzAtt.reset(); dRateAtt.reset(); dDepthAtt.reset(); slurmAtt.reset(); recPanAtt.reset();
        envDepthAtt.reset(); scanAtt.reset();
        changedCallback = nullptr; proc = nullptr; setLookAndFeel (nullptr);
    }

    void paint (juce::Graphics& g) override { g.fillAll (juce::Colour (kBgSurface)); }

    void resized() override
    {
        auto r = getLocalBounds().reduced (8);
        headerLabel.setBounds (r.removeFromTop (18));
        r.removeFromTop (4);

        auto scRow = r.removeFromTop (22);
        r.removeFromTop (3);
        scaleLbl.setBounds (scRow.removeFromLeft (58));
        scaleBox.setBounds (scRow.removeFromLeft (112));
        scRow.removeFromLeft (8);
        rootLbl.setBounds (scRow.removeFromLeft (38));
        rootBox.setBounds (scRow);

        auto placeSl = [&] (juce::Label& l, juce::Slider& s)
        {
            auto line = r.removeFromTop (21);
            r.removeFromTop (2);
            l.setBounds (line.removeFromLeft (58));
            s.setBounds (line);
        };

        placeSl (octSubLbl, octSubSl);
        placeSl (octUp1Lbl, octUp1Sl);
        placeSl (octUp2Lbl, octUp2Sl);
        placeSl (dSzLbl, dSzSl);
        placeSl (dRateLbl, dRateSl);
        placeSl (dDepthLbl, dDepthSl);
        placeSl (slurmLbl, slurmSl);
        placeSl (recPanLbl, recPanSl);

        auto envRow = r.removeFromTop (22);
        r.removeFromTop (3);
        envLbl.setBounds (envRow.removeFromLeft (58));
        envBox.setBounds (envRow.removeFromLeft (80));
        envRow.removeFromLeft (6);
        envDepthLbl.setBounds (envRow.removeFromLeft (32));
        envDepthSl.setBounds (envRow);

        auto mRow = r.removeFromTop (22);
        r.removeFromTop (3);
        metaLbl.setBounds (mRow.removeFromLeft (58));
        metaInitBtn.setBounds (mRow.removeFromRight (46));
        mRow.removeFromRight (4);
        const int bw = (mRow.getWidth() - 9) / 4;
        for (int s = 0; s < MegaDelayProcessor::kNumMetaSlots; ++s)
        {
            metaBtns[static_cast<size_t> (s)].setBounds (mRow.removeFromLeft (bw));
            if (s < 3) mRow.removeFromLeft (3);
        }

        placeSl (scanLbl, scanSl);
    }

private:
    void refreshMetaLeds()
    {
        if (proc == nullptr) return;
        for (int s = 0; s < MegaDelayProcessor::kNumMetaSlots; ++s)
        {
            auto& b = metaBtns[static_cast<size_t> (s)];
            b.getProperties().set ("chickletLedOn", proc->hasMetaSnapshot (s));
            b.repaint();
        }
    }

    juce::WeakReference<MegaDelayProcessor> proc;
    std::function<void()> changedCallback;
    juce::Label headerLabel;
    juce::Label scaleLbl { {}, "SCALE" }, rootLbl { {}, "ROOT" },
                octSubLbl { {}, "-1 OCT" }, octUp1Lbl { {}, "+1 OCT" }, octUp2Lbl { {}, "+2 OCT" },
                dSzLbl { {}, "DIF SZ" }, dRateLbl { {}, "DIF HZ" }, dDepthLbl { {}, "DIF %" },
                slurmLbl { {}, "SLURM" }, recPanLbl { {}, "RECPAN" },
                envLbl { {}, "ENV FLW" }, envDepthLbl { {}, "AMT" },
                metaLbl { {}, "META" }, scanLbl { {}, "SCAN" };
    juce::ComboBox scaleBox, rootBox, envBox;
    juce::Slider octSubSl, octUp1Sl, octUp2Sl, dSzSl, dRateSl, dDepthSl, slurmSl, recPanSl, envDepthSl, scanSl;
    std::array<juce::TextButton, MegaDelayProcessor::kNumMetaSlots> metaBtns;
    juce::TextButton metaInitBtn { "Init" };
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> scaleAtt, rootAtt, envTargetAtt;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> octSubAtt, octUp1Att, octUp2Att, dSzAtt, dRateAtt, dDepthAtt, slurmAtt, recPanAtt, envDepthAtt, scanAtt;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (HarmonyModCallout)
};

class TapFilterCurvePreview : public juce::Component,
                              private juce::Timer
{
public:
    TapFilterCurvePreview (MegaDelayProcessor& processor, int tapIdx)
        : proc (&processor), tapIndex (tapIdx)
    {
        const auto pfx = "tap" + juce::String (tapIndex);
        auto& apvts = processor.getAPVTS();
        rawLoCut   = apvts.getRawParameterValue (pfx + "loCut");
        rawHiCut   = apvts.getRawParameterValue (pfx + "hiCut");
        rawRes     = apvts.getRawParameterValue (pfx + "res");
        rawFltMode = apvts.getRawParameterValue (pfx + "fltMode");
        startTimerHz (15);
    }

    ~TapFilterCurvePreview() override { stopTimer(); }

    void detach()
    {
        stopTimer();
        rawLoCut = nullptr;
        rawHiCut = nullptr;
        rawRes = nullptr;
        rawFltMode = nullptr;
        proc = nullptr;
    }

    void paint (juce::Graphics& g) override
    {
        const auto r = getLocalBounds().toFloat();
        g.setColour (juce::Colour (kBgVfdScreen));
        g.fillRoundedRectangle (r, 4.0f);
        g.setColour (juce::Colour (kVfdBezel));
        g.drawRoundedRectangle (r.reduced (0.5f), 4.0f, 1.0f);

        const auto plot = r.reduced (6.0f, 5.0f);
        const float midY = plot.getY() + plot.getHeight() * 0.52f; // 0 dB line

        // Subtle log-frequency grid lines (100 Hz, 1 kHz, 10 kHz) and 0 dB line
        g.setColour (juce::Colour (0x24e6e8eb));
        g.drawHorizontalLine (juce::roundToInt (midY), plot.getX(), plot.getRight());
        auto freqToX = [&] (float hz) -> float
        {
            const float norm = std::log10 (juce::jlimit (20.0f, 20000.0f, hz) / 20.0f) / 3.0f;
            return plot.getX() + norm * plot.getWidth();
        };
        for (float f : { 100.0f, 1000.0f, 10000.0f })
            g.drawVerticalLine (juce::roundToInt (freqToX (f)), plot.getY(), plot.getBottom());

        float loCut = 20.0f, hiCut = 20000.0f, res = 0.0f;
        int fltMode = 0;
        readCurrentParams (loCut, hiCut, res, fltMode);

        if (curveDirty || plot != lastPlotBounds
            || std::abs (loCut - lastLoCut) > 1.0e-3f
            || std::abs (hiCut - lastHiCut) > 1.0e-3f
            || std::abs (res - lastRes) > 1.0e-3f
            || fltMode != lastFltMode)
        {
            lastLoCut = loCut;
            lastHiCut = hiCut;
            lastRes = res;
            lastFltMode = fltMode;
            lastPlotBounds = plot;
            curveDirty = false;
            rebuildCurvePaths (plot, midY, loCut, hiCut, res, fltMode);
        }

        // Fill subtle green glow underneath response curve
        g.setColour (juce::Colour (kVfdAccent).withAlpha (0.14f));
        g.fillPath (cachedFill);

        g.setColour (juce::Colour (kVfdAccent));
        g.strokePath (cachedCurve, juce::PathStrokeType (1.6f));

        // Tiny frequency tags
        g.setFont (juce::FontOptions ("Google Sans", 8.5f, juce::Font::plain));
        g.setColour (juce::Colour (kVfdTextMuted));
        g.drawText ("100", juce::roundToInt (freqToX (100.0f)) - 12, juce::roundToInt (plot.getBottom()) - 11, 24, 11, juce::Justification::centred, false);
        g.drawText ("1K",  juce::roundToInt (freqToX (1000.0f)) - 10, juce::roundToInt (plot.getBottom()) - 11, 20, 11, juce::Justification::centred, false);
        g.drawText ("10K", juce::roundToInt (freqToX (10000.0f)) - 12, juce::roundToInt (plot.getBottom()) - 11, 24, 11, juce::Justification::centred, false);
    }

private:
    void readCurrentParams (float& loCut, float& hiCut, float& res, int& fltMode) const noexcept
    {
        loCut = 20.0f; hiCut = 20000.0f; res = 0.0f; fltMode = 0;
        if (proc == nullptr)
            return;
        if (rawLoCut != nullptr)   loCut   = rawLoCut->load (std::memory_order_relaxed);
        if (rawHiCut != nullptr)   hiCut   = rawHiCut->load (std::memory_order_relaxed);
        if (rawRes != nullptr)     res     = rawRes->load (std::memory_order_relaxed);
        if (rawFltMode != nullptr) fltMode = juce::roundToInt (rawFltMode->load (std::memory_order_relaxed));
    }

    void rebuildCurvePaths (const juce::Rectangle<float>& plot, float midY,
                            float loCut, float hiCut, float res, int fltMode)
    {
        const float qVal = 0.70710678f + juce::jlimit (0.0f, 0.92f, res) * 8.5f;
        auto svfMag = [] (float f, float fc, float q, int type) -> float
        {
            const float w = f / juce::jmax (20.0f, fc);
            const float w2 = w * w;
            const float denom = std::sqrt ((1.0f - w2) * (1.0f - w2) + (w / q) * (w / q));
            if (denom < 1.0e-5f) return 10.0f;
            if (type == 0) return 1.0f / denom;        // LP
            if (type == 1) return (w / q) / denom;     // BP
            return w2 / denom;                         // HP
        };

        cachedCurve.clear();
        constexpr int steps = 96;
        for (int s = 0; s <= steps; ++s)
        {
            const float t = static_cast<float> (s) / static_cast<float> (steps);
            const float hz = 20.0f * std::pow (1000.0f, t);
            float mag = 1.0f;
            if (fltMode <= 0)
            {
                const bool lpfAct = hiCut < 19500.0f;
                const bool hpfOnly = (! lpfAct) && (loCut > 25.0f);
                mag *= svfMag (hz, loCut, hpfOnly ? qVal : 0.70710678f, 2);
                mag *= svfMag (hz, hiCut, lpfAct ? qVal : 0.70710678f, 0);
            }
            else if (fltMode == 1) // 24 dB LP
            {
                mag = svfMag (hz, hiCut, qVal * 0.75f, 0) * svfMag (hz, hiCut, qVal, 0);
            }
            else if (fltMode == 2) // 24 dB BP
            {
                mag = svfMag (hz, hiCut, qVal * 0.75f, 1) * svfMag (hz, hiCut, qVal, 1);
            }
            else // 24 dB HP
            {
                mag = svfMag (hz, loCut, qVal * 0.75f, 2) * svfMag (hz, loCut, qVal, 2);
            }

            const float db = juce::jlimit (-26.0f, 24.0f, 20.0f * std::log10 (std::max (1.0e-4f, mag)));
            const float x = plot.getX() + t * plot.getWidth();
            const float y = juce::jlimit (plot.getY() + 1.0f, plot.getBottom() - 1.0f,
                                          midY - (db / 26.0f) * (plot.getHeight() * 0.48f));
            if (s == 0) cachedCurve.startNewSubPath (x, y);
            else        cachedCurve.lineTo (x, y);
        }

        cachedFill = cachedCurve;
        cachedFill.lineTo (plot.getRight(), plot.getBottom());
        cachedFill.lineTo (plot.getX(), plot.getBottom());
        cachedFill.closeSubPath();
    }

    void timerCallback() override
    {
        float loCut = 20.0f, hiCut = 20000.0f, res = 0.0f;
        int fltMode = 0;
        readCurrentParams (loCut, hiCut, res, fltMode);
        if (curveDirty
            || std::abs (loCut - lastLoCut) > 1.0e-3f
            || std::abs (hiCut - lastHiCut) > 1.0e-3f
            || std::abs (res - lastRes) > 1.0e-3f
            || fltMode != lastFltMode)
        {
            curveDirty = true;
            repaint();
        }
    }

    juce::WeakReference<MegaDelayProcessor> proc;
    int tapIndex = 0;
    std::atomic<float>* rawLoCut = nullptr;
    std::atomic<float>* rawHiCut = nullptr;
    std::atomic<float>* rawRes = nullptr;
    std::atomic<float>* rawFltMode = nullptr;
    float lastLoCut = -1.0f;
    float lastHiCut = -1.0f;
    float lastRes = -1.0f;
    int lastFltMode = -1;
    juce::Rectangle<float> lastPlotBounds;
    juce::Path cachedCurve;
    juce::Path cachedFill;
    bool curveDirty = true;
};

class TapVoiceCallout : public EditorOwnedCallout
{
public:
    TapVoiceCallout (MegaDelayProcessor& processor, int tapIndex, std::function<void()> onChanged)
        : proc (&processor), changedCallback (std::move (onChanged)), filterPreview (processor, tapIndex)
    {
        auto& apvts = processor.getAPVTS();
        const auto pfx = "tap" + juce::String (tapIndex);

        headerLabel.setText ("TAP " + juce::String (tapIndex + 1).paddedLeft ('0', 2) + " VOICE, FILTER & MOD", juce::dontSendNotification);
        configureSmallLabel (headerLabel, juce::Justification::centredLeft, 10.5f, juce::Colour (kTextSecond));
        addAndMakeVisible (headerLabel);

        configureActionButton (resetBtn);
        resetBtn.setTooltip ("Reset tap voice");
        resetBtn.onClick = [this, pfx]
        {
            if (proc == nullptr) return;
            auto rst = [this] (const juce::String& id, float v)
            {
                if (auto* p = proc->getAPVTS().getParameter (id))
                {
                    p->beginChangeGesture();
                    p->setValueNotifyingHost (p->convertTo0to1 (v));
                    p->endChangeGesture();
                }
            };
            rst (pfx + "scaleDeg", 0.0f);
            rst (pfx + "detune", 0.0f);
            rst (pfx + "clkRate", 3.0f);
            rst (pfx + "transRev", 0.0f);
            rst (pfx + "modTarget", 0.0f);
            rst (pfx + "modWave", 0.0f);
            rst (pfx + "modRate", 1.2f);
            rst (pfx + "modDepth", 0.0f);
            if (changedCallback != nullptr) changedCallback();
        };
        addAndMakeVisible (resetBtn);

        addAndMakeVisible (filterPreview);

        configureSmallLabel (degLbl, juce::Justification::centredLeft, 10.0f, juce::Colour (kTextSecond));
        addAndMakeVisible (degLbl);
        configureLinearSlider (degSl, juce::Slider::LinearHorizontal, 44, 18);
        degSl.setTooltip ("Diatonic scale degree");
        addAndMakeVisible (degSl);
        degAtt = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (apvts, pfx + "scaleDeg", degSl);
        degSl.textFromValueFunction = [] (double v)
        {
            const int d = juce::roundToInt (v);
            return (d > 0 ? "+" : "") + juce::String (d);
        };
        degSl.valueFromTextFunction = [] (const juce::String& t) { return juce::jlimit (-7.0, 7.0, std::round (t.trim().getDoubleValue())); };
        degSl.updateText();
        degSl.onValueChange = [this] { if (changedCallback != nullptr) changedCallback(); };

        configureSmallLabel (detLbl, juce::Justification::centredLeft, 10.0f, juce::Colour (kTextSecond));
        addAndMakeVisible (detLbl);
        configureLinearSlider (detSl, juce::Slider::LinearHorizontal, 56, 18);
        detSl.setTooltip ("Stereo micro pitch detune");
        addAndMakeVisible (detSl);
        detAtt = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (apvts, pfx + "detune", detSl);
        detSl.textFromValueFunction = [] (double v) { return (v > 0.05 ? "+" : "") + juce::String (v, 1) + "ct"; };
        detSl.valueFromTextFunction = [] (const juce::String& t) { return juce::jlimit (-50.0, 50.0, t.trimCharactersAtEnd ("ctCT ").getDoubleValue()); };
        detSl.updateText();
        detSl.onValueChange = [this] { if (changedCallback != nullptr) changedCallback(); };

        configureSmallLabel (clkLbl, juce::Justification::centredLeft, 10.0f, juce::Colour (kTextSecond));
        addAndMakeVisible (clkLbl);
        juce::StringArray rates;
        for (const auto& entry : kTapClockRateTable) rates.add (entry.label);
        configureVfdComboBox (clkBox, rates, "Per-tap clock rate");
        addAndMakeVisible (clkBox);
        clkAtt = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (apvts, pfx + "clkRate", clkBox);
        clkBox.onChange = [this] { if (changedCallback != nullptr) changedCallback(); };

        configureToggleTextButton (transRevBtn);
        transRevBtn.setTooltip ("Onset triggered reverse");
        addAndMakeVisible (transRevBtn);
        transRevAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (apvts, pfx + "transRev", transRevBtn);
        transRevBtn.onClick = [this] { if (changedCallback != nullptr) changedCallback(); };

        configureSmallLabel (modSecLbl, juce::Justification::centredLeft, 10.0f, juce::Colour (kAccentGreen));
        addAndMakeVisible (modSecLbl);

        configureSmallLabel (modTgtLbl, juce::Justification::centredLeft, 10.0f, juce::Colour (kTextSecond));
        addAndMakeVisible (modTgtLbl);
        configureVfdComboBox (modTgtBox, { "Off", "LPF", "Pan", "Gain", "Pitch", "Disp" }, "Tap modulator target");
        addAndMakeVisible (modTgtBox);
        modTgtAtt = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (apvts, pfx + "modTarget", modTgtBox);
        modTgtBox.onChange = [this] { if (changedCallback != nullptr) changedCallback(); };

        configureSmallLabel (modWavLbl, juce::Justification::centredLeft, 10.0f, juce::Colour (kTextSecond));
        addAndMakeVisible (modWavLbl);
        configureVfdComboBox (modWavBox, { "Sine", "Tri", "Env", "S&H" }, "Tap modulator waveform");
        addAndMakeVisible (modWavBox);
        modWavAtt = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (apvts, pfx + "modWave", modWavBox);
        modWavBox.onChange = [this] { if (changedCallback != nullptr) changedCallback(); };

        configureSmallLabel (modRateLbl, juce::Justification::centredLeft, 10.0f, juce::Colour (kTextSecond));
        addAndMakeVisible (modRateLbl);
        configureLinearSlider (modRateSl, juce::Slider::LinearHorizontal, 54, 18);
        modRateSl.setTooltip ("Tap modulator rate");
        addAndMakeVisible (modRateSl);
        modRateAtt = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (apvts, pfx + "modRate", modRateSl);
        modRateSl.textFromValueFunction = [] (double v) { return juce::String (v, 2) + "Hz"; };
        modRateSl.valueFromTextFunction = [] (const juce::String& t) { return juce::jlimit (0.05, 12.0, t.trimCharactersAtEnd ("hzHZ ").getDoubleValue()); };
        modRateSl.updateText();
        modRateSl.onValueChange = [this] { if (changedCallback != nullptr) changedCallback(); };

        configureSmallLabel (modDepLbl, juce::Justification::centredLeft, 10.0f, juce::Colour (kTextSecond));
        addAndMakeVisible (modDepLbl);
        configureLinearSlider (modDepSl, juce::Slider::LinearHorizontal, 44, 18);
        modDepSl.setTooltip ("Tap modulator depth");
        addAndMakeVisible (modDepSl);
        modDepAtt = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (apvts, pfx + "modDepth", modDepSl);
        configurePercentSliderFormatting (modDepSl);
        modDepSl.updateText();
        modDepSl.onValueChange = [this] { if (changedCallback != nullptr) changedCallback(); };

        setSize (336, 338);
    }

    ~TapVoiceCallout() override { detachFromProcessor(); }

    void detachFromProcessor() override
    {
        filterPreview.detach();
        resetBtn.onClick = nullptr; degSl.onValueChange = nullptr; detSl.onValueChange = nullptr;
        clkBox.onChange = nullptr; transRevBtn.onClick = nullptr;
        modTgtBox.onChange = nullptr; modWavBox.onChange = nullptr;
        modRateSl.onValueChange = nullptr; modDepSl.onValueChange = nullptr;
        degAtt.reset(); detAtt.reset(); clkAtt.reset(); transRevAtt.reset();
        modTgtAtt.reset(); modWavAtt.reset(); modRateAtt.reset(); modDepAtt.reset();
        changedCallback = nullptr; proc = nullptr; setLookAndFeel (nullptr);
    }

    void paint (juce::Graphics& g) override { g.fillAll (juce::Colour (kBgSurface)); }

    void resized() override
    {
        auto r = getLocalBounds().reduced (10, 8);
        auto top = r.removeFromTop (20);
        resetBtn.setBounds (top.removeFromRight (52));
        headerLabel.setBounds (top);
        r.removeFromTop (5);

        filterPreview.setBounds (r.removeFromTop (64));
        r.removeFromTop (6);

        auto r1 = r.removeFromTop (24);
        degLbl.setBounds (r1.removeFromLeft (56));
        degSl.setBounds (r1);
        r.removeFromTop (4);

        auto r2 = r.removeFromTop (24);
        detLbl.setBounds (r2.removeFromLeft (56));
        detSl.setBounds (r2);
        r.removeFromTop (4);

        auto r3 = r.removeFromTop (22);
        clkLbl.setBounds (r3.removeFromLeft (56));
        clkBox.setBounds (r3.removeFromLeft (110));
        r3.removeFromLeft (8);
        transRevBtn.setBounds (r3);
        r.removeFromTop (8);

        modSecLbl.setBounds (r.removeFromTop (16));
        r.removeFromTop (4);

        auto r4 = r.removeFromTop (22);
        modTgtLbl.setBounds (r4.removeFromLeft (56));
        modTgtBox.setBounds (r4.removeFromLeft (98));
        r4.removeFromLeft (8);
        modWavLbl.setBounds (r4.removeFromLeft (44));
        modWavBox.setBounds (r4);
        r.removeFromTop (5);

        auto r5 = r.removeFromTop (24);
        modRateLbl.setBounds (r5.removeFromLeft (56));
        modRateSl.setBounds (r5);
        r.removeFromTop (4);

        auto r6 = r.removeFromTop (24);
        modDepLbl.setBounds (r6.removeFromLeft (56));
        modDepSl.setBounds (r6);
    }

private:
    juce::WeakReference<MegaDelayProcessor> proc;
    std::function<void()> changedCallback;
    TapFilterCurvePreview filterPreview;
    juce::Label headerLabel, degLbl { {}, "DEGREE" }, detLbl { {}, "DETUNE" }, clkLbl { {}, "CLK RT" };
    juce::Label modSecLbl { {}, "PER-TAP MODULATOR" };
    juce::Label modTgtLbl { {}, "TARGET" }, modWavLbl { {}, "WAVE" }, modRateLbl { {}, "RATE" }, modDepLbl { {}, "DEPTH" };
    juce::TextButton resetBtn { "Reset" }, transRevBtn { "Trans Rev" };
    juce::Slider degSl, detSl, modRateSl, modDepSl;
    juce::ComboBox clkBox, modTgtBox, modWavBox;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> degAtt, detAtt, modRateAtt, modDepAtt;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> clkAtt, modTgtAtt, modWavAtt;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> transRevAtt;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (TapVoiceCallout)
};

class GlobalInsertsCallout : public EditorOwnedCallout,
                             private juce::Timer
{
public:
    GlobalInsertsCallout (MegaDelayProcessor& processor,
                          std::function<void (int, juce::Rectangle<int>)> onPickPlugin,
                          std::function<void (int)> onOpenGui,
                          std::function<void()> onChanged)
        : proc (&processor),
          pickCallback (std::move (onPickPlugin)),
          guiCallback (std::move (onOpenGui)),
          changedCallback (std::move (onChanged))
    {
        auto& apvts = processor.getAPVTS();
        const std::array<const char*, MegaDelayProcessor::kNumGlobalSlots> titles { "FEEDBACK", "MASTER", "ODD TAPS", "EVEN TAPS" };
        const std::array<const char*, MegaDelayProcessor::kNumGlobalSlots> prefixes { "fbInsert", "masterWet", "oddInsert", "evenInsert" };

        for (int g = 0; g < MegaDelayProcessor::kNumGlobalSlots; ++g)
        {
            auto& row = slotRows[static_cast<size_t> (g)];
            const juce::String pfx (prefixes[static_cast<size_t> (g)]);

            row.sectionLbl.setText (titles[static_cast<size_t> (g)], juce::dontSendNotification);
            configureSmallLabel (row.sectionLbl, juce::Justification::centredLeft, 10.5f, juce::Colour (kAccentGreen));
            addAndMakeVisible (row.sectionLbl);

            configureSmallLabel (row.pluginLbl, juce::Justification::centredLeft, 11.5f, juce::Colour (kTextPrimary));
            addAndMakeVisible (row.pluginLbl);

            configureSmallLabel (row.statsLbl, juce::Justification::centredRight, 10.0f, juce::Colour (kTextMuted));
            addAndMakeVisible (row.statsLbl);

            configureActionButton (row.loadClearBtn);
            row.loadClearBtn.setTooltip ("Load or clear plugin");
            row.loadClearBtn.onClick = [this, g]
            {
                if (proc == nullptr)
                    return;
                if (proc->getGlobalSlot (g).hasInstance())
                {
                    proc->clearPluginOnGlobalSlot (g);
                    refreshState();
                    if (changedCallback != nullptr)
                        changedCallback();
                }
                else if (pickCallback != nullptr)
                {
                    const auto b = slotRows[static_cast<size_t> (g)].loadClearBtn.getScreenBounds();
                    auto cb = pickCallback;
                    if (auto* callOut = findParentComponentOfClass<juce::CallOutBox>())
                        callOut->dismiss();
                    cb (g, b);
                }
            };
            addAndMakeVisible (row.loadClearBtn);

            configureActionButton (row.guiBtn);
            row.guiBtn.setTooltip ("Open plugin window");
            row.guiBtn.onClick = [this, g]
            {
                if (guiCallback != nullptr)
                    guiCallback (g);
            };
            addAndMakeVisible (row.guiBtn);

            configureToggleTextButton (row.bypassBtn, juce::Colour (kSoloAmber), juce::Colour (kAccentInk));
            row.bypassBtn.setTooltip ("Bypass insert");
            addAndMakeVisible (row.bypassBtn);
            row.bypassAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (apvts, pfx + "Bypass", row.bypassBtn);

            configureToggleTextButton (row.sleepBtn);
            row.sleepBtn.setTooltip ("Auto sleep on silence");
            addAndMakeVisible (row.sleepBtn);
            row.sleepAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (apvts, pfx + "Sleep", row.sleepBtn);

            configureActionButton (row.macBtn);
            row.macBtn.setTooltip ("Map macro target");
            auto* rawMac = &row.macBtn;
            row.macBtn.onClick = [this, g, rawMac] { showMacroMenu (g, *rawMac); };
            addAndMakeVisible (row.macBtn);

            configureSmallLabel (row.mixLbl, juce::Justification::centredLeft, 10.0f, juce::Colour (kTextSecond));
            addAndMakeVisible (row.mixLbl);
            configureLinearSlider (row.mixSlider, juce::Slider::LinearHorizontal, 44, 18);
            row.mixSlider.setTooltip ("Insert wet mix");
            row.mixSlider.getProperties().set ("clapParamId", pfx + "Mix");
            addAndMakeVisible (row.mixSlider);
            row.mixAtt = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (apvts, pfx + "Mix", row.mixSlider);
            configurePercentSliderFormatting (row.mixSlider);
            row.mixSlider.updateText();
        }

        setSize (388, 352);
        refreshState();
        startTimerHz (10);
    }

    ~GlobalInsertsCallout() override
    {
        detachFromProcessor();
    }

    void detachFromProcessor() override
    {
        stopTimer();
        for (auto& row : slotRows)
        {
            row.loadClearBtn.onClick = nullptr;
            row.guiBtn.onClick = nullptr;
            row.macBtn.onClick = nullptr;
            row.bypassAtt.reset();
            row.sleepAtt.reset();
            row.mixAtt.reset();
        }
        pickCallback = nullptr;
        guiCallback = nullptr;
        changedCallback = nullptr;
        proc = nullptr;
        setLookAndFeel (nullptr);
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (juce::Colour (kBgSurface));
        g.setColour (juce::Colour (kBorderHair));
        const int innerH = getHeight() - 16;
        constexpr int kNumRows = MegaDelayProcessor::kNumGlobalSlots;
        constexpr int kGap = 8;
        const int rowH = (innerH - kGap * (kNumRows - 1)) / kNumRows;
        for (int r = 1; r < kNumRows; ++r)
        {
            const int y = 8 + r * rowH + (r - 1) * kGap + kGap / 2;
            g.drawHorizontalLine (y, 10.0f, static_cast<float> (getWidth() - 10));
        }
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (10, 8);
        constexpr int kNumRows = MegaDelayProcessor::kNumGlobalSlots;
        constexpr int kGap = 8;
        const int rowH = (r.getHeight() - kGap * (kNumRows - 1)) / kNumRows;
        // Display in signal-flow order: Feedback -> Odd Taps -> Even Taps -> Master
        constexpr std::array<int, kNumRows> kDisplayOrder {
            MegaDelayProcessor::kGlobalSlotFeedback,
            MegaDelayProcessor::kGlobalSlotOdd,
            MegaDelayProcessor::kGlobalSlotEven,
            MegaDelayProcessor::kGlobalSlotMasterWet
        };

        for (int d = 0; d < kNumRows; ++d)
        {
            const int g = kDisplayOrder[static_cast<size_t> (d)];
            auto sec = (d + 1 < kNumRows) ? r.removeFromTop (rowH) : r;
            if (d + 1 < kNumRows)
                r.removeFromTop (kGap);

            auto& row = slotRows[static_cast<size_t> (g)];
            auto line1 = sec.removeFromTop (22);
            row.sectionLbl.setBounds (line1.removeFromLeft (72));
            row.statsLbl.setBounds (line1.removeFromRight (116));
            row.pluginLbl.setBounds (line1);

            sec.removeFromTop (4);
            auto line2 = sec.removeFromTop (24);
            row.loadClearBtn.setBounds (line2.removeFromLeft (52));
            line2.removeFromLeft (4);
            row.guiBtn.setBounds (line2.removeFromLeft (40));
            line2.removeFromLeft (4);
            row.bypassBtn.setBounds (line2.removeFromLeft (40));
            line2.removeFromLeft (4);
            row.sleepBtn.setBounds (line2.removeFromLeft (40));
            line2.removeFromLeft (4);
            row.macBtn.setBounds (line2);

            sec.removeFromTop (4);
            auto line3 = sec.removeFromTop (22);
            row.mixLbl.setBounds (line3.removeFromLeft (32));
            row.mixSlider.setBounds (line3);
        }
    }

private:
    struct SlotRow
    {
        juce::Label sectionLbl;
        juce::Label pluginLbl;
        juce::Label statsLbl;
        juce::TextButton loadClearBtn { "Load" };
        juce::TextButton guiBtn { "GUI" };
        juce::TextButton bypassBtn { "BYP" };
        juce::TextButton sleepBtn { "SLP" };
        juce::TextButton macBtn { "MAC" };
        juce::Label mixLbl { {}, "MIX" };
        juce::Slider mixSlider;
        std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> bypassAtt;
        std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> sleepAtt;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> mixAtt;
    };

    void timerCallback() override
    {
        refreshState();
    }

    void refreshState()
    {
        if (proc == nullptr)
            return;

        for (int g = 0; g < MegaDelayProcessor::kNumGlobalSlots; ++g)
        {
            auto& row = slotRows[static_cast<size_t> (g)];
            const auto& slot = proc->getGlobalSlot (g);
            const bool hasPlug = slot.hasInstance();

            row.pluginLbl.setText (hasPlug ? slot.getPluginName() : "Empty", juce::dontSendNotification);
            row.pluginLbl.setColour (juce::Label::textColourId,
                                     hasPlug ? juce::Colour (kTextPrimary) : juce::Colour (kTextMuted));
            row.loadClearBtn.setButtonText (hasPlug ? "Clear" : "Load");
            row.guiBtn.setEnabled (hasPlug);
            row.macBtn.setEnabled (hasPlug);
            row.macBtn.setButtonText (hasPlug ? slot.getMacroTargetLabel (proc->getGlobalSlotMacroParamIndex (g)) : "MAC");

            if (! hasPlug)
            {
                row.statsLbl.setText ("", juce::dontSendNotification);
            }
            else if (proc->isGlobalSlotSleeping (g))
            {
                row.statsLbl.setText ("SLEEP", juce::dontSendNotification);
            }
            else
            {
                const int cpu = juce::roundToInt (proc->getGlobalSlotCpuPercent (g));
                const int mb = static_cast<int> ((proc->getGlobalSlotMemoryBytes (g) + (512u * 1024u)) / (1024u * 1024u));
                const int lat = slot.getLatencySamples();
                auto txt = juce::String (cpu) + "%  " + juce::String (mb) + "MB";
                if (lat > 0)
                    txt += "  " + juce::String (lat) + "smp";
                row.statsLbl.setText (txt, juce::dontSendNotification);
            }
        }
    }

    void showMacroMenu (int gIdx, juce::TextButton& btn)
    {
        if (proc == nullptr)
            return;

        juce::PopupMenu menu;
        menu.setLookAndFeel (&getLookAndFeel());
        const int cur = proc->getGlobalSlotMacroParamIndex (gIdx);
        menu.addItem (1, "Auto (First Parameter)", true, cur < 0);

        const auto params = proc->getGlobalSlot (gIdx).getAutomatableParameters();
        if (! params.empty())
        {
            menu.addSeparator();
            for (const auto& p : params)
                menu.addItem (100 + p.index, p.name, true, p.index == cur);
        }

        juce::Component::SafePointer<GlobalInsertsCallout> safeThis (this);
        menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&btn),
                            [safeThis, gIdx] (int chosenId)
                            {
                                if (safeThis == nullptr || safeThis->proc == nullptr || chosenId <= 0)
                                    return;
                                const int newIdx = (chosenId == 1) ? -1 : (chosenId - 100);
                                safeThis->proc->setGlobalSlotMacroParamIndex (gIdx, newIdx);
                                if (const auto* macroPtr = safeThis->proc->getAPVTS().getRawParameterValue ("vstMacro"))
                                    safeThis->proc->applyVstMacroEscalation (macroPtr->load (std::memory_order_relaxed));
                                safeThis->refreshState();
                                if (safeThis->changedCallback != nullptr)
                                    safeThis->changedCallback();
                            });
    }

    juce::WeakReference<MegaDelayProcessor> proc;
    std::function<void (int, juce::Rectangle<int>)> pickCallback;
    std::function<void (int)> guiCallback;
    std::function<void()> changedCallback;
    std::array<SlotRow, MegaDelayProcessor::kNumGlobalSlots> slotRows;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (GlobalInsertsCallout)
};

} // namespace

void MegaDelayEditor::showPluginQuickLoaderForGlobalSlot (int globalSlotIndex, juce::Rectangle<int> anchorInEditor)
{
    juce::Component::SafePointer<MegaDelayEditor> safeEd (this);
    auto loader = std::make_unique<PluginQuickLoader> (
        proc,
        [safeEd, globalSlotIndex] (const juce::PluginDescription& chosen)
        {
            if (safeEd != nullptr)
            {
                safeEd->closeGlobalHostWindow (globalSlotIndex);
                safeEd->proc.loadPluginOnGlobalSlot (globalSlotIndex, chosen);
                safeEd->voiceDrawer.refreshMacroMapState();
            }
        },
        [safeEd]
        {
            if (safeEd != nullptr)
                safeEd->openScannerDialog();
        },
        [safeEd, globalSlotIndex]
        {
            if (safeEd != nullptr)
                safeEd->launchFileChooserForGlobalSlot (globalSlotIndex);
        });

    launchStyledCallout (*this, lookAndFeel, std::move (loader), anchorInEditor);
}

void MegaDelayEditor::ZoneBDrawer::showGlobalInsertsCallout()
{
    juce::Component::SafePointer<MegaDelayEditor> safeEd (&editor);
    auto content = std::make_unique<GlobalInsertsCallout> (
        proc,
        [safeEd] (int gIdx, juce::Rectangle<int> screenAnchor)
        {
            if (safeEd == nullptr)
                return;
            const auto localAnchor = safeEd->getLocalArea (nullptr, screenAnchor);
            const auto anchor = localAnchor.isEmpty()
                                    ? juce::Rectangle<int> (safeEd->getWidth() - 90, 90, 38, 24)
                                    : localAnchor;
            safeEd->showPluginQuickLoaderForGlobalSlot (gIdx, anchor);
        },
        [safeEd] (int gIdx)
        {
            if (safeEd != nullptr)
                safeEd->openGlobalHostWindow (gIdx);
        },
        [safeEd]
        {
            if (safeEd != nullptr)
                safeEd->voiceDrawer.refreshMacroMapState();
        });

    const auto targetInEditor = insBtn.isShowing()
                                    ? editor.getLocalArea (&insBtn, insBtn.getLocalBounds())
                                    : juce::Rectangle<int> (editor.getWidth() - 80, 95, 8, 8);
    launchStyledCallout (editor, editor.lookAndFeel, std::move (content), targetInEditor);
}

std::unique_ptr<juce::Component> MegaDelayEditor::createGlobalInsertsCalloutForTest()
{
    auto content = std::make_unique<GlobalInsertsCallout> (proc, nullptr, nullptr, nullptr);
    content->setLookAndFeel (&lookAndFeel);
    applyCalloutLabelMetrics (*content);
    return content;
}

void MegaDelayEditor::ZoneBDrawer::showTapShapeCallout()
{
    juce::Component::SafePointer<MegaDelayEditor> safeEd (&editor);
    auto shaper = std::make_unique<TapShapeCallout> (proc, [safeEd]
    {
        if (safeEd != nullptr)
        {
            safeEd->voiceDrawer.refreshMacroMapState();
            safeEd->timeline.refresh();
            safeEd->routingDiagram.refresh();
        }
    });

    const auto targetInEditor = shapeBtn.isShowing()
                                    ? editor.getLocalArea (&shapeBtn, shapeBtn.getLocalBounds())
                                    : juce::Rectangle<int> (editor.getWidth() / 4, 80, 8, 8);
    launchStyledCallout (editor, editor.lookAndFeel, std::move (shaper), targetInEditor);
}

void MegaDelayEditor::ZoneBDrawer::showLooperCallout()
{
    juce::Component::SafePointer<MegaDelayEditor> safeEd (&editor);
    auto looper = std::make_unique<LooperCallout> (proc, [safeEd]
    {
        if (safeEd != nullptr)
            safeEd->voiceDrawer.refreshMacroMapState();
    });

    const auto targetInEditor = loopBtn.isShowing()
                                    ? editor.getLocalArea (&loopBtn, loopBtn.getLocalBounds())
                                    : juce::Rectangle<int> (editor.getWidth() / 3, 100, 8, 8);
    launchStyledCallout (editor, editor.lookAndFeel, std::move (looper), targetInEditor);
}

void MegaDelayEditor::ZoneBDrawer::showTempoSyncCallout()
{
    juce::Component::SafePointer<MegaDelayEditor> safeEd (&editor);
    auto content = std::make_unique<TempoSyncCallout> (proc, [safeEd]
    {
        if (safeEd != nullptr)
        {
            safeEd->voiceDrawer.refreshMacroMapState();
            safeEd->timeline.refresh();
            safeEd->routingDiagram.refresh();
        }
    });

    const auto targetInEditor = timeBtn.isShowing()
                                    ? editor.getLocalArea (&timeBtn, timeBtn.getLocalBounds())
                                    : juce::Rectangle<int> (editor.getWidth() * 3 / 4, 140, 8, 8);
    launchStyledCallout (editor, editor.lookAndFeel, std::move (content), targetInEditor);
}

void MegaDelayEditor::ZoneBDrawer::showToneStereoCallout()
{
    juce::Component::SafePointer<MegaDelayEditor> safeEd (&editor);
    auto content = std::make_unique<ToneStereoCallout> (proc, [safeEd]
    {
        if (safeEd != nullptr)
            safeEd->voiceDrawer.refreshMacroMapState();
    });

    const auto targetInEditor = toneBtn.isShowing()
                                    ? editor.getLocalArea (&toneBtn, toneBtn.getLocalBounds())
                                    : juce::Rectangle<int> (editor.getWidth() * 3 / 4, 140, 8, 8);
    launchStyledCallout (editor, editor.lookAndFeel, std::move (content), targetInEditor);
}

void MegaDelayEditor::ZoneBDrawer::showTapeWearCallout()
{
    juce::Component::SafePointer<MegaDelayEditor> safeEd (&editor);
    auto content = std::make_unique<TapeWearCallout> (proc, [safeEd]
    {
        if (safeEd != nullptr)
            safeEd->voiceDrawer.refreshMacroMapState();
    });

    const auto targetInEditor = wearBtn.isShowing()
                                    ? editor.getLocalArea (&wearBtn, wearBtn.getLocalBounds())
                                    : juce::Rectangle<int> (editor.getWidth() * 3 / 4, 175, 8, 8);
    launchStyledCallout (editor, editor.lookAndFeel, std::move (content), targetInEditor);
}

void MegaDelayEditor::ZoneBDrawer::showHarmonyModCallout()
{
    juce::Component::SafePointer<MegaDelayEditor> safeEd (&editor);
    auto content = std::make_unique<HarmonyModCallout> (proc, [safeEd]
    {
        if (safeEd != nullptr)
        {
            safeEd->voiceDrawer.refreshMacroMapState();
            safeEd->timeline.refresh();
            safeEd->routingDiagram.refresh();
        }
    });

    const auto targetInEditor = harmBtn.isShowing()
                                    ? editor.getLocalArea (&harmBtn, harmBtn.getLocalBounds())
                                    : juce::Rectangle<int> (editor.getWidth() * 3 / 4, 175, 8, 8);
    launchStyledCallout (editor, editor.lookAndFeel, std::move (content), targetInEditor);
}

void MegaDelayEditor::ZoneBDrawer::showClockModCallout()
{
    juce::Component::SafePointer<MegaDelayEditor> safeEd (&editor);
    auto content = std::make_unique<ClockModCallout> (proc, [safeEd]
    {
        if (safeEd != nullptr)
            safeEd->voiceDrawer.refreshMacroMapState();
    });

    const auto targetInEditor = modBtn.isShowing()
                                    ? editor.getLocalArea (&modBtn, modBtn.getLocalBounds())
                                    : juce::Rectangle<int> (editor.getWidth() - 40, 140, 8, 8);
    launchStyledCallout (editor, editor.lookAndFeel, std::move (content), targetInEditor);
}

void MegaDelayEditor::ZoneBDrawer::showSpectralFxCallout()
{
    juce::Component::SafePointer<MegaDelayEditor> safeEd (&editor);
    auto content = std::make_unique<SpectralFxCallout> (proc, [safeEd]
    {
        if (safeEd != nullptr)
            safeEd->voiceDrawer.refreshMacroMapState();
    });

    const auto targetInEditor = shiftBtn.isShowing()
                                    ? editor.getLocalArea (&shiftBtn, shiftBtn.getLocalBounds())
                                    : juce::Rectangle<int> (editor.getWidth() - 40, 175, 8, 8);
    launchStyledCallout (editor, editor.lookAndFeel, std::move (content), targetInEditor);
}

void MegaDelayEditor::ZoneBDrawer::showZoneCLabCallout (int initialTab)
{
    juce::Component::SafePointer<MegaDelayEditor> safeEd (&editor);
    auto content = std::make_unique<ZoneCLabCallout> (proc, [safeEd]
    {
        if (safeEd != nullptr)
            safeEd->voiceDrawer.refreshMacroMapState();
    }, initialTab);

    const auto targetInEditor = labBtn.isShowing()
                                    ? editor.getLocalArea (&labBtn, labBtn.getLocalBounds())
                                    : juce::Rectangle<int> (editor.getWidth() - 40, 95, 8, 8);
    launchStyledCallout (editor, editor.lookAndFeel, std::move (content), targetInEditor);
}

std::unique_ptr<juce::Component> MegaDelayEditor::createZoneCLabCalloutForTest (int initialTab)
{
    auto content = std::make_unique<ZoneCLabCallout> (proc, nullptr, initialTab);
    content->setLookAndFeel (&lookAndFeel);
    applyCalloutLabelMetrics (*content);
    return content;
}

void MegaDelayEditor::ZoneBDrawer::showGlobalMacroMap()
{
    juce::Component::SafePointer<MegaDelayEditor> safeEd (&editor);
    auto mapper = std::make_unique<GlobalMacroMapCallout> (proc, [safeEd]
    {
        if (safeEd != nullptr)
            safeEd->voiceDrawer.refreshMacroMapState();
    });

    const auto targetInEditor = macroMapBtn.isShowing()
                                    ? editor.getLocalArea (&macroMapBtn, macroMapBtn.getLocalBounds())
                                    : juce::Rectangle<int> (editor.getWidth() / 2 - 4, 80, 8, 8);
    launchStyledCallout (editor, editor.lookAndFeel, std::move (mapper), targetInEditor);
}

void MegaDelayEditor::TapStrip::showTapVoiceCallout()
{
    const int tapIdx = index;
    juce::Component::SafePointer<MegaDelayEditor> safeEd (&editor);
    juce::Component::SafePointer<TapStrip> safeStrip (this);

    auto content = std::make_unique<TapVoiceCallout> (proc, tapIdx, [safeEd, safeStrip, tapIdx]
    {
        if (safeEd != nullptr)
        {
            safeEd->timeline.refresh();
            safeEd->routingDiagram.refresh();
            if (safeStrip != nullptr)
                safeStrip->refreshDynamicState (safeEd->hostWindows[static_cast<size_t> (tapIdx)] != nullptr);
        }
    });

    const auto targetInEditor = tapModBtn.isShowing()
                                    ? editor.getLocalArea (&tapModBtn, tapModBtn.getLocalBounds())
                                    : juce::Rectangle<int> (editor.getWidth() / 2 - 4, editor.getHeight() / 2 - 4, 8, 8);
    launchStyledCallout (editor, editor.lookAndFeel, std::move (content), targetInEditor);
}

void MegaDelayEditor::TapStrip::showMacroPicker()
{
    const int tapIdx = index;
    juce::Component::SafePointer<MegaDelayEditor> safeEd (&editor);
    juce::Component::SafePointer<TapStrip> safeStrip (this);

    auto picker = std::make_unique<TapMacroPickerCallout> (proc, tapIdx, [safeEd, safeStrip, tapIdx]
    {
        if (safeEd != nullptr)
        {
            safeEd->voiceDrawer.refreshMacroMapState();
            if (safeStrip != nullptr)
                safeStrip->refreshDynamicState (safeEd->hostWindows[static_cast<size_t> (tapIdx)] != nullptr);
        }
    });

    const auto targetInEditor = macBtn.isShowing()
                                    ? editor.getLocalArea (&macBtn, macBtn.getLocalBounds())
                                    : juce::Rectangle<int> (editor.getWidth() / 2 - 4, editor.getHeight() / 2 - 4, 8, 8);
    launchStyledCallout (editor, editor.lookAndFeel, std::move (picker), targetInEditor);
}

void MegaDelayEditor::TapStrip::showLoadMenu()
{
    if (editor.onShowLoadMenuForTest != nullptr)
    {
        editor.onShowLoadMenuForTest (index);
        return;
    }

    if (proc.getSlot (index).hasInstance())
        return;

    const int tapIdx = index;
    juce::Component::SafePointer<MegaDelayEditor> safeEd (&editor);

    auto loader = std::make_unique<PluginQuickLoader> (
        proc,
        [safeEd, tapIdx] (const juce::PluginDescription& chosen)
        {
            if (safeEd != nullptr)
            {
                safeEd->closeHostWindow (tapIdx);
                safeEd->proc.loadPluginOnTap (tapIdx, chosen);
            }
        },
        [safeEd]
        {
            if (safeEd != nullptr)
                safeEd->openScannerDialog();
        },
        [safeEd, tapIdx]
        {
            if (safeEd != nullptr)
                safeEd->launchFileChooserForTap (tapIdx);
        });

    juce::Rectangle<int> targetInEditor;
    if (pluginActionBtn.isShowing())
        targetInEditor = editor.getLocalArea (&pluginActionBtn, pluginActionBtn.getLocalBounds());
    else if (isShowing() && ! badgeBounds.isEmpty())
        targetInEditor = editor.getLocalArea (this, badgeBounds.toNearestInt().expanded (2));
    else
        targetInEditor = { editor.getWidth() / 2 - 4, editor.getHeight() / 2 - 4, 8, 8 };

    launchStyledCallout (editor, editor.lookAndFeel, std::move (loader), targetInEditor);
}


void MegaDelayEditor::showSavePresetCallout()
{
    juce::Component::SafePointer<MegaDelayEditor> safeEd (this);
    auto saver = std::make_unique<PresetSaveCallout> (proc, [safeEd]
    {
        if (safeEd != nullptr)
            safeEd->refreshAfterPresetLoaded();
    });

    const auto target = presetBtn.isShowing()
                            ? getLocalArea (&presetBtn, presetBtn.getLocalBounds())
                            : juce::Rectangle<int> (getWidth() - 120, 24, 46, 28);
    launchStyledCallout (*this, lookAndFeel, std::move (saver), target);
}



std::unique_ptr<juce::Component> MegaDelayEditor::createTapVoiceCalloutForTest (int tapIndex)
{
    auto content = std::make_unique<TapVoiceCallout> (proc, tapIndex, nullptr);
    content->setLookAndFeel (&lookAndFeel);
    applyCalloutLabelMetrics (*content);
    return content;
}
