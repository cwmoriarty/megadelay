#include "PluginProcessor.h"
#include "ProcessorHelpers.h"
#include "PluginEditor.h"
#include <chrono>

// Applies A/B Morph and VST Macro automation on the message thread even when no editor is open.
class MegaDelayProcessor::AutomationPoller : private juce::Timer
{
public:
    explicit AutomationPoller (MegaDelayProcessor& ownerProc) : proc (ownerProc) { startTimerHz (30); }
    ~AutomationPoller() override { stopTimer(); }

private:
    void timerCallback() override
    {
        proc.pollVstMacroAutomation();
        proc.pollMorphAutomation();
        proc.pollMetaScanAutomation();
        proc.pollRigMacroAutomation();
        proc.pollSequencerAndRobots (1.0 / 30.0);
        proc.pollMidiMappings();
        proc.commitPendingStrumCapture();
        proc.pollUndoTracker();
        if (proc.isMemoryScanEnabled() && ! proc.isMemoryScanAllocated())
            proc.ensureMemoryScanReady();
    }

    MegaDelayProcessor& proc;
};

class MegaDelayProcessor::AutoPluginScanner : private juce::Timer
{
public:
    AutoPluginScanner (MegaDelayProcessor& ownerProc)
        : proc (ownerProc)
    {
        for (int i = 0; i < proc.getFormatManager().getNumFormats(); ++i)
        {
            if (auto* fmt = proc.getFormatManager().getFormat (i))
            {
                if (fmt->canScanForPlugins())
                    formatsToScan.push_back (fmt);
            }
        }

        if (! formatsToScan.empty())
        {
            advanceFormat();
            if (scanner != nullptr)
                startTimer (15);
        }
    }

    ~AutoPluginScanner() override
    {
        stopTimer();
        scanner.reset();
    }

    bool isScanning() const noexcept { return scanner != nullptr; }

private:
    void advanceFormat()
    {
        scanner.reset();
        while (formatIndex < formatsToScan.size())
        {
            auto* fmt = formatsToScan[formatIndex++];
            auto searchPaths = fmt->getDefaultLocationsToSearch();
            if (searchPaths.getNumPaths() > 0)
            {
                scanner = std::make_unique<juce::PluginDirectoryScanner> (
                    proc.getKnownPlugins(),
                    *fmt,
                    searchPaths,
                    true,
                    proc.getDeadMansPedalFile(),
                    false);
                return;
            }
        }
    }

    void timerCallback() override
    {
        if (scanner == nullptr)
        {
            stopTimer();
            proc.saveKnownPluginsCache();
            return;
        }

        const auto nextFile = scanner->getNextPluginFileThatWillBeScanned();
        if (nextFile.containsIgnoreCase ("MegaDelay"))
        {
            scanner->skipNextFile();
            return;
        }

        juce::String pluginName;
        if (! scanner->scanNextFile (true, pluginName))
        {
            advanceFormat();
            if (scanner == nullptr)
            {
                stopTimer();
                proc.saveKnownPluginsCache();
            }
        }
    }

    MegaDelayProcessor& proc;
    std::vector<juce::AudioPluginFormat*> formatsToScan;
    size_t formatIndex = 0;
    std::unique_ptr<juce::PluginDirectoryScanner> scanner;
};

MegaDelayProcessor::MegaDelayProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput  ("Input",     juce::AudioChannelSet::stereo(), true)
                          .withInput  ("Sidechain", juce::AudioChannelSet::stereo(), false)
                          .withOutput ("Output",    juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, juce::Identifier ("Params"), createParameterLayout())
{
    rawGlobal.timeMs      = apvts.getRawParameterValue ("timeMs");
    rawGlobal.feedback    = apvts.getRawParameterValue ("feedback");
    rawGlobal.mix         = apvts.getRawParameterValue ("mix");
    rawGlobal.killDry     = apvts.getRawParameterValue ("killDry");
    rawGlobal.trails      = apvts.getRawParameterValue ("trails");
    rawGlobal.fbAllTaps   = apvts.getRawParameterValue ("fbAllTaps");
    rawGlobal.numTaps     = apvts.getRawParameterValue ("numTaps");
    rawGlobal.spacingMode = apvts.getRawParameterValue ("spacingMode");
    rawGlobal.taper       = apvts.getRawParameterValue ("taper");
    rawGlobal.drag        = apvts.getRawParameterValue ("drag");
    rawGlobal.preampModel = apvts.getRawParameterValue ("preampModel");
    rawGlobal.preampDrive = apvts.getRawParameterValue ("preampDrive");
    rawGlobal.inputSwell  = apvts.getRawParameterValue ("inputSwell");
    rawGlobal.dacModel    = apvts.getRawParameterValue ("dacModel");
    rawGlobal.clockMult   = apvts.getRawParameterValue ("clockMult");
    rawGlobal.duck        = apvts.getRawParameterValue ("duck");
    rawGlobal.sidechainExt = apvts.getRawParameterValue ("sidechainExt");
    rawGlobal.fbComp      = apvts.getRawParameterValue ("fbComp");
    rawGlobal.freeze      = apvts.getRawParameterValue ("freeze");
    rawGlobal.delayOff    = apvts.getRawParameterValue ("delayOff");
    rawGlobal.vstMacro    = apvts.getRawParameterValue ("vstMacro");
    rawGlobal.xoverMode     = apvts.getRawParameterValue ("xoverMode");
    rawGlobal.xoverFreq     = apvts.getRawParameterValue ("xoverFreq");
    rawGlobal.stereoMode    = apvts.getRawParameterValue ("stereoMode");
    rawGlobal.stereoWidth   = apvts.getRawParameterValue ("stereoWidth");
    rawGlobal.grooveSwing   = apvts.getRawParameterValue ("grooveSwing");
    rawGlobal.grooveFeel    = apvts.getRawParameterValue ("grooveFeel");
    rawGlobal.tapSpread     = apvts.getRawParameterValue ("tapSpread");
    rawGlobal.tapSkew       = apvts.getRawParameterValue ("tapSkew");
    rawGlobal.tapRandom     = apvts.getRawParameterValue ("tapRandom");
    rawGlobal.freezeMode    = apvts.getRawParameterValue ("freezeMode");
    rawGlobal.loopHalfSpeed = apvts.getRawParameterValue ("loopHalfSpeed");
    rawGlobal.loopReverse   = apvts.getRawParameterValue ("loopReverse");
    rawGlobal.eraMode       = apvts.getRawParameterValue ("eraMode");
    rawGlobal.echoDensity   = apvts.getRawParameterValue ("echoDensity");
    rawGlobal.abMorph       = apvts.getRawParameterValue ("abMorph");

    rawGlobal.tempoSync       = apvts.getRawParameterValue ("tempoSync");
    rawGlobal.tapTempoMode    = apvts.getRawParameterValue ("tapTempoMode");
    rawGlobal.accentCurve     = apvts.getRawParameterValue ("accentCurve");
    rawGlobal.accentDepth     = apvts.getRawParameterValue ("accentDepth");
    rawGlobal.delaySlewMs     = apvts.getRawParameterValue ("delaySlewMs");
    rawGlobal.rubberSlewMs    = apvts.getRawParameterValue ("rubberSlewMs");
    rawGlobal.mashAmount      = apvts.getRawParameterValue ("mashAmount");
    rawGlobal.scaleMode       = apvts.getRawParameterValue ("scaleMode");
    rawGlobal.scaleRoot       = apvts.getRawParameterValue ("scaleRoot");
    rawGlobal.octSubMix       = apvts.getRawParameterValue ("octSubMix");
    rawGlobal.octUp1Mix       = apvts.getRawParameterValue ("octUp1Mix");
    rawGlobal.octUp2Mix       = apvts.getRawParameterValue ("octUp2Mix");
    rawGlobal.fbEqFreq        = apvts.getRawParameterValue ("fbEqFreq");
    rawGlobal.fbEqQ           = apvts.getRawParameterValue ("fbEqQ");
    rawGlobal.fbEqGainDb      = apvts.getRawParameterValue ("fbEqGainDb");
    rawGlobal.tiltEqDb        = apvts.getRawParameterValue ("tiltEqDb");
    rawGlobal.sweepRateHz     = apvts.getRawParameterValue ("sweepRateHz");
    rawGlobal.sweepDepth      = apvts.getRawParameterValue ("sweepDepth");
    rawGlobal.autopanRateHz   = apvts.getRawParameterValue ("autopanRateHz");
    rawGlobal.autopanDepth    = apvts.getRawParameterValue ("autopanDepth");
    rawGlobal.diffSize        = apvts.getRawParameterValue ("diffSize");
    rawGlobal.diffModRate     = apvts.getRawParameterValue ("diffModRate");
    rawGlobal.diffModDepth    = apvts.getRawParameterValue ("diffModDepth");
    rawGlobal.slurmAmt        = apvts.getRawParameterValue ("slurmAmt");
    rawGlobal.recPanAmt       = apvts.getRawParameterValue ("recPanAmt");
    rawGlobal.stereoRatio     = apvts.getRawParameterValue ("stereoRatio");
    rawGlobal.stereoSpreadMs  = apvts.getRawParameterValue ("stereoSpreadMs");
    rawGlobal.wetPhaseMode    = apvts.getRawParameterValue ("wetPhaseMode");
    rawGlobal.psModMode       = apvts.getRawParameterValue ("psModMode");
    rawGlobal.psModRateHz     = apvts.getRawParameterValue ("psModRateHz");
    rawGlobal.psModDepth      = apvts.getRawParameterValue ("psModDepth");
    rawGlobal.loopTopology    = apvts.getRawParameterValue ("loopTopology");
    rawGlobal.shThreshold     = apvts.getRawParameterValue ("shThreshold");
    rawGlobal.looperPostFx    = apvts.getRawParameterValue ("looperPostFx");
    rawGlobal.tapeAge         = apvts.getRawParameterValue ("tapeAge");
    rawGlobal.driveNoise      = apvts.getRawParameterValue ("driveNoise");
    rawGlobal.companderOn     = apvts.getRawParameterValue ("companderOn");
    rawGlobal.envFollowTarget = apvts.getRawParameterValue ("envFollowTarget");
    rawGlobal.envFollowDepth  = apvts.getRawParameterValue ("envFollowDepth");
    rawGlobal.fbPolarity      = apvts.getRawParameterValue ("fbPolarity");
    rawGlobal.crossFeedback   = apvts.getRawParameterValue ("crossFeedback");
    rawGlobal.leftClockDiv    = apvts.getRawParameterValue ("leftClockDiv");
    rawGlobal.rightClockDiv   = apvts.getRawParameterValue ("rightClockDiv");
    rawGlobal.timeChangeMode  = apvts.getRawParameterValue ("timeChangeMode");
    rawGlobal.metaScan        = apvts.getRawParameterValue ("metaScan");

    rawGlobal.clockModWave     = apvts.getRawParameterValue ("clockModWave");
    rawGlobal.clockModRate     = apvts.getRawParameterValue ("clockModRate");
    rawGlobal.clockModDepth    = apvts.getRawParameterValue ("clockModDepth");
    rawGlobal.clockModShape    = apvts.getRawParameterValue ("clockModShape");
    rawGlobal.clockModRand     = apvts.getRawParameterValue ("clockModRand");
    rawGlobal.clockModGlide    = apvts.getRawParameterValue ("clockModGlide");
    rawGlobal.overModScale     = apvts.getRawParameterValue ("overModScale");
    rawGlobal.vcoFactor           = apvts.getRawParameterValue ("vcoFactor");
    rawGlobal.selfFmAmt           = apvts.getRawParameterValue ("selfFmAmt");
    rawGlobal.clockModStereoPhase = apvts.getRawParameterValue ("clockModStereoPhase");
    rawGlobal.presetLockCore      = apvts.getRawParameterValue ("presetLockCore");
    for (int m = 0; m < kNumRigMacros; ++m)
        rawGlobal.rigMacros[static_cast<size_t> (m)] = apvts.getRawParameterValue ("rigMacro" + juce::String (m));

    rawGlobal.envWarpAmt       = apvts.getRawParameterValue ("envWarpAmt");
    rawGlobal.envWarpThresh    = apvts.getRawParameterValue ("envWarpThresh");
    rawGlobal.envWarpRunaway   = apvts.getRawParameterValue ("envWarpRunaway");
    rawGlobal.degradeAmt       = apvts.getRawParameterValue ("degradeAmt");
    rawGlobal.bitCrushBits     = apvts.getRawParameterValue ("bitCrushBits");
    rawGlobal.vhsScrape        = apvts.getRawParameterValue ("vhsScrape");
    rawGlobal.burnTape         = apvts.getRawParameterValue ("burnTape");
    rawGlobal.revTremAmt       = apvts.getRawParameterValue ("revTremAmt");
    rawGlobal.spliceClick      = apvts.getRawParameterValue ("spliceClick");

    rawGlobal.freqShiftHz      = apvts.getRawParameterValue ("freqShiftHz");
    rawGlobal.freqShiftMode    = apvts.getRawParameterValue ("freqShiftMode");
    rawGlobal.freqShiftMix     = apvts.getRawParameterValue ("freqShiftMix");
    rawGlobal.ghostAmt         = apvts.getRawParameterValue ("ghostAmt");
    rawGlobal.ghostDetuneHz    = apvts.getRawParameterValue ("ghostDetuneHz");
    rawGlobal.spectralModMode  = apvts.getRawParameterValue ("spectralModMode");
    rawGlobal.spectralModRate  = apvts.getRawParameterValue ("spectralModRate");
    rawGlobal.spectralModDepth = apvts.getRawParameterValue ("spectralModDepth");
    rawGlobal.spectralModFb    = apvts.getRawParameterValue ("spectralModFb");
    rawGlobal.magicAmt         = apvts.getRawParameterValue ("magicAmt");

    rawGlobal.playheadPitchMode = apvts.getRawParameterValue ("playheadPitchMode");
    rawGlobal.cooperMode        = apvts.getRawParameterValue ("cooperMode");
    rawGlobal.cooperMix         = apvts.getRawParameterValue ("cooperMix");
    rawGlobal.adtEnable         = apvts.getRawParameterValue ("adtEnable");
    rawGlobal.adtOffsetMs       = apvts.getRawParameterValue ("adtOffsetMs");
    rawGlobal.adtRateHz         = apvts.getRawParameterValue ("adtRateHz");
    rawGlobal.adtDepth          = apvts.getRawParameterValue ("adtDepth");
    rawGlobal.steedEqAmt        = apvts.getRawParameterValue ("steedEqAmt");
    rawGlobal.satinIps          = apvts.getRawParameterValue ("satinIps");
    rawGlobal.satinAzimuthMs    = apvts.getRawParameterValue ("satinAzimuthMs");
    rawGlobal.satinCrosstalk    = apvts.getRawParameterValue ("satinCrosstalk");
    rawGlobal.satinDolbyA       = apvts.getRawParameterValue ("satinDolbyA");

    rawGlobal.memScanEnable     = apvts.getRawParameterValue ("memScanEnable");
    rawGlobal.memScanPos        = apvts.getRawParameterValue ("memScanPos");
    rawGlobal.memScanWander     = apvts.getRawParameterValue ("memScanWander");
    rawGlobal.memScanMix        = apvts.getRawParameterValue ("memScanMix");
    rawGlobal.loopEditWindow    = apvts.getRawParameterValue ("loopEditWindow");
    rawGlobal.loopStartTrimMs   = apvts.getRawParameterValue ("loopStartTrimMs");
    rawGlobal.loopEndTrimMs     = apvts.getRawParameterValue ("loopEndTrimMs");
    rawGlobal.midiPitchEnable   = apvts.getRawParameterValue ("midiPitchEnable");
    rawGlobal.midiPitchNote     = apvts.getRawParameterValue ("midiPitchNote");
    rawGlobal.midiPitchRoot     = apvts.getRawParameterValue ("midiPitchRoot");
    rawGlobal.bufJumpMode       = apvts.getRawParameterValue ("bufJumpMode");
    rawGlobal.bufJumpRate       = apvts.getRawParameterValue ("bufJumpRate");
    rawGlobal.bufJumpProb       = apvts.getRawParameterValue ("bufJumpProb");

    rawGlobal.microLoopMs       = apvts.getRawParameterValue ("microLoopMs");
    rawGlobal.microLoopMix      = apvts.getRawParameterValue ("microLoopMix");
    rawGlobal.dropperProb       = apvts.getRawParameterValue ("dropperProb");
    rawGlobal.trimmerAmt        = apvts.getRawParameterValue ("trimmerAmt");
    rawGlobal.stretchWeaveAmt   = apvts.getRawParameterValue ("stretchWeaveAmt");
    rawGlobal.slicerMode        = apvts.getRawParameterValue ("slicerMode");
    rawGlobal.slicerDepth       = apvts.getRawParameterValue ("slicerDepth");
    rawGlobal.slicerRateHz      = apvts.getRawParameterValue ("slicerRateHz");
    rawGlobal.tapScannerMode    = apvts.getRawParameterValue ("tapScannerMode");
    rawGlobal.tapScannerRateHz  = apvts.getRawParameterValue ("tapScannerRateHz");

    rawGlobal.seqMode           = apvts.getRawParameterValue ("seqMode");
    rawGlobal.seqRateHz         = apvts.getRawParameterValue ("seqRateHz");
    rawGlobal.seqSmooth         = apvts.getRawParameterValue ("seqSmooth");
    for (int r = 0; r < kNumRobots; ++r)
    {
        const auto pfx = "robot" + juce::String (r);
        rawGlobal.robotTarget[static_cast<size_t> (r)] = apvts.getRawParameterValue (pfx + "Target");
        rawGlobal.robotWave[static_cast<size_t> (r)]   = apvts.getRawParameterValue (pfx + "Wave");
        rawGlobal.robotRate[static_cast<size_t> (r)]   = apvts.getRawParameterValue (pfx + "Rate");
        rawGlobal.robotDepth[static_cast<size_t> (r)]  = apvts.getRawParameterValue (pfx + "Depth");
    }
    rawGlobal.netWarpAmt        = apvts.getRawParameterValue ("netWarpAmt");
    rawGlobal.echorecSwellAmt   = apvts.getRawParameterValue ("echorecSwellAmt");
    rawGlobal.brokenTapAmt      = apvts.getRawParameterValue ("brokenTapAmt");
    rawGlobal.masterFuzz        = apvts.getRawParameterValue ("masterFuzz");

    rawGlobal.combEnable        = apvts.getRawParameterValue ("combEnable");
    rawGlobal.combMidiNote      = apvts.getRawParameterValue ("combMidiNote");
    rawGlobal.combDecay         = apvts.getRawParameterValue ("combDecay");
    rawGlobal.combColor         = apvts.getRawParameterValue ("combColor");
    rawGlobal.combGlimmer       = apvts.getRawParameterValue ("combGlimmer");
    rawGlobal.combModalAmt      = apvts.getRawParameterValue ("combModalAmt");
    rawGlobal.bbdStages         = apvts.getRawParameterValue ("bbdStages");
    rawGlobal.bbdAaBypass       = apvts.getRawParameterValue ("bbdAaBypass");
    rawGlobal.bbdClockBleed     = apvts.getRawParameterValue ("bbdClockBleed");
    rawGlobal.springMode        = apvts.getRawParameterValue ("springMode");
    rawGlobal.springAmt         = apvts.getRawParameterValue ("springAmt");
    rawGlobal.tubeEnsembleAmt   = apvts.getRawParameterValue ("tubeEnsembleAmt");

    rawGlobal.cdSkipAmt         = apvts.getRawParameterValue ("cdSkipAmt");
    rawGlobal.cdSkipRateHz      = apvts.getRawParameterValue ("cdSkipRateHz");
    rawGlobal.cmosBendAmt       = apvts.getRawParameterValue ("cmosBendAmt");
    rawGlobal.reelSplices       = apvts.getRawParameterValue ("reelSplices");
    rawGlobal.geneSize          = apvts.getRawParameterValue ("geneSize");
    rawGlobal.geneSlide         = apvts.getRawParameterValue ("geneSlide");
    rawGlobal.sparScatter       = apvts.getRawParameterValue ("sparScatter");
    rawGlobal.ramMode           = apvts.getRawParameterValue ("ramMode");
    rawGlobal.ramScrub          = apvts.getRawParameterValue ("ramScrub");
    rawGlobal.ramBend           = apvts.getRawParameterValue ("ramBend");
    rawGlobal.halfSpeedBlur     = apvts.getRawParameterValue ("halfSpeedBlur");
    rawGlobal.overdubWear       = apvts.getRawParameterValue ("overdubWear");
    rawGlobal.motorInertia      = apvts.getRawParameterValue ("motorInertia");
    rawGlobal.dualPtChaos       = apvts.getRawParameterValue ("dualPtChaos");
    rawGlobal.chromaAmt         = apvts.getRawParameterValue ("chromaAmt");

    rawGlobal.tapPitchResMode   = apvts.getRawParameterValue ("tapPitchResMode");
    rawGlobal.tapPitchResMix    = apvts.getRawParameterValue ("tapPitchResMix");
    for (int p = 0; p < kNumPortals; ++p)
    {
        const auto pfx = "portal" + juce::String (p);
        rawGlobal.portalSrc[static_cast<size_t> (p)] = apvts.getRawParameterValue (pfx + "Src");
        rawGlobal.portalDst[static_cast<size_t> (p)] = apvts.getRawParameterValue (pfx + "Dst");
        rawGlobal.portalLvl[static_cast<size_t> (p)] = apvts.getRawParameterValue (pfx + "Lvl");
    }
    rawGlobal.fbGateThreshDb    = apvts.getRawParameterValue ("fbGateThreshDb");
    rawGlobal.fbGateHoldMs      = apvts.getRawParameterValue ("fbGateHoldMs");
    rawGlobal.fbGateRelMs       = apvts.getRawParameterValue ("fbGateRelMs");
    rawGlobal.fbReturnDelayMs   = apvts.getRawParameterValue ("fbReturnDelayMs");
    rawGlobal.fbReturnFeel      = apvts.getRawParameterValue ("fbReturnFeel");
    rawGlobal.tapeDropouts      = apvts.getRawParameterValue ("tapeDropouts");
    rawGlobal.tapeDust          = apvts.getRawParameterValue ("tapeDust");

    for (int i = 0; i < kNumTaps; ++i)
    {
        tapMacroParamIndices[static_cast<size_t> (i)].store (-1, std::memory_order_relaxed);
        auto& rt = rawTaps[static_cast<size_t> (i)];
        rt.subdiv    = apvts.getRawParameterValue (tapParamId (i, "subdiv"));
        rt.freeTime  = apvts.getRawParameterValue (tapParamId (i, "freeTime"));
        rt.freeRatio = apvts.getRawParameterValue (tapParamId (i, "freeRatio"));
        rt.bypass    = apvts.getRawParameterValue (tapParamId (i, "bypass"));
        rt.loCut     = apvts.getRawParameterValue (tapParamId (i, "loCut"));
        rt.hiCut     = apvts.getRawParameterValue (tapParamId (i, "hiCut"));
        rt.pan       = apvts.getRawParameterValue (tapParamId (i, "pan"));
        rt.phase     = apvts.getRawParameterValue (tapParamId (i, "phase"));
        rt.mute      = apvts.getRawParameterValue (tapParamId (i, "mute"));
        rt.solo      = apvts.getRawParameterValue (tapParamId (i, "solo"));
        rt.gain      = apvts.getRawParameterValue (tapParamId (i, "gain"));
        rt.autoSleep = apvts.getRawParameterValue (tapParamId (i, "autoSleep"));
        rt.serial    = apvts.getRawParameterValue (tapParamId (i, "serial"));
        rt.reverse   = apvts.getRawParameterValue (tapParamId (i, "reverse"));
        rt.pitch     = apvts.getRawParameterValue (tapParamId (i, "pitch"));
        rt.fltMode   = apvts.getRawParameterValue (tapParamId (i, "fltMode"));
        rt.res       = apvts.getRawParameterValue (tapParamId (i, "res"));
        rt.disp      = apvts.getRawParameterValue (tapParamId (i, "disp"));
        rt.attack    = apvts.getRawParameterValue (tapParamId (i, "attack"));
        rt.band      = apvts.getRawParameterValue (tapParamId (i, "band"));
        rt.msMode    = apvts.getRawParameterValue (tapParamId (i, "msMode"));
        rt.macroMin  = apvts.getRawParameterValue (tapParamId (i, "macroMin"));
        rt.macroMax  = apvts.getRawParameterValue (tapParamId (i, "macroMax"));
        rt.scaleDeg  = apvts.getRawParameterValue (tapParamId (i, "scaleDeg"));
        rt.detune    = apvts.getRawParameterValue (tapParamId (i, "detune"));
        rt.clkRate   = apvts.getRawParameterValue (tapParamId (i, "clkRate"));
        rt.transRev  = apvts.getRawParameterValue (tapParamId (i, "transRev"));
        rt.modTarget = apvts.getRawParameterValue (tapParamId (i, "modTarget"));
        rt.modWave   = apvts.getRawParameterValue (tapParamId (i, "modWave"));
        rt.modRate   = apvts.getRawParameterValue (tapParamId (i, "modRate"));
        rt.modDepth  = apvts.getRawParameterValue (tapParamId (i, "modDepth"));
        rt.vstMix    = apvts.getRawParameterValue (tapParamId (i, "vstMix"));
    }

    juce::addDefaultFormatsToManager (formatManager);

    juce::PropertiesFile::Options propOpts;
    propOpts.applicationName = "MegaDelay";
    propOpts.filenameSuffix = ".settings";
    propOpts.folderName = "MegaDelay";
    propOpts.osxLibrarySubFolder = "Application Support";
    propOpts.storageFormat = juce::PropertiesFile::storeAsXML;
    scannerProps = std::make_unique<juce::PropertiesFile> (propOpts);

    if (scannerProps != nullptr)
    {
        const auto savedDisabled = scannerProps->getValue ("disabledPluginIds");
        if (savedDisabled.isNotEmpty())
        {
            disabledPluginIds.addTokens (savedDisabled, "|", "");
            disabledPluginIds.trim();
            disabledPluginIds.removeEmptyStrings();
        }

        const auto savedFavs = scannerProps->getValue ("favoritePresetKeys");
        if (savedFavs.isNotEmpty())
        {
            favoritePresetKeys.addTokens (savedFavs, "|", "");
            favoritePresetKeys.trim();
            favoritePresetKeys.removeEmptyStrings();
        }

        const double savedZoom = scannerProps->getDoubleValue ("uiZoom", 1.0);
        if (std::isfinite (savedZoom) && savedZoom >= 0.74 && savedZoom <= 1.51)
            uiZoomFactor.store (juce::jlimit (0.75f, 1.5f, static_cast<float> (savedZoom)), std::memory_order_release);

        uiLightTheme.store (scannerProps->getBoolValue ("uiLightTheme", false), std::memory_order_release);
    }

    appDataDir = propOpts.getDefaultFile().getParentDirectory();
    appDataDir.createDirectory();
    knownPluginsXmlFile = appDataDir.getChildFile ("KnownPlugins.xml");

    if (knownPluginsXmlFile.existsAsFile())
    {
        if (auto xml = juce::parseXML (knownPluginsXmlFile))
            knownPlugins.recreateFromXml (*xml);
    }

    knownPlugins.addChangeListener (this);

    prepareToPlay (44100.0, 512);
    recordUndoCheckpointNow();
    startDefaultPluginScanIfEmpty();
    automationPoller = std::make_unique<AutomationPoller> (*this);
}

MegaDelayProcessor::~MegaDelayProcessor()
{
    automationPoller.reset();
    autoScanner.reset();
    knownPlugins.removeChangeListener (this);
    saveKnownPluginsCache();

    for (auto& tap : taps)
        tap.getSlot().unload (nullptr);

    deletionPool.flushAll();
}

