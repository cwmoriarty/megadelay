#include "PluginEditor.h"
#include "EditorUiHelpers.h"
#include "OutOfProcessScanner.h"
#if __has_include("MegaDelayBuildStamp.h")
 #include "MegaDelayBuildStamp.h"
#endif
#ifndef MEGADELAY_BUILD_TIME
 #define MEGADELAY_BUILD_TIME "dev"
#endif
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
        searchBox.setFont (juce::FontOptions (juce::Font::getDefaultSansSerifFontName(), 12.0f, juce::Font::plain));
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

        configureActionButton (scanNowBtn);
        scanNowBtn.getProperties().set ("chickletHasLed", true);
        scanNowBtn.getProperties().set ("chickletLedColour", static_cast<int> (kAccentGreen));
        scanNowBtn.getProperties().set ("chickletLedOn", true);
        scanNowBtn.setTooltip ("Scan installed plugins");
        scanNowBtn.onClick = [this]
        {
            auto cb = managerCallback;
            dismissParentCallOut();
            if (cb != nullptr)
                cb();
        };
        addChildComponent (scanNowBtn);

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
        scanNowBtn.onClick = nullptr;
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
        emptyLabel.setBounds (r.reduced (10).withTrimmedBottom (34));
        scanNowBtn.setBounds (r.withSizeKeepingCentre (168, 28).translated (0, 22));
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
        g.setFont (juce::FontOptions (juce::Font::getDefaultSansSerifFontName(), 9.5f, juce::Font::bold));
        g.setColour (rowIsSelected ? juce::Colour (kAccentInk) : juce::Colour (kVfdAccent));
        g.drawText (fmtShort, fmtBox, juce::Justification::centred, false);

        const int textAvailW = juce::jmax (40, width - static_cast<int> (badgeW) - 18);
        const int nameW = (textAvailW * 62) / 100;
        g.setFont (juce::FontOptions (juce::Font::getDefaultSansSerifFontName(), 11.5f, juce::Font::bold));
        g.setColour (rowIsSelected ? juce::Colour (kAccentInk) : juce::Colour (kVfdText));
        g.drawFittedText (desc.name, 8, 0, nameW, height, juce::Justification::centredLeft, 1, 1.0f);

        g.setFont (juce::FontOptions (juce::Font::getDefaultSansSerifFontName(), 10.5f, juce::Font::plain));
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
        emptyLabel.setText (noneScanned ? "No plugins scanned" : "No matching plugins",
                            juce::dontSendNotification);
        emptyLabel.setVisible (filtered.isEmpty());
        scanNowBtn.setVisible (noneScanned && filtered.isEmpty());
        manageBtn.setButtonText (noneScanned ? "Scan Plugins..." : "Plugins...");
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
    juce::TextButton scanNowBtn { "Scan Plugins Now..." };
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
        searchBox.setFont (juce::FontOptions (juce::Font::getDefaultSansSerifFontName(), 11.5f, juce::Font::plain));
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

        g.setFont (juce::FontOptions (juce::Font::getDefaultSansSerifFontName(), 11.5f, isActiveTarget ? juce::Font::bold : juce::Font::plain));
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
        nameBox.setFont (juce::FontOptions (juce::Font::getDefaultSansSerifFontName(), 12.0f, juce::Font::plain));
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
        const float midY = plot.getY() + plot.getHeight() * 0.62f; // 0 dB line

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
        g.setFont (juce::FontOptions (juce::Font::getDefaultSansSerifFontName(), 8.5f, juce::Font::plain));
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

            const float db = juce::jlimit (-24.0f, 36.0f, 20.0f * std::log10 (std::max (1.0e-4f, mag)));
            const float x = plot.getX() + t * plot.getWidth();
            const float pxPerDb = (db >= 0.0f) ? ((midY - (plot.getY() + 2.5f)) / 36.5f)
                                               : (((plot.getBottom() - 2.0f) - midY) / 24.0f);
            const float y = juce::jlimit (plot.getY() + 2.0f, plot.getBottom() - 1.5f, midY - db * pxPerDb);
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
        setOpaque (true);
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
                const auto& gSlot = proc->getGlobalSlot (g);
                if (gSlot.hasInstance() || gSlot.isMissing())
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
        uint64_t lastSlotToken = 0u;
        bool lastHasPlug = false;
        bool lastIsMissing = false;
        int lastMacroIdx = -99;
        int lastStatsKind = -1; // 0=empty, 1=missing, 2=sleep, 3=active
        int lastStatsCpu = -1;
        int lastStatsMb = -1;
        int lastStatsLat = -1;
        juce::String lastStatsText;
        bool initialized = false;
    };

    void timerCallback() override
    {
        refreshState();
    }

    void refreshState()
    {
        if (proc == nullptr)
            return;

        const uint64_t curRev = proc->getStateRevision();
        const bool revChanged = (curRev != lastStateRev);
        lastStateRev = curRev;

        for (int g = 0; g < MegaDelayProcessor::kNumGlobalSlots; ++g)
        {
            auto& row = slotRows[static_cast<size_t> (g)];
            const auto& slot = proc->getGlobalSlot (g);
            const uint64_t tok = slot.getInstanceToken();
            const bool hasPlug = slot.hasInstance();
            const bool isMissing = ! hasPlug && slot.isMissing();
            const int macroIdx = proc->getGlobalSlotMacroParamIndex (g);

            if (! row.initialized || revChanged || tok != row.lastSlotToken
                || hasPlug != row.lastHasPlug || isMissing != row.lastIsMissing || macroIdx != row.lastMacroIdx)
            {
                row.initialized = true;
                row.lastSlotToken = tok;
                row.lastHasPlug = hasPlug;
                row.lastIsMissing = isMissing;
                row.lastMacroIdx = macroIdx;

                if (hasPlug)
                {
                    row.pluginLbl.setText (slot.getPluginName(), juce::dontSendNotification);
                    row.pluginLbl.setColour (juce::Label::textColourId, juce::Colour (kTextPrimary));
                }
                else if (isMissing)
                {
                    const auto mn = slot.getMissingPluginName();
                    row.pluginLbl.setText ("! " + (mn.isNotEmpty() ? mn : juce::String ("Missing")), juce::dontSendNotification);
                    row.pluginLbl.setColour (juce::Label::textColourId, juce::Colour (kSoloAmber));
                }
                else
                {
                    row.pluginLbl.setText ("Empty", juce::dontSendNotification);
                    row.pluginLbl.setColour (juce::Label::textColourId, juce::Colour (kTextMuted));
                }
                row.loadClearBtn.setButtonText ((hasPlug || isMissing) ? "Clear" : "Load");
                row.guiBtn.setEnabled (hasPlug);
                row.macBtn.setEnabled (hasPlug);
                row.macBtn.setButtonText (hasPlug ? slot.getMacroTargetLabel (macroIdx) : "MAC");
            }

            const int curKind = ! hasPlug ? (isMissing ? 1 : 0) : (proc->isGlobalSlotSleeping (g) ? 2 : 3);
            const int curCpu  = (curKind == 3) ? juce::roundToInt (proc->getGlobalSlotCpuPercent (g)) : -1;
            const int curMb   = (curKind == 3) ? static_cast<int> ((proc->getGlobalSlotMemoryBytes (g) + (512u * 1024u)) / (1024u * 1024u)) : -1;
            const int curLat  = (curKind == 3) ? slot.getLatencySamples() : -1;
            if (curKind != row.lastStatsKind || curCpu != row.lastStatsCpu
                || curMb != row.lastStatsMb || curLat != row.lastStatsLat)
            {
                row.lastStatsKind = curKind;
                row.lastStatsCpu  = curCpu;
                row.lastStatsMb   = curMb;
                row.lastStatsLat  = curLat;

                juce::String nextStats;
                if (curKind == 1)      nextStats = "MISSING";
                else if (curKind == 2) nextStats = "SLEEP";
                else if (curKind == 3)
                {
                    nextStats = juce::String (curCpu) + "%  " + juce::String (curMb) + "MB";
                    if (curLat > 0)
                        nextStats += "  " + juce::String (curLat) + "smp";
                }
                if (nextStats != row.lastStatsText)
                {
                    row.lastStatsText = nextStats;
                    row.statsLbl.setText (nextStats, juce::dontSendNotification);
                }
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
    uint64_t lastStateRev = 0u;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (GlobalInsertsCallout)
};

class AboutCallout : public EditorOwnedCallout
{
public:
    explicit AboutCallout (MegaDelayProcessor& processor) : proc (&processor)
    {
        setOpaque (true);
        titleLbl.setText ("MegaDelay MD-1  v" + juce::String (JucePlugin_VersionString), juce::dontSendNotification);
        configureSmallLabel (titleLbl, juce::Justification::centredLeft, 13.0f, juce::Colour (kAccentGreen));
        addAndMakeVisible (titleLbl);

       #if JUCE_MAC
        buildLbl.setText ("Build " + juce::String (MEGADELAY_BUILD_TIME) + "  |  VST3 / AU / CLAP", juce::dontSendNotification);
        shortcutsLbl.setText ("Cmd+K Browse  |  Cmd+Z Undo  |  Shift+Open Safe-Load", juce::dontSendNotification);
       #else
        buildLbl.setText ("Build " + juce::String (MEGADELAY_BUILD_TIME) + "  |  VST3 / CLAP", juce::dontSendNotification);
        shortcutsLbl.setText ("Ctrl+K Browse  |  Ctrl+Z Undo  |  Shift+Open Safe-Load", juce::dontSendNotification);
       #endif
        configureSmallLabel (buildLbl, juce::Justification::centredLeft, 10.5f, juce::Colour (kTextSecond));
        addAndMakeVisible (buildLbl);
        configureSmallLabel (shortcutsLbl, juce::Justification::centredLeft, 10.5f, juce::Colour (kTextPrimary));
        addAndMakeVisible (shortcutsLbl);

        licenseLbl.setText ("License: AGPL-3.0-or-later (JUCE 9) / GPL-3.0-or-later", juce::dontSendNotification);
        configureSmallLabel (licenseLbl, juce::Justification::centredLeft, 10.0f, juce::Colour (kTextSecond));
        addAndMakeVisible (licenseLbl);

        trademarksLbl.setText ("VST3 is a trademark of Steinberg Media Technologies GmbH.\n"
                               "Audio Units is a trademark of Apple Inc. Built with JUCE & CLAP.\n"
                               "Independent circuit voicings; no third-party endorsements.",
                               juce::dontSendNotification);
        configureSmallLabel (trademarksLbl, juce::Justification::topLeft, 9.8f, juce::Colour (kTextMuted));
        addAndMakeVisible (trademarksLbl);

        configureActionButton (presetsBtn);
        presetsBtn.setTooltip ("Open presets folder");
        presetsBtn.onClick = [this]
        {
            if (proc != nullptr)
                proc->getUserPresetsDirectory().revealToUser();
        };
        addAndMakeVisible (presetsBtn);

        configureActionButton (diagBtn);
        diagBtn.setTooltip ("Copy diagnostic report");
        diagBtn.onClick = [this]
        {
            if (proc == nullptr)
                return;
            const auto scanner = megadelay::oop::findScannerHelperExecutable();
            const juce::String report =
                "MegaDelay MD-1 v" + juce::String (JucePlugin_VersionString) + " (" + juce::String (MEGADELAY_BUILD_TIME) + ")\n"
                "OS: " + juce::SystemStats::getOperatingSystemName() + "\n"
                "CPU: " + juce::SystemStats::getCpuModel() + " (" + juce::String (juce::SystemStats::getNumCpus()) + " cores)\n"
                "SampleRate: " + juce::String (proc->getPreparedSampleRate(), 1) + " Hz\n"
                "Scanner: " + (scanner.existsAsFile() ? scanner.getFullPathName() : juce::String ("MISSING")) + "\n"
                "KnownPlugins: " + juce::String (proc->getKnownPlugins().getNumTypes())
                + " | Blacklisted: " + juce::String (proc->getKnownPlugins().getBlacklistedFiles().size()) + "\n"
                "DataDir: " + proc->getAppDataDir().getFullPathName();
            juce::SystemClipboard::copyTextToClipboard (report);
            diagBtn.setButtonText ("Copied");
        };
        addAndMakeVisible (diagBtn);

        configureActionButton (closeBtn);
        closeBtn.setTooltip ("Close about dialog");
        closeBtn.onClick = [this]
        {
            if (auto* callOut = findParentComponentOfClass<juce::CallOutBox>())
                callOut->dismiss();
        };
        addAndMakeVisible (closeBtn);

        setSize (404, 198);
    }

    ~AboutCallout() override { detachFromProcessor(); }

    void detachFromProcessor() override
    {
        presetsBtn.onClick = nullptr;
        diagBtn.onClick = nullptr;
        closeBtn.onClick = nullptr;
        proc = nullptr;
        setLookAndFeel (nullptr);
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (juce::Colour (kBgSurface));
        g.setColour (juce::Colour (kBorderHair));
        g.drawHorizontalLine (54, 10.0f, static_cast<float> (getWidth() - 10));
        g.drawHorizontalLine (getHeight() - 40, 10.0f, static_cast<float> (getWidth() - 10));
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (12, 10);
        titleLbl.setBounds (r.removeFromTop (20));
        buildLbl.setBounds (r.removeFromTop (18));
        r.removeFromTop (12);
        shortcutsLbl.setBounds (r.removeFromTop (18));
        r.removeFromTop (4);
        licenseLbl.setBounds (r.removeFromTop (18));
        r.removeFromTop (4);
        auto footer = r.removeFromBottom (26);
        r.removeFromBottom (8);
        trademarksLbl.setBounds (r);

        closeBtn.setBounds (footer.removeFromRight (64));
        presetsBtn.setBounds (footer.removeFromLeft (114));
        footer.removeFromLeft (8);
        diagBtn.setBounds (footer.removeFromLeft (124));
    }

private:
    juce::WeakReference<MegaDelayProcessor> proc;
    juce::Label titleLbl, buildLbl, shortcutsLbl, licenseLbl, trademarksLbl;
    juce::TextButton presetsBtn { "Presets Folder" }, diagBtn { "Copy Diagnostics" }, closeBtn { "Close" };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (AboutCallout)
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
                safeEd->toneModView.refreshLiveState();
                safeEd->refreshModeRailState();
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

void MegaDelayEditor::showGlobalInsertsCallout()
{
    juce::Component::SafePointer<MegaDelayEditor> safeEd (this);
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
                safeEd->toneModView.refreshLiveState();
        });

    const auto targetInEditor = globalInsertsBtn.isShowing()
                                    ? getLocalArea (&globalInsertsBtn, globalInsertsBtn.getLocalBounds())
                                    : juce::Rectangle<int> (getWidth() - 80, 95, 8, 8);
    launchStyledCallout (*this, lookAndFeel, std::move (content), targetInEditor);
}

std::unique_ptr<juce::Component> MegaDelayEditor::createGlobalInsertsCalloutForTest()
{
    auto content = std::make_unique<GlobalInsertsCallout> (proc, nullptr, nullptr, nullptr);
    content->setLookAndFeel (&lookAndFeel);
    applyCalloutLabelMetrics (*content);
    return content;
}

void MegaDelayEditor::showGlobalMacroMapCallout()
{
    juce::Component::SafePointer<MegaDelayEditor> safeEd (this);
    auto mapper = std::make_unique<GlobalMacroMapCallout> (proc, [safeEd]
    {
        if (safeEd != nullptr)
            safeEd->toneModView.refreshLiveState();
    });

    const auto targetInEditor = juce::Rectangle<int> (getWidth() / 2 - 4, 110, 8, 8);
    launchStyledCallout (*this, lookAndFeel, std::move (mapper), targetInEditor);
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
            safeEd->toneModView.refreshLiveState();
                safeEd->refreshModeRailState();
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

void MegaDelayEditor::showAboutCallout()
{
    auto about = std::make_unique<AboutCallout> (proc);
    const auto target = presetBtn.isShowing()
                            ? getLocalArea (&presetBtn, presetBtn.getLocalBounds())
                            : juce::Rectangle<int> (getWidth() - 120, 24, 50, 28);
    launchStyledCallout (*this, lookAndFeel, std::move (about), target);
}

std::unique_ptr<juce::Component> MegaDelayEditor::createAboutCalloutForTest()
{
    auto content = std::make_unique<AboutCallout> (proc);
    content->setLookAndFeel (&lookAndFeel);
    applyCalloutLabelMetrics (*content);
    return content;
}
