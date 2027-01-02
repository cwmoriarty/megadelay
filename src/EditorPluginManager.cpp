#include "PluginEditor.h"
#include "EditorUiHelpers.h"
#include "ProcessorHelpers.h"
#include "OutOfProcessScanner.h"

namespace
{
class PluginManagerComponent : public juce::Component,
                               private juce::ListBoxModel,
                               private juce::ChangeListener,
                               private juce::Timer
{
public:
    explicit PluginManagerComponent (MegaDelayProcessor& processor)
        : proc (processor)
    {
        setOpaque (true);
        filterBox.setMultiLine (false);
        filterBox.setReturnKeyStartsNewLine (false);
        filterBox.setScrollbarsShown (false);
        filterBox.setWantsKeyboardFocus (true);
        filterBox.setFont (juce::FontOptions (juce::Font::getDefaultSansSerifFontName(), 12.0f, juce::Font::plain));
        filterBox.setIndents (6, 5);
        filterBox.setBorder (juce::BorderSize<int> (1));
        filterBox.setColour (juce::TextEditor::backgroundColourId, juce::Colour (kBgVfdScreen));
        filterBox.setColour (juce::TextEditor::textColourId, juce::Colour (kVfdAccent));
        filterBox.setColour (juce::TextEditor::highlightColourId, juce::Colour (0x4474c69d));
        filterBox.setColour (juce::TextEditor::highlightedTextColourId, juce::Colour (0xffffffff));
        filterBox.setColour (juce::TextEditor::outlineColourId, juce::Colour (kVfdBezel));
        filterBox.setColour (juce::TextEditor::focusedOutlineColourId, juce::Colour (kAccentGreen));
        filterBox.setTextToShowWhenEmpty ("Type to filter scanned plugins...", juce::Colour (kTextMuted));
        filterBox.setTooltip ("Filter scanned plugins");
        filterBox.onTextChange = [this] { refreshList(); };
        filterBox.onNavigationKey = [this] (const juce::KeyPress& key) -> bool
        {
            if (key == juce::KeyPress::downKey)
            {
                if (! rows.isEmpty())
                    listBox.selectRow (juce::jlimit (0, rows.size() - 1, listBox.getSelectedRow() + 1));
                return true;
            }
            if (key == juce::KeyPress::upKey)
            {
                if (! rows.isEmpty())
                    listBox.selectRow (juce::jlimit (0, rows.size() - 1, listBox.getSelectedRow() - 1));
                return true;
            }
            return false;
        };
        addAndMakeVisible (filterBox);

        configureActionButton (checkAllBtn);
        checkAllBtn.setTooltip ("Enable shown plugins");
        checkAllBtn.onClick = [this]
        {
            for (const auto& d : rows)
                proc.setPluginEnabledForLoad (d, true);
            updateStatusText();
            listBox.repaint();
        };
        addAndMakeVisible (checkAllBtn);

        configureActionButton (uncheckAllBtn);
        uncheckAllBtn.setTooltip ("Disable shown plugins");
        uncheckAllBtn.onClick = [this]
        {
            for (const auto& d : rows)
                proc.setPluginEnabledForLoad (d, false);
            updateStatusText();
            listBox.repaint();
        };
        addAndMakeVisible (uncheckAllBtn);

        configureActionButton (scanFoldersBtn);
        scanFoldersBtn.setTooltip ("Scan standard folders");
        scanFoldersBtn.onClick = [this]
        {
            if (oopScanner != nullptr || activeScanner != nullptr)
                stopManualScan ("Scan stopped");
            else
                startManualScan();
        };
        addAndMakeVisible (scanFoldersBtn);

        configureActionButton (addFileBtn);
        addFileBtn.setTooltip ("Add plugin file");
        addFileBtn.onClick = [this] { browseAndAddPluginFile(); };
        addAndMakeVisible (addFileBtn);

        configureActionButton (resetBlacklistBtn);
        resetBlacklistBtn.setTooltip ("Clear skipped/crashed plugin blacklist");
        resetBlacklistBtn.onClick = [this]
        {
            proc.getKnownPlugins().clearBlacklistedFiles();
            proc.saveKnownPluginsCache();
            refreshList();
        };
        addAndMakeVisible (resetBlacklistBtn);

        listBox.setModel (this);
        listBox.setRowHeight (28);
        listBox.setColour (juce::ListBox::backgroundColourId, juce::Colour (kBgVfdScreen));
        listBox.setColour (juce::ListBox::outlineColourId, juce::Colour (kBorderHair));
        listBox.setOutlineThickness (1);
        addAndMakeVisible (listBox);

        configureSmallLabel (statusLabel, juce::Justification::centredLeft, 11.0f, juce::Colour (kTextSecond));
        addAndMakeVisible (statusLabel);

        proc.getKnownPlugins().addChangeListener (this);
        setSize (740, 500);
        refreshList();

        juce::Component::SafePointer<juce::TextEditor> safeFilter (&filterBox);
        juce::MessageManager::callAsync ([safeFilter]
        {
            if (safeFilter != nullptr && safeFilter->isShowing())
                safeFilter->grabKeyboardFocus();
        });
    }

    ~PluginManagerComponent() override
    {
        stopTimer();
        fileChooser.reset();
        if (oopScanner != nullptr)
            oopScanner->stopScanning();
        oopScanner.reset();
        activeScanner.reset();
        proc.getKnownPlugins().removeChangeListener (this);
        listBox.setModel (nullptr);
        setLookAndFeel (nullptr);
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (juce::Colour (kBgSurface));

        // Column header bar above listBox
        const auto lb = listBox.getBounds();
        const juce::Rectangle<int> header (lb.getX(), lb.getY() - 22, lb.getWidth(), 20);
        g.setColour (juce::Colour (kBgControl));
        g.fillRoundedRectangle (header.toFloat(), 1.5f);
        g.setFont (juce::FontOptions (juce::Font::getDefaultSansSerifFontName(), 10.5f, juce::Font::bold));
        g.setColour (juce::Colour (kTextSecond));

        const int w = header.getWidth();
        const int nameW = (w - 134) * 52 / 100;
        const int mfgW = (w - 134) * 32 / 100;
        g.drawText ("ON", header.getX() + 6, header.getY(), 28, header.getHeight(), juce::Justification::centred, false);
        g.drawText ("PLUGIN", header.getX() + 38, header.getY(), nameW, header.getHeight(), juce::Justification::centredLeft, false);
        g.drawText ("MANUFACTURER", header.getX() + 38 + nameW, header.getY(), mfgW, header.getHeight(), juce::Justification::centredLeft, false);
        g.drawText ("CATEGORY", header.getX() + 38 + nameW + mfgW, header.getY(), w - 134 - nameW - mfgW, header.getHeight(), juce::Justification::centredLeft, false);
        g.drawText ("FORMAT", header.getRight() - 88, header.getY(), 80, header.getHeight(), juce::Justification::centredRight, false);
        // Progress bar above status line while scanning
        if (manualScanRunning)
        {
            float frac = 0.0f;
            if (oopScanner != nullptr)
                frac = oopScanner->getProgress();
            else if (activeScanner != nullptr)
                frac = activeScanner->getProgress();
            const auto bar = juce::Rectangle<float> (static_cast<float> (lb.getX()), static_cast<float> (lb.getBottom() + 2),
                                                     static_cast<float> (lb.getWidth()), 3.0f);
            g.setColour (juce::Colour (kBgVfdScreen));
            g.fillRoundedRectangle (bar, 1.0f);
            g.setColour (juce::Colour (kAccentGreen));
            g.fillRoundedRectangle (bar.withWidth (bar.getWidth() * juce::jlimit (0.02f, 1.0f, frac)), 1.0f);
        }
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (12);
        auto top = r.removeFromTop (30);

        addFileBtn.setBounds (top.removeFromRight (80));
        top.removeFromRight (6);
        resetBlacklistBtn.setBounds (top.removeFromRight (104));
        top.removeFromRight (6);
        scanFoldersBtn.setBounds (top.removeFromRight (98));
        top.removeFromRight (6);
        uncheckAllBtn.setBounds (top.removeFromRight (48));
        top.removeFromRight (4);
        checkAllBtn.setBounds (top.removeFromRight (42));
        top.removeFromRight (8);
        filterBox.setBounds (top);

        auto bottom = r.removeFromBottom (20);
        statusLabel.setBounds (bottom);

        r.removeFromTop (28); // leaves space for painted column header
        r.removeFromBottom (6);
        listBox.setBounds (r);
    }

    int getNumRows() override
    {
        return rows.size();
    }

    void paintListBoxItem (int rowNumber, juce::Graphics& g, int width, int height, bool rowIsSelected) override
    {
        if (! juce::isPositiveAndBelow (rowNumber, rows.size()))
            return;

        const auto& desc = rows.getReference (rowNumber);
        const bool enabled = proc.isPluginEnabledForLoad (desc);

        if (rowIsSelected)
        {
            g.setColour (juce::Colour (0x2474c69d));
            g.fillRect (0, 0, width, height);
        }
        else if (rowNumber % 2 == 1)
        {
            g.setColour (juce::Colour (0x10ffffff));
            g.fillRect (0, 0, width, height);
        }

        // Hardware check toggle box (left 34 px zone)
        const juce::Rectangle<float> cb (11.0f, static_cast<float> (height) * 0.5f - 7.5f, 15.0f, 15.0f);
        g.setColour (enabled ? juce::Colour (kAccentGreen) : juce::Colour (kBgControl));
        g.fillRoundedRectangle (cb, 2.0f);
        g.setColour (enabled ? juce::Colour (kAccentGreen) : juce::Colour (kVfdBezel));
        g.drawRoundedRectangle (cb.reduced (0.5f), 2.0f, 1.0f);

        if (enabled)
        {
            juce::Path tick;
            tick.startNewSubPath (cb.getX() + 3.4f, cb.getCentreY() + 0.3f);
            tick.lineTo (cb.getX() + 6.4f, cb.getBottom() - 3.6f);
            tick.lineTo (cb.getRight() - 3.0f, cb.getY() + 3.6f);
            g.setColour (juce::Colour (kAccentInk));
            g.strokePath (tick, juce::PathStrokeType (2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }

        const float alpha = enabled ? 1.0f : 0.52f;
        const int nameW = (width - 134) * 52 / 100;
        const int mfgW = (width - 134) * 32 / 100;

        g.setFont (juce::FontOptions (juce::Font::getDefaultSansSerifFontName(), 11.5f, juce::Font::bold));
        g.setColour (juce::Colour (kVfdText).withAlpha (alpha));
        g.drawFittedText (desc.name, 38, 0, nameW - 6, height, juce::Justification::centredLeft, 1, 1.0f);

        g.setFont (juce::FontOptions (juce::Font::getDefaultSansSerifFontName(), 11.0f, juce::Font::plain));
        g.setColour (juce::Colour (kVfdTextSecond).withAlpha (alpha));
        g.drawFittedText (desc.manufacturerName, 38 + nameW, 0, mfgW - 6, height, juce::Justification::centredLeft, 1, 1.0f);

        g.setColour (juce::Colour (kVfdTextMuted).withAlpha (alpha));
        g.drawFittedText (desc.category, 38 + nameW + mfgW, 0, width - 134 - nameW - mfgW, height, juce::Justification::centredLeft, 1, 1.0f);

        const auto fmtShort = desc.pluginFormatName.containsIgnoreCase ("AudioUnit") ? juce::String ("AU")
                                                                                     : desc.pluginFormatName;
        g.setFont (juce::FontOptions (juce::Font::getDefaultSansSerifFontName(), 10.5f, juce::Font::bold));
        g.setColour (juce::Colour (kVfdAccent).withAlpha (alpha));
        g.drawText (fmtShort, width - 88, 0, 78, height, juce::Justification::centredRight, false);
    }

    void listBoxItemClicked (int row, const juce::MouseEvent& e) override
    {
        if (! juce::isPositiveAndBelow (row, rows.size()))
            return;

        // Clicking anywhere on the checkbox column (x < 40) or double-clicking toggles enabled state
        if (e.x <= 40 || e.getNumberOfClicks() >= 2)
        {
            const auto& desc = rows.getReference (row);
            proc.setPluginEnabledForLoad (desc, ! proc.isPluginEnabledForLoad (desc));
            updateStatusText();
            listBox.repaintRow (row);
        }
    }

    void returnKeyPressed (int lastRowSelected) override
    {
        if (juce::isPositiveAndBelow (lastRowSelected, rows.size()))
        {
            const auto& desc = rows.getReference (lastRowSelected);
            proc.setPluginEnabledForLoad (desc, ! proc.isPluginEnabledForLoad (desc));
            updateStatusText();
            listBox.repaintRow (lastRowSelected);
        }
    }

private:
    void changeListenerCallback (juce::ChangeBroadcaster*) override
    {
        refreshList();
    }

    void syncAutoScanLockState()
    {
        if (manualScanRunning)
            return;

        const bool autoBusy = proc.isAutoScanning();
        scanFoldersBtn.setEnabled (! autoBusy);
        const juce::String wanted = autoBusy ? "Auto-scanning..." : "Scan Folders";
        if (scanFoldersBtn.getButtonText() != wanted)
            scanFoldersBtn.setButtonText (wanted);

        if (autoBusy)
        {
            if (! isTimerRunning())
                startTimer (250);
        }
        else if (isTimerRunning())
        {
            stopTimer();
        }
    }

    void refreshList()
    {
        const int prevSelected = listBox.getSelectedRow();
        rows = proc.getFilteredKnownPlugins (filterBox.getText(), false);
        listBox.updateContent();
        if (! rows.isEmpty())
            listBox.selectRow (juce::jlimit (0, rows.size() - 1, prevSelected >= 0 ? prevSelected : 0));
        syncAutoScanLockState();
        updateStatusText();
        listBox.repaint();
    }

    void updateStatusText()
    {
        if (oopScanner != nullptr || activeScanner != nullptr)
            return;

        const auto all = proc.getFilteredKnownPlugins ({}, false);
        int enabledTotal = 0;
        for (const auto& d : all)
            if (proc.isPluginEnabledForLoad (d))
                ++enabledTotal;

        const auto blCount = proc.getKnownPlugins().getBlacklistedFiles().size();
        resetBlacklistBtn.setEnabled (blCount > 0 && ! manualScanRunning);
        const juce::String blText = blCount > 0 ? ("  |  " + juce::String (blCount) + " blacklisted") : juce::String();
        statusLabel.setText (juce::String (rows.size()) + " shown  |  "
                             + juce::String (enabledTotal) + " of " + juce::String (all.size()) + " enabled" + blText,
                             juce::dontSendNotification);
    }

    void startManualScan()
    {
        if (proc.isAutoScanning())
        {
            syncAutoScanLockState();
            return;
        }

        if (megadelay::oop::findScannerHelperExecutable().existsAsFile())
        {
            oopScanner = std::make_unique<megadelay::oop::AsyncBatchScanner> (
                proc.getFormatManager(),
                proc.getKnownPlugins(),
                proc.getDeadMansPedalFile(),
                12000);
            if (oopScanner->startScanning())
            {
                manualScanRunning = true;
                scanFoldersBtn.setEnabled (true);
                scanFoldersBtn.setButtonText ("Stop Scan");
                startTimer (60);
                return;
            }
            oopScanner.reset();
            stopManualScan ("Up to date");
            return;
        }

        formatsToScan.clear();
        formatScanIdx = 0;
        for (int i = 0; i < proc.getFormatManager().getNumFormats(); ++i)
            if (auto* fmt = proc.getFormatManager().getFormat (i))
                if (fmt->canScanForPlugins())
                    formatsToScan.push_back (fmt);

        advanceManualScanFormat();
        if (activeScanner != nullptr)
        {
            manualScanRunning = true;
            scanFoldersBtn.setEnabled (true);
            scanFoldersBtn.setButtonText ("Stop Scan");
            startTimer (15);
        }
    }

    void advanceManualScanFormat()
    {
        activeScanner.reset();
        while (formatScanIdx < formatsToScan.size())
        {
            auto* fmt = formatsToScan[formatScanIdx++];
            auto paths = fmt->getDefaultLocationsToSearch();
            if (paths.getNumPaths() > 0)
            {
                activeScanner = std::make_unique<juce::PluginDirectoryScanner> (
                    proc.getKnownPlugins(), *fmt, paths, true, proc.getDeadMansPedalFile(), false);
                return;
            }
        }
    }

    void stopManualScan (const juce::String& finalMsg)
    {
        manualScanRunning = false;
        stopTimer();
        if (oopScanner != nullptr)
        {
            oopScanner->stopScanning();
            oopScanner->drainCompletedInto (proc.getKnownPlugins());
            oopScanner.reset();
        }
        activeScanner.reset();
        scanFoldersBtn.setButtonText ("Scan Folders");
        proc.saveKnownPluginsCache();
        refreshList();
        if (finalMsg.isNotEmpty())
            statusLabel.setText (finalMsg + "  |  " + statusLabel.getText(), juce::dontSendNotification);
    }

    void timerCallback() override
    {
        if (! manualScanRunning)
        {
            if (! proc.isAutoScanning())
                refreshList();
            return;
        }

        if (oopScanner != nullptr)
        {
            oopScanner->drainCompletedInto (proc.getKnownPlugins());
            const int pct = juce::roundToInt (oopScanner->getProgress() * 100.0f);
            const auto cur = oopScanner->getCurrentPluginName();
            statusLabel.setText ("Scanning (" + juce::String (pct) + "%): " + cur,
                                 juce::dontSendNotification);

            if (oopScanner->hasFinished())
            {
                if (oopScanner->wasHelperBlocked())
                {
                    const auto err = oopScanner->getHelperError();
                    stopManualScan ("Scanner blocked: " + (err.isNotEmpty() ? err : "check OS security settings"));
                    return;
                }
                const int skipped = oopScanner->getCrashedOrTimedOutCount();
                const auto msg = skipped > 0
                                     ? ("Scan complete (" + juce::String (skipped) + " skipped)")
                                     : juce::String ("Scan complete");
                stopManualScan (msg);
            }
            else
            {
                repaint();
            }
            return;
        }

        if (activeScanner == nullptr)
        {
            stopManualScan ("Scan complete");
            return;
        }

        const auto nextFile = activeScanner->getNextPluginFileThatWillBeScanned();
        if (nextFile.containsIgnoreCase ("MegaDelay") || nextFile.containsIgnoreCase ("Mdly,Cwma"))
        {
            activeScanner->skipNextFile();
            return;
        }

        statusLabel.setText ("Scanning (" + juce::String (juce::roundToInt (activeScanner->getProgress() * 100.0f)) + "%): "
                             + juce::File (nextFile).getFileName(),
                             juce::dontSendNotification);

        juce::String scannedName;
        juce::Component::SafePointer<PluginManagerComponent> safeThis (this);
        const bool moreFiles = activeScanner->scanNextFile (true, scannedName);
        if (safeThis == nullptr)
            return;
        if (! moreFiles)
        {
            advanceManualScanFormat();
            if (activeScanner == nullptr)
                stopManualScan ("Scan complete");
        }
    }

    void browseAndAddPluginFile()
    {
       #if JUCE_MAC
        const juce::String chooserTitle = "Select VST3, AudioUnit, or CLAP Plugin";
        const juce::String chooserFilter = "*.vst3;*.component;*.clap";
       #else
        const juce::String chooserTitle = "Select VST3 or CLAP Plugin";
        const juce::String chooserFilter = "*.vst3;*.clap";
       #endif
        fileChooser = std::make_unique<juce::FileChooser> (
            chooserTitle,
            juce::File(),
            chooserFilter);

        juce::Component::SafePointer<PluginManagerComponent> safeThis (this);
        fileChooser->launchAsync (juce::FileBrowserComponent::openMode
                                  | juce::FileBrowserComponent::canSelectFiles
                                  | juce::FileBrowserComponent::canSelectDirectories,
                                  [safeThis] (const juce::FileChooser& chooser)
        {
            if (safeThis == nullptr)
                return;

            const auto f = chooser.getResult();
            safeThis->fileChooser.reset();
            if (! f.exists() || f.getFileName().containsIgnoreCase ("MegaDelay"))
                return;

            safeThis->statusLabel.setText ("Scanning " + f.getFileName() + "...", juce::dontSendNotification);
            safeThis->proc.scanPluginFileAsync (f, [safeThis] (bool ok, juce::Array<juce::PluginDescription> found, juce::String err)
            {
                if (safeThis == nullptr)
                    return;
                safeThis->refreshList();
                if ((! ok || found.isEmpty()) && err.isNotEmpty())
                    safeThis->statusLabel.setText (err, juce::dontSendNotification);
            });
        });
    }

    MegaDelayProcessor& proc;
    QuickFilterSearchBox filterBox { "ScannerFilterBox" };
    juce::TextButton checkAllBtn { "All" };
    juce::TextButton uncheckAllBtn { "None" };
    juce::TextButton scanFoldersBtn { "Scan Folders" };
    juce::TextButton resetBlacklistBtn { "Reset Blacklist" };
    juce::TextButton addFileBtn { "Add File..." };
    juce::ListBox listBox { "ScannerPluginList" };
    juce::Label statusLabel { {}, "" };
    juce::Array<juce::PluginDescription> rows;

    std::vector<juce::AudioPluginFormat*> formatsToScan;
    size_t formatScanIdx = 0;
    bool manualScanRunning = false;
    std::unique_ptr<megadelay::oop::AsyncBatchScanner> oopScanner;
    std::unique_ptr<juce::PluginDirectoryScanner> activeScanner;
    std::unique_ptr<juce::FileChooser> fileChooser;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PluginManagerComponent)
};
} // namespace

void MegaDelayEditor::openScannerDialog()
{
    if (scannerWindow != nullptr)
    {
        scannerWindow->toFront (true);
        return;
    }

    auto managerComp = std::make_unique<PluginManagerComponent> (proc);
    managerComp->setLookAndFeel (&lookAndFeel);

    juce::DialogWindow::LaunchOptions opts;
   #if JUCE_MAC
    opts.dialogTitle = "Plugins (VST3 / AU / CLAP)";
   #else
    opts.dialogTitle = "Plugins (VST3 / CLAP)";
   #endif
    opts.dialogBackgroundColour = juce::Colour (kBgSurface);
    opts.content.setOwned (managerComp.release());
    opts.componentToCentreAround = this;
    opts.associatedComponent = this;
    opts.escapeKeyTriggersCloseButton = true;
    opts.useNativeTitleBar = true;
    opts.resizable = true;

    scannerWindow = opts.launchAsync();
    if (scannerWindow != nullptr)
        scannerWindow->setResizeLimits (480, 320, 2000, 1400);
}

void MegaDelayEditor::closeScannerDialog()
{
    if (scannerWindow != nullptr)
    {
        scannerWindow->exitModalState (0);
        delete scannerWindow.getComponent();
        scannerWindow = nullptr;
    }
}