void MegaDelayProcessor::changeListenerCallback (juce::ChangeBroadcaster* source)
{
    if (source == &knownPlugins)
        saveKnownPluginsCache();
}

void MegaDelayProcessor::saveKnownPluginsCache() const
{
    if (! appDataDir.exists())
        appDataDir.createDirectory();

    if (auto xml = knownPlugins.createXml())
        xml->writeTo (knownPluginsXmlFile);
}

bool MegaDelayProcessor::isPluginEnabledForLoad (const juce::PluginDescription& desc) const
{
    const juce::ScopedLock sl (disabledPluginsLock);
    return ! disabledPluginIds.contains (desc.createIdentifierString());
}

void MegaDelayProcessor::setPluginEnabledForLoad (const juce::PluginDescription& desc, bool enabled)
{
    const auto id = desc.createIdentifierString();
    if (id.isEmpty())
        return;

    juce::String serialized;
    {
        const juce::ScopedLock sl (disabledPluginsLock);
        if (enabled)
            disabledPluginIds.removeString (id);
        else if (! disabledPluginIds.contains (id))
            disabledPluginIds.add (id);

        serialized = disabledPluginIds.joinIntoString ("|");
    }

    if (scannerProps != nullptr)
    {
        scannerProps->setValue ("disabledPluginIds", serialized);
        scannerProps->saveIfNeeded();
    }
}

bool MegaDelayProcessor::pluginMatchesFilter (const juce::PluginDescription& desc, const juce::String& filterText)
{
    const auto trimmed = filterText.trim();
    if (trimmed.isEmpty())
        return true;

    const auto haystack = (desc.name + " " + desc.manufacturerName + " " + desc.category + " " + desc.pluginFormatName).toLowerCase();
    juce::StringArray tokens;
    tokens.addTokens (trimmed.toLowerCase(), " \t", "");
    tokens.removeEmptyStrings();

    for (const auto& tok : tokens)
    {
        if (! haystack.contains (tok))
            return false;
    }
    return true;
}

juce::Array<juce::PluginDescription> MegaDelayProcessor::getFilteredKnownPlugins (const juce::String& filterText,
                                                                                  bool onlyEnabled) const
{
    auto allTypes = knownPlugins.getTypes();
    juce::Array<juce::PluginDescription> out;
    out.ensureStorageAllocated (allTypes.size());

    for (const auto& desc : allTypes)
    {
        if (desc.name.containsIgnoreCase ("MegaDelay"))
            continue;
        if (onlyEnabled && ! isPluginEnabledForLoad (desc))
            continue;
        if (! pluginMatchesFilter (desc, filterText))
            continue;
        out.add (desc);
    }

    std::sort (out.begin(), out.end(), [] (const juce::PluginDescription& a, const juce::PluginDescription& b)
    {
        const int cmp = a.name.compareIgnoreCase (b.name);
        if (cmp != 0)
            return cmp < 0;
        const int mCmp = a.manufacturerName.compareIgnoreCase (b.manufacturerName);
        if (mCmp != 0)
            return mCmp < 0;
        return a.pluginFormatName.compareIgnoreCase (b.pluginFormatName) < 0;
    });

    return out;
}

bool MegaDelayProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto& in = layouts.getMainInputChannelSet();
    const auto& out = layouts.getMainOutputChannelSet();
    if (in != out)
        return false;

    if (in != juce::AudioChannelSet::mono() && in != juce::AudioChannelSet::stereo())
        return false;

    if (layouts.inputBuses.size() > 1)
    {
        const auto& sc = layouts.getChannelSet (true, 1);
        if (! sc.isDisabled() && sc != juce::AudioChannelSet::mono() && sc != juce::AudioChannelSet::stereo())
            return false;
    }
    return true;
}

double MegaDelayProcessor::getTailLengthSeconds() const
{
    // Longest tap delay, repeated until feedback decays below about -60 dB (capped at 60 s)
    double longestSec = 0.0;
    const int active = getActiveTapCount();
    for (int i = 0; i < active; ++i)
        longestSec = juce::jmax (longestSec, static_cast<double> (getTapEffectiveDelayMs (i)) * 0.001);

    const double fb = rawGlobal.feedback != nullptr ? static_cast<double> (rawGlobal.feedback->load (std::memory_order_relaxed)) : 0.0;
    double repeats = 1.0;
    if (fb >= 0.99)
        repeats = 60.0;
    else if (fb > 0.01)
        repeats = 1.0 + std::log (0.001) / std::log (fb);

    return juce::jlimit (0.0, 60.0, longestSec * repeats);
}

void MegaDelayProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    const double sr = sampleRate > 0.0 ? sampleRate : 44100.0;
    const int safeBlock = juce::jmax (512, samplesPerBlock);

    preparedSampleRate.store (sr, std::memory_order_release);
    preparedBlockSize.store (samplesPerBlock > 0 ? samplesPerBlock : 512, std::memory_order_release);
    allocatedBlockSize = safeBlock;

    dryPdcRing.setSize (2, kMaxPdcRingSamples, false, true, false);
    dryPdcRing.clear();
    dryPdcWritePos = 0;

    dryBuf.setSize (2, allocatedBlockSize, false, true, false);
    sidechainBuf.setSize (2, allocatedBlockSize, false, true, false);
    clockInBuf.setSize (2, allocatedBlockSize, false, true, false);
    adtScratchBuf.setSize (2, allocatedBlockSize, false, true, false);
    swellSumBuf.setSize (2, allocatedBlockSize, false, true, false);
    tapBuf.setSize (2, allocatedBlockSize, false, true, false);
    preVstTapBuf.setSize (2, allocatedBlockSize, false, true, false);
    cleanWetAccum.setSize (2, allocatedBlockSize, false, true, false);
    cleanLastTapBuf.setSize (2, allocatedBlockSize, false, true, false);
    wetAccum.setSize (2, allocatedBlockSize, false, true, false);
    lastTapBuf.setSize (2, allocatedBlockSize, false, true, false);
    feedbackBuf.setSize (2, allocatedBlockSize, false, true, false);
    serialPrevBuf.setSize (2, allocatedBlockSize, false, true, false);
    outScratchBuf.setSize (2, allocatedBlockSize, false, true, false);

    dryBuf.clear();
    sidechainBuf.clear();
    chunkHasExternalSidechain = false;
    clockInBuf.clear();
    adtScratchBuf.clear();
    swellSumBuf.clear();
    tapBuf.clear();
    preVstTapBuf.clear();
    cleanWetAccum.clear();
    cleanLastTapBuf.clear();
    wetAccum.clear();
    lastTapBuf.clear();
    feedbackBuf.clear();
    serialPrevBuf.clear();
    outScratchBuf.clear();
    psModLfoPhase = 0.0;
    psModEnvState = 0.0f;

    clock.prepare (sr, allocatedBlockSize);
    routing.prepare (sr);
    safety.prepare (sr, allocatedBlockSize);
    cooperCube.prepare (sr);
    adtSteed.prepare (sr);
    satinTape.prepare (sr);
    rollingMemory.prepare (sr);
    microSlicer.prepare (sr);
    echorecSwell.prepare (sr);
    karplusComb.prepare (sr);
    rawBbdStages.prepare (sr);
    springEnsemble.prepare (sr);
    circuitBentReel.prepare (sr);
    tapPitchBank.prepare (sr);
    fbGateReturn.prepare (sr);
    portalRingSize = juce::jmax (4096, static_cast<int> (std::ceil (sr * 2.0)) + allocatedBlockSize + 32);
    for (size_t p = 0; p < kNumPortals; ++p)
    {
        portalDelayRings[p].setSize (2, portalRingSize, false, true, false);
        portalDelayRings[p].clear();
        portalRingWrite[p] = 0;
    }
    for (size_t i = 0; i < kNumTaps; ++i)
    {
        portalTapHistory[i].setSize (2, allocatedBlockSize, false, true, false);
        portalTapHistory[i].clear();
        portalDcX1[i] = { 0.0f, 0.0f };
        portalDcY1[i] = { 0.0f, 0.0f };
    }
    if (isMemoryScanEnabled())
        rollingMemory.ensureAllocatedOffThread();
    wasAdtEnabled = false;
    for (auto& tap : taps)
        tap.prepare (sr, allocatedBlockSize);
    for (size_t i = 0; i < kNumTaps; ++i)
    {
        tapCpuSmoothed[i] = 0.0f;
        tapCpuPct[i].store (0.0f, std::memory_order_relaxed);
    }

    inputSendSmoother.reset (sr, 0.015);
    inputSendNeedsSnap = true;
    wasBypassedLastBlock = false;
}

void MegaDelayProcessor::releaseResources()
{
    clock.clear();
    cooperCube.reset();
    adtSteed.reset();
    satinTape.reset();
    rollingMemory.clear();
    microSlicer.reset();
    echorecSwell.reset();
    karplusComb.reset();
    rawBbdStages.reset();
    springEnsemble.reset();
    circuitBentReel.reset();
    tapPitchBank.reset();
    fbGateReturn.reset();
    for (size_t p = 0; p < kNumPortals; ++p)
    {
        portalDelayRings[p].clear();
        portalRingWrite[p] = 0;
    }
    for (size_t i = 0; i < kNumTaps; ++i)
    {
        portalTapHistory[i].clear();
        portalDcX1[i] = { 0.0f, 0.0f };
        portalDcY1[i] = { 0.0f, 0.0f };
    }
    dryPdcRing.clear();
    dryPdcWritePos = 0;
    for (auto& tap : taps)
    {
        tap.reset();
        tap.getSlot().releaseResources();
    }
    clearTapeSignalHistory();
    clearPolyVoices();
    safety.reset();
}

void MegaDelayProcessor::clearPolyVoices() noexcept
{
    for (auto& v : polyVoices)
        v = PolyMidiVoice {};
    polyVoiceSeq = 0;
    globalPitchBendSemis = 0.0f;
    globalTimbre = 0.0f;
    globalPressure = 0.0f;
    activePolyVoiceCount.store (0, std::memory_order_relaxed);
    for (auto& n : activePolyMidiNotes)
        n.store (-1, std::memory_order_relaxed);
}

void MegaDelayProcessor::clearTapeSignalHistory() noexcept
{
    for (auto& bin : tapeVisEnv)
        bin.store (0.0f, std::memory_order_relaxed);
    tapeVisWritePos.store (0, std::memory_order_release);
    tapeVisSampAccum = 0;
    tapeVisBinPeak = 0.0f;
}

void MegaDelayProcessor::copyTapeSignalHistory (float* dst, int count) const noexcept
{
    if (dst == nullptr || count <= 0)
        return;

    const int n = juce::jmin (count, kTapeVisBins);
    const int wp = tapeVisWritePos.load (std::memory_order_acquire);
    for (int i = 0; i < n; ++i)
    {
        int idx = wp - 1 - i;
        while (idx < 0)
            idx += kTapeVisBins;
        dst[i] = tapeVisEnv[static_cast<size_t> (idx % kTapeVisBins)].load (std::memory_order_relaxed);
    }
    for (int i = n; i < count; ++i)
        dst[i] = 0.0f;
}

void MegaDelayProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    processInternal (buffer, midi, false);
}

void MegaDelayProcessor::processBlockBypassed (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    processInternal (buffer, midi, true);
}

void MegaDelayProcessor::processInternal (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi, bool isBypassed)
{
    for (const auto metadata : midi)
    {
        const auto msg = metadata.getMessage();
        const int ch = juce::jlimit (1, 16, msg.getChannel());
        if (msg.isNoteOn())
        {
            const int noteNum = juce::jlimit (24, 96, msg.getNoteNumber());
            liveMidiNote.store (noteNum, std::memory_order_relaxed);
            useLiveMidiNote.store (true, std::memory_order_relaxed);

            int slotIdx = -1;
            for (int v = 0; v < kMaxPolyVoices; ++v)
            {
                if (polyVoices[static_cast<size_t> (v)].note == noteNum
                    && polyVoices[static_cast<size_t> (v)].channel == ch)
                {
                    slotIdx = v;
                    break;
                }
            }
            if (slotIdx < 0)
            {
                for (int v = 0; v < kMaxPolyVoices; ++v)
                {
                    if (polyVoices[static_cast<size_t> (v)].note < 0)
                    {
                        slotIdx = v;
                        break;
                    }
                }
            }
            if (slotIdx < 0)
            {
                uint32_t oldestAge = polyVoices[0].age;
                slotIdx = 0;
                for (int v = 1; v < kMaxPolyVoices; ++v)
                {
                    if (polyVoices[static_cast<size_t> (v)].age < oldestAge)
                    {
                        oldestAge = polyVoices[static_cast<size_t> (v)].age;
                        slotIdx = v;
                    }
                }
            }

            auto& voice = polyVoices[static_cast<size_t> (slotIdx)];
            voice.note = noteNum;
            voice.channel = ch;
            voice.pitchBendSemis = (ch == 1) ? globalPitchBendSemis : 0.0f;
            voice.timbre = globalTimbre;
            voice.pressure = globalPressure;
            voice.age = ++polyVoiceSeq;
        }
        else if (msg.isNoteOff())
        {
            const int noteNum = juce::jlimit (24, 96, msg.getNoteNumber());
            for (auto& voice : polyVoices)
            {
                if (voice.note == noteNum && (voice.channel == ch || ch == 1))
                {
                    voice.note = -1;
                    break;
                }
            }
        }
        else if (msg.isPitchWheel())
        {
            const float norm = juce::jlimit (-1.0f, 1.0f, static_cast<float> (msg.getPitchWheelValue() - 8192) / 8192.0f);
            if (ch == 1)
            {
                globalPitchBendSemis = norm * 2.0f;
                for (auto& voice : polyVoices)
                    if (voice.note >= 0 && voice.channel == 1)
                        voice.pitchBendSemis = globalPitchBendSemis;
            }
            else
            {
                // MPE per-note member channel pitch bend (+/- 12 semitones)
                const float mpeSemis = norm * 12.0f;
                for (auto& voice : polyVoices)
                    if (voice.note >= 0 && voice.channel == ch)
                        voice.pitchBendSemis = mpeSemis;
            }
        }
        else if (msg.isChannelPressure())
        {
            const float pNorm = juce::jlimit (0.0f, 1.0f, static_cast<float> (msg.getChannelPressureValue()) / 127.0f);
            if (ch == 1)
                globalPressure = pNorm;
            for (auto& voice : polyVoices)
                if (voice.note >= 0 && (voice.channel == ch || ch == 1))
                    voice.pressure = pNorm;
        }
        else if (msg.isAftertouch())
        {
            const int noteNum = juce::jlimit (24, 96, msg.getNoteNumber());
            const float pNorm = juce::jlimit (0.0f, 1.0f, static_cast<float> (msg.getAfterTouchValue()) / 127.0f);
            for (auto& voice : polyVoices)
                if (voice.note == noteNum)
                    voice.pressure = pNorm;
        }
        else if (msg.isAllNotesOff() || msg.isAllSoundOff())
        {
            clearPolyVoices();
        }
        else if (msg.isController())
        {
            const int cc = juce::jlimit (0, 127, msg.getControllerNumber());
            const float norm = juce::jlimit (0.0f, 1.0f, static_cast<float> (msg.getControllerValue()) / 127.0f);
            midiCcValues[static_cast<size_t> (cc)].store (norm, std::memory_order_relaxed);
            midiCcLastCh[static_cast<size_t> (cc)].store (ch, std::memory_order_relaxed);
            midiCcSeq[static_cast<size_t> (cc)].fetch_add (1u, std::memory_order_release);
            lastMidiCcNumber.store (cc, std::memory_order_relaxed);
            lastMidiCcValue.store (norm, std::memory_order_relaxed);
            lastMidiCcChannel.store (ch, std::memory_order_relaxed);
            lastMidiCcCounter.fetch_add (1u, std::memory_order_release);

            if (cc == 74) // MPE Slide / Timbre
            {
                if (ch == 1)
                    globalTimbre = norm;
                for (auto& voice : polyVoices)
                    if (voice.note >= 0 && (voice.channel == ch || ch == 1))
                        voice.timbre = norm;
            }
            if (cc == 120 || cc == 123)
                clearPolyVoices();

            if (cc == midiWarpCc.load (std::memory_order_relaxed))
                momentaryWarp.store (norm >= 0.5f, std::memory_order_relaxed);
            if (cc == midiRubberCc.load (std::memory_order_relaxed))
                momentaryRubber.store (norm >= 0.5f, std::memory_order_relaxed);
            if (cc == midiBrakeCc.load (std::memory_order_relaxed))
                momentaryBrake.store (norm >= 0.5f, std::memory_order_relaxed);
        }
    }

    {
        int activeCount = 0;
        for (int v = 0; v < kMaxPolyVoices; ++v)
        {
            if (polyVoices[static_cast<size_t> (v)].note >= 0)
            {
                activePolyMidiNotes[static_cast<size_t> (activeCount)].store (
                    polyVoices[static_cast<size_t> (v)].note, std::memory_order_relaxed);
                ++activeCount;
            }
        }
        for (int v = activeCount; v < kMaxPolyVoices; ++v)
            activePolyMidiNotes[static_cast<size_t> (v)].store (-1, std::memory_order_relaxed);
        activePolyVoiceCount.store (activeCount, std::memory_order_relaxed);
    }

    const int totalSamples = buffer.getNumSamples();
    const int numHostCh = buffer.getNumChannels();
    if (totalSamples <= 0 || numHostCh <= 0 || allocatedBlockSize <= 0)
        return;

    const bool trailsEnabled = rawGlobal.trails->load (std::memory_order_relaxed) > 0.5f;

    if (isBypassed && ! trailsEnabled)
    {
        if (! wasBypassedLastBlock)
        {
            clock.clear();
            dryPdcRing.clear();
            dryPdcWritePos = 0;
            lastTapBuf.clear();
            feedbackBuf.clear();
            serialPrevBuf.clear();
            wetAccum.clear();
            routing.reset();
            safety.reset();
            for (auto& tap : taps)
                tap.reset();
            for (size_t i = 0; i < kNumTaps; ++i)
            {
                tapCpuSmoothed[i] = 0.0f;
                tapCpuPct[i].store (0.0f, std::memory_order_relaxed);
            }
        }
        wasBypassedLastBlock = true;
        inputSendNeedsSnap = true;
        return; // host bypass passes the input straight through
    }

    wasBypassedLastBlock = isBypassed;

    const bool useExtSc = rawGlobal.sidechainExt != nullptr
                          && rawGlobal.sidechainExt->load (std::memory_order_relaxed) > 0.5f;
    const int mainInChCount = juce::jmin (numHostCh, juce::jmax (1, getChannelCountOfBus (true, 0)));
    const int mainOutChCount = juce::jmin (numHostCh, juce::jmax (1, getChannelCountOfBus (false, 0)));
    const int scBusChannels = (getBusCount (true) > 1 && getBus (true, 1) != nullptr && getBus (true, 1)->isEnabled())
                                  ? getChannelCountOfBus (true, 1)
                                  : 0;
    const int scStartCh = (scBusChannels > 0) ? getChannelIndexInProcessBlockBuffer (true, 1, 0) : -1;
    const bool hasValidScBus = useExtSc && scBusChannels > 0 && scStartCh >= 0 && (scStartCh + scBusChannels) <= numHostCh;

    int offset = 0;
    while (offset < totalSamples)
    {
        const int chunk = juce::jmin (allocatedBlockSize, kMaxInternalChunk, totalSamples - offset);

        const float* inL = buffer.getReadPointer (0, offset);
        const float* inR = mainInChCount >= 2 ? buffer.getReadPointer (1, offset) : inL;

        dryBuf.copyFrom (0, 0, inL, chunk);
        dryBuf.copyFrom (1, 0, inR, chunk);

        chunkHasExternalSidechain = hasValidScBus;
        if (hasValidScBus)
        {
            const float* scL = buffer.getReadPointer (scStartCh, offset);
            const float* scR = (scBusChannels >= 2) ? buffer.getReadPointer (scStartCh + 1, offset) : scL;
            sidechainBuf.copyFrom (0, 0, scL, chunk);
            sidechainBuf.copyFrom (1, 0, scR, chunk);
        }

        processChunk (chunk, getPlayHead(), isBypassed);

        buffer.copyFrom (0, offset, outScratchBuf, 0, 0, chunk);
        if (mainOutChCount >= 2)
        {
            buffer.copyFrom (1, offset, outScratchBuf, 1, 0, chunk);
        }
        else
        {
            // Mono host layout: fold the stereo wet/dry result instead of dropping the right channel
            buffer.addFrom (0, offset, outScratchBuf, 1, 0, chunk);
            buffer.applyGain (0, offset, chunk, 0.5f);
        }

        // Only clear extra output channels beyond mainOutChCount that are NOT input-only sidechain buffers
        const int totalOutCh = getTotalNumOutputChannels();
        for (int ch = mainOutChCount; ch < juce::jmin (numHostCh, totalOutCh); ++ch)
            buffer.clear (ch, offset, chunk);

        offset += chunk;
    }
}

