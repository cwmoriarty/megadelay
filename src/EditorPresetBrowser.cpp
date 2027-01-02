#include "PluginEditor.h"
#include "EditorUiHelpers.h"

namespace
{
struct BrowserEntry
{
    enum class Kind { Rig, Factory, User };
    Kind kind = Kind::Rig;
    int index = -1;
    juce::File userFile;
    juce::String key;
    juce::String name;
    juce::String subtitle;
    juce::String category;
    juce::String searchBlob;
    juce::String detailSummary;
    juce::String specTag;
};

class PresetBrowserCallout : public EditorOwnedCallout,
                             private juce::ListBoxModel
{
public:
    PresetBrowserCallout (MegaDelayProcessor& processor,
                          std::function<void (BrowserEntry::Kind, bool)> onLoadedCb,
                          std::function<void()> onToggleRigViewCb,
                          std::function<void()> onOpenSaveCb)
        : proc (&processor),
          onLoaded (std::move (onLoadedCb)),
          onToggleRigView (std::move (onToggleRigViewCb)),
          onOpenSave (std::move (onOpenSaveCb))
    {
        setOpaque (true);
        setSize (588, 444);

        configureSmallLabel (titleLabel, juce::Justification::centredLeft, 12.0f, juce::Colour (kTextPrimary));
        titleLabel.setText ("PRESET & RIG BROWSER", juce::dontSendNotification);
        addAndMakeVisible (titleLabel);

        configureVfdLabel (countLabel, juce::Justification::centredRight, 11.0f);
        addAndMakeVisible (countLabel);

        configureActionButton (rigViewBtn);
        rigViewBtn.setTooltip ("Toggle stompbox view");
        rigViewBtn.onClick = [this]
        {
            if (onToggleRigView != nullptr)
                onToggleRigView();
        };
        addAndMakeVisible (rigViewBtn);

        configureActionButton (saveBtn);
        saveBtn.setTooltip ("Save current preset");
        saveBtn.onClick = [this]
        {
            auto cb = onOpenSave;
            dismissCallout();
            if (cb != nullptr)
                juce::MessageManager::callAsync (std::move (cb));
        };
        addAndMakeVisible (saveBtn);

        searchBox.setMultiLine (false);
        searchBox.setReturnKeyStartsNewLine (false);
        searchBox.setScrollbarsShown (false);
        searchBox.setWantsKeyboardFocus (true);
        searchBox.setFont (juce::FontOptions (juce::Font::getDefaultSansSerifFontName(), 12.0f, juce::Font::plain));
        searchBox.setIndents (6, 5);
        searchBox.setBorder (juce::BorderSize<int> (1));
        searchBox.setColour (juce::TextEditor::backgroundColourId, juce::Colour (kBgVfdScreen));
        searchBox.setColour (juce::TextEditor::textColourId, juce::Colour (kVfdAccent));
        searchBox.setColour (juce::TextEditor::highlightColourId, juce::Colour (0x4474c69d));
        searchBox.setColour (juce::TextEditor::highlightedTextColourId, juce::Colour (0xffffffff));
        searchBox.setColour (juce::TextEditor::outlineColourId, juce::Colour (kVfdBezel));
        searchBox.setColour (juce::TextEditor::focusedOutlineColourId, juce::Colour (kAccentGreen));
        searchBox.setTextToShowWhenEmpty ("Search " + juce::String (processor.getNumPedalRigs()) + " rigs, factory, or user presets...", juce::Colour (kTextMuted));
        searchBox.setTooltip ("Search presets and rigs");
        searchBox.onTextChange = [this] { applyFilter(); };
        searchBox.onNavigationKey = [this] (const juce::KeyPress& key) -> bool
        {
            if (key == juce::KeyPress::downKey)
            {
                moveSelection (+1, true);
                return true;
            }
            if (key == juce::KeyPress::upKey)
            {
                moveSelection (-1, true);
                return true;
            }
            if (key == juce::KeyPress::returnKey)
            {
                loadSelectedEntry (true);
                return true;
            }
            if (key == juce::KeyPress::escapeKey)
            {
                dismissCallout();
                return true;
            }
            return false;
        };
        addAndMakeVisible (searchBox);

        juce::StringArray catItems { "All", "Favorites" };
        for (const auto& c : PedalRigs::getCategoryOrder())
            catItems.add (c);
        catItems.add ("Factory Presets");
        catItems.add ("User Presets");
        configureVfdComboBox (categoryBox, catItems, "Filter by category");
        categoryBox.setSelectedId (1, juce::dontSendNotification);
        categoryBox.onChange = [this] { applyFilter(); };
        addAndMakeVisible (categoryBox);

        configureToggleTextButton (favOnlyBtn, juce::Colour (kSoloAmber));
        favOnlyBtn.setTooltip ("Show favorites only");
        favOnlyBtn.onClick = [this] { applyFilter(); };
        addAndMakeVisible (favOnlyBtn);

        configureToggleTextButton (lockCoreBtn, juce::Colour (kSoloAmber));
        lockCoreBtn.setTooltip ("Lock time mix taps");
        addAndMakeVisible (lockCoreBtn);
        lockCoreAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (
            proc->getAPVTS(), "presetLockCore", lockCoreBtn);

        listBox.setModel (this);
        listBox.setRowHeight (34);
        listBox.setColour (juce::ListBox::backgroundColourId, juce::Colour (kBgVfdScreen));
        listBox.setColour (juce::ListBox::outlineColourId, juce::Colour (kVfdBezel));
        listBox.setOutlineThickness (1);
        addAndMakeVisible (listBox);

        configureSmallLabel (detailLabel, juce::Justification::centredLeft, 10.5f, juce::Colour (kTextSecond));
        detailLabel.setText ("", juce::dontSendNotification);
        addAndMakeVisible (detailLabel);

        configureActionButton (starBtn);
        starBtn.setTooltip ("Star selected preset");
        starBtn.onClick = [this] { toggleSelectedFavorite(); };
        addAndMakeVisible (starBtn);

        configureActionButton (deleteBtn);
        deleteBtn.setTooltip ("Delete user preset");
        deleteBtn.onClick = [this] { deleteSelectedUserPreset(); };
        addAndMakeVisible (deleteBtn);

        configureActionButton (folderBtn);
        folderBtn.setTooltip ("Open presets folder");
        folderBtn.onClick = [this]
        {
            if (proc != nullptr)
                proc->getUserPresetsDirectory().revealToUser();
        };
        addAndMakeVisible (folderBtn);

        configureActionButton (mutateBtn);
        mutateBtn.setTooltip ("Subtle patch variation");
        mutateBtn.onClick = [this]
        {
            if (proc == nullptr)
                return;
            proc->randomizeParameters (true);
            if (onLoaded != nullptr)
                onLoaded (BrowserEntry::Kind::Rig, false);
        };
        addAndMakeVisible (mutateBtn);

        configureActionButton (randomBtn);
        randomBtn.setTooltip ("Randomize delay patch");
        randomBtn.onClick = [this]
        {
            if (proc == nullptr)
                return;
            proc->randomizeParameters (false);
            if (onLoaded != nullptr)
                onLoaded (BrowserEntry::Kind::Factory, false);
        };
        addAndMakeVisible (randomBtn);

        rebuildAllEntries();
        applyFilter();

        juce::Component::SafePointer<PresetBrowserCallout> safeSelf (this);
        juce::MessageManager::callAsync ([safeSelf]
        {
            if (safeSelf != nullptr && safeSelf->isShowing())
                safeSelf->searchBox.grabKeyboardFocus();
        });
    }

    ~PresetBrowserCallout() override
    {
        detachFromProcessor();
    }

    void detachFromProcessor() override
    {
        searchBox.onTextChange = nullptr;
        searchBox.onNavigationKey = nullptr;
        categoryBox.onChange = nullptr;
        favOnlyBtn.onClick = nullptr;
        rigViewBtn.onClick = nullptr;
        saveBtn.onClick = nullptr;
        starBtn.onClick = nullptr;
        deleteBtn.onClick = nullptr;
        folderBtn.onClick = nullptr;
        mutateBtn.onClick = nullptr;
        randomBtn.onClick = nullptr;
        lockCoreAtt.reset();
        listBox.setModel (nullptr);
        onLoaded = nullptr;
        onToggleRigView = nullptr;
        onOpenSave = nullptr;
        proc = nullptr;
        setLookAndFeel (nullptr);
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
        saveBtn.setBounds (hdr.removeFromRight (64));
        hdr.removeFromRight (6);
        rigViewBtn.setBounds (hdr.removeFromRight (74));
        hdr.removeFromRight (8);
        countLabel.setBounds (hdr.removeFromRight (72));
        titleLabel.setBounds (hdr);
        r.removeFromTop (6);

        auto searchRow = r.removeFromTop (26);
        lockCoreBtn.setBounds (searchRow.removeFromRight (56));
        searchRow.removeFromRight (6);
        favOnlyBtn.setBounds (searchRow.removeFromRight (58));
        searchRow.removeFromRight (6);
        categoryBox.setBounds (searchRow.removeFromRight (166));
        searchRow.removeFromRight (6);
        searchBox.setBounds (searchRow);

        r.removeFromTop (8);
        auto foot = r.removeFromBottom (26);
        r.removeFromBottom (6);
        listBox.setBounds (r);

        folderBtn.setBounds (foot.removeFromRight (58));
        foot.removeFromRight (4);
        deleteBtn.setBounds (foot.removeFromRight (54));
        foot.removeFromRight (4);
        starBtn.setBounds (foot.removeFromRight (56));
        foot.removeFromRight (4);
        randomBtn.setBounds (foot.removeFromRight (58));
        foot.removeFromRight (4);
        mutateBtn.setBounds (foot.removeFromRight (56));
        foot.removeFromRight (6);
        detailLabel.setBounds (foot);
    }

private:
    void rebuildAllEntries()
    {
        allEntries.clear();
        if (proc == nullptr)
            return;

        // 1. All built-in Pedal Rigs (ordered by category)
        const int nRigs = proc->getNumPedalRigs();
        for (int i = 0; i < nRigs; ++i)
        {
            const auto& def = PedalRigs::getBuiltInRigRef (i);
            BrowserEntry e;
            e.kind = BrowserEntry::Kind::Rig;
            e.index = i;
            e.key = "rig:" + def.name;
            e.name = def.name;
            e.subtitle = def.subtitle;
            e.category = def.category;
            e.specTag = juce::String (def.numTaps) + "T  " + juce::String (juce::roundToInt (def.defaultTimeMs)) + "ms";
            juce::String macroStr;
            for (int m = 0; m < MegaDelayProcessor::kNumRigMacros; ++m)
            {
                if (m > 0) macroStr += " / ";
                macroStr += def.macros[static_cast<size_t> (m)].name;
            }
            e.detailSummary = juce::String (def.numTaps) + " Taps · "
                            + juce::String (juce::roundToInt (def.defaultTimeMs)) + " ms · Macros: " + macroStr;
            e.searchBlob = (def.name + " " + def.subtitle + " " + def.category + " " + macroStr).toLowerCase();
            allEntries.push_back (std::move (e));
        }

        // 2. Factory Presets
        const int nFac = proc->getNumPrograms();
        for (int i = 0; i < nFac; ++i)
        {
            BrowserEntry e;
            e.kind = BrowserEntry::Kind::Factory;
            e.index = i;
            e.name = proc->getProgramName (i);
            e.key = "factory:" + e.name;
            e.subtitle = "Factory Preset #" + juce::String (i + 1);
            e.category = "Factory Presets";
            e.detailSummary = "Built-in factory multi-tap delay preset";
            e.searchBlob = (e.name + " factory preset").toLowerCase();
            allEntries.push_back (std::move (e));
        }

        // 3. User .mdpreset Files
        const auto userFiles = proc->getUserPresetFiles();
        for (int i = 0; i < userFiles.size(); ++i)
        {
            const auto& f = userFiles.getReference (i);
            BrowserEntry e;
            e.kind = BrowserEntry::Kind::User;
            e.index = i;
            e.userFile = f;
            e.name = f.getFileNameWithoutExtension();
            e.key = "user:" + f.getFileName();
            e.subtitle = "User preset (.mdpreset)";
            e.category = "User Presets";
            e.detailSummary = f.getFileName();
            e.searchBlob = (e.name + " user mdpreset").toLowerCase();
            allEntries.push_back (std::move (e));
        }
    }

    void applyFilter()
    {
        filteredIndices.clear();
        if (proc == nullptr)
            return;

        const auto query = searchBox.getText().trim().toLowerCase();
        juce::StringArray tokens;
        tokens.addTokens (query, " ", "");
        tokens.removeEmptyStrings();

        const auto catText = categoryBox.getText();
        const bool favOnly = favOnlyBtn.getToggleState() || (catText == "Favorites");

        for (size_t i = 0; i < allEntries.size(); ++i)
        {
            const auto& e = allEntries[i];
            if (favOnly && ! proc->isPresetFavorite (e.key))
                continue;
            if (catText != "All" && catText != "Favorites" && e.category != catText)
                continue;

            bool ok = true;
            for (const auto& tok : tokens)
            {
                if (! e.searchBlob.contains (tok))
                {
                    ok = false;
                    break;
                }
            }
            if (ok)
                filteredIndices.push_back (i);
        }

        countLabel.setText (juce::String (static_cast<int> (filteredIndices.size())) + " / "
                            + juce::String (static_cast<int> (allEntries.size())),
                            juce::dontSendNotification);

        listBox.updateContent();
        if (! filteredIndices.empty())
        {
            // Highlight currently active rig/preset if present
            int activeRow = 0;
            const int activeRig = proc->getActiveRigIndex();
            const bool userAct = proc->isUserPresetActive();
            const auto activeFile = proc->getActiveUserPresetFile();
            const int activeFac = proc->getCurrentProgram();
            for (int r = 0; r < static_cast<int> (filteredIndices.size()); ++r)
            {
                const auto& e = allEntries[filteredIndices[static_cast<size_t> (r)]];
                if (userAct && e.kind == BrowserEntry::Kind::User && e.userFile == activeFile) { activeRow = r; break; }
                if (! userAct && activeRig >= 0 && e.kind == BrowserEntry::Kind::Rig && e.index == activeRig) { activeRow = r; break; }
                if (! userAct && activeRig < 0 && e.kind == BrowserEntry::Kind::Factory && e.index == activeFac) { activeRow = r; break; }
            }
            suppressSelectionLoad = true;
            listBox.selectRow (activeRow);
            suppressSelectionLoad = false;
        }
        else
        {
            listBox.deselectAllRows();
        }
        updateFooterForRow (listBox.getSelectedRow());
    }

    int getNumRows() override { return static_cast<int> (filteredIndices.size()); }

    bool isEntryActive (const BrowserEntry& e) const
    {
        if (proc == nullptr)
            return false;
        if (proc->isUserPresetActive())
            return e.kind == BrowserEntry::Kind::User && e.userFile == proc->getActiveUserPresetFile();
        if (proc->getActiveRigIndex() >= 0)
            return e.kind == BrowserEntry::Kind::Rig && e.index == proc->getActiveRigIndex();
        return e.kind == BrowserEntry::Kind::Factory && e.index == proc->getCurrentProgram();
    }

    void paintListBoxItem (int row, juce::Graphics& g, int width, int height, bool selected) override
    {
        if (proc == nullptr || row < 0 || row >= static_cast<int> (filteredIndices.size()))
            return;

        const auto& e = allEntries[filteredIndices[static_cast<size_t> (row)]];
        const bool active = isEntryActive (e);
        const bool fav = proc->isPresetFavorite (e.key);

        if (selected)
            g.fillAll (juce::Colour (0x3074c69d));
        else
            g.fillAll ((row % 2 == 0) ? juce::Colour (kBgVfdScreen) : juce::Colour (0xff101513));

        // Star icon column (0..26 px)
        g.setFont (juce::FontOptions (juce::Font::getDefaultSansSerifFontName(), 13.0f, juce::Font::bold));
        g.setColour (fav ? juce::Colour (0xffe5a93c) : juce::Colour (kVfdTextMuted).withAlpha (0.65f));
        g.drawText (fav ? juce::String::fromUTF8 ("\xe2\x98\x85") : juce::String::fromUTF8 ("\xe2\x98\x86"),
                    2, 0, 24, height, juce::Justification::centred, false);

        // Compact auto-sized category pill + subtle rig spec tag on right
        g.setFont (juce::FontOptions (juce::Font::getDefaultSansSerifFontName(), 9.2f, juce::Font::plain));
        const int catTextW = juce::roundToInt (std::ceil (juce::GlyphArrangement::getStringWidth (g.getCurrentFont(), e.category)));
        const int pillW = juce::jlimit (72, 146, catTextW + 14);
        const juce::Rectangle<float> pill (static_cast<float> (width - pillW - 8), 8.0f,
                                           static_cast<float> (pillW), static_cast<float> (height - 16));
        g.setColour (juce::Colour (active ? 0x2674c69d : 0xff1a211d));
        g.fillRoundedRectangle (pill, 3.0f);
        g.setColour (juce::Colour (active ? 0x5574c69d : 0x20e6e8eb));
        g.drawRoundedRectangle (pill, 3.0f, 0.9f);
        g.setColour (juce::Colour (active ? kVfdAccent : kVfdTextSecond));
        g.drawText (e.category, pill.toNearestInt().reduced (5, 0), juce::Justification::centred, true);

        int specReserve = 0;
        if (e.specTag.isNotEmpty())
        {
            g.setFont (juce::FontOptions (juce::Font::getDefaultSansSerifFontName(), 8.8f, juce::Font::bold));
            specReserve = 74;
            g.setColour (juce::Colour (kVfdTextMuted));
            g.drawText (e.specTag, width - pillW - 14 - specReserve, 0, specReserve, height, juce::Justification::centredRight, false);
        }

        // Title + Subtitle
        const int textW = juce::jmax (80, width - pillW - specReserve - 46);
        g.setFont (juce::FontOptions (juce::Font::getDefaultSansSerifFontName(), 11.5f, active ? juce::Font::bold : juce::Font::plain));
        g.setColour (active ? juce::Colour (kVfdAccent) : juce::Colour (kVfdText));
        g.drawText (e.name, 28, 2, textW, 16, juce::Justification::centredLeft, true);

        g.setFont (juce::FontOptions (juce::Font::getDefaultSansSerifFontName(), 9.5f, juce::Font::plain));
        g.setColour (juce::Colour (kVfdTextMuted));
        g.drawText (e.subtitle, 28, 17, textW, 14, juce::Justification::centredLeft, true);
    }

    void listBoxItemClicked (int row, const juce::MouseEvent& e) override
    {
        if (proc == nullptr || row < 0 || row >= static_cast<int> (filteredIndices.size()))
            return;

        // Clicking the left star column toggles favorite without loading
        if (e.x < 26)
        {
            const auto& entry = allEntries[filteredIndices[static_cast<size_t> (row)]];
            proc->togglePresetFavorite (entry.key);
            if (favOnlyBtn.getToggleState() || categoryBox.getText() == "Favorites")
                applyFilter();
            else
            {
                listBox.repaintRow (row);
                updateFooterForRow (row);
            }
            return;
        }

        loadRow (row, false);
    }

    void listBoxItemDoubleClicked (int row, const juce::MouseEvent& e) override
    {
        if (e.x < 26)
            return;
        loadRow (row, true);
    }

    void selectedRowsChanged (int lastRowSelected) override
    {
        updateFooterForRow (lastRowSelected);
    }

    void moveSelection (int delta, bool audition)
    {
        if (filteredIndices.empty())
            return;
        const int cur = listBox.getSelectedRow();
        const int next = juce::jlimit (0, static_cast<int> (filteredIndices.size()) - 1,
                                       (cur < 0 ? 0 : cur + delta));
        listBox.selectRow (next);
        listBox.scrollToEnsureRowIsOnscreen (next);
        if (audition)
            loadRow (next, false);
    }

    void loadSelectedEntry (bool closeAfter)
    {
        const int row = listBox.getSelectedRow();
        if (row >= 0)
            loadRow (row, closeAfter);
    }

    void loadRow (int row, bool closeAfter)
    {
        if (suppressSelectionLoad || proc == nullptr || row < 0 || row >= static_cast<int> (filteredIndices.size()))
            return;

        const auto& e = allEntries[filteredIndices[static_cast<size_t> (row)]];
        const auto kind = e.kind;
        if (kind == BrowserEntry::Kind::Rig)
            proc->loadPedalRig (e.index);
        else if (kind == BrowserEntry::Kind::Factory)
            proc->setCurrentProgram (e.index);
        else if (kind == BrowserEntry::Kind::User)
            proc->loadUserPresetFromFile (e.userFile);

        listBox.repaint();
        updateFooterForRow (row);
        if (onLoaded != nullptr)
            onLoaded (kind, false);
        if (closeAfter)
            dismissCallout();
    }

    void toggleSelectedFavorite()
    {
        if (proc == nullptr)
            return;
        const int row = listBox.getSelectedRow();
        if (row < 0 || row >= static_cast<int> (filteredIndices.size()))
            return;
        const auto& e = allEntries[filteredIndices[static_cast<size_t> (row)]];
        proc->togglePresetFavorite (e.key);
        if (favOnlyBtn.getToggleState() || categoryBox.getText() == "Favorites")
            applyFilter();
        else
        {
            listBox.repaintRow (row);
            updateFooterForRow (row);
        }
    }

    void deleteSelectedUserPreset()
    {
        if (proc == nullptr)
            return;
        const int row = listBox.getSelectedRow();
        if (row < 0 || row >= static_cast<int> (filteredIndices.size()))
            return;
        const auto& e = allEntries[filteredIndices[static_cast<size_t> (row)]];
        if (e.kind != BrowserEntry::Kind::User || ! e.userFile.existsAsFile())
            return;
        if (proc->deleteUserPreset (e.userFile))
        {
            rebuildAllEntries();
            applyFilter();
            if (onLoaded != nullptr)
                onLoaded (BrowserEntry::Kind::User, true);
        }
    }

    void returnKeyPressed (int lastRowSelected) override
    {
        if (lastRowSelected >= 0 && lastRowSelected < static_cast<int> (filteredIndices.size()))
            loadRow (lastRowSelected, true);
    }

    void updateFooterForRow (int row)
    {
        const bool valid = (proc != nullptr && row >= 0 && row < static_cast<int> (filteredIndices.size()));
        starBtn.setEnabled (valid);
        if (! valid)
        {
            deleteBtn.setEnabled (false);
            starBtn.setButtonText ("Star");
            detailLabel.setText ("", juce::dontSendNotification);
            return;
        }
        const auto& e = allEntries[filteredIndices[static_cast<size_t> (row)]];
        const bool fav = proc->isPresetFavorite (e.key);
        starBtn.setButtonText (fav ? "Unstar" : "Star");
        deleteBtn.setEnabled (e.kind == BrowserEntry::Kind::User && e.userFile.existsAsFile());
        detailLabel.setText (e.detailSummary, juce::dontSendNotification);
    }

    void dismissCallout()
    {
        if (auto* box = findParentComponentOfClass<juce::CallOutBox>())
            box->dismiss();
    }

    juce::WeakReference<MegaDelayProcessor> proc;
    std::function<void (BrowserEntry::Kind, bool)> onLoaded;
    std::function<void()> onToggleRigView;
    std::function<void()> onOpenSave;

    std::vector<BrowserEntry> allEntries;
    std::vector<size_t> filteredIndices;
    bool suppressSelectionLoad = false;

    juce::Label titleLabel;
    juce::Label countLabel;
    juce::TextButton rigViewBtn { "Rig View" };
    juce::TextButton saveBtn { "Save..." };
    QuickFilterSearchBox searchBox { "PresetBrowserSearch" };
    juce::ComboBox categoryBox;
    juce::TextButton favOnlyBtn { "Fav" };
    juce::TextButton lockCoreBtn { "Lock" };
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> lockCoreAtt;
    juce::ListBox listBox { "PresetBrowserList" };
    juce::Label detailLabel;
    juce::TextButton starBtn { "Star" };
    juce::TextButton deleteBtn { "Delete" };
    juce::TextButton folderBtn { "Folder" };
    juce::TextButton mutateBtn { "Mutate" };
    juce::TextButton randomBtn { "Random" };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PresetBrowserCallout)
};
} // namespace