void MegaDelayProcessor::processChunk (int n, juce::AudioPlayHead* activePlayHead, bool isBypassed)
{
    if (safety.consumePanic())
    {
        clock.clear();
        cooperCube.reset();
        adtSteed.reset();
        satinTape.reset();
        rollingMemory.clear();
        microSlicer.reset();
        echorecSwell.reset();
        karplusComb.reset();
        rawBbdStages.reset();
        springEnsemble.reset();
        circuitBentReel.reset();
        tapPitchBank.reset();
        fbGateReturn.reset();
        for (size_t p = 0; p < kNumPortals; ++p)
        {
            portalDelayRings[p].clear();
            portalRingWrite[p] = 0;
        }
        for (size_t i = 0; i < kNumTaps; ++i)
        {
            portalTapHistory[i].clear();
            portalDcX1[i] = { 0.0f, 0.0f };
            portalDcY1[i] = { 0.0f, 0.0f };
        }
        dryPdcRing.clear();
        dryPdcWritePos = 0;
        preVstTapBuf.clear();
        cleanWetAccum.clear();
        cleanLastTapBuf.clear();
        lastTapBuf.clear();
        feedbackBuf.clear();
        serialPrevBuf.clear();
        wetAccum.clear();
        routing.reset();
        clearTapeSignalHistory();
        clearPolyVoices();
        safety.reset();
        for (auto& tap : taps)
            tap.reset();
    }

    const float masterTimeMs  = rawGlobal.timeMs->load (std::memory_order_relaxed);
    const float baseFeedback  = rawGlobal.feedback->load (std::memory_order_relaxed);
    const float mixAmt        = rawGlobal.mix->load (std::memory_order_relaxed);
    const bool killDry        = rawGlobal.killDry->load (std::memory_order_relaxed) > 0.5f;
    const bool fbAllTaps      = rawGlobal.fbAllTaps != nullptr && rawGlobal.fbAllTaps->load (std::memory_order_relaxed) > 0.5f;

    const int spacingMode     = rawGlobal.spacingMode != nullptr ? juce::roundToInt (rawGlobal.spacingMode->load (std::memory_order_relaxed)) : 0;
    const float taperAmt      = rawGlobal.taper != nullptr ? rawGlobal.taper->load (std::memory_order_relaxed) : 0.0f;
    const float dragAmt       = rawGlobal.drag != nullptr ? rawGlobal.drag->load (std::memory_order_relaxed) : 0.0f;
    const int preampModel     = rawGlobal.preampModel != nullptr ? juce::roundToInt (rawGlobal.preampModel->load (std::memory_order_relaxed)) : 0;
    const float preampDrive   = rawGlobal.preampDrive != nullptr ? rawGlobal.preampDrive->load (std::memory_order_relaxed) : 0.0f;
    const float inputSwell    = rawGlobal.inputSwell != nullptr ? rawGlobal.inputSwell->load (std::memory_order_relaxed) : 0.0f;
    const int dacModel        = rawGlobal.dacModel != nullptr ? juce::roundToInt (rawGlobal.dacModel->load (std::memory_order_relaxed)) : 0;
    const int clockMult       = rawGlobal.clockMult != nullptr ? juce::roundToInt (rawGlobal.clockMult->load (std::memory_order_relaxed)) : 0;
    const float duckAmt       = rawGlobal.duck != nullptr ? rawGlobal.duck->load (std::memory_order_relaxed) : 0.0f;
    const bool fbComp         = rawGlobal.fbComp != nullptr && rawGlobal.fbComp->load (std::memory_order_relaxed) > 0.5f;
    const bool freezeEnabled  = rawGlobal.freeze != nullptr && rawGlobal.freeze->load (std::memory_order_relaxed) > 0.5f;
    const bool delayOff       = rawGlobal.delayOff != nullptr && rawGlobal.delayOff->load (std::memory_order_relaxed) > 0.5f;
    const int xoverMode       = rawGlobal.xoverMode != nullptr ? juce::roundToInt (rawGlobal.xoverMode->load (std::memory_order_relaxed)) : 0;
    const float xoverFreqHz   = rawGlobal.xoverFreq != nullptr ? rawGlobal.xoverFreq->load (std::memory_order_relaxed) : 350.0f;
    const int stereoMode      = rawGlobal.stereoMode != nullptr ? juce::roundToInt (rawGlobal.stereoMode->load (std::memory_order_relaxed)) : 0;
    const float stereoWidth   = rawGlobal.stereoWidth != nullptr ? rawGlobal.stereoWidth->load (std::memory_order_relaxed) : 1.0f;
    const float grooveSwing   = rawGlobal.grooveSwing != nullptr ? rawGlobal.grooveSwing->load (std::memory_order_relaxed) : 0.0f;
    const float grooveFeel    = rawGlobal.grooveFeel != nullptr ? rawGlobal.grooveFeel->load (std::memory_order_relaxed) : 0.0f;
    const float tapSpread     = rawGlobal.tapSpread != nullptr ? rawGlobal.tapSpread->load (std::memory_order_relaxed) : 1.0f;
    const float tapSkew       = rawGlobal.tapSkew != nullptr ? rawGlobal.tapSkew->load (std::memory_order_relaxed) : 0.0f;
    const float tapRandom     = rawGlobal.tapRandom != nullptr ? rawGlobal.tapRandom->load (std::memory_order_relaxed) : 0.0f;
    const int freezeMode      = rawGlobal.freezeMode != nullptr ? juce::roundToInt (rawGlobal.freezeMode->load (std::memory_order_relaxed)) : 0;
    const bool loopHalfSpeed  = rawGlobal.loopHalfSpeed != nullptr && rawGlobal.loopHalfSpeed->load (std::memory_order_relaxed) > 0.5f;
    const bool loopReverse    = rawGlobal.loopReverse != nullptr && rawGlobal.loopReverse->load (std::memory_order_relaxed) > 0.5f;
    const int eraMode         = rawGlobal.eraMode != nullptr ? juce::roundToInt (rawGlobal.eraMode->load (std::memory_order_relaxed)) : 0;
    const float baseDensity   = rawGlobal.echoDensity != nullptr ? rawGlobal.echoDensity->load (std::memory_order_relaxed) : 0.0f;

    // Zone B expansion parameters (#1, #2, #3, #11, #26)
    const bool tempoSync      = rawGlobal.tempoSync != nullptr && rawGlobal.tempoSync->load (std::memory_order_relaxed) > 0.5f;
    const int accentCurve     = rawGlobal.accentCurve != nullptr ? juce::roundToInt (rawGlobal.accentCurve->load (std::memory_order_relaxed)) : 0;
    const float accentDepth   = rawGlobal.accentDepth != nullptr ? rawGlobal.accentDepth->load (std::memory_order_relaxed) : 0.5f;
    const float delaySlewMs   = rawGlobal.delaySlewMs != nullptr ? rawGlobal.delaySlewMs->load (std::memory_order_relaxed) : 50.0f;
    const float rubberSlewMs  = rawGlobal.rubberSlewMs != nullptr ? rawGlobal.rubberSlewMs->load (std::memory_order_relaxed) : 140.0f;
    const float mashAmt       = rawGlobal.mashAmount != nullptr ? juce::jlimit (0.0f, 1.0f, rawGlobal.mashAmount->load (std::memory_order_relaxed)) : 0.0f;

    const int scaleMode       = rawGlobal.scaleMode != nullptr ? juce::roundToInt (rawGlobal.scaleMode->load (std::memory_order_relaxed)) : 0;
    const int scaleRoot       = rawGlobal.scaleRoot != nullptr ? juce::roundToInt (rawGlobal.scaleRoot->load (std::memory_order_relaxed)) : 0;
    const float octSubMix     = rawGlobal.octSubMix != nullptr ? rawGlobal.octSubMix->load (std::memory_order_relaxed) : 0.0f;
    const float octUp1Mix     = rawGlobal.octUp1Mix != nullptr ? rawGlobal.octUp1Mix->load (std::memory_order_relaxed) : 0.0f;
    const float octUp2Mix     = rawGlobal.octUp2Mix != nullptr ? rawGlobal.octUp2Mix->load (std::memory_order_relaxed) : 0.0f;

    const float fbEqFreq      = rawGlobal.fbEqFreq != nullptr ? rawGlobal.fbEqFreq->load (std::memory_order_relaxed) : 1000.0f;
    const float fbEqQ         = rawGlobal.fbEqQ != nullptr ? rawGlobal.fbEqQ->load (std::memory_order_relaxed) : 1.0f;
    const float fbEqGainDb    = rawGlobal.fbEqGainDb != nullptr ? rawGlobal.fbEqGainDb->load (std::memory_order_relaxed) : 0.0f;
    const float tiltEqDb      = rawGlobal.tiltEqDb != nullptr ? rawGlobal.tiltEqDb->load (std::memory_order_relaxed) : 0.0f;
    const float sweepRateHz   = rawGlobal.sweepRateHz != nullptr ? rawGlobal.sweepRateHz->load (std::memory_order_relaxed) : 0.8f;
    const float baseSweepD    = rawGlobal.sweepDepth != nullptr ? rawGlobal.sweepDepth->load (std::memory_order_relaxed) : 0.0f;
    const float autopanRateHz = rawGlobal.autopanRateHz != nullptr ? rawGlobal.autopanRateHz->load (std::memory_order_relaxed) : 0.6f;
    const float autopanDepth  = rawGlobal.autopanDepth != nullptr ? rawGlobal.autopanDepth->load (std::memory_order_relaxed) : 0.0f;
    const float diffSize      = rawGlobal.diffSize != nullptr ? rawGlobal.diffSize->load (std::memory_order_relaxed) : 1.0f;
    const float diffModRate   = rawGlobal.diffModRate != nullptr ? rawGlobal.diffModRate->load (std::memory_order_relaxed) : 0.51f;
    const float diffModDepth  = rawGlobal.diffModDepth != nullptr ? rawGlobal.diffModDepth->load (std::memory_order_relaxed) : 0.25f;
    const float slurmAmt      = rawGlobal.slurmAmt != nullptr ? rawGlobal.slurmAmt->load (std::memory_order_relaxed) : 0.0f;
    const float recPanAmt     = rawGlobal.recPanAmt != nullptr ? rawGlobal.recPanAmt->load (std::memory_order_relaxed) : 0.0f;
    const float stereoRatio   = rawGlobal.stereoRatio != nullptr ? rawGlobal.stereoRatio->load (std::memory_order_relaxed) : 1.0f;
    const float stereoSpread  = rawGlobal.stereoSpreadMs != nullptr ? rawGlobal.stereoSpreadMs->load (std::memory_order_relaxed) : 0.0f;
    const int wetPhaseMode    = rawGlobal.wetPhaseMode != nullptr ? juce::roundToInt (rawGlobal.wetPhaseMode->load (std::memory_order_relaxed)) : 0;

    const int psModMode       = rawGlobal.psModMode != nullptr ? juce::roundToInt (rawGlobal.psModMode->load (std::memory_order_relaxed)) : 0;
    const float psModRateHz   = rawGlobal.psModRateHz != nullptr ? rawGlobal.psModRateHz->load (std::memory_order_relaxed) : 0.4f;
    const float psModDepth    = rawGlobal.psModDepth != nullptr ? rawGlobal.psModDepth->load (std::memory_order_relaxed) : 0.0f;
    const bool directLoopTopo = rawGlobal.loopTopology != nullptr && juce::roundToInt (rawGlobal.loopTopology->load (std::memory_order_relaxed)) == 1;
    const float shThreshold   = rawGlobal.shThreshold != nullptr ? rawGlobal.shThreshold->load (std::memory_order_relaxed) : 0.15f;
    const bool looperPostFx   = rawGlobal.looperPostFx != nullptr && rawGlobal.looperPostFx->load (std::memory_order_relaxed) > 0.5f;
    const float tapeAge       = rawGlobal.tapeAge != nullptr ? rawGlobal.tapeAge->load (std::memory_order_relaxed) : 0.0f;
    const float driveNoise    = rawGlobal.driveNoise != nullptr ? rawGlobal.driveNoise->load (std::memory_order_relaxed) : 0.0f;
    const bool companderOn    = rawGlobal.companderOn != nullptr && rawGlobal.companderOn->load (std::memory_order_relaxed) > 0.5f;

    const int envTarget       = rawGlobal.envFollowTarget != nullptr ? juce::roundToInt (rawGlobal.envFollowTarget->load (std::memory_order_relaxed)) : 0;
    const float envDepth      = rawGlobal.envFollowDepth != nullptr ? rawGlobal.envFollowDepth->load (std::memory_order_relaxed) : 0.0f;
    const float fbPolarity    = rawGlobal.fbPolarity != nullptr ? rawGlobal.fbPolarity->load (std::memory_order_relaxed) : 1.0f;
    const float crossFb       = rawGlobal.crossFeedback != nullptr ? rawGlobal.crossFeedback->load (std::memory_order_relaxed) : 0.0f;
    const int leftDivIdx      = rawGlobal.leftClockDiv != nullptr ? juce::jlimit (0, kNumLrClockDivs - 1, juce::roundToInt (rawGlobal.leftClockDiv->load (std::memory_order_relaxed))) : 3;
    const int rightDivIdx     = rawGlobal.rightClockDiv != nullptr ? juce::jlimit (0, kNumLrClockDivs - 1, juce::roundToInt (rawGlobal.rightClockDiv->load (std::memory_order_relaxed))) : 3;
    const float leftClkRate   = kLrClockDivTable[static_cast<size_t> (leftDivIdx)].multiplier;
    const float rightClkRate  = kLrClockDivTable[static_cast<size_t> (rightDivIdx)].multiplier;
    const bool fadeTimeMode   = rawGlobal.timeChangeMode != nullptr && juce::roundToInt (rawGlobal.timeChangeMode->load (std::memory_order_relaxed)) == 1;

    // DAW BPM Transport Sync with clean fallback to timeMs when host does not report BPM
    double effectiveBpm = 120.0;
    bool useHostSync = false;
    if (activePlayHead != nullptr)
    {
        if (const auto pos = activePlayHead->getPosition())
        {
            if (const auto bpmOpt = pos->getBpm())
            {
                if (std::isfinite (*bpmOpt) && *bpmOpt >= 20.0 && *bpmOpt <= 400.0)
                {
                    effectiveBpm = *bpmOpt;
                    lastHostBpm.store (effectiveBpm, std::memory_order_relaxed);
                    hostBpmValid.store (true, std::memory_order_relaxed);
                    useHostSync = tempoSync;
                }
                else
                {
                    hostBpmValid.store (false, std::memory_order_relaxed);
                }
            }
            else
            {
                hostBpmValid.store (false, std::memory_order_relaxed);
            }
        }
        else
        {
            hostBpmValid.store (false, std::memory_order_relaxed);
        }
    }
    else
    {
        hostBpmValid.store (false, std::memory_order_relaxed);
    }

    const bool rubHeld   = momentaryRubber.load (std::memory_order_relaxed);
    const bool brakeHeld = momentaryBrake.load (std::memory_order_relaxed);
    const bool warpHeld  = momentaryWarp.load (std::memory_order_relaxed);
    const bool fsrHeld   = momentaryFsrDrop.load (std::memory_order_relaxed);

    // Zone C Wave 1 (#6, #7, #8) POD configs
    Layer1Clock::ClockModConfig clockModCfg;
    clockModCfg.waveMode   = rawGlobal.clockModWave != nullptr ? juce::roundToInt (rawGlobal.clockModWave->load (std::memory_order_relaxed)) : 0;
    clockModCfg.rateHz     = rawGlobal.clockModRate != nullptr ? rawGlobal.clockModRate->load (std::memory_order_relaxed) : 1.1f;
    clockModCfg.depth      = rawGlobal.clockModDepth != nullptr ? rawGlobal.clockModDepth->load (std::memory_order_relaxed) : 0.0f;
    clockModCfg.shape      = rawGlobal.clockModShape != nullptr ? rawGlobal.clockModShape->load (std::memory_order_relaxed) : 0.0f;
    clockModCfg.randRatio  = rawGlobal.clockModRand != nullptr ? rawGlobal.clockModRand->load (std::memory_order_relaxed) : 0.0f;
    clockModCfg.glideMs    = rawGlobal.clockModGlide != nullptr ? rawGlobal.clockModGlide->load (std::memory_order_relaxed) : 40.0f;
    clockModCfg.overModIdx = rawGlobal.overModScale != nullptr ? juce::roundToInt (rawGlobal.overModScale->load (std::memory_order_relaxed)) : 0;
    clockModCfg.vcoFactor      = rawGlobal.vcoFactor != nullptr ? rawGlobal.vcoFactor->load (std::memory_order_relaxed) : 1.0f;
    clockModCfg.selfFmAmt      = rawGlobal.selfFmAmt != nullptr ? rawGlobal.selfFmAmt->load (std::memory_order_relaxed) : 0.0f;
    clockModCfg.stereoPhaseDeg = rawGlobal.clockModStereoPhase != nullptr ? rawGlobal.clockModStereoPhase->load (std::memory_order_relaxed) : 0.0f;

    Layer1Clock::DegradeConfig degradeCfg;
    degradeCfg.envWarpAmt     = rawGlobal.envWarpAmt != nullptr ? rawGlobal.envWarpAmt->load (std::memory_order_relaxed) : 0.0f;
    degradeCfg.envWarpThresh  = rawGlobal.envWarpThresh != nullptr ? rawGlobal.envWarpThresh->load (std::memory_order_relaxed) : 0.25f;
    degradeCfg.envWarpRunaway = rawGlobal.envWarpRunaway != nullptr && rawGlobal.envWarpRunaway->load (std::memory_order_relaxed) > 0.5f;
    degradeCfg.degradeAmt     = rawGlobal.degradeAmt != nullptr ? rawGlobal.degradeAmt->load (std::memory_order_relaxed) : 0.0f;
    degradeCfg.bitCrushBits   = rawGlobal.bitCrushBits != nullptr ? rawGlobal.bitCrushBits->load (std::memory_order_relaxed) : 24.0f;
    degradeCfg.vhsScrape      = rawGlobal.vhsScrape != nullptr ? rawGlobal.vhsScrape->load (std::memory_order_relaxed) : 0.0f;
    degradeCfg.burnTape       = rawGlobal.burnTape != nullptr ? rawGlobal.burnTape->load (std::memory_order_relaxed) : 0.0f;
    degradeCfg.revTremAmt     = rawGlobal.revTremAmt != nullptr ? rawGlobal.revTremAmt->load (std::memory_order_relaxed) : 0.0f;
    degradeCfg.spliceClick    = rawGlobal.spliceClick != nullptr ? rawGlobal.spliceClick->load (std::memory_order_relaxed) : 0.0f;
    degradeCfg.fsrClockDrop   = fsrHeld;
    degradeCfg.tapeDropouts   = rawGlobal.tapeDropouts != nullptr ? rawGlobal.tapeDropouts->load (std::memory_order_relaxed) : 0.0f;
    degradeCfg.tapeDust       = rawGlobal.tapeDust != nullptr ? rawGlobal.tapeDust->load (std::memory_order_relaxed) : 0.0f;

    Layer4Safety::SpectralFxConfig spectralCfg;
    spectralCfg.freqShiftHz   = rawGlobal.freqShiftHz != nullptr ? rawGlobal.freqShiftHz->load (std::memory_order_relaxed) : 0.0f;
    spectralCfg.freqShiftMode = rawGlobal.freqShiftMode != nullptr ? juce::roundToInt (rawGlobal.freqShiftMode->load (std::memory_order_relaxed)) : 0;
    spectralCfg.freqShiftMix  = rawGlobal.freqShiftMix != nullptr ? rawGlobal.freqShiftMix->load (std::memory_order_relaxed) : 1.0f;
    spectralCfg.ghostAmt      = rawGlobal.ghostAmt != nullptr ? rawGlobal.ghostAmt->load (std::memory_order_relaxed) : 0.0f;
    spectralCfg.ghostDetuneHz = rawGlobal.ghostDetuneHz != nullptr ? rawGlobal.ghostDetuneHz->load (std::memory_order_relaxed) : 6.5f;
    spectralCfg.modMode       = rawGlobal.spectralModMode != nullptr ? juce::roundToInt (rawGlobal.spectralModMode->load (std::memory_order_relaxed)) : 0;
    spectralCfg.modRateHz     = rawGlobal.spectralModRate != nullptr ? rawGlobal.spectralModRate->load (std::memory_order_relaxed) : 0.35f;
    spectralCfg.modDepth      = rawGlobal.spectralModDepth != nullptr ? rawGlobal.spectralModDepth->load (std::memory_order_relaxed) : 0.0f;
    spectralCfg.modFeedback   = rawGlobal.spectralModFb != nullptr ? rawGlobal.spectralModFb->load (std::memory_order_relaxed) : 0.45f;
    spectralCfg.magicAmt      = rawGlobal.magicAmt != nullptr ? rawGlobal.magicAmt->load (std::memory_order_relaxed) : 0.0f;

    const float runawayBoost = (degradeCfg.envWarpRunaway && degradeCfg.envWarpAmt > 0.01f) ? (0.18f * degradeCfg.envWarpAmt) : 0.0f;
    const float netWarpAmt   = rawGlobal.netWarpAmt != nullptr ? rawGlobal.netWarpAmt->load (std::memory_order_relaxed) : 0.0f;
    const float echorecSwellAmt = rawGlobal.echorecSwellAmt != nullptr ? rawGlobal.echorecSwellAmt->load (std::memory_order_relaxed) : 0.0f;
    const float brokenTapAmt = rawGlobal.brokenTapAmt != nullptr ? rawGlobal.brokenTapAmt->load (std::memory_order_relaxed) : 0.0f;
    const float masterFuzz   = rawGlobal.masterFuzz != nullptr ? rawGlobal.masterFuzz->load (std::memory_order_relaxed) : 0.0f;

    // Zone C (#27, #28, #29) POD configs
    CombBbdSpringConfig combCfg;
    combCfg.combEnable      = rawGlobal.combEnable != nullptr && rawGlobal.combEnable->load (std::memory_order_relaxed) > 0.5f;
    combCfg.combMidiNote    = rawGlobal.combMidiNote != nullptr ? juce::jlimit (24, 96, juce::roundToInt (rawGlobal.combMidiNote->load (std::memory_order_relaxed))) : 69;
    combCfg.combDecay       = rawGlobal.combDecay != nullptr ? rawGlobal.combDecay->load (std::memory_order_relaxed) : 0.84f;
    combCfg.combColor       = rawGlobal.combColor != nullptr ? rawGlobal.combColor->load (std::memory_order_relaxed) : 0.55f;
    combCfg.combGlimmer     = rawGlobal.combGlimmer != nullptr ? rawGlobal.combGlimmer->load (std::memory_order_relaxed) : 0.0f;
    combCfg.combModalAmt    = rawGlobal.combModalAmt != nullptr ? rawGlobal.combModalAmt->load (std::memory_order_relaxed) : 0.0f;
    combCfg.bbdStages       = rawGlobal.bbdStages != nullptr ? juce::jlimit (0, 6, juce::roundToInt (rawGlobal.bbdStages->load (std::memory_order_relaxed))) : 0;
    combCfg.bbdAaBypass     = rawGlobal.bbdAaBypass != nullptr && rawGlobal.bbdAaBypass->load (std::memory_order_relaxed) > 0.5f;
    combCfg.bbdClockBleed   = rawGlobal.bbdClockBleed != nullptr ? rawGlobal.bbdClockBleed->load (std::memory_order_relaxed) : 0.0f;
    combCfg.springMode      = rawGlobal.springMode != nullptr ? juce::jlimit (0, 2, juce::roundToInt (rawGlobal.springMode->load (std::memory_order_relaxed))) : 0;
    combCfg.springAmt       = rawGlobal.springAmt != nullptr ? rawGlobal.springAmt->load (std::memory_order_relaxed) : 0.0f;
    combCfg.tubeEnsembleAmt = rawGlobal.tubeEnsembleAmt != nullptr ? rawGlobal.tubeEnsembleAmt->load (std::memory_order_relaxed) : 0.0f;

    CircuitBentReelConfig bentCfg;
    bentCfg.cdSkipAmt       = rawGlobal.cdSkipAmt != nullptr ? rawGlobal.cdSkipAmt->load (std::memory_order_relaxed) : 0.0f;
    bentCfg.cdSkipRateHz    = rawGlobal.cdSkipRateHz != nullptr ? rawGlobal.cdSkipRateHz->load (std::memory_order_relaxed) : 8.0f;
    bentCfg.cmosBendAmt     = rawGlobal.cmosBendAmt != nullptr ? rawGlobal.cmosBendAmt->load (std::memory_order_relaxed) : 0.0f;
    bentCfg.reelSplices     = rawGlobal.reelSplices != nullptr ? juce::jlimit (1, 8, juce::roundToInt (rawGlobal.reelSplices->load (std::memory_order_relaxed))) : 1;
    bentCfg.geneSize        = rawGlobal.geneSize != nullptr ? rawGlobal.geneSize->load (std::memory_order_relaxed) : 0.45f;
    bentCfg.geneSlide       = rawGlobal.geneSlide != nullptr ? rawGlobal.geneSlide->load (std::memory_order_relaxed) : 0.0f;
    bentCfg.sparScatter     = rawGlobal.sparScatter != nullptr ? rawGlobal.sparScatter->load (std::memory_order_relaxed) : 0.0f;
    bentCfg.ramMode         = rawGlobal.ramMode != nullptr ? juce::jlimit (0, 2, juce::roundToInt (rawGlobal.ramMode->load (std::memory_order_relaxed))) : 0;
    bentCfg.ramScrub        = rawGlobal.ramScrub != nullptr ? rawGlobal.ramScrub->load (std::memory_order_relaxed) : 0.0f;
    bentCfg.ramBend         = rawGlobal.ramBend != nullptr ? rawGlobal.ramBend->load (std::memory_order_relaxed) : 0.0f;
    bentCfg.halfSpeedBlur   = rawGlobal.halfSpeedBlur != nullptr ? rawGlobal.halfSpeedBlur->load (std::memory_order_relaxed) : 0.0f;
    bentCfg.overdubWear     = rawGlobal.overdubWear != nullptr ? rawGlobal.overdubWear->load (std::memory_order_relaxed) : 0.0f;
    bentCfg.motorInertia    = rawGlobal.motorInertia != nullptr ? rawGlobal.motorInertia->load (std::memory_order_relaxed) : 0.0f;
    bentCfg.dualPtChaos     = rawGlobal.dualPtChaos != nullptr ? rawGlobal.dualPtChaos->load (std::memory_order_relaxed) : 0.0f;
    bentCfg.chromaAmt       = rawGlobal.chromaAmt != nullptr ? rawGlobal.chromaAmt->load (std::memory_order_relaxed) : 0.0f;

    const int tapPitchResMode = rawGlobal.tapPitchResMode != nullptr ? juce::jlimit (0, 5, juce::roundToInt (rawGlobal.tapPitchResMode->load (std::memory_order_relaxed))) : 0;
    const float tapPitchResMix = rawGlobal.tapPitchResMix != nullptr ? rawGlobal.tapPitchResMix->load (std::memory_order_relaxed) : 0.0f;
    std::array<int, kNumPortals> pSrc {}, pDst {};
    std::array<float, kNumPortals> pLvl {};
    bool anyPortalActive = false;
    for (int p = 0; p < kNumPortals; ++p)
    {
        const auto pi = static_cast<size_t> (p);
        pSrc[pi] = rawGlobal.portalSrc[pi] != nullptr ? juce::jlimit (0, kMaxTaps - 1, juce::roundToInt (rawGlobal.portalSrc[pi]->load (std::memory_order_relaxed))) : 0;
        pDst[pi] = rawGlobal.portalDst[pi] != nullptr ? juce::jlimit (0, kMaxTaps - 1, juce::roundToInt (rawGlobal.portalDst[pi]->load (std::memory_order_relaxed))) : 0;
        pLvl[pi] = rawGlobal.portalLvl[pi] != nullptr ? juce::jlimit (0.0f, 0.95f, rawGlobal.portalLvl[pi]->load (std::memory_order_relaxed)) : 0.0f;
        if (pLvl[pi] > 0.001f)
            anyPortalActive = true;
    }
    const float fbGateThreshDb  = rawGlobal.fbGateThreshDb != nullptr ? rawGlobal.fbGateThreshDb->load (std::memory_order_relaxed) : -72.0f;
    const float fbGateHoldMs    = rawGlobal.fbGateHoldMs != nullptr ? rawGlobal.fbGateHoldMs->load (std::memory_order_relaxed) : 45.0f;
    const float fbGateRelMs     = rawGlobal.fbGateRelMs != nullptr ? rawGlobal.fbGateRelMs->load (std::memory_order_relaxed) : 120.0f;
    const float fbReturnDelayMs = rawGlobal.fbReturnDelayMs != nullptr ? rawGlobal.fbReturnDelayMs->load (std::memory_order_relaxed) : 0.0f;
    const float fbReturnFeel    = rawGlobal.fbReturnFeel != nullptr ? rawGlobal.fbReturnFeel->load (std::memory_order_relaxed) : 0.0f;

    MicroLoopSlicerConfig microCfg;
    microCfg.microLoopMs      = rawGlobal.microLoopMs != nullptr ? rawGlobal.microLoopMs->load (std::memory_order_relaxed) : 60.0f;
    microCfg.microLoopMix     = rawGlobal.microLoopMix != nullptr ? rawGlobal.microLoopMix->load (std::memory_order_relaxed) : 0.0f;
    microCfg.dropperProb      = rawGlobal.dropperProb != nullptr ? rawGlobal.dropperProb->load (std::memory_order_relaxed) : 0.0f;
    microCfg.trimmerAmt       = rawGlobal.trimmerAmt != nullptr ? rawGlobal.trimmerAmt->load (std::memory_order_relaxed) : 0.0f;
    microCfg.stretchWeaveAmt  = rawGlobal.stretchWeaveAmt != nullptr ? rawGlobal.stretchWeaveAmt->load (std::memory_order_relaxed) : 0.0f;
    microCfg.slicerMode       = rawGlobal.slicerMode != nullptr ? juce::jlimit (0, 7, juce::roundToInt (rawGlobal.slicerMode->load (std::memory_order_relaxed))) : 0;
    microCfg.slicerDepth      = rawGlobal.slicerDepth != nullptr ? rawGlobal.slicerDepth->load (std::memory_order_relaxed) : 0.0f;
    microCfg.slicerRateHz     = rawGlobal.slicerRateHz != nullptr ? rawGlobal.slicerRateHz->load (std::memory_order_relaxed) : 4.0f;
    microCfg.tapScannerMode   = rawGlobal.tapScannerMode != nullptr ? juce::jlimit (0, 3, juce::roundToInt (rawGlobal.tapScannerMode->load (std::memory_order_relaxed))) : 0;
    microCfg.tapScannerRateHz = rawGlobal.tapScannerRateHz != nullptr ? rawGlobal.tapScannerRateHz->load (std::memory_order_relaxed) : 2.0f;

    const float mashFb   = juce::jlimit (0.0f, 1.18f, baseFeedback + 0.35f * mashAmt + runawayBoost);
    const float feedbackAmt = warpHeld ? juce::jmax (mashFb, 1.12f) : mashFb;
    const float echoDensity = juce::jlimit (0.0f, 1.0f, juce::jmax (baseDensity + 0.30f * mashAmt, juce::jmax (spectralCfg.ghostAmt * 0.55f, netWarpAmt * 0.65f)));
    const float sweepDepth  = juce::jlimit (0.0f, 1.0f, baseSweepD + 0.25f * mashAmt);

    const double sr = clock.getSampleRate();
    const int activeTaps = getActiveTapCount();
    routing.setDelaySlewMs (delaySlewMs);

    // Zone C (#4 & #5) Physics & Memory Lab parameters
    const int playheadPitchMode = rawGlobal.playheadPitchMode != nullptr ? juce::jlimit (0, 2, juce::roundToInt (rawGlobal.playheadPitchMode->load (std::memory_order_relaxed))) : 0;
    const int cooperMode        = rawGlobal.cooperMode != nullptr ? juce::jlimit (0, 4, juce::roundToInt (rawGlobal.cooperMode->load (std::memory_order_relaxed))) : 0;
    const float cooperMix       = rawGlobal.cooperMix != nullptr ? rawGlobal.cooperMix->load (std::memory_order_relaxed) : 0.0f;
    const bool adtEnable        = rawGlobal.adtEnable != nullptr && rawGlobal.adtEnable->load (std::memory_order_relaxed) > 0.5f;
    const float adtOffsetMs     = rawGlobal.adtOffsetMs != nullptr ? rawGlobal.adtOffsetMs->load (std::memory_order_relaxed) : 0.0f;
    const float adtRateHz       = rawGlobal.adtRateHz != nullptr ? rawGlobal.adtRateHz->load (std::memory_order_relaxed) : 0.45f;
    const float adtDepth        = rawGlobal.adtDepth != nullptr ? rawGlobal.adtDepth->load (std::memory_order_relaxed) : 0.35f;
    const float steedEqAmt      = rawGlobal.steedEqAmt != nullptr ? rawGlobal.steedEqAmt->load (std::memory_order_relaxed) : 0.0f;
    const int satinIps          = rawGlobal.satinIps != nullptr ? juce::jlimit (0, 5, juce::roundToInt (rawGlobal.satinIps->load (std::memory_order_relaxed))) : 0;
    const float satinAzimuthMs  = rawGlobal.satinAzimuthMs != nullptr ? rawGlobal.satinAzimuthMs->load (std::memory_order_relaxed) : 0.0f;
    const float satinCrosstalk  = rawGlobal.satinCrosstalk != nullptr ? rawGlobal.satinCrosstalk->load (std::memory_order_relaxed) : 0.0f;
    const bool satinDolbyA      = rawGlobal.satinDolbyA != nullptr && rawGlobal.satinDolbyA->load (std::memory_order_relaxed) > 0.5f;

    const bool memScanEnable    = rawGlobal.memScanEnable != nullptr && rawGlobal.memScanEnable->load (std::memory_order_relaxed) > 0.5f;
    const float memScanPos      = rawGlobal.memScanPos != nullptr ? rawGlobal.memScanPos->load (std::memory_order_relaxed) : 0.25f;
    const float memScanWander   = rawGlobal.memScanWander != nullptr ? rawGlobal.memScanWander->load (std::memory_order_relaxed) : 0.0f;
    const float memScanMix      = rawGlobal.memScanMix != nullptr ? rawGlobal.memScanMix->load (std::memory_order_relaxed) : 0.0f;
    const bool midiPitchEnable  = rawGlobal.midiPitchEnable != nullptr && rawGlobal.midiPitchEnable->load (std::memory_order_relaxed) > 0.5f;
    const int apvtsMidiNote     = rawGlobal.midiPitchNote != nullptr ? juce::jlimit (24, 96, juce::roundToInt (rawGlobal.midiPitchNote->load (std::memory_order_relaxed))) : 60;
    const int midiPitchRoot     = rawGlobal.midiPitchRoot != nullptr ? juce::jlimit (24, 96, juce::roundToInt (rawGlobal.midiPitchRoot->load (std::memory_order_relaxed))) : 60;
    if (apvtsMidiNote != lastApvtsMidiNote)
    {
        lastApvtsMidiNote = apvtsMidiNote;
        useLiveMidiNote.store (false, std::memory_order_relaxed);
    }
    const int activeMidiNote = useLiveMidiNote.load (std::memory_order_relaxed)
                                   ? liveMidiNote.load (std::memory_order_relaxed)
                                   : apvtsMidiNote;
    const int midiSemiDelta = midiPitchEnable ? juce::jlimit (-24, 24, activeMidiNote - midiPitchRoot) : 0;

    Layer1Clock::LoopMemoryConfig loopMemCfg;
    loopMemCfg.loopEditWindow  = rawGlobal.loopEditWindow != nullptr && rawGlobal.loopEditWindow->load (std::memory_order_relaxed) > 0.5f;
    loopMemCfg.loopStartTrimMs = rawGlobal.loopStartTrimMs != nullptr ? rawGlobal.loopStartTrimMs->load (std::memory_order_relaxed) : 0.0f;
    loopMemCfg.loopEndTrimMs   = rawGlobal.loopEndTrimMs != nullptr ? rawGlobal.loopEndTrimMs->load (std::memory_order_relaxed) : 0.0f;
    loopMemCfg.midiPitchRatio  = midiPitchEnable ? static_cast<float> (std::pow (2.0, static_cast<double> (activeMidiNote - midiPitchRoot) / 12.0)) : 1.0f;
    loopMemCfg.bufJumpMode     = rawGlobal.bufJumpMode != nullptr ? juce::jlimit (0, 3, juce::roundToInt (rawGlobal.bufJumpMode->load (std::memory_order_relaxed))) : 0;
    loopMemCfg.bufJumpRate     = rawGlobal.bufJumpRate != nullptr ? rawGlobal.bufJumpRate->load (std::memory_order_relaxed) : 2.0f;
    loopMemCfg.bufJumpProb     = rawGlobal.bufJumpProb != nullptr ? rawGlobal.bufJumpProb->load (std::memory_order_relaxed) : 0.5f;

    juce::AudioBuffer<float> adtScratchView (adtScratchBuf.getArrayOfWritePointers(), 2, n);
    if (adtEnable)
    {
        juce::AudioBuffer<float> dryPreView (dryBuf.getArrayOfWritePointers(), 2, n);
        adtSteed.processDryAndAdt (dryPreView, adtScratchView, n, adtOffsetMs, adtRateHz, adtDepth, steedEqAmt);
        wasAdtEnabled = true;
    }
    else if (wasAdtEnabled)
    {
        adtSteed.reset();
        wasAdtEnabled = false;
    }

    float* dryL = dryBuf.getWritePointer (0);
    float* dryR = dryBuf.getWritePointer (1);

    // Track key input envelope peak for Per-Knob "Robot" Env / RevEnv modulators (#10)
    // Uses External Sidechain when enabled and routed, otherwise main dry input.
    {
        const float* envSrcL = chunkHasExternalSidechain ? sidechainBuf.getReadPointer (0) : dryL;
        const float* envSrcR = chunkHasExternalSidechain ? sidechainBuf.getReadPointer (1) : dryR;
        float blkPk = 0.0f;
        for (int s = 0; s < n; ++s)
            blkPk = juce::jmax (blkPk, std::abs (envSrcL[s]), std::abs (envSrcR[s]));
        const float prevPk = liveInputEnvPeak.load (std::memory_order_relaxed);
        const float smoothed = (blkPk > prevPk) ? (prevPk * 0.35f + blkPk * 0.65f) : (prevPk * 0.85f + blkPk * 0.15f);
        liveInputEnvPeak.store (juce::jlimit (0.0f, 1.0f, smoothed), std::memory_order_relaxed);
    }

    // Audio-Strummed Tap Pattern Capture (zero-allocation transient onset detector)
    if (strumArmed.load (std::memory_order_acquire) && ! isBypassed && sr > 0.0)
    {
        const int64_t refractory = juce::jmax<int64_t> (64, static_cast<int64_t> (std::round (0.042 * sr)));
        const int64_t silenceEnd = static_cast<int64_t> (std::round (1.20 * sr));
        const int64_t maxWindow  = static_cast<int64_t> (std::round (5.00 * sr));
        const float slowDecay = static_cast<float> (std::exp (-1.0 / (0.030 * sr)));
        const int maxHits = juce::jmin (kMaxTaps + 1, activeTaps + 1);

        int count = strumCount.load (std::memory_order_relaxed);
        for (int s = 0; s < n; ++s)
        {
            const float pk = juce::jmax (std::abs (dryL[s]), std::abs (dryR[s]));
            if (count < maxHits && (strumSampleCounter - strumLastHitSample) >= refractory
                && pk > strumSlowEnv * 2.8f + 0.045f)
            {
                const float ms = static_cast<float> ((static_cast<double> (strumSampleCounter) / sr) * 1000.0);
                strumHitTimeMs[static_cast<size_t> (count)] = ms;
                strumHitVel[static_cast<size_t> (count)] = juce::jlimit (0.15f, 1.0f, pk);
                strumLastHitSample = strumSampleCounter;
                ++count;
                strumCount.store (count, std::memory_order_release);
                if (count >= maxHits)
                {
                    strumArmed.store (false, std::memory_order_release);
                    strumReadyToCommit.store (true, std::memory_order_release);
                    break;
                }
            }
            strumSlowEnv = slowDecay * strumSlowEnv + (1.0f - slowDecay) * pk;
            ++strumSampleCounter;

            if (count >= 2 && ((strumSampleCounter - strumLastHitSample) >= silenceEnd || strumSampleCounter >= maxWindow))
            {
                strumArmed.store (false, std::memory_order_release);
                strumReadyToCommit.store (true, std::memory_order_release);
                break;
            }
        }
    }

    // Update hybrid P/S blend modulator (LFO or input transient envelope)
    float psModOffset = 0.0f;
    if (psModMode > 0 && psModDepth > 0.001f && sr > 0.0)
    {
        if (psModMode == 1) // LFO
        {
            psModLfoPhase += juce::MathConstants<double>::twoPi * juce::jlimit (0.05, 6.0, static_cast<double> (psModRateHz)) * static_cast<double> (n) / sr;
            psModLfoPhase = std::fmod (psModLfoPhase, juce::MathConstants<double>::twoPi);
            psModOffset = psModDepth * static_cast<float> (std::sin (psModLfoPhase));
        }
        else // Envelope follower on dry input
        {
            float pk = 0.0f;
            for (int s = 0; s < n; ++s)
                pk = juce::jmax (pk, std::abs (dryL[s]), std::abs (dryR[s]));
            const float att = static_cast<float> (std::exp (-static_cast<double> (n) / (0.008 * sr)));
            const float rel = static_cast<float> (std::exp (-static_cast<double> (n) / (0.140 * sr)));
            psModEnvState = (pk > psModEnvState) ? (att * psModEnvState + (1.0f - att) * pk) : (rel * psModEnvState + (1.0f - rel) * pk);
            psModOffset = juce::jlimit (0.0f, 1.0f, psModEnvState * 1.8f) * psModDepth;
        }
    }

    const float effBaseMs = useHostSync ? static_cast<float> (60000.0 / effectiveBpm) : masterTimeMs;
    float freezeLoopSamples = static_cast<float> (effBaseMs * 0.001 * sr);
    if (freezeEnabled)
    {
        float maxTapSamples = 0.0f;
        for (int i = 0; i < activeTaps; ++i)
        {
            const auto& rp = rawTaps[static_cast<size_t> (i)];
            const int subdivIdx = juce::jlimit (0, kNumSubdivs - 1, juce::roundToInt (rp.subdiv->load (std::memory_order_relaxed)));
            const bool useFree = rp.freeTime != nullptr && rp.freeTime->load (std::memory_order_relaxed) > 0.5f;
            const float subdivMult = (useFree && rp.freeRatio != nullptr)
                                         ? rp.freeRatio->load (std::memory_order_relaxed)
                                         : kSubdivTable[static_cast<size_t> (subdivIdx)].multiplier;
            const int clkIdx = rp.clkRate != nullptr ? juce::jlimit (0, kNumTapClockRates - 1, juce::roundToInt (rp.clkRate->load (std::memory_order_relaxed))) : 3;
            const float tapClk = kTapClockRateTable[static_cast<size_t> (clkIdx)].multiplier;
            const float s = routing.computeTapDelaySamples (
                sr, masterTimeMs, useHostSync, effectiveBpm, subdivMult, 0, false,
                clock.getMaxDelaySamples(), spacingMode, i, activeTaps, dragAmt, false, 1.0f,
                grooveSwing, grooveFeel, tapSpread, tapSkew, tapRandom, tapClk);
            maxTapSamples = juce::jmax (maxTapSamples, s);
        }
        if (maxTapSamples >= 64.0f)
            freezeLoopSamples = maxTapSamples;
    }

    const float targetInputSend = isBypassed ? 0.0f : 1.0f;
    if (inputSendNeedsSnap)
    {
        inputSendSmoother.setCurrentAndTargetValue (targetInputSend);
        inputSendNeedsSnap = false;
    }
    else
    {
        inputSendSmoother.setTargetValue (targetInputSend);
    }

    // Smooth input send for click-free Trails soft-bypass + 3-Min Memory Scan (#5) + Layer 1 Clock
    degradeCfg.loopPeriodSamples = juce::jmax (256.0f, static_cast<float> (effBaseMs * 0.001 * sr));
    float* sendL = clockInBuf.getWritePointer (0);
    float* sendR = clockInBuf.getWritePointer (1);
    if (inputSendSmoother.isSmoothing())
    {
        for (int i = 0; i < n; ++i)
        {
            const float s = inputSendSmoother.getNextValue();
            sendL[i] = dryL[i] * s;
            sendR[i] = dryR[i] * s;
        }
    }
    else
    {
        const float sendGain = inputSendSmoother.getCurrentValue();
        inputSendSmoother.skip (n);
        for (int i = 0; i < n; ++i)
        {
            sendL[i] = dryL[i] * sendGain;
            sendR[i] = dryR[i] * sendGain;
        }
    }
    if (memScanEnable && rollingMemory.isAllocated())
        rollingMemory.processAudioThread (dryL, dryR, sendL, sendR, n, memScanPos, memScanWander, memScanMix);

    // Zone C (#27): Pre-delay Spring Tank dispersion (Strymon Magneto / Endorphin.es Ghost)
    if (combCfg.springMode == 1 && combCfg.springAmt > 0.001f)
    {
        juce::AudioBuffer<float> clockInView (clockInBuf.getArrayOfWritePointers(), 2, n);
        springEnsemble.processSpring (clockInView, n, combCfg.springAmt);
    }

    clock.beginBlock (sendL, sendR, n, 1.0f, preampModel, preampDrive, inputSwell,
                      dacModel, clockMult, freezeEnabled, rubHeld, brakeHeld, freezeLoopSamples,
                      stereoMode, freezeMode, loopHalfSpeed, loopReverse, eraMode,
                      tapeAge, driveNoise, companderOn, shThreshold, rubberSlewMs, mashAmt, looperPostFx,
                      clockModCfg, degradeCfg, loopMemCfg);

    juce::AudioBuffer<float> tapView (tapBuf.getArrayOfWritePointers(), 2, n);
    juce::AudioBuffer<float> preVstView (preVstTapBuf.getArrayOfWritePointers(), 2, n);
    juce::AudioBuffer<float> cleanWetView (cleanWetAccum.getArrayOfWritePointers(), 2, n);
    juce::AudioBuffer<float> cleanLastView (cleanLastTapBuf.getArrayOfWritePointers(), 2, n);
    juce::AudioBuffer<float> serialView (serialPrevBuf.getArrayOfWritePointers(), 2, n);
    juce::AudioBuffer<float> wetView (wetAccum.getArrayOfWritePointers(), 2, n);
    juce::AudioBuffer<float> lastView (lastTapBuf.getArrayOfWritePointers(), 2, n);
    juce::AudioBuffer<float> fbView (feedbackBuf.getArrayOfWritePointers(), 2, n);
    juce::AudioBuffer<float> dryView (dryBuf.getArrayOfWritePointers(), 2, n);
    juce::AudioBuffer<float> outView (outScratchBuf.getArrayOfWritePointers(), 2, n);
    juce::AudioBuffer<float> swellView (swellSumBuf.getArrayOfWritePointers(), 2, n);

    wetView.clear();
    lastView.clear();
    if (echorecSwellAmt > 0.001f)
        swellView.clear();
    std::array<float, kMaxTaps> scannerTapGains {};
    microSlicer.advanceTapScanner (n, activeTaps, microCfg.tapScannerMode, microCfg.tapScannerRateHz, scannerTapGains);
    if (directLoopTopo || envTarget == 3)
    {
        cleanWetView.clear();
        cleanLastView.clear();
    }

    const float perfScale = clock.getPerformanceTimeScale();

    bool anySolo = false;
    for (int i = 0; i < activeTaps; ++i)
    {
        if (rawTaps[static_cast<size_t> (i)].solo->load (std::memory_order_relaxed) > 0.5f)
        {
            anySolo = true;
            break;
        }
    }

    const double invBlockBudgetPct = (n > 0 && sr > 0.0) ? (100.0 * sr / static_cast<double> (n)) : 0.0;
    const float maxDelaySamp = clock.getMaxDelaySamples();
    const float halfSpreadSamp = static_cast<float> (0.5 * static_cast<double> (stereoSpread) * 0.001 * sr);

    // Pre-pass: compute raw tap delays and active hosted plugin latencies so uncompensated latency
    // is reported to the host and aligned across dry and wet paths.
    std::array<float, kNumTaps> rawTapDelays {};
    std::array<float, kNumTaps> tapSerialBlends {};
    std::array<int, kNumTaps> tapPluginLats {};
    std::array<int, kNumTaps> chainTotalLat {};

    for (int i = 0; i < activeTaps; ++i)
    {
        const auto& rp = rawTaps[static_cast<size_t> (i)];
        const int subdivIdx = juce::jlimit (0, kNumSubdivs - 1, juce::roundToInt (rp.subdiv->load (std::memory_order_relaxed)));
        const bool useFree = rp.freeTime != nullptr && rp.freeTime->load (std::memory_order_relaxed) > 0.5f;
        const float subdivMult = (useFree && rp.freeRatio != nullptr)
                                     ? rp.freeRatio->load (std::memory_order_relaxed)
                                     : kSubdivTable[static_cast<size_t> (subdivIdx)].multiplier;
        const int clkIdx = rp.clkRate != nullptr ? juce::jlimit (0, kNumTapClockRates - 1, juce::roundToInt (rp.clkRate->load (std::memory_order_relaxed))) : 3;
        const float tapClk = kTapClockRateTable[static_cast<size_t> (clkIdx)].multiplier;
        const bool hostBypass = rp.bypass->load (std::memory_order_relaxed) > 0.5f;
        auto& tap = taps[static_cast<size_t> (i)];
        const bool pluginActive = tap.getSlot().hasInstance() && ! hostBypass;

        rawTapDelays[static_cast<size_t> (i)] = routing.computeTapDelaySamples (
            sr, masterTimeMs, useHostSync, effectiveBpm, subdivMult,
            0, false, maxDelaySamp,
            spacingMode, i, activeTaps, dragAmt, delayOff, perfScale,
            grooveSwing, grooveFeel, tapSpread, tapSkew, tapRandom, tapClk, netWarpAmt);

        const float baseSb = (i == 0 || rp.serial == nullptr) ? 0.0f : rp.serial->load (std::memory_order_relaxed);
        tapSerialBlends[static_cast<size_t> (i)] = (i == 0) ? 0.0f : juce::jlimit (0.0f, 1.0f, baseSb + psModOffset);
        tapPluginLats[static_cast<size_t> (i)] = pluginActive ? juce::jmax (0, tap.getSlot().getLatencySamples()) : 0;
    }

    int hostPdcSamples = 0;
    {
        int i = 0;
        while (i < activeTaps)
        {
            const int root = i;
            int sumLat = tapPluginLats[static_cast<size_t> (root)];
            int end = root;
            while (end + 1 < activeTaps && tapSerialBlends[static_cast<size_t> (end + 1)] >= 0.5f)
            {
                ++end;
                sumLat += tapPluginLats[static_cast<size_t> (end)];
            }

            for (int k = root; k <= end; ++k)
                chainTotalLat[static_cast<size_t> (k)] = sumLat;

            bool chainAudible = false;
            for (int k = root; k <= end; ++k)
            {
                const auto& rpk = rawTaps[static_cast<size_t> (k)];
                const bool mk = rpk.mute->load (std::memory_order_relaxed) > 0.5f;
                const bool sk = rpk.solo->load (std::memory_order_relaxed) > 0.5f;
                if (! mk && (! anySolo || sk))
                    chainAudible = true;
            }

            if (chainAudible)
            {
                const int rawFloor = static_cast<int> (std::floor (rawTapDelays[static_cast<size_t> (root)]));
                hostPdcSamples = juce::jmax (hostPdcSamples, juce::jmax (0, sumLat - rawFloor));
            }
            i = end + 1;
        }
    }
    hostPdcSamples = juce::jlimit (0, kMaxPdcRingSamples - 8, hostPdcSamples);
    const int totalReportedLatency = hostPdcSamples + (adtEnable ? adtSteed.getLookaheadSamples() : 0);
    if (totalReportedLatency != lastReportedHostLatency)
    {
        lastReportedHostLatency = totalReportedLatency;
        setLatencySamples (totalReportedLatency);
    }

    // Snapshot active polyphonic / MPE MIDI chord voices on stack (zero allocations)
    int polyChordCount = 0;
    std::array<float, kMaxPolyVoices> polyChordNotes { 69.0f, 69.0f, 69.0f, 69.0f };
    std::array<float, kMaxPolyVoices> polyChordTimbre { 0.0f, 0.0f, 0.0f, 0.0f };
    std::array<float, kMaxPolyVoices> polyChordPressure { 0.0f, 0.0f, 0.0f, 0.0f };
    if (midiPitchEnable)
    {
        for (const auto& voice : polyVoices)
        {
            if (voice.note >= 0 && polyChordCount < kMaxPolyVoices)
            {
                const auto idx = static_cast<size_t> (polyChordCount++);
                polyChordNotes[idx] = juce::jlimit (24.0f, 96.0f, static_cast<float> (voice.note) + voice.pitchBendSemis);
                polyChordTimbre[idx] = voice.timbre;
                polyChordPressure[idx] = voice.pressure;
            }
        }
    }

    float sumAudibleTapGain = 0.0f;
    const uint32_t cpuSampleMask = (n <= 64) ? 7u : 3u;
    const bool sampleTapCpuThisChunk = ((tapCpuMeterTick++ & cpuSampleMask) == 0u);

    for (int i = 0; i < activeTaps; ++i)
    {
        const auto tStart = sampleTapCpuThisChunk ? std::chrono::steady_clock::now()
                                                  : std::chrono::steady_clock::time_point {};

        const auto& rp = rawTaps[static_cast<size_t> (i)];
        const bool hostBypass = rp.bypass->load (std::memory_order_relaxed) > 0.5f;
        const float loCutHz   = rp.loCut->load (std::memory_order_relaxed);
        const float hiCutHz   = rp.hiCut->load (std::memory_order_relaxed);
        const float pan       = rp.pan->load (std::memory_order_relaxed);
        const bool phaseFlip  = rp.phase->load (std::memory_order_relaxed) > 0.5f;
        const bool muted      = rp.mute->load (std::memory_order_relaxed) > 0.5f;
        const bool soloed     = rp.solo->load (std::memory_order_relaxed) > 0.5f;
        const float rawGain   = rp.gain->load (std::memory_order_relaxed);
        const bool autoSleep  = rp.autoSleep->load (std::memory_order_relaxed) > 0.5f;

        const bool revPlay    = rp.reverse != nullptr && rp.reverse->load (std::memory_order_relaxed) > 0.5f;
        const int pitchIdx    = rp.pitch != nullptr ? juce::jlimit (0, kNumPitchChoices - 1, juce::roundToInt (rp.pitch->load (std::memory_order_relaxed))) : 3;
        const int chromSemi   = kPitchSemitoneTable[static_cast<size_t> (pitchIdx)];
        const int scaleDeg    = rp.scaleDeg != nullptr ? juce::jlimit (-7, 7, juce::roundToInt (rp.scaleDeg->load (std::memory_order_relaxed))) : 0;
        const int basePitchSemi = (scaleMode > 0)
                                      ? ((scaleDeg != 0)
                                             ? juce::jlimit (-24, 24, chromSemi + Layer3TapStrip::computeScaleDegreeSemitones (scaleMode, scaleRoot, scaleDeg))
                                             : Layer3TapStrip::quantizeSemitoneToScale (chromSemi, scaleMode, scaleRoot))
                                      : chromSemi;
        const int pitchSemi = freezeEnabled ? basePitchSemi : juce::jlimit (-24, 24, basePitchSemi + midiSemiDelta);
        const float detuneCt  = rp.detune != nullptr ? rp.detune->load (std::memory_order_relaxed) : 0.0f;
        const bool transRev   = rp.transRev != nullptr && rp.transRev->load (std::memory_order_relaxed) > 0.5f;

        const int fltMode     = rp.fltMode != nullptr ? juce::roundToInt (rp.fltMode->load (std::memory_order_relaxed)) : 0;
        const float fltRes    = rp.res != nullptr ? rp.res->load (std::memory_order_relaxed) : 0.0f;
        const float dispAmt   = rp.disp != nullptr ? rp.disp->load (std::memory_order_relaxed) : 0.0f;
        const float atkAmt    = rp.attack != nullptr ? rp.attack->load (std::memory_order_relaxed) : 0.0f;
        const int bandChoice  = rp.band != nullptr ? juce::roundToInt (rp.band->load (std::memory_order_relaxed)) : 0;
        const int msChoice    = rp.msMode != nullptr ? juce::roundToInt (rp.msMode->load (std::memory_order_relaxed)) : 0;

        int effXoverBand = 0; // 0 = Full, 1 = Low, 2 = High
        if (bandChoice == 1)
            effXoverBand = 0;
        else if (bandChoice == 2)
            effXoverBand = 1;
        else if (bandChoice == 3)
            effXoverBand = 2;
        else if (xoverMode == 1)
            effXoverBand = (i < juce::jmax (1, activeTaps / 2)) ? 1 : 2;
        else if (xoverMode == 2)
            effXoverBand = (i % 2 == 0) ? 1 : 2;

        int effChanMode = 0; // 0 = Normal, 1 = Swap L/R, 2 = Mid, 3 = Side, 4 = Haas Lag-R, 5 = Haas Lag-L
        if (msChoice == 1)
            effChanMode = 0;
        else if (msChoice == 2)
            effChanMode = 2;
        else if (msChoice == 3)
            effChanMode = 3;
        else if (msChoice == 4)
            effChanMode = 1;
        else if (stereoMode == 1 || stereoMode == 2)
            effChanMode = (i % 2 == 1) ? 1 : 0;
        else if (stereoMode == 3)
            effChanMode = (i % 2 == 0) ? 2 : 3;
        else if (stereoMode == 4)
            effChanMode = (i % 2 == 0) ? 4 : 5;

        const float taperG = Layer2Routing::computeTaperGain (taperAmt, i, activeTaps);
        const float accentG = Layer2Routing::computeAccentGain (accentCurve, accentDepth, i, activeTaps);
        const float taperedGain = juce::jlimit (0.0f, 2.0f, rawGain * taperG * accentG);

        auto& tap = taps[static_cast<size_t> (i)];
        const float baseDelay = rawTapDelays[static_cast<size_t> (i)];
        float targetDelayL = baseDelay;
        float targetDelayR = baseDelay;
        if (! delayOff)
        {
            targetDelayL = juce::jlimit (0.0f, maxDelaySamp, (baseDelay / leftClkRate) - halfSpreadSamp);
            targetDelayR = juce::jlimit (0.0f, maxDelaySamp, ((baseDelay * stereoRatio) / rightClkRate) + halfSpreadSamp);
        }

        const float serialBlend = tapSerialBlends[static_cast<size_t> (i)];
        const float pdcClockOffset = static_cast<float> (hostPdcSamples - chainTotalLat[static_cast<size_t> (i)]);
        routing.setTapSerialBlend (i, serialBlend);
        routing.fillTapInputStereo (i, clock, targetDelayL, targetDelayR, serialView, tapView, n, pdcClockOffset, fadeTimeMode);

        // Zone C (#29): 3x Arbitrary / Nested Tap -> Tap Feedback Portals (recirculating at Dst tap's musical delay)
        if (anyPortalActive && portalRingSize > n + 8)
        {
            for (int p = 0; p < kNumPortals; ++p)
            {
                const auto pi = static_cast<size_t> (p);
                if (pLvl[pi] > 0.001f && pDst[pi] == i && pSrc[pi] < activeTaps && portalDelayRings[pi].getNumSamples() >= portalRingSize)
                {
                    const int dSamp = juce::jlimit (n + 1, portalRingSize - 8,
                                                    juce::jmax (n + 1, static_cast<int> (std::round (rawTapDelays[static_cast<size_t> (i)]))));
                    const float* rL = portalDelayRings[pi].getReadPointer (0);
                    const float* rR = portalDelayRings[pi].getReadPointer (1);
                    float* dL = tapView.getWritePointer (0);
                    float* dR = tapView.getWritePointer (1);
                    const float lvl = pLvl[pi];
                    int wp = portalRingWrite[pi];
                    auto& dcX = portalDcX1[static_cast<size_t> (i)];
                    auto& dcY = portalDcY1[static_cast<size_t> (i)];
                    for (int s = 0; s < n; ++s)
                    {
                        int rd = (wp + s) - dSamp;
                        while (rd < 0) rd += portalRingSize;
                        rd %= portalRingSize;
                        const float pInL = Layer4Safety::sanitizeSample (rL[rd]);
                        const float pInR = Layer4Safety::sanitizeSample (rR[rd]);
                        const float fL = pInL - dcX[0] + 0.995f * dcY[0]; dcX[0] = pInL; dcY[0] = fL;
                        const float fR = pInR - dcX[1] + 0.995f * dcY[1]; dcX[1] = pInR; dcY[1] = fR;
                        dL[s] = std::tanh (dL[s] + std::tanh (fL) * lvl);
                        dR[s] = std::tanh (dR[s] + std::tanh (fR) * lvl);
                    }
                }
            }
        }

        const int tModTgt = (rp.modTarget != nullptr) ? juce::roundToInt (rp.modTarget->load (std::memory_order_relaxed)) : 0;
        const int tModWav = (rp.modWave != nullptr) ? juce::roundToInt (rp.modWave->load (std::memory_order_relaxed)) : 0;
        const float tModRt = (rp.modRate != nullptr) ? rp.modRate->load (std::memory_order_relaxed) : 1.2f;
        const float tModDep = (rp.modDepth != nullptr) ? rp.modDepth->load (std::memory_order_relaxed) : 0.0f;
        const float slotMix = (rp.vstMix != nullptr) ? rp.vstMix->load (std::memory_order_relaxed) : 1.0f;

        tap.processBlock (tapView, scratchMidi, activePlayHead, hostBypass,
                          loCutHz, hiCutHz, phaseFlip, pan, taperedGain, muted, autoSleep,
                          revPlay, pitchSemi, fltMode, fltRes, dispAmt, atkAmt,
                          effXoverBand, xoverFreqHz, effChanMode,
                          detuneCt, transRev, envTarget, envDepth, (i % 2 == 0) ? -1.0f : 1.0f,
                          directLoopTopo ? &preVstView : nullptr,
                          playheadPitchMode,
                          tModTgt, tModWav, tModRt, tModDep, slotMix);

        // Zone C (#29): Unified Note/Scale-Quantized 5-Mode Per-Tap Pitch Bank (with Polyphonic/MPE chord voicing)
        if (tapPitchResMode > 0 && tapPitchResMix > 0.0005f)
        {
            float rootHz = 261.6256f;
            float targetHz = 261.6256f;
            if (midiPitchEnable && polyChordCount > 0)
            {
                const float rootNote = polyChordNotes[0];
                const float tapNote = polyChordNotes[static_cast<size_t> (i % polyChordCount)];
                rootHz = static_cast<float> (440.0 * std::pow (2.0, (static_cast<double> (rootNote) - 69.0) / 12.0));
                targetHz = static_cast<float> (440.0 * std::pow (2.0, (static_cast<double> (tapNote) - 69.0) / 12.0));
            }
            else
            {
                const int effScale = (scaleMode > 0) ? scaleMode : 1; // default Major chord spread if Chromatic
                const int deg = (scaleDeg != 0) ? scaleDeg : (i % 8);
                const int semi = Layer3TapStrip::computeScaleDegreeSemitones (effScale, scaleRoot, deg);
                const int rootMidi = 60 + ((scaleRoot % 12 + 12) % 12);
                rootHz = static_cast<float> (440.0 * std::pow (2.0, static_cast<double> (rootMidi - 69) / 12.0));
                targetHz = static_cast<float> (440.0 * std::pow (2.0, static_cast<double> (rootMidi + semi - 69) / 12.0));
            }
            tapPitchBank.processTap (i, tapView, n, tapPitchResMode, tapPitchResMix, targetHz, rootHz);
        }

        // Record tap output into portal history ring for arbitrary forward/backward/nested portals
        if (anyPortalActive && portalTapHistory[static_cast<size_t> (i)].getNumSamples() >= n)
        {
            portalTapHistory[static_cast<size_t> (i)].copyFrom (0, 0, tapView, 0, 0, n);
            portalTapHistory[static_cast<size_t> (i)].copyFrom (1, 0, tapView, 1, 0, n);
        }

        // Zone C (#9): Cross-tap stretched grain weaving (Drolo Stamme[n] / Stretch Weaver)
        microSlicer.processTapStretchWeave (i, activeTaps, tapView, n, microCfg.stretchWeaveAmt);

        // Zone C (#9 & #10): Sequential Tap Scanner gating + Ursa Major SST-282 Broken Tap aging
        const float scanG = scannerTapGains[static_cast<size_t> (i)];
        float ageGainL = scanG;
        float ageGainR = scanG;
        if (brokenTapAmt > 0.001f)
        {
            const float bt = juce::jlimit (0.0f, 1.0f, brokenTapAmt);
            const bool dropL = (i % 4 == 2) || (i % 7 == 5);
            const bool dropR = (i % 4 == 1) || (i % 5 == 3);
            const float highDecay = 1.0f - bt * 0.32f * (static_cast<float> (i) / static_cast<float> (juce::jmax (1, activeTaps - 1)));
            ageGainL *= highDecay * (dropL ? (1.0f - 0.85f * bt) : 1.0f);
            ageGainR *= highDecay * (dropR ? (1.0f - 0.85f * bt) : 1.0f);
        }
        if (std::abs (ageGainL - 1.0f) > 1.0e-4f)
            tapView.applyGain (0, 0, n, ageGainL);
        if (std::abs (ageGainR - 1.0f) > 1.0e-4f)
            tapView.applyGain (1, 0, n, ageGainR);

        serialView.copyFrom (0, 0, tapView, 0, 0, n);
        serialView.copyFrom (1, 0, tapView, 1, 0, n);

        const bool audible = ! muted && (! anySolo || soloed);
        if (audible)
        {
            sumAudibleTapGain += taperedGain;
            wetView.addFrom (0, 0, tapView, 0, 0, n);
            wetView.addFrom (1, 0, tapView, 1, 0, n);
            lastView.copyFrom (0, 0, tapView, 0, 0, n);
            lastView.copyFrom (1, 0, tapView, 1, 0, n);
            if (echorecSwellAmt > 0.001f)
            {
                const float headWeight = std::pow (0.86f, static_cast<float> (i)) / juce::jmax (1.0f, std::sqrt (static_cast<float> (activeTaps)));
                swellView.addFrom (0, 0, tapView, 0, 0, n, headWeight);
                swellView.addFrom (1, 0, tapView, 1, 0, n, headWeight);
            }

            if (directLoopTopo || envTarget == 3)
            {
                const auto& fbSrc = directLoopTopo ? preVstView : tapView;
                const float envFbW = (envTarget == 3)
                                         ? juce::jlimit (0.1f, 2.0f, 1.0f + envDepth * (tap.getEnvelopeLevel() - 0.30f) * 1.8f)
                                         : 1.0f;
                cleanWetView.addFrom (0, 0, fbSrc, 0, 0, n, envFbW);
                cleanWetView.addFrom (1, 0, fbSrc, 1, 0, n, envFbW);
                cleanLastView.copyFrom (0, 0, fbSrc, 0, 0, n);
                cleanLastView.copyFrom (1, 0, fbSrc, 1, 0, n);
                if (std::abs (envFbW - 1.0f) > 1.0e-4f)
                    cleanLastView.applyGain (0, n, envFbW);
            }
        }
        else
        {
            (void) tap.consumeOutputPeak();
        }

        if (sampleTapCpuThisChunk)
        {
            const auto tEnd = std::chrono::steady_clock::now();
            const double elapsedSec = std::chrono::duration<double> (tEnd - tStart).count();
            const float instPct = juce::jlimit (0.0f, 999.0f, static_cast<float> (elapsedSec * invBlockBudgetPct));
            auto& sm = tapCpuSmoothed[static_cast<size_t> (i)];
            sm = sm * 0.85f + instPct * 0.15f;
            tapCpuPct[static_cast<size_t> (i)].store (sm, std::memory_order_relaxed);
        }
    }

    for (int i = activeTaps; i < kNumTaps; ++i)
    {
        tapCpuSmoothed[static_cast<size_t> (i)] = 0.0f;
        tapCpuPct[static_cast<size_t> (i)].store (0.0f, std::memory_order_relaxed);
    }

    // Push processed source tap audio into each active Portal's musical delay ring (#29)
    if (anyPortalActive && portalRingSize > n + 8)
    {
        for (int p = 0; p < kNumPortals; ++p)
        {
            const auto pi = static_cast<size_t> (p);
            if (pLvl[pi] > 0.001f && pSrc[pi] < activeTaps
                && portalDelayRings[pi].getNumSamples() >= portalRingSize
                && portalTapHistory[static_cast<size_t> (pSrc[pi])].getNumSamples() >= n)
            {
                const float* sL = portalTapHistory[static_cast<size_t> (pSrc[pi])].getReadPointer (0);
                const float* sR = portalTapHistory[static_cast<size_t> (pSrc[pi])].getReadPointer (1);
                float* rL = portalDelayRings[pi].getWritePointer (0);
                float* rR = portalDelayRings[pi].getWritePointer (1);
                int wp = portalRingWrite[pi];
                for (int s = 0; s < n; ++s)
                {
                    rL[wp] = Layer4Safety::sanitizeSample (sL[s]);
                    rR[wp] = Layer4Safety::sanitizeSample (sR[s]);
                    if (++wp >= portalRingSize) wp = 0;
                }
                portalRingWrite[pi] = wp;
            }
        }
    }

    // Keep dry PDC ring warm and delay dryView by hostPdcSamples when uncompensated hosted latency is active
    if (dryPdcRing.getNumSamples() >= kMaxPdcRingSamples)
    {
        float* ringL = dryPdcRing.getWritePointer (0);
        float* ringR = dryPdcRing.getWritePointer (1);
        float* dViewL = dryView.getWritePointer (0);
        float* dViewR = dryView.getWritePointer (1);
        for (int s = 0; s < n; ++s)
        {
            const float inL = dViewL[s];
            const float inR = dViewR[s];
            ringL[dryPdcWritePos] = inL;
            ringR[dryPdcWritePos] = inR;
            if (hostPdcSamples > 0)
            {
                int rd = dryPdcWritePos - hostPdcSamples;
                if (rd < 0)
                    rd += kMaxPdcRingSamples;
                dViewL[s] = ringL[rd];
                dViewR[s] = ringR[rd];
            }
            if (++dryPdcWritePos >= kMaxPdcRingSamples)
                dryPdcWritePos = 0;
        }
    }

    // Zone C (#4 & #27): Satin Tape Mechanics, Cooper Time Cube, Raw BBD Stages & Karplus-Strong 1V/Oct / Modal Comb
    satinTape.processBlock (wetView, n, satinIps, satinAzimuthMs, satinCrosstalk, satinDolbyA);
    cooperCube.processBlock (wetView, n, cooperMode, cooperMix);
    rawBbdStages.processBlock (wetView, n, effBaseMs, combCfg.bbdStages, combCfg.bbdAaBypass, combCfg.bbdClockBleed);
    if (midiPitchEnable)
    {
        if (polyChordCount > 0)
        {
            combCfg.polyVoiceCount = polyChordCount;
            combCfg.polyNotes = polyChordNotes;
            combCfg.polyTimbre = polyChordTimbre;
            combCfg.polyPressure = polyChordPressure;
            combCfg.combMidiNote = juce::jlimit (24, 96, juce::roundToInt (polyChordNotes[0]));
        }
        else if (useLiveMidiNote.load (std::memory_order_relaxed))
        {
            combCfg.combMidiNote = activeMidiNote;
            if (std::abs (globalPitchBendSemis) > 0.001f || globalTimbre > 0.001f || globalPressure > 0.001f)
            {
                combCfg.polyVoiceCount = 1;
                combCfg.polyNotes[0] = juce::jlimit (24.0f, 96.0f, static_cast<float> (activeMidiNote) + globalPitchBendSemis);
                combCfg.polyTimbre[0] = globalTimbre;
                combCfg.polyPressure[0] = globalPressure;
            }
        }
    }
    karplusComb.processBlock (wetView, n, combCfg);

    safety.processWetToneAndOctaves (wetView, n, fbEqFreq, fbEqQ, fbEqGainDb, tiltEqDb,
                                     sweepRateHz, sweepDepth, octSubMix, octUp1Mix, octUp2Mix, slurmAmt);
    safety.processEchoVerbDiffusion (wetView, n, echoDensity, diffSize, diffModRate, diffModDepth);

    const float allTapsNorm = 1.0f / juce::jmax (1.0f, sumAudibleTapGain);
    const bool separateFbBuf = directLoopTopo || envTarget == 3;
    if (fbAllTaps)
    {
        // Grab feedback before wet Shift-Once SSB shift so Shift-Once does not compound across repeats
        const auto& src = separateFbBuf ? cleanWetView : wetView;
        fbView.copyFrom (0, 0, src, 0, 0, n);
        fbView.copyFrom (1, 0, src, 1, 0, n);
        fbView.applyGain (0, n, allTapsNorm);
        if (separateFbBuf)
            safety.processFeedbackTone (fbView, n, fbEqFreq, fbEqQ, fbEqGainDb, tiltEqDb, sweepRateHz, sweepDepth);
    }
    else
    {
        const auto& src = separateFbBuf ? cleanLastView : lastView;
        fbView.copyFrom (0, 0, src, 0, 0, n);
        fbView.copyFrom (1, 0, src, 1, 0, n);
        safety.processFeedbackTone (fbView, n, fbEqFreq, fbEqQ, fbEqGainDb, tiltEqDb, sweepRateHz, sweepDepth);

        const float maxOct = juce::jmax (octSubMix, octUp1Mix, octUp2Mix);
        if (! directLoopTopo && (echoDensity > 0.001f || maxOct > 0.001f))
        {
            const float fdnFeed = juce::jlimit (0.0f, 0.72f, 0.62f * echoDensity + 0.35f * maxOct) * allTapsNorm;
            fbView.addFrom (0, 0, wetView, 0, 0, n, fdnFeed);
            fbView.addFrom (1, 0, wetView, 1, 0, n, fdnFeed);
        }
    }
    // Apply Binson Echorec Swell Bus (#10), Overdub Wear / Dual-PT2399 / Chroma (#28),
    // Continuous spiral frequency shifting (#8), and Feedback Noise Gate + Return Delay (#29)
    if (echorecSwellAmt > 0.001f)
        echorecSwell.processAddToFeedback (fbView, swellView, n, echorecSwellAmt);
    circuitBentReel.processFeedbackBlock (fbView, n, bentCfg);
    safety.processFeedbackSpectralFx (fbView, n, spectralCfg);
    juce::AudioBuffer<float> scKeyView (sidechainBuf.getArrayOfWritePointers(), 2, n);
    const juce::AudioBuffer<float>* extKeyPtr = chunkHasExternalSidechain ? &scKeyView : nullptr;
    fbGateReturn.processBlock (fbView, n, fbGateThreshDb, fbGateHoldMs, fbGateRelMs, fbReturnDelayMs, fbReturnFeel, extKeyPtr);
    safety.processFeedbackReturn (fbView, n, feedbackAmt, fbComp, stereoMode, fbPolarity, crossFb, recPanAmt);
    clock.pushFeedback (fbView.getReadPointer (0), fbView.getReadPointer (1), n, freezeEnabled && ! looperPostFx);

    // Update scrolling magnetic tape-signal visualizer ring (REC head flux = input send + recirculating feedback)
    {
        const float* fbL = fbView.getReadPointer (0);
        const float* fbR = fbView.getReadPointer (1);
        const int binSamples = juce::jmax (128, juce::roundToInt (sr / 60.0));
        int wp = tapeVisWritePos.load (std::memory_order_relaxed);
        for (int s = 0; s < n; ++s)
        {
            const float sigL = std::abs (sendL[s] + fbL[s]);
            const float sigR = std::abs (sendR[s] + fbR[s]);
            tapeVisBinPeak = juce::jmax (tapeVisBinPeak, sigL, sigR);
            if (++tapeVisSampAccum >= binSamples)
            {
                tapeVisEnv[static_cast<size_t> (wp)].store (juce::jlimit (0.0f, 1.0f, tapeVisBinPeak), std::memory_order_relaxed);
                wp = (wp + 1) % kTapeVisBins;
                tapeVisSampAccum = 0;
                tapeVisBinPeak = 0.0f;
            }
        }
        tapeVisWritePos.store (wp, std::memory_order_release);
    }

    // Apply Spectral FX (#8), Micro-Loops / Slicer (#9), Circuit-Bent / Reel Microsound / A-Law RAM (#28),
    // and Post Spring-Tank + Tube Ensemble (#27) on wet bus
    safety.processSpectralFx (wetView, n, spectralCfg);
    microSlicer.processWetBlock (wetView, n, microCfg);
    circuitBentReel.processWetBlock (wetView, n, bentCfg);
    if (combCfg.springMode == 2 && combCfg.springAmt > 0.001f)
        springEnsemble.processSpring (wetView, n, combCfg.springAmt);
    if (combCfg.tubeEnsembleAmt > 0.001f)
        springEnsemble.processTubeEnsemble (wetView, n, combCfg.tubeEnsembleAmt);

    if (looperPostFx)
    {
        clock.processPostFxLooper (wetView, dryView.getReadPointer (0), dryView.getReadPointer (1),
                                   n, freezeEnabled, freezeMode, loopHalfSpeed, loopReverse,
                                   freezeLoopSamples, shThreshold, loopMemCfg);
    }

    // Zone C (#4): Blend Abbey Road Negative-Delay ADT voice or standalone RS127 S.T.E.E.D. EQ
    if (adtEnable)
    {
        wetView.addFrom (0, 0, adtScratchView, 0, 0, n, 0.78f);
        wetView.addFrom (1, 0, adtScratchView, 1, 0, n, 0.78f);
    }
    else if (steedEqAmt > 0.001f)
    {
        adtSteed.applySteedFilter (wetView, n, steedEqAmt);
    }

    safety.processMasterOutput (outView, dryView, wetView, n, mixAmt, killDry, duckAmt,
                                stereoMode, stereoWidth, wetPhaseMode, autopanRateHz, autopanDepth, companderOn,
                                masterFuzz, extKeyPtr);
}

bool MegaDelayProcessor::loadPluginOnTap (int tapIndex, const juce::PluginDescription& desc, juce::String* errorOut)
{
    if (tapIndex < 0 || tapIndex >= kNumTaps)
        return false;

    tapMacroParamIndices[static_cast<size_t> (tapIndex)].store (-1, std::memory_order_release);
    return taps[static_cast<size_t> (tapIndex)].getSlot().loadPlugin (
        desc, formatManager, getPreparedSampleRate(), getPreparedBlockSize(),
        &deletionPool, nullptr, errorOut);
}

void MegaDelayProcessor::clearPluginOnTap (int tapIndex)
{
    if (tapIndex < 0 || tapIndex >= kNumTaps)
        return;

    tapMacroParamIndices[static_cast<size_t> (tapIndex)].store (-1, std::memory_order_release);
    taps[static_cast<size_t> (tapIndex)].getSlot().unload (&deletionPool);
}

int MegaDelayProcessor::getActiveTapCount() const noexcept
{
    if (rawGlobal.numTaps == nullptr)
        return kDefaultTaps;

    return juce::jlimit (kMinTaps, kMaxTaps, juce::roundToInt (rawGlobal.numTaps->load (std::memory_order_relaxed)));
}

void MegaDelayProcessor::setActiveTapCount (int count)
{
    const int clamped = juce::jlimit (kMinTaps, kMaxTaps, count);
    if (auto* param = apvts.getParameter ("numTaps"))
    {
        param->beginChangeGesture();
        param->setValueNotifyingHost (param->convertTo0to1 (static_cast<float> (clamped)));
        param->endChangeGesture();
    }
}