void MegaDelayEditor::showPresetBrowserCallout()
{
    juce::Component::SafePointer<MegaDelayEditor> safeEd (this);
    auto content = std::make_unique<PresetBrowserCallout> (
        proc,
        [safeEd] (BrowserEntry::Kind kind, bool wasDelete)
        {
            if (safeEd == nullptr)
                return;
            if (! wasDelete)
            {
                if (kind == BrowserEntry::Kind::User)
                    safeEd->closeAllHostWindows();
                else
                    safeEd->closeOutOfRangeHostWindows (safeEd->proc.getActiveTapCount());

                if (kind == BrowserEntry::Kind::Factory && safeEd->isRigViewVisible())
                {
                    safeEd->setRigViewVisible (false);
                    return;
                }
            }
            safeEd->refreshAfterPresetLoaded();
        },
        [safeEd]
        {
            if (safeEd != nullptr)
                safeEd->toggleRigView();
        },
        [safeEd]
        {
            if (safeEd != nullptr)
                safeEd->showSavePresetCallout();
        });

    const int fitW = juce::jlimit (380, 588, juce::jmax (380, getWidth() - 48));
    const int fitH = juce::jlimit (230, 444, juce::jmax (230, getHeight() - 56));
    content->setSize (fitW, fitH);

    const auto target = presetBtn.isShowing()
                            ? getLocalArea (&presetBtn, presetBtn.getLocalBounds())
                            : juce::Rectangle<int> (getWidth() - 160, 24, 50, 28);
    launchStyledCallout (*this, lookAndFeel, std::move (content), target);
}

std::unique_ptr<juce::Component> MegaDelayEditor::createPresetBrowserCalloutForTest()
{
    auto content = std::make_unique<PresetBrowserCallout> (proc, nullptr, nullptr, nullptr);
    content->setLookAndFeel (&lookAndFeel);
    applyCalloutLabelMetrics (*content);
    return content;
}