bool MegaDelayProcessor::isAutoScanning() const noexcept
{
    return autoScanner != nullptr && autoScanner->isScanning();
}

void MegaDelayProcessor::startDefaultPluginScanIfEmpty()
{
    if (knownPlugins.getNumTypes() > 0)
        return;

    juce::WeakReference<MegaDelayProcessor> safeThis (this);
    juce::MessageManager::callAsync ([safeThis]
    {
        if (safeThis != nullptr && safeThis->knownPlugins.getNumTypes() == 0 && safeThis->autoScanner == nullptr)
            safeThis->autoScanner = std::make_unique<AutoPluginScanner> (*safeThis);
    });
}

void MegaDelayProcessor::setAllTapsSerialBlend (float blend)
{
    const float clamped = juce::jlimit (0.0f, 1.0f, blend);
    for (int i = 1; i < kNumTaps; ++i)
        setTapSerialBlendParam (i, clamped);
}

bool MegaDelayProcessor::areAllActiveTapsSerial() const noexcept
{
    const int active = getActiveTapCount();
    if (active <= 1)
        return false;

    for (int i = 1; i < active; ++i)
    {
        if (getTapSerialBlend (i) < 0.5f)
            return false;
    }
    return true;
}

float MegaDelayProcessor::getTapSerialBlend (int tapIndex) const noexcept
{
    if (tapIndex <= 0 || tapIndex >= kNumTaps)
        return 0.0f;

    const auto* ptr = rawTaps[static_cast<size_t> (tapIndex)].serial;
    return ptr != nullptr ? juce::jlimit (0.0f, 1.0f, ptr->load (std::memory_order_relaxed)) : 0.0f;
}

void MegaDelayProcessor::setTapSerialBlendParam (int tapIndex, float blend)
{
    if (tapIndex <= 0 || tapIndex >= kNumTaps)
        return;

    const float clamped = juce::jlimit (0.0f, 1.0f, blend);
    if (auto* param = apvts.getParameter (tapParamId (tapIndex, "serial")))
    {
        param->beginChangeGesture();
        param->setValueNotifyingHost (param->convertTo0to1 (clamped));
        param->endChangeGesture();
    }
}

bool MegaDelayProcessor::isFeedbackAllTaps() const noexcept
{
    return rawGlobal.fbAllTaps != nullptr && rawGlobal.fbAllTaps->load (std::memory_order_relaxed) > 0.5f;
}

void MegaDelayProcessor::setFeedbackAllTaps (bool allTaps)
{
    if (auto* param = apvts.getParameter ("fbAllTaps"))
    {
        param->beginChangeGesture();
        param->setValueNotifyingHost (allTaps ? 1.0f : 0.0f);
        param->endChangeGesture();
    }
}

void MegaDelayProcessor::applyVstMacroEscalation (float macroNormalized)
{
    const float clamped = juce::jlimit (0.0f, 1.0f, macroNormalized);
    lastAppliedVstMacro = clamped;
    const int active = getActiveTapCount();
    for (int i = 0; i < active; ++i)
    {
        const float ramp = (active > 1)
                               ? (0.35f + 0.65f * (static_cast<float> (i) / static_cast<float> (active - 1)))
                               : 1.0f;
        taps[static_cast<size_t> (i)].getSlot().applyMacroToParameter (
            getTapMacroParamIndex (i),
            clamped * ramp,
            getTapMacroMin (i),
            getTapMacroMax (i));
    }
}

void MegaDelayProcessor::pollVstMacroAutomation()
{
    if (rawGlobal.vstMacro == nullptr)
        return;

    const float val = rawGlobal.vstMacro->load (std::memory_order_relaxed);
    const int envTarget = rawGlobal.envFollowTarget != nullptr ? juce::roundToInt (rawGlobal.envFollowTarget->load (std::memory_order_relaxed)) : 0;
    const float envDepth = rawGlobal.envFollowDepth != nullptr ? rawGlobal.envFollowDepth->load (std::memory_order_relaxed) : 0.0f;

    if (envTarget == 4 && std::abs (envDepth) > 0.005f)
    {
        lastAppliedVstMacro = val;
        const int active = getActiveTapCount();
        for (int i = 0; i < active; ++i)
        {
            const float ramp = (active > 1)
                                   ? (0.35f + 0.65f * (static_cast<float> (i) / static_cast<float> (active - 1)))
                                   : 1.0f;
            const float env = taps[static_cast<size_t> (i)].getEnvelopeLevel();
            const float eff = juce::jlimit (0.0f, 1.0f, val * ramp + env * envDepth);
            taps[static_cast<size_t> (i)].getSlot().applyMacroToParameter (
                getTapMacroParamIndex (i), eff, getTapMacroMin (i), getTapMacroMax (i));
        }
        return;
    }

    if (std::abs (val - lastAppliedVstMacro) > 1.0e-4f)
        applyVstMacroEscalation (val);
}

int MegaDelayProcessor::getTapMacroParamIndex (int tapIndex) const noexcept
{
    if (tapIndex < 0 || tapIndex >= kNumTaps)
        return -1;
    return tapMacroParamIndices[static_cast<size_t> (tapIndex)].load (std::memory_order_acquire);
}

void MegaDelayProcessor::setTapMacroParamIndex (int tapIndex, int paramIndex) noexcept
{
    if (tapIndex < 0 || tapIndex >= kNumTaps)
        return;
    tapMacroParamIndices[static_cast<size_t> (tapIndex)].store (juce::jmax (-1, paramIndex), std::memory_order_release);
}

float MegaDelayProcessor::getTapMacroMin (int tapIndex) const noexcept
{
    if (tapIndex < 0 || tapIndex >= kNumTaps)
        return 0.0f;
    const auto* ptr = rawTaps[static_cast<size_t> (tapIndex)].macroMin;
    return ptr != nullptr ? juce::jlimit (0.0f, 1.0f, ptr->load (std::memory_order_relaxed)) : 0.0f;
}

float MegaDelayProcessor::getTapMacroMax (int tapIndex) const noexcept
{
    if (tapIndex < 0 || tapIndex >= kNumTaps)
        return 1.0f;
    const auto* ptr = rawTaps[static_cast<size_t> (tapIndex)].macroMax;
    return ptr != nullptr ? juce::jlimit (0.0f, 1.0f, ptr->load (std::memory_order_relaxed)) : 1.0f;
}

bool MegaDelayProcessor::hasActiveTapZoneBEffects (int tapIndex) const noexcept
{
    if (tapIndex < 0 || tapIndex >= kNumTaps)
        return false;

    const auto& rp = rawTaps[static_cast<size_t> (tapIndex)];
    const bool rev   = rp.reverse != nullptr && rp.reverse->load (std::memory_order_relaxed) > 0.5f;
    const int pitch  = rp.pitch != nullptr ? juce::roundToInt (rp.pitch->load (std::memory_order_relaxed)) : 3;
    const int flt    = rp.fltMode != nullptr ? juce::roundToInt (rp.fltMode->load (std::memory_order_relaxed)) : 0;
    const float disp = rp.disp != nullptr ? rp.disp->load (std::memory_order_relaxed) : 0.0f;
    const float atk  = rp.attack != nullptr ? rp.attack->load (std::memory_order_relaxed) : 0.0f;
    const int band   = rp.band != nullptr ? juce::roundToInt (rp.band->load (std::memory_order_relaxed)) : 0;
    const int msMode = rp.msMode != nullptr ? juce::roundToInt (rp.msMode->load (std::memory_order_relaxed)) : 0;
    const int sDeg   = rp.scaleDeg != nullptr ? juce::roundToInt (rp.scaleDeg->load (std::memory_order_relaxed)) : 0;
    const float det  = rp.detune != nullptr ? rp.detune->load (std::memory_order_relaxed) : 0.0f;
    const int clkR   = rp.clkRate != nullptr ? juce::roundToInt (rp.clkRate->load (std::memory_order_relaxed)) : 3;
    const bool tRev  = rp.transRev != nullptr && rp.transRev->load (std::memory_order_relaxed) > 0.5f;
    const int modTgt = rp.modTarget != nullptr ? juce::roundToInt (rp.modTarget->load (std::memory_order_relaxed)) : 0;
    const float modD = rp.modDepth != nullptr ? rp.modDepth->load (std::memory_order_relaxed) : 0.0f;
    const float vMix = rp.vstMix != nullptr ? rp.vstMix->load (std::memory_order_relaxed) : 1.0f;

    return rev || (pitch != 3) || (flt != 0) || (disp > 0.01f) || (atk > 0.01f)
        || (band != 0) || (msMode != 0) || (sDeg != 0) || (std::abs (det) > 0.1f)
        || (clkR != 3) || tRev || (modTgt > 0 && modD > 0.005f) || (vMix < 0.995f)
        || (getTapMacroParamIndex (tapIndex) >= 0)
        || (getTapMacroMin (tapIndex) > 0.005f) || (getTapMacroMax (tapIndex) < 0.995f);
}

bool MegaDelayProcessor::hasActiveGlobalZoneBEffects() const
{
    const int sp     = rawGlobal.spacingMode != nullptr ? juce::roundToInt (rawGlobal.spacingMode->load (std::memory_order_relaxed)) : 0;
    const float tapr = rawGlobal.taper != nullptr ? rawGlobal.taper->load (std::memory_order_relaxed) : 0.0f;
    const float drg  = rawGlobal.drag != nullptr ? rawGlobal.drag->load (std::memory_order_relaxed) : 0.0f;
    const int pre    = rawGlobal.preampModel != nullptr ? juce::roundToInt (rawGlobal.preampModel->load (std::memory_order_relaxed)) : 0;
    const float swl  = rawGlobal.inputSwell != nullptr ? rawGlobal.inputSwell->load (std::memory_order_relaxed) : 0.0f;
    const int dac    = rawGlobal.dacModel != nullptr ? juce::roundToInt (rawGlobal.dacModel->load (std::memory_order_relaxed)) : 0;
    const int clk    = rawGlobal.clockMult != nullptr ? juce::roundToInt (rawGlobal.clockMult->load (std::memory_order_relaxed)) : 0;
    const float dck  = rawGlobal.duck != nullptr ? rawGlobal.duck->load (std::memory_order_relaxed) : 0.0f;
    const bool fbc   = rawGlobal.fbComp != nullptr && rawGlobal.fbComp->load (std::memory_order_relaxed) > 0.5f;
    const bool frz   = rawGlobal.freeze != nullptr && rawGlobal.freeze->load (std::memory_order_relaxed) > 0.5f;
    const bool doff  = rawGlobal.delayOff != nullptr && rawGlobal.delayOff->load (std::memory_order_relaxed) > 0.5f;
    const int xov    = rawGlobal.xoverMode != nullptr ? juce::roundToInt (rawGlobal.xoverMode->load (std::memory_order_relaxed)) : 0;
    const int st     = rawGlobal.stereoMode != nullptr ? juce::roundToInt (rawGlobal.stereoMode->load (std::memory_order_relaxed)) : 0;
    const float wid  = rawGlobal.stereoWidth != nullptr ? rawGlobal.stereoWidth->load (std::memory_order_relaxed) : 1.0f;
    const int era    = rawGlobal.eraMode != nullptr ? juce::roundToInt (rawGlobal.eraMode->load (std::memory_order_relaxed)) : 0;
    const float dens = rawGlobal.echoDensity != nullptr ? rawGlobal.echoDensity->load (std::memory_order_relaxed) : 0.0f;

    return (sp != 0) || (std::abs (tapr) > 0.005f) || (drg > 0.005f) || (pre != 0)
        || (swl > 0.005f) || (dac != 0) || (clk != 0) || (dck > 0.005f)
        || fbc || frz || doff || (xov != 0) || (st != 0) || (std::abs (wid - 1.0f) > 0.005f)
        || (era != 0) || (dens > 0.005f)
        || hasActiveTapShapeSettings() || hasActiveLooperSettings()
        || hasActiveTempoSettings() || hasActiveToneSettings()
        || hasActiveWearSettings() || hasActiveHarmonySettings()
        || hasActiveClockModSettings() || hasActiveSpectralFxSettings()
        || hasActiveZoneCLabSettings()
        || hasMorphSnapshot (0) || hasMorphSnapshot (1);
}

bool MegaDelayProcessor::hasActiveTapShapeSettings() const noexcept
{
    const float sw = rawGlobal.grooveSwing != nullptr ? rawGlobal.grooveSwing->load (std::memory_order_relaxed) : 0.0f;
    const float fl = rawGlobal.grooveFeel != nullptr ? rawGlobal.grooveFeel->load (std::memory_order_relaxed) : 0.0f;
    const float sp = rawGlobal.tapSpread != nullptr ? rawGlobal.tapSpread->load (std::memory_order_relaxed) : 1.0f;
    const float sk = rawGlobal.tapSkew != nullptr ? rawGlobal.tapSkew->load (std::memory_order_relaxed) : 0.0f;
    const float rn = rawGlobal.tapRandom != nullptr ? rawGlobal.tapRandom->load (std::memory_order_relaxed) : 0.0f;
    const int acc  = rawGlobal.accentCurve != nullptr ? juce::roundToInt (rawGlobal.accentCurve->load (std::memory_order_relaxed)) : 0;
    const int psm  = rawGlobal.psModMode != nullptr ? juce::roundToInt (rawGlobal.psModMode->load (std::memory_order_relaxed)) : 0;
    const int topo = rawGlobal.loopTopology != nullptr ? juce::roundToInt (rawGlobal.loopTopology->load (std::memory_order_relaxed)) : 0;
    return (std::abs (sw) > 0.005f) || (std::abs (fl) > 0.005f)
        || (sp < 0.995f) || (std::abs (sk) > 0.005f) || (rn > 0.005f)
        || (acc != 0) || (psm != 0) || (topo != 0);
}

bool MegaDelayProcessor::hasActiveLooperSettings() const noexcept
{
    const int fm    = rawGlobal.freezeMode != nullptr ? juce::roundToInt (rawGlobal.freezeMode->load (std::memory_order_relaxed)) : 0;
    const bool hs   = rawGlobal.loopHalfSpeed != nullptr && rawGlobal.loopHalfSpeed->load (std::memory_order_relaxed) > 0.5f;
    const bool rev  = rawGlobal.loopReverse != nullptr && rawGlobal.loopReverse->load (std::memory_order_relaxed) > 0.5f;
    const bool post = rawGlobal.looperPostFx != nullptr && rawGlobal.looperPostFx->load (std::memory_order_relaxed) > 0.5f;
    return (fm != 0) || hs || rev || post;
}

bool MegaDelayProcessor::hasActiveTempoSettings() const noexcept
{
    const bool sync  = rawGlobal.tempoSync != nullptr && rawGlobal.tempoSync->load (std::memory_order_relaxed) > 0.5f;
    const float slew = rawGlobal.delaySlewMs != nullptr ? rawGlobal.delaySlewMs->load (std::memory_order_relaxed) : 50.0f;
    const float rub  = rawGlobal.rubberSlewMs != nullptr ? rawGlobal.rubberSlewMs->load (std::memory_order_relaxed) : 140.0f;
    const float mash = rawGlobal.mashAmount != nullptr ? rawGlobal.mashAmount->load (std::memory_order_relaxed) : 0.0f;
    const int tcm    = rawGlobal.timeChangeMode != nullptr ? juce::roundToInt (rawGlobal.timeChangeMode->load (std::memory_order_relaxed)) : 0;
    return sync || strumArmed.load (std::memory_order_relaxed)
        || std::abs (slew - 50.0f) > 1.0f || std::abs (rub - 140.0f) > 2.0f
        || mash > 0.005f || (tcm != 0);
}

bool MegaDelayProcessor::hasActiveToneSettings() const noexcept
{
    const float eqG  = rawGlobal.fbEqGainDb != nullptr ? rawGlobal.fbEqGainDb->load (std::memory_order_relaxed) : 0.0f;
    const float tilt = rawGlobal.tiltEqDb != nullptr ? rawGlobal.tiltEqDb->load (std::memory_order_relaxed) : 0.0f;
    const float swp  = rawGlobal.sweepDepth != nullptr ? rawGlobal.sweepDepth->load (std::memory_order_relaxed) : 0.0f;
    const float ap   = rawGlobal.autopanDepth != nullptr ? rawGlobal.autopanDepth->load (std::memory_order_relaxed) : 0.0f;
    const float rat  = rawGlobal.stereoRatio != nullptr ? rawGlobal.stereoRatio->load (std::memory_order_relaxed) : 1.0f;
    const float spr  = rawGlobal.stereoSpreadMs != nullptr ? rawGlobal.stereoSpreadMs->load (std::memory_order_relaxed) : 0.0f;
    const int phm    = rawGlobal.wetPhaseMode != nullptr ? juce::roundToInt (rawGlobal.wetPhaseMode->load (std::memory_order_relaxed)) : 0;
    const float pol  = rawGlobal.fbPolarity != nullptr ? rawGlobal.fbPolarity->load (std::memory_order_relaxed) : 1.0f;
    const float xfb  = rawGlobal.crossFeedback != nullptr ? rawGlobal.crossFeedback->load (std::memory_order_relaxed) : 0.0f;
    const int lDiv   = rawGlobal.leftClockDiv != nullptr ? juce::roundToInt (rawGlobal.leftClockDiv->load (std::memory_order_relaxed)) : 3;
    const int rDiv   = rawGlobal.rightClockDiv != nullptr ? juce::roundToInt (rawGlobal.rightClockDiv->load (std::memory_order_relaxed)) : 3;
    return std::abs (eqG) > 0.05f || std::abs (tilt) > 0.05f || swp > 0.005f || ap > 0.005f
        || std::abs (rat - 1.0f) > 0.005f || std::abs (spr) > 0.05f || phm != 0
        || std::abs (pol - 1.0f) > 0.01f || xfb > 0.005f || lDiv != 3 || rDiv != 3;
}

bool MegaDelayProcessor::hasActiveWearSettings() const noexcept
{
    const float age  = rawGlobal.tapeAge != nullptr ? rawGlobal.tapeAge->load (std::memory_order_relaxed) : 0.0f;
    const float nse  = rawGlobal.driveNoise != nullptr ? rawGlobal.driveNoise->load (std::memory_order_relaxed) : 0.0f;
    const bool comp  = rawGlobal.companderOn != nullptr && rawGlobal.companderOn->load (std::memory_order_relaxed) > 0.5f;
    const float ew   = rawGlobal.envWarpAmt != nullptr ? rawGlobal.envWarpAmt->load (std::memory_order_relaxed) : 0.0f;
    const float deg  = rawGlobal.degradeAmt != nullptr ? rawGlobal.degradeAmt->load (std::memory_order_relaxed) : 0.0f;
    const float bits = rawGlobal.bitCrushBits != nullptr ? rawGlobal.bitCrushBits->load (std::memory_order_relaxed) : 24.0f;
    const float vhs  = rawGlobal.vhsScrape != nullptr ? rawGlobal.vhsScrape->load (std::memory_order_relaxed) : 0.0f;
    const float burn = rawGlobal.burnTape != nullptr ? rawGlobal.burnTape->load (std::memory_order_relaxed) : 0.0f;
    const float rtr  = rawGlobal.revTremAmt != nullptr ? rawGlobal.revTremAmt->load (std::memory_order_relaxed) : 0.0f;
    const float spl  = rawGlobal.spliceClick != nullptr ? rawGlobal.spliceClick->load (std::memory_order_relaxed) : 0.0f;
    return age > 0.005f || nse > 0.005f || comp
        || ew > 0.005f || deg > 0.005f || bits < 23.5f
        || vhs > 0.005f || burn > 0.005f || rtr > 0.005f || spl > 0.005f
        || momentaryFsrDrop.load (std::memory_order_relaxed);
}

bool MegaDelayProcessor::hasActiveClockModSettings() const noexcept
{
    const int wave  = rawGlobal.clockModWave != nullptr ? juce::roundToInt (rawGlobal.clockModWave->load (std::memory_order_relaxed)) : 0;
    const float dep = rawGlobal.clockModDepth != nullptr ? rawGlobal.clockModDepth->load (std::memory_order_relaxed) : 0.0f;
    const int om    = rawGlobal.overModScale != nullptr ? juce::roundToInt (rawGlobal.overModScale->load (std::memory_order_relaxed)) : 0;
    const float vco = rawGlobal.vcoFactor != nullptr ? rawGlobal.vcoFactor->load (std::memory_order_relaxed) : 1.0f;
    const float sfm = rawGlobal.selfFmAmt != nullptr ? rawGlobal.selfFmAmt->load (std::memory_order_relaxed) : 0.0f;
    return (wave != 0 && dep > 0.005f) || om != 0 || std::abs (vco - 1.0f) > 0.005f || sfm > 0.005f;
}

bool MegaDelayProcessor::hasActiveSpectralFxSettings() const noexcept
{
    const float hz  = rawGlobal.freqShiftHz != nullptr ? rawGlobal.freqShiftHz->load (std::memory_order_relaxed) : 0.0f;
    const float mix = rawGlobal.freqShiftMix != nullptr ? rawGlobal.freqShiftMix->load (std::memory_order_relaxed) : 1.0f;
    const float gh  = rawGlobal.ghostAmt != nullptr ? rawGlobal.ghostAmt->load (std::memory_order_relaxed) : 0.0f;
    const int mm    = rawGlobal.spectralModMode != nullptr ? juce::roundToInt (rawGlobal.spectralModMode->load (std::memory_order_relaxed)) : 0;
    const float md  = rawGlobal.spectralModDepth != nullptr ? rawGlobal.spectralModDepth->load (std::memory_order_relaxed) : 0.0f;
    const float mg  = rawGlobal.magicAmt != nullptr ? rawGlobal.magicAmt->load (std::memory_order_relaxed) : 0.0f;
    return (std::abs (hz) > 0.05f && mix > 0.005f) || gh > 0.005f || (mm != 0 && md > 0.005f) || mg > 0.005f;
}

bool MegaDelayProcessor::hasActiveZoneCLabSettings() const noexcept
{
    const int pm    = rawGlobal.playheadPitchMode != nullptr ? juce::roundToInt (rawGlobal.playheadPitchMode->load (std::memory_order_relaxed)) : 0;
    const int cm    = rawGlobal.cooperMode != nullptr ? juce::roundToInt (rawGlobal.cooperMode->load (std::memory_order_relaxed)) : 0;
    const float cmx = rawGlobal.cooperMix != nullptr ? rawGlobal.cooperMix->load (std::memory_order_relaxed) : 0.0f;
    const bool adt  = rawGlobal.adtEnable != nullptr && rawGlobal.adtEnable->load (std::memory_order_relaxed) > 0.5f;
    const float std = rawGlobal.steedEqAmt != nullptr ? rawGlobal.steedEqAmt->load (std::memory_order_relaxed) : 0.0f;
    const int ips   = rawGlobal.satinIps != nullptr ? juce::roundToInt (rawGlobal.satinIps->load (std::memory_order_relaxed)) : 0;
    const float az  = rawGlobal.satinAzimuthMs != nullptr ? rawGlobal.satinAzimuthMs->load (std::memory_order_relaxed) : 0.0f;
    const float xt  = rawGlobal.satinCrosstalk != nullptr ? rawGlobal.satinCrosstalk->load (std::memory_order_relaxed) : 0.0f;
    const bool dolb = rawGlobal.satinDolbyA != nullptr && rawGlobal.satinDolbyA->load (std::memory_order_relaxed) > 0.5f;
    const bool mem  = isMemoryScanEnabled();
    const bool led  = rawGlobal.loopEditWindow != nullptr && rawGlobal.loopEditWindow->load (std::memory_order_relaxed) > 0.5f;
    const float lst = rawGlobal.loopStartTrimMs != nullptr ? rawGlobal.loopStartTrimMs->load (std::memory_order_relaxed) : 0.0f;
    const float let = rawGlobal.loopEndTrimMs != nullptr ? rawGlobal.loopEndTrimMs->load (std::memory_order_relaxed) : 0.0f;
    const bool mpe  = rawGlobal.midiPitchEnable != nullptr && rawGlobal.midiPitchEnable->load (std::memory_order_relaxed) > 0.5f;
    const int bjm   = rawGlobal.bufJumpMode != nullptr ? juce::roundToInt (rawGlobal.bufJumpMode->load (std::memory_order_relaxed)) : 0;
    const float mlm = rawGlobal.microLoopMix != nullptr ? rawGlobal.microLoopMix->load (std::memory_order_relaxed) : 0.0f;
    const float drp = rawGlobal.dropperProb != nullptr ? rawGlobal.dropperProb->load (std::memory_order_relaxed) : 0.0f;
    const float trm = rawGlobal.trimmerAmt != nullptr ? rawGlobal.trimmerAmt->load (std::memory_order_relaxed) : 0.0f;
    const float swv = rawGlobal.stretchWeaveAmt != nullptr ? rawGlobal.stretchWeaveAmt->load (std::memory_order_relaxed) : 0.0f;
    const int slm   = rawGlobal.slicerMode != nullptr ? juce::roundToInt (rawGlobal.slicerMode->load (std::memory_order_relaxed)) : 0;
    const float sld = rawGlobal.slicerDepth != nullptr ? rawGlobal.slicerDepth->load (std::memory_order_relaxed) : 0.0f;
    const int tsm   = rawGlobal.tapScannerMode != nullptr ? juce::roundToInt (rawGlobal.tapScannerMode->load (std::memory_order_relaxed)) : 0;
    const int sqm   = rawGlobal.seqMode != nullptr ? juce::roundToInt (rawGlobal.seqMode->load (std::memory_order_relaxed)) : 0;
    const float nwp = rawGlobal.netWarpAmt != nullptr ? rawGlobal.netWarpAmt->load (std::memory_order_relaxed) : 0.0f;
    const float esw = rawGlobal.echorecSwellAmt != nullptr ? rawGlobal.echorecSwellAmt->load (std::memory_order_relaxed) : 0.0f;
    const float brk = rawGlobal.brokenTapAmt != nullptr ? rawGlobal.brokenTapAmt->load (std::memory_order_relaxed) : 0.0f;
    const float mfz = rawGlobal.masterFuzz != nullptr ? rawGlobal.masterFuzz->load (std::memory_order_relaxed) : 0.0f;
    bool anyRobot = false;
    for (int r = 0; r < kNumRobots; ++r)
    {
        const int rt = rawGlobal.robotTarget[static_cast<size_t> (r)] != nullptr ? juce::roundToInt (rawGlobal.robotTarget[static_cast<size_t> (r)]->load (std::memory_order_relaxed)) : 0;
        const float rd = rawGlobal.robotDepth[static_cast<size_t> (r)] != nullptr ? rawGlobal.robotDepth[static_cast<size_t> (r)]->load (std::memory_order_relaxed) : 0.0f;
        if (rt != 0 && std::abs (rd) > 0.005f)
            anyRobot = true;
    }
    const bool combOn = rawGlobal.combEnable != nullptr && rawGlobal.combEnable->load (std::memory_order_relaxed) > 0.5f;
    const int bbdSt   = rawGlobal.bbdStages != nullptr ? juce::roundToInt (rawGlobal.bbdStages->load (std::memory_order_relaxed)) : 0;
    const int sprM    = rawGlobal.springMode != nullptr ? juce::roundToInt (rawGlobal.springMode->load (std::memory_order_relaxed)) : 0;
    const float sprA  = rawGlobal.springAmt != nullptr ? rawGlobal.springAmt->load (std::memory_order_relaxed) : 0.0f;
    const float ensA  = rawGlobal.tubeEnsembleAmt != nullptr ? rawGlobal.tubeEnsembleAmt->load (std::memory_order_relaxed) : 0.0f;
    const float cdA   = rawGlobal.cdSkipAmt != nullptr ? rawGlobal.cdSkipAmt->load (std::memory_order_relaxed) : 0.0f;
    const float cmosA = rawGlobal.cmosBendAmt != nullptr ? rawGlobal.cmosBendAmt->load (std::memory_order_relaxed) : 0.0f;
    const int splN    = rawGlobal.reelSplices != nullptr ? juce::roundToInt (rawGlobal.reelSplices->load (std::memory_order_relaxed)) : 1;
    const float gSl   = rawGlobal.geneSlide != nullptr ? rawGlobal.geneSlide->load (std::memory_order_relaxed) : 0.0f;
    const float gSp   = rawGlobal.sparScatter != nullptr ? rawGlobal.sparScatter->load (std::memory_order_relaxed) : 0.0f;
    const int ramM    = rawGlobal.ramMode != nullptr ? juce::roundToInt (rawGlobal.ramMode->load (std::memory_order_relaxed)) : 0;
    const float blurA = rawGlobal.halfSpeedBlur != nullptr ? rawGlobal.halfSpeedBlur->load (std::memory_order_relaxed) : 0.0f;
    const float wearA = rawGlobal.overdubWear != nullptr ? rawGlobal.overdubWear->load (std::memory_order_relaxed) : 0.0f;
    const float inrA  = rawGlobal.motorInertia != nullptr ? rawGlobal.motorInertia->load (std::memory_order_relaxed) : 0.0f;
    const float ptA   = rawGlobal.dualPtChaos != nullptr ? rawGlobal.dualPtChaos->load (std::memory_order_relaxed) : 0.0f;
    const float chrA  = rawGlobal.chromaAmt != nullptr ? rawGlobal.chromaAmt->load (std::memory_order_relaxed) : 0.0f;
    const int tprM    = rawGlobal.tapPitchResMode != nullptr ? juce::roundToInt (rawGlobal.tapPitchResMode->load (std::memory_order_relaxed)) : 0;
    const float tprX  = rawGlobal.tapPitchResMix != nullptr ? rawGlobal.tapPitchResMix->load (std::memory_order_relaxed) : 0.0f;
    const float fgT   = rawGlobal.fbGateThreshDb != nullptr ? rawGlobal.fbGateThreshDb->load (std::memory_order_relaxed) : -72.0f;
    const float frD   = rawGlobal.fbReturnDelayMs != nullptr ? rawGlobal.fbReturnDelayMs->load (std::memory_order_relaxed) : 0.0f;
    const float tDrp  = rawGlobal.tapeDropouts != nullptr ? rawGlobal.tapeDropouts->load (std::memory_order_relaxed) : 0.0f;
    const float tDst  = rawGlobal.tapeDust != nullptr ? rawGlobal.tapeDust->load (std::memory_order_relaxed) : 0.0f;
    bool anyPortal = false;
    for (int p = 0; p < kNumPortals; ++p)
        if (rawGlobal.portalLvl[static_cast<size_t> (p)] != nullptr && rawGlobal.portalLvl[static_cast<size_t> (p)]->load (std::memory_order_relaxed) > 0.005f)
            anyPortal = true;

    return pm != 0 || (cm != 0 && cmx > 0.005f) || adt || std > 0.005f
        || ips != 0 || std::abs (az) > 0.005f || xt > 0.005f || dolb
        || mem || led || lst > 0.5f || let > 0.5f || mpe || bjm != 0
        || mlm > 0.005f || drp > 0.005f || trm > 0.005f || swv > 0.005f
        || (slm != 0 && sld > 0.005f) || tsm != 0 || sqm != 0 || anyRobot
        || nwp > 0.005f || esw > 0.005f || brk > 0.005f || mfz > 0.005f
        || combOn || bbdSt != 0 || (sprM != 0 && sprA > 0.005f) || ensA > 0.005f
        || cdA > 0.005f || cmosA > 0.005f || splN > 1 || gSl > 0.005f || gSp > 0.005f
        || ramM != 0 || blurA > 0.005f || wearA > 0.005f || inrA > 0.005f
        || ptA > 0.005f || chrA > 0.005f || (tprM != 0 && tprX > 0.005f)
        || anyPortal || fgT > -71.5f || frD > 0.5f || tDrp > 0.005f || tDst > 0.005f;
}

bool MegaDelayProcessor::isMemoryScanEnabled() const noexcept
{
    return rawGlobal.memScanEnable != nullptr && rawGlobal.memScanEnable->load (std::memory_order_relaxed) > 0.5f;
}

void MegaDelayProcessor::ensureMemoryScanReady()
{
    rollingMemory.ensureAllocatedOffThread();
}

void MegaDelayProcessor::scaleBaseTimeByFactor (float factor)
{
    const float safeF = juce::jlimit (0.125f, 8.0f, factor);
    if (! isTempoSyncEnabled())
    {
        if (auto* p = apvts.getParameter ("timeMs"))
        {
            const float cur = rawGlobal.timeMs != nullptr ? rawGlobal.timeMs->load (std::memory_order_relaxed) : 500.0f;
            const float next = juce::jlimit (1.0f, static_cast<float> (kMaxDelaySec * 1000.0), cur * safeF);
            p->beginChangeGesture();
            p->setValueNotifyingHost (p->convertTo0to1 (next));
            p->endChangeGesture();
        }
        return;
    }

    // In DAW Tempo Sync mode, halve or double every active tap's subdivision / free ratio
    const int active = getActiveTapCount();
    for (int t = 0; t < active; ++t)
    {
        const auto& rp = rawTaps[static_cast<size_t> (t)];
        const bool isFree = rp.freeTime != nullptr && rp.freeTime->load (std::memory_order_relaxed) > 0.5f;
        if (isFree)
        {
            const float curR = rp.freeRatio != nullptr ? rp.freeRatio->load (std::memory_order_relaxed) : 1.0f;
            const float nextR = juce::jlimit (0.0005f, 18.0f, curR * safeF);
            if (auto* fr = apvts.getParameter (tapParamId (t, "freeRatio")))
            {
                fr->beginChangeGesture();
                fr->setValueNotifyingHost (fr->convertTo0to1 (nextR));
                fr->endChangeGesture();
            }
        }
        else
        {
            const int curIdx = rp.subdiv != nullptr ? juce::jlimit (0, kNumSubdivs - 1, juce::roundToInt (rp.subdiv->load (std::memory_order_relaxed))) : 8;
            const float targetMult = kSubdivTable[static_cast<size_t> (curIdx)].multiplier * safeF;
            int bestIdx = curIdx;
            float bestDist = 1.0e9f;
            for (int s = 0; s < kNumSubdivs; ++s)
            {
                const float d = std::abs (kSubdivTable[static_cast<size_t> (s)].multiplier - targetMult);
                if (d < bestDist)
                {
                    bestDist = d;
                    bestIdx = s;
                }
            }
            if (auto* sp = apvts.getParameter (tapParamId (t, "subdiv")))
            {
                sp->beginChangeGesture();
                sp->setValueNotifyingHost (sp->convertTo0to1 (static_cast<float> (bestIdx)));
                sp->endChangeGesture();
            }
        }
    }
}

bool MegaDelayProcessor::hasActiveHarmonySettings() const
{
    const int sm     = rawGlobal.scaleMode != nullptr ? juce::roundToInt (rawGlobal.scaleMode->load (std::memory_order_relaxed)) : 0;
    const float oSub = rawGlobal.octSubMix != nullptr ? rawGlobal.octSubMix->load (std::memory_order_relaxed) : 0.0f;
    const float oUp1 = rawGlobal.octUp1Mix != nullptr ? rawGlobal.octUp1Mix->load (std::memory_order_relaxed) : 0.0f;
    const float oUp2 = rawGlobal.octUp2Mix != nullptr ? rawGlobal.octUp2Mix->load (std::memory_order_relaxed) : 0.0f;
    const float dSz  = rawGlobal.diffSize != nullptr ? rawGlobal.diffSize->load (std::memory_order_relaxed) : 1.0f;
    const float slm  = rawGlobal.slurmAmt != nullptr ? rawGlobal.slurmAmt->load (std::memory_order_relaxed) : 0.0f;
    const float rpn  = rawGlobal.recPanAmt != nullptr ? rawGlobal.recPanAmt->load (std::memory_order_relaxed) : 0.0f;
    const int envT   = rawGlobal.envFollowTarget != nullptr ? juce::roundToInt (rawGlobal.envFollowTarget->load (std::memory_order_relaxed)) : 0;
    const float envD = rawGlobal.envFollowDepth != nullptr ? rawGlobal.envFollowDepth->load (std::memory_order_relaxed) : 0.0f;
    bool anyMeta = false;
    for (int s = 0; s < kNumMetaSlots; ++s)
        if (hasMetaSnapshot (s))
            anyMeta = true;
    return sm != 0 || oSub > 0.005f || oUp1 > 0.005f || oUp2 > 0.005f
        || std::abs (dSz - 1.0f) > 0.01f || slm > 0.005f || std::abs (rpn) > 0.005f
        || (envT != 0 && std::abs (envD) > 0.005f) || anyMeta;
}

//==============================================================================
// Zone B Performance: Tempo Sync, Tap Tempo, Strum Capture, Tapography, Patterns
//==============================================================================
bool MegaDelayProcessor::isTempoSyncEnabled() const noexcept
{
    return rawGlobal.tempoSync != nullptr && rawGlobal.tempoSync->load (std::memory_order_relaxed) > 0.5f;
}

float MegaDelayProcessor::getEffectiveBaseTimeMs() const noexcept
{
    const float masterMs = rawGlobal.timeMs != nullptr
                               ? juce::jmax (1.0f, rawGlobal.timeMs->load (std::memory_order_relaxed))
                               : 500.0f;
    if (isTempoSyncEnabled() && hostBpmValid.load (std::memory_order_relaxed))
    {
        const double bpm = juce::jlimit (20.0, 400.0, lastHostBpm.load (std::memory_order_relaxed));
        return static_cast<float> (60000.0 / bpm);
    }
    return masterMs;
}

void MegaDelayProcessor::resetTapTempoHistory() noexcept
{
    const juce::ScopedLock sl (tapTempoLock);
    tapTempoCount = 0;
}

float MegaDelayProcessor::recordTapTempo (double timestampSec, int localTapIndex)
{
    double avgIntervalSec = 0.0;
    {
        const juce::ScopedLock sl (tapTempoLock);
        if (tapTempoCount > 0)
        {
            const double dt = timestampSec - tapTempoTimes[static_cast<size_t> (tapTempoCount - 1)];
            if (dt <= 0.02 || dt > 3.2)
                tapTempoCount = 0;
        }

        if (tapTempoCount < static_cast<int> (tapTempoTimes.size()))
        {
            tapTempoTimes[static_cast<size_t> (tapTempoCount++)] = timestampSec;
        }
        else
        {
            for (size_t k = 1; k < tapTempoTimes.size(); ++k)
                tapTempoTimes[k - 1] = tapTempoTimes[k];
            tapTempoTimes.back() = timestampSec;
        }

        if (tapTempoCount >= 2)
        {
            const double span = tapTempoTimes[static_cast<size_t> (tapTempoCount - 1)] - tapTempoTimes[0];
            avgIntervalSec = span / static_cast<double> (tapTempoCount - 1);
        }
    }

    if (avgIntervalSec <= 0.0)
        return getEffectiveBaseTimeMs();

    const float newMs = juce::jlimit (20.0f, 9000.0f, static_cast<float> (avgIntervalSec * 1000.0));
    const bool localMode = rawGlobal.tapTempoMode != nullptr
                        && juce::roundToInt (rawGlobal.tapTempoMode->load (std::memory_order_relaxed)) == 1;
    if (localMode)
    {
        const int targetTap = juce::jlimit (0, getActiveTapCount() - 1, localTapIndex);
        if (auto* ft = apvts.getParameter (tapParamId (targetTap, "freeTime")))
            ft->beginChangeGesture();
        if (auto* fr = apvts.getParameter (tapParamId (targetTap, "freeRatio")))
            fr->beginChangeGesture();
        setTapFreeDelayMs (targetTap, newMs);
        if (auto* fr = apvts.getParameter (tapParamId (targetTap, "freeRatio")))
            fr->endChangeGesture();
        if (auto* ft = apvts.getParameter (tapParamId (targetTap, "freeTime")))
            ft->endChangeGesture();
    }
    else if (auto* timeParam = apvts.getParameter ("timeMs"))
    {
        timeParam->beginChangeGesture();
        timeParam->setValueNotifyingHost (timeParam->convertTo0to1 (newMs));
        timeParam->endChangeGesture();
    }
    return newMs;
}

float MegaDelayProcessor::triggerTapTempo (int localTapIndex)
{
    return recordTapTempo (juce::Time::getMillisecondCounterHiRes() * 0.001, localTapIndex);
}

void MegaDelayProcessor::armStrumCapture (bool armed) noexcept
{
    if (armed)
    {
        strumReadyToCommit.store (false, std::memory_order_release);
        strumCount.store (0, std::memory_order_release);
        strumSampleCounter = 0;
        strumLastHitSample = -1000000;
        strumSlowEnv = 0.0f;
        strumArmed.store (true, std::memory_order_release);
    }
    else
    {
        strumArmed.store (false, std::memory_order_release);
        if (strumCount.load (std::memory_order_acquire) >= 2)
            strumReadyToCommit.store (true, std::memory_order_release);
    }
}

bool MegaDelayProcessor::commitPendingStrumCapture()
{
    if (! strumReadyToCommit.exchange (false, std::memory_order_acq_rel))
        return false;

    const int count = juce::jlimit (0, kMaxTaps + 1, strumCount.load (std::memory_order_acquire));
    if (count < 2)
        return false;

    const int numTapsCaptured = juce::jlimit (kMinTaps, kMaxTaps, count - 1);
    const float t0 = strumHitTimeMs[0];
    if (auto* sp = apvts.getParameter ("spacingMode"))
    {
        sp->beginChangeGesture();
        sp->setValueNotifyingHost (sp->convertTo0to1 (0.0f)); // Subdiv so freeRatio governs exact captured times
        sp->endChangeGesture();
    }

    const int active = getActiveTapCount();
    const int mapCount = juce::jmin (active, count - 1);
    for (int i = 0; i < mapCount; ++i)
    {
        const float relMs = juce::jlimit (10.0f, 9000.0f, strumHitTimeMs[static_cast<size_t> (i + 1)] - t0);
        setTapFreeDelayMs (i, relMs);
        const float vel = juce::jlimit (0.15f, 1.0f, strumHitVel[static_cast<size_t> (i + 1)]);
        const float g = juce::jlimit (0.25f, 1.45f, 0.25f + vel * 1.05f);
        if (auto* gp = apvts.getParameter (tapParamId (i, "gain")))
        {
            gp->beginChangeGesture();
            gp->setValueNotifyingHost (gp->convertTo0to1 (g));
            gp->endChangeGesture();
        }
    }

    if (numTapsCaptured < active && mapCount >= kMinTaps)
        setActiveTapCount (mapCount);

    return true;
}

void MegaDelayProcessor::clearTapographicSession() noexcept
{
    const juce::ScopedLock sl (tapoLock);
    tapoSessionCount = 0;
}

int MegaDelayProcessor::getTapographicHitCount() const noexcept
{
    const juce::ScopedLock sl (tapoLock);
    return tapoSessionCount;
}

int MegaDelayProcessor::recordTapographicHit (float velocity01, double timestampSec)
{
    const float vel = juce::jlimit (0.05f, 1.0f, velocity01);
    int recordedTaps = 0;
    std::array<float, kMaxTaps> relMs {};
    std::array<float, kMaxTaps> vels {};

    {
        const juce::ScopedLock sl (tapoLock);
        if (tapoSessionCount > 0)
        {
            const double dt = timestampSec - tapoSessionTimes[static_cast<size_t> (tapoSessionCount - 1)];
            if (dt < 0.005 || dt > 4.0)
                tapoSessionCount = 0;
        }
        if (tapoSessionCount >= static_cast<int> (tapoSessionTimes.size()))
            tapoSessionCount = 0;

        tapoSessionTimes[static_cast<size_t> (tapoSessionCount)] = timestampSec;
        tapoSessionVels[static_cast<size_t> (tapoSessionCount)] = vel;
        ++tapoSessionCount;

        if (tapoSessionCount >= 2)
        {
            const double t0 = tapoSessionTimes[0];
            recordedTaps = juce::jmin (kMaxTaps, tapoSessionCount - 1);
            for (int i = 0; i < recordedTaps; ++i)
            {
                relMs[static_cast<size_t> (i)] = juce::jlimit (
                    10.0f, 9000.0f, static_cast<float> ((tapoSessionTimes[static_cast<size_t> (i + 1)] - t0) * 1000.0));
                vels[static_cast<size_t> (i)] = tapoSessionVels[static_cast<size_t> (i + 1)];
            }
        }
    }

    if (recordedTaps >= 1)
    {
        if (auto* sp = apvts.getParameter ("spacingMode"))
            sp->setValueNotifyingHost (sp->convertTo0to1 (0.0f));

        const int targetActive = juce::jlimit (kMinTaps, kMaxTaps, recordedTaps);
        if (recordedTaps > getActiveTapCount())
            setActiveTapCount (targetActive);

        const int i = recordedTaps - 1;
        setTapFreeDelayMs (i, relMs[static_cast<size_t> (i)]);
        const float v = vels[static_cast<size_t> (i)];
        const float tapGain = juce::jlimit (0.20f, 1.50f, 0.20f + v * 1.25f);
        const float tapCut  = juce::jlimit (1600.0f, 18000.0f, 1600.0f * std::pow (18000.0f / 1600.0f, v));
        if (auto* gp = apvts.getParameter (tapParamId (i, "gain")))
        {
            gp->beginChangeGesture();
            gp->setValueNotifyingHost (gp->convertTo0to1 (tapGain));
            gp->endChangeGesture();
        }
        if (auto* hp = apvts.getParameter (tapParamId (i, "hiCut")))
        {
            hp->beginChangeGesture();
            hp->setValueNotifyingHost (hp->convertTo0to1 (tapCut));
            hp->endChangeGesture();
        }
    }

    return recordedTaps;
}

void MegaDelayProcessor::storeTapographicBank (int bankIndex)
{
    if (bankIndex < 0 || bankIndex >= kNumTapoBanks)
        return;

    TapographicBank bank;
    bank.valid = true;
    bank.numHits = getActiveTapCount();
    for (int i = 0; i < kMaxTaps; ++i)
    {
        bank.delayMs[static_cast<size_t> (i)] = juce::jmax (1.0f, getTapEffectiveDelayMs (i));
        bank.gains[static_cast<size_t> (i)] = rawTaps[static_cast<size_t> (i)].gain->load (std::memory_order_relaxed);
        bank.hiCutHz[static_cast<size_t> (i)] = rawTaps[static_cast<size_t> (i)].hiCut->load (std::memory_order_relaxed);
    }
    const juce::ScopedLock sl (tapoLock);
    tapoBanks[static_cast<size_t> (bankIndex)] = bank;
}

bool MegaDelayProcessor::recallTapographicBank (int bankIndex)
{
    if (bankIndex < 0 || bankIndex >= kNumTapoBanks)
        return false;

    TapographicBank bank;
    {
        const juce::ScopedLock sl (tapoLock);
        bank = tapoBanks[static_cast<size_t> (bankIndex)];
    }
    if (! bank.valid || bank.numHits < kMinTaps)
        return false;

    setActiveTapCount (bank.numHits);
    if (auto* sp = apvts.getParameter ("spacingMode"))
        sp->setValueNotifyingHost (sp->convertTo0to1 (0.0f));
    for (int i = 0; i < bank.numHits; ++i)
    {
        setTapFreeDelayMs (i, bank.delayMs[static_cast<size_t> (i)]);
        setPresetFloat (apvts, tapParamId (i, "gain"), bank.gains[static_cast<size_t> (i)]);
        setPresetFloat (apvts, tapParamId (i, "hiCut"), bank.hiCutHz[static_cast<size_t> (i)]);
    }
    return true;
}

bool MegaDelayProcessor::hasTapographicBank (int bankIndex) const
{
    if (bankIndex < 0 || bankIndex >= kNumTapoBanks)
        return false;
    const juce::ScopedLock sl (tapoLock);
    return tapoBanks[static_cast<size_t> (bankIndex)].valid;
}

void MegaDelayProcessor::applyRoutingPattern (int patternIndex)
{
    const int active = getActiveTapCount();
    for (int i = 1; i < active; ++i)
    {
        float blend = 0.0f;
        switch (patternIndex)
        {
            case 0: // All Parallel
                blend = 0.0f;
                break;
            case 1: // All Serial
                blend = 1.0f;
                break;
            case 2: // Pairs (2xN: 0->1, 2->3, 4->5...)
                blend = (i % 2 == 1) ? 1.0f : 0.0f;
                break;
            case 3: // Quads (4x4 cascades: roots at 0, 4, 8, 12)
                blend = (i % 4 == 0) ? 0.0f : 1.0f;
                break;
            case 4: // Pyramid (growing serial runs: 1, 2, 3, 4...)
                blend = (i == 1 || i == 3 || i == 6 || i == 10 || i == 15) ? 0.0f : 1.0f;
                break;
            case 5: // Dual Split (two equal serial chains)
                blend = (i == juce::jmax (1, active / 2)) ? 0.0f : 1.0f;
                break;
            case 6: // Progressive 50/50 Hybrid Ramp
                blend = static_cast<float> (i) / static_cast<float> (juce::jmax (1, active - 1));
                break;
            default:
                blend = 0.0f;
                break;
        }
        setTapSerialBlendParam (i, blend);
    }
}

void MegaDelayProcessor::randomizeSerialPattern (uint32_t seed)
{
    if (seed != 0u)
        psRandomState = seed;
    const int active = getActiveTapCount();
    for (int i = 1; i < active; ++i)
    {
        uint32_t x = psRandomState;
        x ^= x << 13;
        x ^= x >> 17;
        x ^= x << 5;
        psRandomState = x != 0u ? x : 0x51a7f3c9u;
        const float r = static_cast<float> (psRandomState & 0xffffu) / 65535.0f;
        // Quantize to crisp 0 / 0.5 / 1.0 musical routing nodes
        const float blend = (r < 0.38f) ? 0.0f : ((r < 0.62f) ? 0.5f : 1.0f);
        setTapSerialBlendParam (i, blend);
    }
}

void MegaDelayProcessor::applyTapPolarityPreset (int presetIndex)
{
    const int active = getActiveTapCount();
    for (int i = 0; i < active; ++i)
    {
        bool inv = false;
        switch (presetIndex)
        {
            case 0: inv = false; break;                       // All +
            case 1: inv = (i % 2 == 1); break;                // Alt +-+-
            case 2: inv = ((i / 2) % 2 == 1); break;          // Pairs ++--
            case 3: inv = (i >= juce::jmax (1, active / 2)); break; // Split ++--
            case 4: inv = true; break;                        // Invert All
            default: inv = false; break;
        }
        if (auto* p = apvts.getParameter (tapParamId (i, "phase")))
        {
            p->beginChangeGesture();
            p->setValueNotifyingHost (inv ? 1.0f : 0.0f);
            p->endChangeGesture();
        }
    }
}

namespace
{
bool isMorphExcludedParamId (const juce::String& id)
{
    return id == "abMorph" || id == "metaScan" || id == "numTaps" || id == "killDry" || id == "trails" || id == "freeze"
        || id == "seqMode" || id == "seqRateHz" || id == "seqSmooth" || id.startsWith ("robot");
}
} // namespace

void MegaDelayProcessor::captureMorphSnapshot (int slotIndex)
{
    if (slotIndex < 0 || slotIndex > 1)
        return;

    std::vector<std::pair<juce::String, float>> captured;
    for (auto* p : getParameters())
    {
        if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (p))
        {
            const auto id = ranged->getParameterID();
            if (! isMorphExcludedParamId (id))
                captured.emplace_back (id, ranged->convertFrom0to1 (ranged->getValue()));
        }
    }

    const int otherIdx = 1 - slotIndex;
    {
        const juce::ScopedLock sl (morphLock);
        morphSnapshots[static_cast<size_t> (slotIndex)].valid = true;
        morphSnapshots[static_cast<size_t> (slotIndex)].values = captured;
        if (! morphSnapshots[static_cast<size_t> (otherIdx)].valid)
        {
            morphSnapshots[static_cast<size_t> (otherIdx)].valid = true;
            morphSnapshots[static_cast<size_t> (otherIdx)].values = captured;
        }
    }

    suppressMorphPoll = true;
    const float targetPos = (slotIndex == 0) ? 0.0f : 1.0f;
    lastAppliedAbMorph = targetPos;
    if (auto* morphParam = apvts.getParameter ("abMorph"))
        morphParam->setValueNotifyingHost (targetPos);
    suppressMorphPoll = false;
}

bool MegaDelayProcessor::hasMorphSnapshot (int slotIndex) const
{
    if (slotIndex < 0 || slotIndex > 1)
        return false;
    const juce::ScopedLock sl (morphLock);
    return morphSnapshots[static_cast<size_t> (slotIndex)].valid;
}

void MegaDelayProcessor::applyMorphPosition (float morphNormalized)
{
    const float t = juce::jlimit (0.0f, 1.0f, morphNormalized);

    MorphSnapshot snapA, snapB;
    {
        const juce::ScopedLock sl (morphLock);
        snapA = morphSnapshots[0];
        snapB = morphSnapshots[1];
    }

    suppressMorphPoll = true;
    lastAppliedAbMorph = t;
    if (auto* morphParam = apvts.getParameter ("abMorph"))
        morphParam->setValueNotifyingHost (t);
    suppressMorphPoll = false;

    if (! snapA.valid || ! snapB.valid || snapA.values.size() != snapB.values.size())
        return;

    for (size_t i = 0; i < snapA.values.size(); ++i)
    {
        const auto& id = snapA.values[i].first;
        const float valA = snapA.values[i].second;
        const float valB = snapB.values[i].second;
        if (auto* ranged = apvts.getParameter (id))
        {
            float targetPlain = valA;
            if (dynamic_cast<juce::AudioParameterFloat*> (ranged) != nullptr)
                targetPlain = valA + t * (valB - valA);
            else
                targetPlain = (t < 0.5f) ? valA : valB;

            ranged->setValueNotifyingHost (ranged->convertTo0to1 (targetPlain));
        }
    }

    if (rawGlobal.vstMacro != nullptr)
        applyVstMacroEscalation (rawGlobal.vstMacro->load (std::memory_order_relaxed));
}

void MegaDelayProcessor::pollMorphAutomation()
{
    if (suppressMorphPoll || rawGlobal.abMorph == nullptr)
        return;

    const float val = rawGlobal.abMorph->load (std::memory_order_relaxed);
    if (std::abs (val - lastAppliedAbMorph) > 1.0e-4f)
    {
        if (hasMorphSnapshot (0) && hasMorphSnapshot (1))
            applyMorphPosition (val);
        else
            lastAppliedAbMorph = val;
    }
}

void MegaDelayProcessor::captureMetaSnapshot (int slotIndex)
{
    if (slotIndex < 0 || slotIndex >= kNumMetaSlots)
        return;

    std::vector<std::pair<juce::String, float>> captured;
    for (auto* p : getParameters())
    {
        if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (p))
        {
            const auto id = ranged->getParameterID();
            if (! isMorphExcludedParamId (id))
                captured.emplace_back (id, ranged->convertFrom0to1 (ranged->getValue()));
        }
    }

    const juce::ScopedLock sl (morphLock);
    metaSnapshots[static_cast<size_t> (slotIndex)].valid = true;
    metaSnapshots[static_cast<size_t> (slotIndex)].values = std::move (captured);
}

bool MegaDelayProcessor::hasMetaSnapshot (int slotIndex) const
{
    if (slotIndex < 0 || slotIndex >= kNumMetaSlots)
        return false;
    const juce::ScopedLock sl (morphLock);
    return metaSnapshots[static_cast<size_t> (slotIndex)].valid;
}

void MegaDelayProcessor::populateDefaultMetaSnapshots()
{
    // Save current state, capture 4 distinct factory voicings (Clean, Tape, Golden Wash, Reverse Shimmer), then restore
    auto backup = createStateXml();
    constexpr std::array<int, kNumMetaSlots> kSrcPrograms { 0, 1, 3, 6 };
    std::array<MorphSnapshot, kNumMetaSlots> built;
    for (int s = 0; s < kNumMetaSlots; ++s)
    {
        setCurrentProgram (kSrcPrograms[static_cast<size_t> (s)]);
        MorphSnapshot snap;
        snap.valid = true;
        for (auto* p : getParameters())
        {
            if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (p))
            {
                const auto id = ranged->getParameterID();
                if (! isMorphExcludedParamId (id))
                    snap.values.emplace_back (id, ranged->convertFrom0to1 (ranged->getValue()));
            }
        }
        built[static_cast<size_t> (s)] = std::move (snap);
    }
    if (backup != nullptr)
        loadStateFromXml (*backup);
    const juce::ScopedLock sl (morphLock);
    metaSnapshots = std::move (built);
}

void MegaDelayProcessor::applyMetaScanPosition (float scanNormalized)
{
    const float pos = juce::jlimit (0.0f, 1.0f, scanNormalized);

    std::vector<MorphSnapshot> activeSnaps;
    {
        const juce::ScopedLock sl (morphLock);
        for (const auto& ms : metaSnapshots)
            if (ms.valid && ! ms.values.empty())
                activeSnaps.push_back (ms);
    }

    suppressMetaPoll = true;
    lastAppliedMetaScan = pos;
    if (auto* scanParam = apvts.getParameter ("metaScan"))
        scanParam->setValueNotifyingHost (pos);
    suppressMetaPoll = false;

    if (activeSnaps.size() < 2)
        return;

    const float scaled = pos * static_cast<float> (activeSnaps.size() - 1);
    const size_t i0 = juce::jmin (activeSnaps.size() - 2, static_cast<size_t> (std::floor (scaled)));
    const size_t i1 = i0 + 1;
    const float localT = juce::jlimit (0.0f, 1.0f, scaled - static_cast<float> (i0));

    const auto& s0 = activeSnaps[i0];
    const auto& s1 = activeSnaps[i1];
    if (s0.values.size() != s1.values.size())
        return;

    suppressMorphPoll = true;
    for (size_t i = 0; i < s0.values.size(); ++i)
    {
        const auto& id = s0.values[i].first;
        const float v0 = s0.values[i].second;
        const float v1 = s1.values[i].second;
        if (auto* ranged = apvts.getParameter (id))
        {
            const float outVal = (dynamic_cast<juce::AudioParameterFloat*> (ranged) != nullptr)
                                     ? (v0 + localT * (v1 - v0))
                                     : ((localT < 0.5f) ? v0 : v1);
            ranged->setValueNotifyingHost (ranged->convertTo0to1 (outVal));
        }
    }
    suppressMorphPoll = false;

    if (rawGlobal.vstMacro != nullptr)
        applyVstMacroEscalation (rawGlobal.vstMacro->load (std::memory_order_relaxed));
}

void MegaDelayProcessor::pollMetaScanAutomation()
{
    if (suppressMetaPoll || rawGlobal.metaScan == nullptr)
        return;

    const float val = rawGlobal.metaScan->load (std::memory_order_relaxed);
    if (std::abs (val - lastAppliedMetaScan) > 1.0e-4f)
    {
        int validCount = 0;
        for (int s = 0; s < kNumMetaSlots; ++s)
            if (hasMetaSnapshot (s))
                ++validCount;
        if (validCount >= 2)
            applyMetaScanPosition (val);
        else
            lastAppliedMetaScan = val;
    }
}

// =============================================================================
// Zone C (#10): Clocked 8-Snapshot Sequencer & Per-Knob "Robot" Modulators
// =============================================================================
void MegaDelayProcessor::captureSeqSnapshot (int slotIndex)
{
    if (slotIndex < 0 || slotIndex >= kNumSeqSlots)
        return;

    std::vector<std::pair<juce::String, float>> captured;
    for (auto* p : getParameters())
    {
        if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (p))
        {
            const auto id = ranged->getParameterID();
            if (! isMorphExcludedParamId (id))
                captured.emplace_back (id, ranged->convertFrom0to1 (ranged->getValue()));
        }
    }

    const juce::ScopedLock sl (morphLock);
    seqSnapshots[static_cast<size_t> (slotIndex)].valid = true;
    seqSnapshots[static_cast<size_t> (slotIndex)].values = std::move (captured);
}

bool MegaDelayProcessor::hasSeqSnapshot (int slotIndex) const
{
    if (slotIndex < 0 || slotIndex >= kNumSeqSlots)
        return false;
    const juce::ScopedLock sl (morphLock);
    return seqSnapshots[static_cast<size_t> (slotIndex)].valid;
}

void MegaDelayProcessor::recallSeqSnapshot (int slotIndex)
{
    if (slotIndex < 0 || slotIndex >= kNumSeqSlots)
        return;

    MorphSnapshot snap;
    {
        const juce::ScopedLock sl (morphLock);
        snap = seqSnapshots[static_cast<size_t> (slotIndex)];
    }
    if (! snap.valid || snap.values.empty())
        return;

    seqCurrentStep.store (slotIndex, std::memory_order_release);
    suppressMorphPoll = true;
    suppressMetaPoll = true;
    suppressRigMacroPoll = true;
    for (const auto& kv : snap.values)
    {
        if (auto* ranged = apvts.getParameter (kv.first))
            ranged->setValueNotifyingHost (ranged->convertTo0to1 (kv.second));
    }
    suppressRigMacroPoll = false;
    suppressMetaPoll = false;
    suppressMorphPoll = false;
}

void MegaDelayProcessor::populateDefaultSeqSnapshots()
{
    auto backup = createStateXml();
    constexpr std::array<float, kNumSeqSlots> kTimes   { 180.0f, 240.0f, 320.0f, 440.0f, 520.0f, 360.0f, 260.0f, 150.0f };
    constexpr std::array<float, kNumSeqSlots> kHiCuts  { 12000.0f, 8000.0f, 5400.0f, 3600.0f, 2400.0f, 4800.0f, 9200.0f, 15000.0f };
    constexpr std::array<float, kNumSeqSlots> kPans    { -0.7f, -0.45f, -0.2f, 0.2f, 0.55f, 0.75f, 0.3f, -0.3f };
    std::array<MorphSnapshot, kNumSeqSlots> built;

    for (int s = 0; s < kNumSeqSlots; ++s)
    {
        setPresetFloat (apvts, "timeMs", kTimes[static_cast<size_t> (s)]);
        setPresetFloat (apvts, "tap0hiCut", kHiCuts[static_cast<size_t> (s)]);
        setPresetFloat (apvts, "tap0pan", kPans[static_cast<size_t> (s)]);
        setPresetBool  (apvts, "tap0reverse", (s % 4 == 3));
        MorphSnapshot snap;
        snap.valid = true;
        for (auto* p : getParameters())
        {
            if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (p))
            {
                const auto id = ranged->getParameterID();
                if (! isMorphExcludedParamId (id))
                    snap.values.emplace_back (id, ranged->convertFrom0to1 (ranged->getValue()));
            }
        }
        built[static_cast<size_t> (s)] = std::move (snap);
    }

    if (backup != nullptr)
        loadStateFromXml (*backup);
    const juce::ScopedLock sl (morphLock);
    seqSnapshots = std::move (built);
}

void MegaDelayProcessor::advanceSequencerSteps (int steps)
{
    std::vector<int> validSlots;
    {
        const juce::ScopedLock sl (morphLock);
        for (int s = 0; s < kNumSeqSlots; ++s)
            if (seqSnapshots[static_cast<size_t> (s)].valid)
                validSlots.push_back (s);
    }
    if (validSlots.empty())
    {
        populateDefaultSeqSnapshots();
        for (int s = 0; s < kNumSeqSlots; ++s)
            validSlots.push_back (s);
    }
    if (validSlots.size() == 1)
    {
        recallSeqSnapshot (validSlots[0]);
        return;
    }

    const int mode = rawGlobal.seqMode != nullptr ? juce::jlimit (0, 3, juce::roundToInt (rawGlobal.seqMode->load (std::memory_order_relaxed))) : 1;
    int cur = seqCurrentStep.load (std::memory_order_acquire);
    int posInValid = 0;
    for (size_t i = 0; i < validSlots.size(); ++i)
        if (validSlots[i] == cur)
            posInValid = static_cast<int> (i);

    const int count = static_cast<int> (validSlots.size());
    for (int st = 0; st < juce::jmax (1, steps); ++st)
    {
        seqPrevStep = validSlots[static_cast<size_t> (posInValid)];
        if (mode == 2) // Pendulum
        {
            posInValid += seqDir;
            if (posInValid >= count - 1) { posInValid = count - 1; seqDir = -1; }
            else if (posInValid <= 0)    { posInValid = 0;         seqDir = 1; }
        }
        else if (mode == 3) // Random
        {
            uint32_t x = seqRng; x ^= x << 13; x ^= x >> 17; x ^= x << 5;
            seqRng = x != 0u ? x : 0x73a19e2bu;
            posInValid = static_cast<int> (seqRng % static_cast<uint32_t> (count));
        }
        else // Forward
        {
            posInValid = (posInValid + 1) % count;
        }
    }

    const int nextSlot = validSlots[static_cast<size_t> (posInValid)];
    seqCurrentStep.store (nextSlot, std::memory_order_release);
    const float smooth = rawGlobal.seqSmooth != nullptr ? juce::jlimit (0.0f, 1.0f, rawGlobal.seqSmooth->load (std::memory_order_relaxed)) : 0.0f;
    if (smooth <= 0.02f)
    {
        seqGlideAlpha = 1.0f;
        recallSeqSnapshot (nextSlot);
    }
    else
    {
        seqGlideAlpha = 0.0f;
    }
}

juce::String MegaDelayProcessor::getRobotTargetParamId (int choiceIndex)
{
    static constexpr std::array<const char*, 12> kRobotTargetIds {{
        "", "timeMs", "feedback", "mix", "preampDrive", "echoDensity",
        "stereoWidth", "clockModDepth", "freqShiftHz", "masterFuzz", "tap0hiCut", "netWarpAmt"
    }};
    const int idx = juce::jlimit (0, static_cast<int> (kRobotTargetIds.size()) - 1, choiceIndex);
    return kRobotTargetIds[static_cast<size_t> (idx)];
}

void MegaDelayProcessor::setRobotCustomParamId (int slotIndex, const juce::String& paramId)
{
    if (slotIndex < 0 || slotIndex >= kNumRobots)
        return;
    const juce::ScopedLock sl (morphLock);
    robotCustomParamId[static_cast<size_t> (slotIndex)] = paramId.trim();
}

juce::String MegaDelayProcessor::getRobotCustomParamId (int slotIndex) const
{
    if (slotIndex < 0 || slotIndex >= kNumRobots)
        return {};
    const juce::ScopedLock sl (morphLock);
    return robotCustomParamId[static_cast<size_t> (slotIndex)];
}

void MegaDelayProcessor::pollSequencerAndRobots (double dtSec)
{
    const double safeDt = juce::jlimit (0.001, 0.25, dtSec);

    // 1. Clocked 8-Snapshot Sequencer
    const int seqM = rawGlobal.seqMode != nullptr ? juce::jlimit (0, 3, juce::roundToInt (rawGlobal.seqMode->load (std::memory_order_relaxed))) : 0;
    if (seqM > 0)
    {
        const double rate = rawGlobal.seqRateHz != nullptr ? juce::jlimit (0.1, 8.0, static_cast<double> (rawGlobal.seqRateHz->load (std::memory_order_relaxed))) : 1.0;
        seqClockPhase += rate * safeDt;
        if (seqClockPhase >= 1.0)
        {
            const int adv = static_cast<int> (std::floor (seqClockPhase));
            seqClockPhase -= static_cast<double> (adv);
            advanceSequencerSteps (adv);
        }

        const float smooth = rawGlobal.seqSmooth != nullptr ? juce::jlimit (0.0f, 1.0f, rawGlobal.seqSmooth->load (std::memory_order_relaxed)) : 0.0f;
        if (smooth > 0.02f && seqGlideAlpha < 1.0f)
        {
            const double glideSec = juce::jmax (0.04, static_cast<double> (smooth) / juce::jmax (0.25, rate));
            seqGlideAlpha = juce::jmin (1.0f, seqGlideAlpha + static_cast<float> (safeDt / glideSec));
            MorphSnapshot sPrev, sCur;
            {
                const juce::ScopedLock sl (morphLock);
                sPrev = seqSnapshots[static_cast<size_t> (juce::jlimit (0, kNumSeqSlots - 1, seqPrevStep))];
                sCur  = seqSnapshots[static_cast<size_t> (juce::jlimit (0, kNumSeqSlots - 1, seqCurrentStep.load (std::memory_order_acquire)))];
            }
            if (sPrev.valid && sCur.valid && sPrev.values.size() == sCur.values.size())
            {
                suppressMorphPoll = true;
                suppressMetaPoll = true;
                suppressRigMacroPoll = true;
                for (size_t i = 0; i < sCur.values.size(); ++i)
                {
                    if (auto* ranged = apvts.getParameter (sCur.values[i].first))
                    {
                        const float v0 = sPrev.values[i].second;
                        const float v1 = sCur.values[i].second;
                        const float outPlain = (dynamic_cast<juce::AudioParameterFloat*> (ranged) != nullptr)
                                                   ? (v0 + seqGlideAlpha * (v1 - v0))
                                                   : ((seqGlideAlpha < 0.5f) ? v0 : v1);
                        ranged->setValueNotifyingHost (ranged->convertTo0to1 (outPlain));
                    }
                }
                suppressRigMacroPoll = false;
                suppressMetaPoll = false;
                suppressMorphPoll = false;
            }
        }
    }

    // 2. Per-Knob "Robot" Modulators (LFO / Env / RevEnv / Ramp)
    const float envVal = juce::jlimit (0.0f, 1.0f, liveInputEnvPeak.load (std::memory_order_relaxed) * 1.8f);
    for (int r = 0; r < kNumRobots; ++r)
    {
        const auto idx = static_cast<size_t> (r);
        const int targetChoice = rawGlobal.robotTarget[idx] != nullptr ? juce::roundToInt (rawGlobal.robotTarget[idx]->load (std::memory_order_relaxed)) : 0;
        const int waveMode     = rawGlobal.robotWave[idx] != nullptr ? juce::jlimit (0, 3, juce::roundToInt (rawGlobal.robotWave[idx]->load (std::memory_order_relaxed))) : 0;
        const double rateHz    = rawGlobal.robotRate[idx] != nullptr ? juce::jlimit (0.05, 10.0, static_cast<double> (rawGlobal.robotRate[idx]->load (std::memory_order_relaxed))) : 0.75;
        const float depth      = rawGlobal.robotDepth[idx] != nullptr ? juce::jlimit (-1.0f, 1.0f, rawGlobal.robotDepth[idx]->load (std::memory_order_relaxed)) : 0.0f;

        juce::String customId;
        {
            const juce::ScopedLock sl (morphLock);
            customId = robotCustomParamId[idx];
        }
        const juce::String targetId = customId.isNotEmpty() ? customId : getRobotTargetParamId (targetChoice);
        if (targetId.isEmpty() || std::abs (depth) <= 0.002f)
        {
            robotActiveParamId[idx].clear();
            robotLastWrittenNorm[idx] = -1.0f;
            continue;
        }

        auto* ranged = apvts.getParameter (targetId);
        if (ranged == nullptr)
            continue;

        const float curNorm = ranged->getValue();
        if (robotActiveParamId[idx] != targetId)
        {
            robotActiveParamId[idx] = targetId;
            robotBaseNorm[idx] = curNorm;
            robotLastWrittenNorm[idx] = curNorm;
        }
        else if (robotLastWrittenNorm[idx] >= 0.0f && std::abs (curNorm - robotLastWrittenNorm[idx]) > 0.015f)
        {
            // User manually dragged the modulated knob — recenter robot around new base position
            robotBaseNorm[idx] = curNorm;
        }

        robotPhase[idx] += rateHz * safeDt;
        robotPhase[idx] -= std::floor (robotPhase[idx]);

        float modSignal = 0.0f; // bipolar [-1..+1] or unipolar [0..1]
        switch (waveMode)
        {
            case 0: // LFO sine
                modSignal = static_cast<float> (std::sin (juce::MathConstants<double>::twoPi * robotPhase[idx]));
                break;
            case 1: // Env follower
                modSignal = envVal;
                break;
            case 2: // Reverse Envelope (ducks down on loud input, rises in silence)
                modSignal = 1.0f - envVal;
                break;
            case 3: // Ramp sawtooth
            default:
                modSignal = static_cast<float> (2.0 * robotPhase[idx] - 1.0);
                break;
        }

        const float targetNorm = juce::jlimit (0.0f, 1.0f, robotBaseNorm[idx] + depth * 0.45f * modSignal);
        robotLastWrittenNorm[idx] = targetNorm;
        ranged->setValueNotifyingHost (targetNorm);
    }
}

juce::String MegaDelayProcessor::getTapCustomName (int tapIndex) const
{
    if (tapIndex < 0 || tapIndex >= kNumTaps)
        return {};

    const juce::ScopedLock sl (tapNamesLock);
    return customTapNames[static_cast<size_t> (tapIndex)];
}

void MegaDelayProcessor::setTapCustomName (int tapIndex, const juce::String& newName)
{
    if (tapIndex < 0 || tapIndex >= kNumTaps)
        return;

    auto trimmed = newName.trim().substring (0, 32);
    if (trimmed == juce::String (tapIndex + 1)
        || trimmed.equalsIgnoreCase ("T" + juce::String (tapIndex + 1))
        || trimmed.equalsIgnoreCase ("Tap " + juce::String (tapIndex + 1)))
    {
        trimmed.clear();
    }

    const juce::ScopedLock sl (tapNamesLock);
    customTapNames[static_cast<size_t> (tapIndex)] = trimmed;
}

bool MegaDelayProcessor::isTapUsingFreeTime (int index) const noexcept
{
    if (index < 0 || index >= kNumTaps)
        return false;
    const auto* ptr = rawTaps[static_cast<size_t> (index)].freeTime;
    return ptr != nullptr && ptr->load (std::memory_order_relaxed) > 0.5f;
}

void MegaDelayProcessor::setTapFreeDelayMs (int index, float delayMs)
{
    if (index < 0 || index >= kNumTaps)
        return;

    const float baseMs = juce::jmax (1.0f, getEffectiveBaseTimeMs());
    const float clampedMs = juce::jlimit (0.5f, static_cast<float> (kMaxDelaySec * 1000.0), delayMs);
    const auto& rp = rawTaps[static_cast<size_t> (index)];
    const int clkIdx = rp.clkRate != nullptr ? juce::jlimit (0, kNumTapClockRates - 1, juce::roundToInt (rp.clkRate->load (std::memory_order_relaxed))) : 3;
    const float tapClk = kTapClockRateTable[static_cast<size_t> (clkIdx)].multiplier;
    const float ratio = juce::jlimit (0.0005f, 18.0f, (clampedMs * tapClk) / baseMs);

    if (auto* ft = apvts.getParameter (tapParamId (index, "freeTime")))
        ft->setValueNotifyingHost (1.0f);
    if (auto* fr = apvts.getParameter (tapParamId (index, "freeRatio")))
        fr->setValueNotifyingHost (fr->convertTo0to1 (ratio));
}

void MegaDelayProcessor::clearTapFreeTime (int index)
{
    if (index < 0 || index >= kNumTaps)
        return;

    if (auto* ft = apvts.getParameter (tapParamId (index, "freeTime")))
        ft->setValueNotifyingHost (0.0f);
}

float MegaDelayProcessor::getTapEffectiveDelayMs (int index) const noexcept
{
    if (index < 0 || index >= kNumTaps)
        return 0.0f;

    const double sr = preparedSampleRate.load (std::memory_order_acquire);
    if (sr <= 0.0)
        return 0.0f;

    const auto& rp = rawTaps[static_cast<size_t> (index)];
    const int subdivIdx = juce::jlimit (0, kNumSubdivs - 1, juce::roundToInt (rp.subdiv->load (std::memory_order_relaxed)));
    const bool useFree = rp.freeTime != nullptr && rp.freeTime->load (std::memory_order_relaxed) > 0.5f;
    const float subdivMult = (useFree && rp.freeRatio != nullptr)
                                 ? rp.freeRatio->load (std::memory_order_relaxed)
                                 : kSubdivTable[static_cast<size_t> (subdivIdx)].multiplier;

    const float masterTimeMs = rawGlobal.timeMs->load (std::memory_order_relaxed);
    const bool useHostSync = isTempoSyncEnabled() && hostBpmValid.load (std::memory_order_relaxed);
    const double hostBpm = lastHostBpm.load (std::memory_order_relaxed);
    const int clkIdx = rp.clkRate != nullptr ? juce::jlimit (0, kNumTapClockRates - 1, juce::roundToInt (rp.clkRate->load (std::memory_order_relaxed))) : 3;
    const float tapClk = kTapClockRateTable[static_cast<size_t> (clkIdx)].multiplier;
    const bool hostBypass = rp.bypass->load (std::memory_order_relaxed) > 0.5f;
    const int spacingMode = rawGlobal.spacingMode != nullptr ? juce::roundToInt (rawGlobal.spacingMode->load (std::memory_order_relaxed)) : 0;
    const float dragAmt = rawGlobal.drag != nullptr ? rawGlobal.drag->load (std::memory_order_relaxed) : 0.0f;
    const bool delayOff = rawGlobal.delayOff != nullptr && rawGlobal.delayOff->load (std::memory_order_relaxed) > 0.5f;
    const float grooveSwing = rawGlobal.grooveSwing != nullptr ? rawGlobal.grooveSwing->load (std::memory_order_relaxed) : 0.0f;
    const float grooveFeel  = rawGlobal.grooveFeel != nullptr ? rawGlobal.grooveFeel->load (std::memory_order_relaxed) : 0.0f;
    const float tapSpread   = rawGlobal.tapSpread != nullptr ? rawGlobal.tapSpread->load (std::memory_order_relaxed) : 1.0f;
    const float tapSkew     = rawGlobal.tapSkew != nullptr ? rawGlobal.tapSkew->load (std::memory_order_relaxed) : 0.0f;
    const float tapRandom   = rawGlobal.tapRandom != nullptr ? rawGlobal.tapRandom->load (std::memory_order_relaxed) : 0.0f;
    const float netWarp     = rawGlobal.netWarpAmt != nullptr ? rawGlobal.netWarpAmt->load (std::memory_order_relaxed) : 0.0f;
    const int activeTaps = getActiveTapCount();

    const auto& slot = taps[static_cast<size_t> (index)].getSlot();
    const bool pluginActive = slot.hasInstance() && ! hostBypass;
    const int pluginLatency = slot.getLatencySamples();

    const float delaySamples = routing.computeTapDelaySamples (
        sr, masterTimeMs, useHostSync, hostBpm, subdivMult,
        pluginLatency, pluginActive, clock.getMaxDelaySamples(),
        spacingMode, index, activeTaps, dragAmt, delayOff, clock.getPerformanceTimeScale(),
        grooveSwing, grooveFeel, tapSpread, tapSkew, tapRandom, tapClk, netWarp);

    return static_cast<float> ((static_cast<double> (delaySamples) / sr) * 1000.0);
}

float MegaDelayProcessor::getTapTaperedGain (int index) const noexcept
{
    if (index < 0 || index >= kNumTaps)
        return 0.75f;

    const auto* gPtr = rawTaps[static_cast<size_t> (index)].gain;
    const float rawGain = gPtr != nullptr ? gPtr->load (std::memory_order_relaxed) : 0.75f;
    const float taperAmt = rawGlobal.taper != nullptr ? rawGlobal.taper->load (std::memory_order_relaxed) : 0.0f;
    const int accCurve = rawGlobal.accentCurve != nullptr ? juce::roundToInt (rawGlobal.accentCurve->load (std::memory_order_relaxed)) : 0;
    const float accDepth = rawGlobal.accentDepth != nullptr ? rawGlobal.accentDepth->load (std::memory_order_relaxed) : 0.5f;
    const int active = getActiveTapCount();
    return juce::jlimit (0.0f, 2.0f, rawGain * Layer2Routing::computeTaperGain (taperAmt, index, active)
                                             * Layer2Routing::computeAccentGain (accCurve, accDepth, index, active));
}

float MegaDelayProcessor::getTapCpuPercent (int index) const noexcept
{
    if (index < 0 || index >= kNumTaps)
        return 0.0f;

    return juce::jlimit (0.0f, 999.0f, tapCpuPct[static_cast<size_t> (index)].load (std::memory_order_relaxed));
}

uint64_t MegaDelayProcessor::getVisualStateHash (bool includeStats) const noexcept
{
    uint64_t h = 1469598103934665603ull;
    const auto mix = [&h] (uint64_t v)
    {
        h ^= v;
        h *= 1099511628211ull;
    };

    for (auto* p : apvts.processor.getParameters())
        mix (static_cast<uint64_t> (std::lround (p->getValue() * 1.0e6f)));

    const int active = getActiveTapCount();
    mix (static_cast<uint64_t> (active));

    for (int i = 0; i < active; ++i)
    {
        mix (static_cast<uint64_t> (std::lround (getTapEffectiveDelayMs (i) * 100.0f)));
        mix (static_cast<uint64_t> (std::lround (getTapTaperedGain (i) * 1.0e5f)));
        mix (static_cast<uint64_t> (taps[static_cast<size_t> (i)].isSleeping()));
        mix (static_cast<uint64_t> (taps[static_cast<size_t> (i)].getSlot().hasInstance()));
        mix (static_cast<uint64_t> (getTapCustomName (i).hashCode64()));
        mix (static_cast<uint64_t> (taps[static_cast<size_t> (i)].getSlot().getPluginName().hashCode64()));

        if (includeStats)
        {
            mix (static_cast<uint64_t> (std::lround (getTapCpuPercent (i))));
            mix (static_cast<uint64_t> (getTapMemoryBytes (i) >> 18));
        }
    }

    return h;
}

size_t MegaDelayProcessor::getTapMemoryBytes (int index) const noexcept
{
    if (index < 0 || index >= kNumTaps)
        return 0;

    const double sr = juce::jmax (1.0, preparedSampleRate.load (std::memory_order_acquire));
    const double delaySec = static_cast<double> (getTapEffectiveDelayMs (index)) * 0.001;
    const size_t delayWindowBytes = static_cast<size_t> (std::ceil (delaySec * sr)) * 2u * sizeof (float);
    const auto& tap = taps[static_cast<size_t> (index)];

    return tap.getBufferBytes() + tap.getSlot().getEstimatedRamBytes() + delayWindowBytes;
}

juce::AudioProcessorEditor* MegaDelayProcessor::createEditor()
{
    return new MegaDelayEditor (*this);
}

bool MegaDelayProcessor::isPresetFavorite (const juce::String& presetKey) const
{
    const juce::ScopedLock sl (favoritePresetsLock);
    return favoritePresetKeys.contains (presetKey);
}

void MegaDelayProcessor::togglePresetFavorite (const juce::String& presetKey)
{
    const auto clean = presetKey.trim();
    if (clean.isEmpty())
        return;

    juce::String serialized;
    {
        const juce::ScopedLock sl (favoritePresetsLock);
        const int idx = favoritePresetKeys.indexOf (clean);
        if (idx >= 0)
            favoritePresetKeys.remove (idx);
        else
            favoritePresetKeys.add (clean);
        serialized = favoritePresetKeys.joinIntoString ("|");
    }

    if (scannerProps != nullptr)
    {
        scannerProps->setValue ("favoritePresetKeys", serialized);
        scannerProps->saveIfNeeded();
    }
}

juce::StringArray MegaDelayProcessor::getFavoritePresetKeys() const
{
    const juce::ScopedLock sl (favoritePresetsLock);
    return favoritePresetKeys;
}

void MegaDelayProcessor::setUiZoomFactor (float zoom, bool persist)
{
    const float clamped = std::isfinite (zoom) ? juce::jlimit (0.75f, 1.5f, zoom) : 1.0f;
    uiZoomFactor.store (clamped, std::memory_order_release);
    if (persist && scannerProps != nullptr)
    {
        scannerProps->setValue ("uiZoom", static_cast<double> (clamped));
        scannerProps->saveIfNeeded();
    }
}

void MegaDelayProcessor::setLightThemeEnabled (bool light, bool persist)
{
    uiLightTheme.store (light, std::memory_order_release);
    if (persist && scannerProps != nullptr)
    {
        scannerProps->setValue ("uiLightTheme", light);
        scannerProps->saveIfNeeded();
    }
}

//==============================================================================
// MIDI Learn & Expression Pedal CC Mapping
//==============================================================================
juce::String MegaDelayProcessor::getMidiTargetDisplayName (const juce::String& targetId)
{
    if (targetId == "__warp")   return "WARP (Hold)";
    if (targetId == "__rubber") return "Rubber (Hold)";
    if (targetId == "__brake")  return "Brake (Hold)";
    if (targetId == "timeMs")   return "Time (ms)";
    if (targetId == "feedback") return "Feedback";
    if (targetId == "mix")      return "Mix";
    if (targetId == "rigMacro0") return "Rig Macro 1";
    if (targetId == "rigMacro1") return "Rig Macro 2";
    if (targetId == "rigMacro2") return "Rig Macro 3";
    if (targetId == "rigMacro3") return "Rig Macro 4";
    if (targetId == "vstMacro")  return "VST Macro";
    if (targetId == "abMorph")   return "A/B Morph";
    if (targetId == "duck")      return "Duck";
    if (targetId == "preampDrive") return "Preamp Drive";
    if (targetId == "echoDensity") return "Echo Density";
    if (targetId == "clockModDepth") return "Clock Mod Depth";
    if (targetId == "freqShiftHz") return "Freq Shift Hz";
    if (targetId == "masterFuzz") return "Master Fuzz";
    if (targetId == "combDecay") return "Comb Decay";
    return targetId;
}

void MegaDelayProcessor::syncMomentaryMidiCcAtomics()
{
    int wCc = -1, rCc = -1, bCc = -1;
    const juce::ScopedLock sl (midiMapLock);
    for (const auto& m : midiMappings)
    {
        if (m.targetId == "__warp")   wCc = m.ccNumber;
        if (m.targetId == "__rubber") rCc = m.ccNumber;
        if (m.targetId == "__brake")  bCc = m.ccNumber;
    }
    midiWarpCc.store (wCc, std::memory_order_relaxed);
    midiRubberCc.store (rCc, std::memory_order_relaxed);
    midiBrakeCc.store (bCc, std::memory_order_relaxed);
}

std::vector<MegaDelayProcessor::MidiCcMapping> MegaDelayProcessor::getMidiMappings() const
{
    const juce::ScopedLock sl (midiMapLock);
    return midiMappings;
}

void MegaDelayProcessor::addOrUpdateMidiMapping (const MidiCcMapping& mapping)
{
    if (mapping.targetId.trim().isEmpty())
        return;

    MidiCcMapping clean = mapping;
    clean.ccNumber = juce::jlimit (0, 127, clean.ccNumber);
    clean.channel  = juce::jlimit (0, 16, clean.channel);
    clean.targetId = clean.targetId.trim();
    clean.minVal   = juce::jlimit (0.0f, 1.0f, clean.minVal);
    clean.maxVal   = juce::jlimit (0.0f, 1.0f, clean.maxVal);

    {
        const juce::ScopedLock sl (midiMapLock);
        for (auto& existing : midiMappings)
        {
            if (existing.targetId == clean.targetId && existing.ccNumber == clean.ccNumber)
            {
                existing = clean;
                syncMomentaryMidiCcAtomics();
                return;
            }
        }
        // Replace existing mapping for the same target if learning a new CC
        for (auto& existing : midiMappings)
        {
            if (existing.targetId == clean.targetId)
            {
                existing = clean;
                syncMomentaryMidiCcAtomics();
                return;
            }
        }
        if (midiMappings.size() < 64)
            midiMappings.push_back (std::move (clean));
    }
    syncMomentaryMidiCcAtomics();
}

void MegaDelayProcessor::removeMidiMappingAt (int index)
{
    {
        const juce::ScopedLock sl (midiMapLock);
        if (index >= 0 && index < static_cast<int> (midiMappings.size()))
            midiMappings.erase (midiMappings.begin() + index);
    }
    syncMomentaryMidiCcAtomics();
}

void MegaDelayProcessor::removeMidiMappingsForTarget (const juce::String& targetId)
{
    {
        const juce::ScopedLock sl (midiMapLock);
        midiMappings.erase (std::remove_if (midiMappings.begin(), midiMappings.end(),
                                            [&] (const MidiCcMapping& m) { return m.targetId == targetId; }),
                            midiMappings.end());
    }
    syncMomentaryMidiCcAtomics();
}

void MegaDelayProcessor::clearMidiMappings()
{
    {
        const juce::ScopedLock sl (midiMapLock);
        midiMappings.clear();
        midiLearnTargetId.clear();
    }
    syncMomentaryMidiCcAtomics();
}

bool MegaDelayProcessor::hasMidiMappings() const
{
    const juce::ScopedLock sl (midiMapLock);
    return ! midiMappings.empty();
}

void MegaDelayProcessor::startMidiLearn (const juce::String& targetId)
{
    const juce::ScopedLock sl (midiMapLock);
    midiLearnTargetId = targetId.trim();
    midiLearnStartCounter = lastMidiCcCounter.load (std::memory_order_acquire);
}

void MegaDelayProcessor::cancelMidiLearn()
{
    const juce::ScopedLock sl (midiMapLock);
    midiLearnTargetId.clear();
}

bool MegaDelayProcessor::isMidiLearning() const
{
    const juce::ScopedLock sl (midiMapLock);
    return midiLearnTargetId.isNotEmpty();
}

juce::String MegaDelayProcessor::getMidiLearnTargetId() const
{
    const juce::ScopedLock sl (midiMapLock);
    return midiLearnTargetId;
}

void MegaDelayProcessor::pollMidiMappings()
{
    // 1. Check pending MIDI Learn capture
    juce::String learnedTarget;
    int learnedCc = -1;
    {
        const juce::ScopedLock sl (midiMapLock);
        if (midiLearnTargetId.isNotEmpty())
        {
            const uint32_t curCnt = lastMidiCcCounter.load (std::memory_order_acquire);
            if (curCnt != midiLearnStartCounter)
            {
                learnedCc = lastMidiCcNumber.load (std::memory_order_relaxed);
                learnedTarget = midiLearnTargetId;
                midiLearnTargetId.clear();
            }
        }
    }
    if (learnedTarget.isNotEmpty() && learnedCc >= 0 && learnedCc <= 127)
    {
        MidiCcMapping m;
        m.ccNumber = learnedCc;
        m.channel  = 0; // Omni by default so expression pedals work on any channel
        m.targetId = learnedTarget;
        m.minVal   = 0.0f;
        m.maxVal   = 1.0f;
        m.invert   = false;
        addOrUpdateMidiMapping (m);
    }

    // 2. Apply any changed CC values to mapped APVTS targets
    std::vector<MidiCcMapping> snapshot;
    {
        const juce::ScopedLock sl (midiMapLock);
        if (midiMappings.empty())
            return;
        snapshot = midiMappings;
    }

    for (size_t cc = 0; cc < 128; ++cc)
    {
        const uint32_t seq = midiCcSeq[cc].load (std::memory_order_acquire);
        if (seq == lastProcessedMidiCcSeq[cc])
            continue;
        lastProcessedMidiCcSeq[cc] = seq;

        const float rawNorm = juce::jlimit (0.0f, 1.0f, midiCcValues[cc].load (std::memory_order_relaxed));
        const int rxCh = midiCcLastCh[cc].load (std::memory_order_relaxed);

        for (const auto& m : snapshot)
        {
            if (m.ccNumber != static_cast<int> (cc))
                continue;
            if (m.channel > 0 && m.channel != rxCh)
                continue;

            const float shaped = m.invert ? (1.0f - rawNorm) : rawNorm;
            const float outNorm = juce::jlimit (0.0f, 1.0f, m.minVal + shaped * (m.maxVal - m.minVal));

            if (m.targetId == "__warp")
                setMomentaryWarp (outNorm >= 0.5f);
            else if (m.targetId == "__rubber")
                setMomentaryRubber (outNorm >= 0.5f);
            else if (m.targetId == "__brake")
                setMomentaryBrake (outNorm >= 0.5f);
            else if (auto* param = apvts.getParameter (m.targetId))
                param->setValueNotifyingHost (outNorm);
        }
    }
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new MegaDelayProcessor();
}
