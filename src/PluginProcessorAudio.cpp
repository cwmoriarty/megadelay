#include "PluginProcessor.h"
#include "ProcessorHelpers.h"
#include <chrono>

namespace
{
struct ConstexprMidiHzLut
{
    std::array<float, 129> hz {};
    constexpr ConstexprMidiHzLut() noexcept
    {
        constexpr double kSemi[12] = {
            1.0,
            1.0594630943592953,
            1.1224620483093730,
            1.1892071150027211,
            1.2599210498948732,
            1.3348398541700344,
            1.4142135623730951,
            1.4983070768766815,
            1.5874010519681994,
            1.6817928305074290,
            1.7817974362806785,
            1.8877486253633868
        };
        for (int m = 0; m <= 128; ++m)
        {
            const int rel = m - 69;
            const int oct = (rel >= 0) ? (rel / 12) : ((rel - 11) / 12);
            const int rem = rel - oct * 12;
            double v = 440.0 * kSemi[rem];
            if (oct > 0)
                v *= static_cast<double> (1 << oct);
            else if (oct < 0)
                v /= static_cast<double> (1 << (-oct));
            hz[static_cast<size_t> (m)] = static_cast<float> (v);
        }
    }

    inline float eval (float midiNote) const noexcept
    {
        const float c = juce::jlimit (0.0f, 127.999f, midiNote);
        const int i0 = static_cast<int> (c);
        const float f = c - static_cast<float> (i0);
        const float h0 = hz[static_cast<size_t> (i0)];
        return h0 + f * (hz[static_cast<size_t> (i0 + 1)] - h0);
    }
};
constexpr ConstexprMidiHzLut kMidiHzLut {};

bool evalMomentaryCcSpec (uint32_t packed, int rxCc, int rxCh, float rawNorm, bool& outHeld) noexcept
{
    if ((packed & (1u << 14)) == 0u)
        return false;
    const int mapCc = static_cast<int> (packed & 0x7fu);
    const int mapCh = static_cast<int> ((packed >> 7) & 0x1fu);
    if (rxCc != mapCc || (mapCh > 0 && mapCh != rxCh))
        return false;
    const bool inv = ((packed >> 15) & 1u) != 0u;
    const float minV = static_cast<float> ((packed >> 16) & 0xffu) / 255.0f;
    const float maxV = static_cast<float> ((packed >> 24) & 0xffu) / 255.0f;
    const float shaped = inv ? (1.0f - rawNorm) : rawNorm;
    const float outNorm = juce::jlimit (0.0f, 1.0f, minV + shaped * (maxV - minV));
    outHeld = (outNorm >= 0.5f);
    return true;
}
} // namespace


int MegaDelayProcessor::computeStablePdcSamples (int& outAdtLookahead) const noexcept
{
    const double sr = preparedSampleRate.load (std::memory_order_acquire);
    const bool adtEnable = rawGlobal.adtEnable != nullptr && rawGlobal.adtEnable->load (std::memory_order_relaxed) > 0.5f;
    outAdtLookahead = adtEnable ? juce::jmax (0, static_cast<int> (std::round (0.025 * sr))) : 0;

    if (sr <= 0.0)
        return 0;

    const int activeTaps = getActiveTapCount();

    // Fast path: if no active tap or global insert slot reports non-zero latency, host PDC is guaranteed 0.
    bool anyPluginLatency = false;
    for (int i = 0; i < activeTaps; ++i)
    {
        const auto idx = static_cast<size_t> (i);
        const auto& rp = rawTaps[idx];
        const bool hostBypass = rp.bypass != nullptr && rp.bypass->load (std::memory_order_relaxed) > 0.5f;
        const auto& slot = taps[idx].getSlot();
        if (slot.hasInstance() && ! hostBypass && slot.getLatencySamples() > 0)
        {
            anyPluginLatency = true;
            break;
        }
    }
    if (! anyPluginLatency)
    {
        for (int g = 0; g < kNumGlobalSlots; ++g)
        {
            const auto& gs = globalSlots[static_cast<size_t> (g)];
            if (gs.hasInstance() && gs.getLatencySamples() > 0)
            {
                anyPluginLatency = true;
                break;
            }
        }
    }
    if (! anyPluginLatency)
        return 0;
    const bool delayOff = rawGlobal.delayOff != nullptr && rawGlobal.delayOff->load (std::memory_order_relaxed) > 0.5f;
    const float masterTimeMs = rawGlobal.timeMs != nullptr ? rawGlobal.timeMs->load (std::memory_order_relaxed) : 500.0f;
    const bool useHostSync = isTempoSyncEnabled() && hostBpmValid.load (std::memory_order_acquire);
    const double hostBpm = lastHostBpm.load (std::memory_order_relaxed);
    const int spacingMode = rawGlobal.spacingMode != nullptr ? juce::roundToInt (rawGlobal.spacingMode->load (std::memory_order_relaxed)) : 0;
    const float dragAmt = rawGlobal.drag != nullptr ? rawGlobal.drag->load (std::memory_order_relaxed) : 0.0f;
    const float grooveSwing = rawGlobal.grooveSwing != nullptr ? rawGlobal.grooveSwing->load (std::memory_order_relaxed) : 0.0f;
    const float grooveFeel  = rawGlobal.grooveFeel != nullptr ? rawGlobal.grooveFeel->load (std::memory_order_relaxed) : 0.0f;
    const float tapSpread   = rawGlobal.tapSpread != nullptr ? rawGlobal.tapSpread->load (std::memory_order_relaxed) : 1.0f;
    const float tapSkew     = rawGlobal.tapSkew != nullptr ? rawGlobal.tapSkew->load (std::memory_order_relaxed) : 0.0f;
    const float tapRandom   = rawGlobal.tapRandom != nullptr ? rawGlobal.tapRandom->load (std::memory_order_relaxed) : 0.0f;
    const float netWarpAmt  = rawGlobal.netWarpAmt != nullptr ? rawGlobal.netWarpAmt->load (std::memory_order_relaxed) : 0.0f;
    const float stereoRatio = rawGlobal.stereoRatio != nullptr ? rawGlobal.stereoRatio->load (std::memory_order_relaxed) : 1.0f;
    const float stereoSpread = rawGlobal.stereoSpreadMs != nullptr ? rawGlobal.stereoSpreadMs->load (std::memory_order_relaxed) : 0.0f;
    const int leftDivIdx = rawGlobal.leftClockDiv != nullptr ? juce::jlimit (0, kNumLrClockDivs - 1, juce::roundToInt (rawGlobal.leftClockDiv->load (std::memory_order_relaxed))) : 3;
    const int rightDivIdx = rawGlobal.rightClockDiv != nullptr ? juce::jlimit (0, kNumLrClockDivs - 1, juce::roundToInt (rawGlobal.rightClockDiv->load (std::memory_order_relaxed))) : 3;
    const float leftClkRate = kLrClockDivTable[static_cast<size_t> (leftDivIdx)].multiplier;
    const float rightClkRate = kLrClockDivTable[static_cast<size_t> (rightDivIdx)].multiplier;
    const float maxDelaySamp = clock.getMaxDelaySamples();
    const float halfSpreadSamp = static_cast<float> (0.5 * static_cast<double> (stereoSpread) * 0.001 * sr);

    bool anySolo = false;
    for (int i = 0; i < activeTaps; ++i)
    {
        if (rawTaps[static_cast<size_t> (i)].solo != nullptr
            && rawTaps[static_cast<size_t> (i)].solo->load (std::memory_order_relaxed) > 0.5f)
        {
            anySolo = true;
            break;
        }
    }

    std::array<float, kNumTaps> minLrDelays {};
    std::array<float, kNumTaps> baseSerial {};
    std::array<int, kNumTaps> tapLats {};
    std::array<bool, kNumTaps> tapAudible {};

    for (int i = 0; i < activeTaps; ++i)
    {
        const auto idx = static_cast<size_t> (i);
        const auto& rp = rawTaps[idx];
        const bool hostBypass = rp.bypass != nullptr && rp.bypass->load (std::memory_order_relaxed) > 0.5f;
        const bool mk = rp.mute != nullptr && rp.mute->load (std::memory_order_relaxed) > 0.5f;
        const bool sk = rp.solo != nullptr && rp.solo->load (std::memory_order_relaxed) > 0.5f;
        tapAudible[idx] = ! mk && (! anySolo || sk);
        const auto& slot = taps[idx].getSlot();
        tapLats[idx] = (slot.hasInstance() && ! hostBypass) ? juce::jmax (0, slot.getLatencySamples()) : 0;
        baseSerial[idx] = (i == 0 || rp.serial == nullptr) ? 0.0f : juce::jlimit (0.0f, 1.0f, rp.serial->load (std::memory_order_relaxed));

        if (delayOff)
        {
            minLrDelays[idx] = 0.0f;
        }
        else
        {
            const int subdivIdx = rp.subdiv != nullptr ? juce::jlimit (0, kNumSubdivs - 1, juce::roundToInt (rp.subdiv->load (std::memory_order_relaxed))) : 8;
            const bool useFree = rp.freeTime != nullptr && rp.freeTime->load (std::memory_order_relaxed) > 0.5f;
            const float subdivMult = (useFree && rp.freeRatio != nullptr)
                                         ? rp.freeRatio->load (std::memory_order_relaxed)
                                         : kSubdivTable[static_cast<size_t> (subdivIdx)].multiplier;
            const int clkIdx = rp.clkRate != nullptr ? juce::jlimit (0, kNumTapClockRates - 1, juce::roundToInt (rp.clkRate->load (std::memory_order_relaxed))) : 3;
            const float tapClk = kTapClockRateTable[static_cast<size_t> (clkIdx)].multiplier;
            // Stable unmodulated delay (perfScale = 1.0f) so modulation/LFO sweeps never churn host PDC.
            const float baseD = routing.computeTapDelaySamples (
                sr, masterTimeMs, useHostSync, hostBpm, subdivMult,
                0, false, maxDelaySamp, spacingMode, i, activeTaps, dragAmt, false, 1.0f,
                grooveSwing, grooveFeel, tapSpread, tapSkew, tapRandom, tapClk, netWarpAmt);
            const float dL = juce::jlimit (0.0f, maxDelaySamp, (baseD / leftClkRate) - halfSpreadSamp);
            const float dR = juce::jlimit (0.0f, maxDelaySamp, ((baseD * stereoRatio) / rightClkRate) + halfSpreadSamp);
            minLrDelays[idx] = juce::jmin (dL, dR);
        }
    }

    int hostPdcSamples = 0;
    int i = 0;
    while (i < activeTaps)
    {
        const int root = i;
        int end = root;
        while (end + 1 < activeTaps && baseSerial[static_cast<size_t> (end + 1)] >= 0.5f)
            ++end;

        int prefixLat = 0;
        const int rootFloor = static_cast<int> (std::floor (minLrDelays[static_cast<size_t> (root)]));
        for (int k = root; k <= end; ++k)
        {
            const auto ki = static_cast<size_t> (k);
            prefixLat += tapLats[ki];
            if (tapAudible[ki])
            {
                // Serial path from root accumulates prefixLat; parallel path at k uses tapLats[k] vs minLrDelays[k].
                if (k == root)
                    hostPdcSamples = juce::jmax (hostPdcSamples, juce::jmax (0, tapLats[ki] - rootFloor));
                else
                {
                    hostPdcSamples = juce::jmax (hostPdcSamples, juce::jmax (0, prefixLat - rootFloor));
                    if (baseSerial[ki] < 0.999f)
                    {
                        const int kFloor = static_cast<int> (std::floor (minLrDelays[ki]));
                        hostPdcSamples = juce::jmax (hostPdcSamples, juce::jmax (0, tapLats[ki] - kFloor));
                    }
                }
            }
        }
        i = end + 1;
    }

    const bool masterWetByp = rawGlobal.masterWetBypass != nullptr
                           && rawGlobal.masterWetBypass->load (std::memory_order_relaxed) > 0.5f;
    const auto& masterSlot = globalSlots[static_cast<size_t> (kGlobalSlotMasterWet)];
    const int masterWetLat = (masterSlot.hasInstance() && ! masterWetByp)
                                 ? juce::jmax (0, masterSlot.getLatencySamples())
                                 : 0;
    const bool oddByp = rawGlobal.oddInsertBypass != nullptr
                     && rawGlobal.oddInsertBypass->load (std::memory_order_relaxed) > 0.5f;
    const auto& oddSlot = globalSlots[static_cast<size_t> (kGlobalSlotOdd)];
    const int oddLat = (oddSlot.hasInstance() && ! oddByp)
                           ? juce::jlimit (0, kMaxSerialAlignSamples - 8, juce::jmax (0, oddSlot.getLatencySamples()))
                           : 0;
    const bool evenByp = rawGlobal.evenInsertBypass != nullptr
                      && rawGlobal.evenInsertBypass->load (std::memory_order_relaxed) > 0.5f;
    const auto& evenSlot = globalSlots[static_cast<size_t> (kGlobalSlotEven)];
    const int evenLat = (evenSlot.hasInstance() && ! evenByp)
                            ? juce::jlimit (0, kMaxSerialAlignSamples - 8, juce::jmax (0, evenSlot.getLatencySamples()))
                            : 0;
    const int oddEvenLat = juce::jmax (oddLat, evenLat);
    hostPdcSamples += oddEvenLat + masterWetLat;

    return juce::jlimit (0, juce::jmax (0, kMaxPdcRingSamples - 8 - outAdtLookahead), hostPdcSamples);
}


void MegaDelayProcessor::clearPolyVoices() noexcept
{
    for (auto& v : polyVoices)
        v = PolyMidiVoice {};
    memberPitchBendSemis.fill (0.0f);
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

void MegaDelayProcessor::processMidiRange (const juce::MidiBuffer& midi,
                                           int startSample,
                                           int endSample,
                                           bool updatePerformanceState) noexcept
{
    const uint32_t warpSpec   = midiWarpCc.load (std::memory_order_relaxed);
    const uint32_t rubberSpec = midiRubberCc.load (std::memory_order_relaxed);
    const uint32_t brakeSpec  = midiBrakeCc.load (std::memory_order_relaxed);
    bool voicesChanged = false;

    for (const auto metadata : midi)
    {
        if (metadata.samplePosition < startSample || metadata.samplePosition >= endSample)
            continue;

        const auto msg = metadata.getMessage();
        const int ch = juce::jlimit (1, 16, msg.getChannel());

        if (msg.isController())
        {
            if (msg.isAllNotesOff() || msg.isAllSoundOff())
            {
                if (updatePerformanceState)
                    clearPolyVoices();
                continue;
            }

            const int cc = juce::jlimit (0, 127, msg.getControllerNumber());
            const int ccVal = juce::jlimit (0, 127, msg.getControllerValue());
            const float norm = static_cast<float> (ccVal) / 127.0f;

            // Ignore Channel Mode messages (CC 120..127) for MIDI Learn so All Notes/Sound Off never hijack Learn.
            if (cc < 120)
            {
                lastMidiCcNumber.store (cc, std::memory_order_relaxed);
                lastMidiCcValue.store (norm, std::memory_order_relaxed);
                lastMidiCcChannel.store (ch, std::memory_order_relaxed);
                lastMidiCcCounter.fetch_add (1u, std::memory_order_release);
            }

            if (! updatePerformanceState)
                continue;

            auto& slot = midiCcPacked[static_cast<size_t> (ch - 1)][static_cast<size_t> (cc)];
            const uint32_t prev = slot.load (std::memory_order_relaxed);
            const uint32_t nextSeq = ((prev >> 7) + 1u) & 0x01ffffffu;
            slot.store ((nextSeq << 7) | static_cast<uint32_t> (ccVal), std::memory_order_release);
            midiCcDirtyChMask.fetch_or (1u << static_cast<uint32_t> (ch - 1), std::memory_order_release);

            if (cc == 74) // MPE Slide / Timbre
            {
                if (ch == 1)
                    globalTimbre = norm;
                for (auto& voice : polyVoices)
                    if (voice.note >= 0 && (voice.channel == ch || ch == 1))
                        voice.timbre = norm;
            }

            bool held = false;
            if (evalMomentaryCcSpec (warpSpec, cc, ch, norm, held))
                momentaryWarp.store (held, std::memory_order_relaxed);
            if (evalMomentaryCcSpec (rubberSpec, cc, ch, norm, held))
                momentaryRubber.store (held, std::memory_order_relaxed);
            if (evalMomentaryCcSpec (brakeSpec, cc, ch, norm, held))
                momentaryBrake.store (held, std::memory_order_relaxed);
            continue;
        }

        if (! updatePerformanceState)
            continue;

        if (msg.isNoteOn())
        {
            const int rawNote = juce::jlimit (0, 127, msg.getNoteNumber());
            liveMidiNote.store (juce::jlimit (24, 96, rawNote), std::memory_order_relaxed);
            useLiveMidiNote.store (true, std::memory_order_relaxed);

            int slotIdx = -1;
            for (int v = 0; v < kMaxPolyVoices; ++v)
            {
                if (polyVoices[static_cast<size_t> (v)].note == rawNote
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
            voice.note = rawNote;
            voice.channel = ch;
            voice.pitchBendSemis = (ch == 1) ? globalPitchBendSemis : memberPitchBendSemis[static_cast<size_t> (ch - 1)];
            voice.timbre = globalTimbre;
            voice.pressure = globalPressure;
            voice.age = ++polyVoiceSeq;
            voicesChanged = true;
        }
        else if (msg.isNoteOff())
        {
            const int rawNote = juce::jlimit (0, 127, msg.getNoteNumber());
            for (auto& voice : polyVoices)
            {
                if (voice.note == rawNote && voice.channel == ch)
                {
                    voice.note = -1;
                    voicesChanged = true;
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
                // MPE per-note member channel pitch bend (+/- 12 semitones); persisted for pre-Note-On bend.
                const float mpeSemis = norm * 12.0f;
                memberPitchBendSemis[static_cast<size_t> (ch - 1)] = mpeSemis;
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
            const int rawNote = juce::jlimit (0, 127, msg.getNoteNumber());
            const float pNorm = juce::jlimit (0.0f, 1.0f, static_cast<float> (msg.getAfterTouchValue()) / 127.0f);
            for (auto& voice : polyVoices)
                if (voice.note == rawNote)
                    voice.pressure = pNorm;
        }
    }

    if (voicesChanged)
    {
        int activeCount = 0;
        for (int v = 0; v < kMaxPolyVoices; ++v)
        {
            if (polyVoices[static_cast<size_t> (v)].note >= 0)
            {
                activePolyMidiNotes[static_cast<size_t> (activeCount)].store (
                    juce::jlimit (24, 96, polyVoices[static_cast<size_t> (v)].note), std::memory_order_relaxed);
                ++activeCount;
            }
        }
        for (int v = activeCount; v < kMaxPolyVoices; ++v)
            activePolyMidiNotes[static_cast<size_t> (v)].store (-1, std::memory_order_relaxed);
        activePolyVoiceCount.store (activeCount, std::memory_order_relaxed);
    }
}

void MegaDelayProcessor::processInternal (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi, bool isBypassed)
{
    struct ProcessBlockGuard
    {
        std::atomic<bool>& flag;
        explicit ProcessBlockGuard (std::atomic<bool>& f) noexcept : flag (f) { flag.store (true, std::memory_order_relaxed); }
        ~ProcessBlockGuard() noexcept { flag.store (false, std::memory_order_relaxed); }
    } pbGuard (inProcessBlockFlag);

    const int totalSamples = buffer.getNumSamples();
    const int numHostCh = buffer.getNumChannels();
    if (totalSamples <= 0 || numHostCh <= 0 || allocatedBlockSize <= 0)
    {
        if (! midi.isEmpty())
            processMidiRange (midi, std::numeric_limits<int>::min(), std::numeric_limits<int>::max(), ! isBypassed);
        return;
    }

    // If a host (e.g. FL Studio / Reaper) resumes processBlock after releaseResources() without prepareToPlay(),
    // avoid invoking released third-party plugins and pass clean dry audio.
    if (resourcesReleased.load (std::memory_order_acquire))
    {
        if (! midi.isEmpty())
            processMidiRange (midi, std::numeric_limits<int>::min(), std::numeric_limits<int>::max(), false);
        return;
    }

    const bool trailsEnabled = rawGlobal.trails->load (std::memory_order_relaxed) > 0.5f;

    if (! isBypassed)
    {
        trailsSilentSamples = 0;
        trailsSleeping = false;
    }

    if (isBypassed && (! trailsEnabled || trailsSleeping))
    {
        if (! midi.isEmpty())
            processMidiRange (midi, std::numeric_limits<int>::min(), std::numeric_limits<int>::max(), false);

        if (! trailsEnabled && ! wasBypassedLastBlock)
        {
            clearAllDelayState (false); // preserve dryPdcRing so host PDC stays phase-aligned while bypassed
            for (size_t i = 0; i < kNumTaps; ++i)
            {
                tapCpuSmoothed[i] = 0.0f;
                tapCpuPct[i].store (0.0f, std::memory_order_relaxed);
            }
            for (size_t g = 0; g < kNumGlobalSlots; ++g)
            {
                globalSlotCpuSmoothed[g] = 0.0f;
                globalSlotCpuPct[g].store (0.0f, std::memory_order_relaxed);
            }
        }
        wasBypassedLastBlock = true;
        inputSendNeedsSnap = true;

        // Keep bypassed dry audio aligned to reported host latency instead of jumping latency to 0,
        // and support 1->2 Mono-to-Stereo passthrough cleanly.
        const int mainInCh = juce::jmin (numHostCh, juce::jmax (1, getChannelCountOfBus (true, 0)));
        const int mainOutCh = juce::jmin (numHostCh, juce::jmax (1, getChannelCountOfBus (false, 0)));
        const int bypassPdc = juce::jlimit (0, kMaxPdcRingSamples - 8,
                                            pendingReportedLatency.load (std::memory_order_acquire));
        lastReportedHostLatency = bypassPdc;
        float pkInL = 0.0f, pkInR = 0.0f, pkOutL = 0.0f, pkOutR = 0.0f;
        auto* bypRingBuf = (bypassPdc > 0) ? bypassPdcRing.getAudioThread() : nullptr;
        if (bypassPdc > 0 && bypRingBuf != nullptr && bypRingBuf->getNumSamples() >= kMaxPdcRingSamples)
        {
            float* ringL = bypRingBuf->getWritePointer (0);
            float* ringR = bypRingBuf->getWritePointer (1);
            float* outL = buffer.getWritePointer (0);
            float* outR = (mainOutCh >= 2) ? buffer.getWritePointer (1) : nullptr;
            const float* inR = (mainInCh >= 2) ? buffer.getReadPointer (1) : outL;
            for (int s = 0; s < totalSamples; ++s)
            {
                const float inL = outL[s];
                const float curR = inR[s];
                pkInL = juce::jmax (pkInL, std::abs (inL));
                pkInR = juce::jmax (pkInR, std::abs (curR));
                ringL[bypassPdcWritePos] = inL;
                ringR[bypassPdcWritePos] = curR;
                const bool validRd = (bypassPdcValidSamples >= bypassPdc);
                if (bypassPdcValidSamples < kMaxPdcRingSamples)
                    ++bypassPdcValidSamples;
                int rd = bypassPdcWritePos - bypassPdc;
                if (rd < 0)
                    rd += kMaxPdcRingSamples;
                const float yL = validRd ? ringL[rd] : 0.0f;
                const float yR = validRd ? ringR[rd] : 0.0f;
                outL[s] = yL;
                if (outR != nullptr)
                    outR[s] = yR;
                pkOutL = juce::jmax (pkOutL, std::abs (yL));
                pkOutR = juce::jmax (pkOutR, std::abs (outR != nullptr ? yR : yL));
                if (++bypassPdcWritePos >= kMaxPdcRingSamples)
                    bypassPdcWritePos = 0;
            }
        }
        else
        {
            if (mainInCh == 1 && mainOutCh >= 2)
                buffer.copyFrom (1, 0, buffer, 0, 0, totalSamples);
            const float* bL = buffer.getReadPointer (0);
            const float* bR = (mainOutCh >= 2) ? buffer.getReadPointer (1) : bL;
            for (int s = 0; s < totalSamples; ++s)
            {
                const float aL = std::abs (bL[s]);
                const float aR = std::abs (bR[s]);
                pkInL = juce::jmax (pkInL, aL);
                pkInR = juce::jmax (pkInR, aR);
            }
            pkOutL = pkInL;
            pkOutR = pkInR;
        }
        auto storeMaxBypass = [] (std::atomic<float>& atom, float val) noexcept
        {
            if (! std::isfinite (val) || val <= 0.0f) return;
            float prev = atom.load (std::memory_order_relaxed);
            while (val > prev && ! atom.compare_exchange_weak (prev, val, std::memory_order_release, std::memory_order_relaxed)) {}
        };
        storeMaxBypass (inputPeakLinearL, pkInL);
        storeMaxBypass (inputPeakLinearR, pkInR);
        safety.recordExternalOutputPeaks (pkOutL, pkOutR);
        return;
    }

    wasBypassedLastBlock = isBypassed;

    // During offline bounces, advance sample-clocked Rig Macros, Morph, Meta-Scan, Sequencer & Robots
    // before snapshotting block parameters (wall-clock 30 Hz Timer cannot keep pace with fast bounces).
    if (isNonRealtime())
    {
        const double srOffline = preparedSampleRate.load (std::memory_order_acquire);
        const double dtSec = static_cast<double> (totalSamples) / (srOffline > 0.0 ? srOffline : 44100.0);
        pollRigMacroAutomation();
        pollMorphAutomation();
        pollMetaScanAutomation();
        pollSequencerAndRobots (dtSec);
    }

    // Hoist block-invariant parameters once per stateRevision/clapModRevision change (eliminates ~150 atomic loads per 32-sample block).
    // CLAP-modulatable parameters read non-destructive effective values (base + CLAP_EVENT_PARAM_MOD).
    const uint64_t curStateRev = stateRevision.load (std::memory_order_acquire);
    const uint64_t curClapRev  = clapModRevision.load (std::memory_order_acquire);
    BlockParamsSnapshot& bp = cachedBlockParams;
    if (! cachedBpValid || curStateRev != cachedBpStateRev || curClapRev != cachedBpClapRev)
    {
        bp = BlockParamsSnapshot {};
        bp.baseTimeMs    = rawGlobal.timeMs != nullptr ? rawGlobal.timeMs->load (std::memory_order_relaxed) : 500.0f;
        bp.masterTimeMs  = readModParam (rawGlobal.timeMs, rawGlobal.modTimeMs, 500.0f);
        bp.baseFeedback  = readModParam (rawGlobal.feedback, rawGlobal.modFeedback, 0.35f);
        bp.mixAmt        = readModParam (rawGlobal.mix, rawGlobal.modMix, 0.5f);
        bp.killDry       = rawGlobal.killDry->load (std::memory_order_relaxed) > 0.5f;
        bp.fbAllTaps     = rawGlobal.fbAllTaps != nullptr && rawGlobal.fbAllTaps->load (std::memory_order_relaxed) > 0.5f;

        bp.spacingMode   = rawGlobal.spacingMode != nullptr ? juce::roundToInt (rawGlobal.spacingMode->load (std::memory_order_relaxed)) : 0;
        bp.taperAmt      = readModParam (rawGlobal.taper, rawGlobal.modTaper, 0.0f);
        bp.baseDragAmt   = rawGlobal.drag != nullptr ? rawGlobal.drag->load (std::memory_order_relaxed) : 0.0f;
        bp.dragAmt       = readModParam (rawGlobal.drag, rawGlobal.modDrag, 0.0f);
        bp.preampModel   = rawGlobal.preampModel != nullptr ? juce::roundToInt (rawGlobal.preampModel->load (std::memory_order_relaxed)) : 0;
        bp.preampDrive   = readModParam (rawGlobal.preampDrive, rawGlobal.modPreampDrive, 0.0f);
        bp.inputSwell    = readModParam (rawGlobal.inputSwell, rawGlobal.modInputSwell, 0.0f);
        bp.dacModel      = rawGlobal.dacModel != nullptr ? juce::roundToInt (rawGlobal.dacModel->load (std::memory_order_relaxed)) : 0;
        bp.clockMult     = rawGlobal.clockMult != nullptr ? juce::roundToInt (rawGlobal.clockMult->load (std::memory_order_relaxed)) : 0;
        bp.duckAmt       = readModParam (rawGlobal.duck, rawGlobal.modDuck, 0.0f);
        bp.fbComp        = rawGlobal.fbComp != nullptr && rawGlobal.fbComp->load (std::memory_order_relaxed) > 0.5f;
        bp.freezeEnabled = rawGlobal.freeze != nullptr && rawGlobal.freeze->load (std::memory_order_relaxed) > 0.5f;
        bp.delayOff      = rawGlobal.delayOff != nullptr && rawGlobal.delayOff->load (std::memory_order_relaxed) > 0.5f;
        bp.xoverMode     = rawGlobal.xoverMode != nullptr ? juce::roundToInt (rawGlobal.xoverMode->load (std::memory_order_relaxed)) : 0;
        bp.xoverFreqHz   = readModParam (rawGlobal.xoverFreq, rawGlobal.modXoverFreq, 350.0f);
        bp.stereoMode    = rawGlobal.stereoMode != nullptr ? juce::roundToInt (rawGlobal.stereoMode->load (std::memory_order_relaxed)) : 0;
        bp.stereoWidth   = readModParam (rawGlobal.stereoWidth, rawGlobal.modStereoWidth, 1.0f);
        bp.grooveSwing   = rawGlobal.grooveSwing != nullptr ? rawGlobal.grooveSwing->load (std::memory_order_relaxed) : 0.0f;
        bp.grooveFeel    = rawGlobal.grooveFeel != nullptr ? rawGlobal.grooveFeel->load (std::memory_order_relaxed) : 0.0f;
        bp.tapSpread     = rawGlobal.tapSpread != nullptr ? rawGlobal.tapSpread->load (std::memory_order_relaxed) : 1.0f;
        bp.tapSkew       = rawGlobal.tapSkew != nullptr ? rawGlobal.tapSkew->load (std::memory_order_relaxed) : 0.0f;
        bp.tapRandom     = rawGlobal.tapRandom != nullptr ? rawGlobal.tapRandom->load (std::memory_order_relaxed) : 0.0f;
        bp.freezeMode    = rawGlobal.freezeMode != nullptr ? juce::roundToInt (rawGlobal.freezeMode->load (std::memory_order_relaxed)) : 0;
        bp.loopHalfSpeed = rawGlobal.loopHalfSpeed != nullptr && rawGlobal.loopHalfSpeed->load (std::memory_order_relaxed) > 0.5f;
        bp.loopReverse   = rawGlobal.loopReverse != nullptr && rawGlobal.loopReverse->load (std::memory_order_relaxed) > 0.5f;
        bp.eraMode       = rawGlobal.eraMode != nullptr ? juce::roundToInt (rawGlobal.eraMode->load (std::memory_order_relaxed)) : 0;
        bp.baseDensity   = readModParam (rawGlobal.echoDensity, rawGlobal.modEchoDensity, 0.0f);

        bp.tempoSync     = rawGlobal.tempoSync != nullptr && rawGlobal.tempoSync->load (std::memory_order_relaxed) > 0.5f;
        bp.accentCurve   = rawGlobal.accentCurve != nullptr ? juce::roundToInt (rawGlobal.accentCurve->load (std::memory_order_relaxed)) : 0;
        bp.accentDepth   = rawGlobal.accentDepth != nullptr ? rawGlobal.accentDepth->load (std::memory_order_relaxed) : 0.5f;
        bp.delaySlewMs   = rawGlobal.delaySlewMs != nullptr ? rawGlobal.delaySlewMs->load (std::memory_order_relaxed) : 50.0f;
        bp.rubberSlewMs  = rawGlobal.rubberSlewMs != nullptr ? rawGlobal.rubberSlewMs->load (std::memory_order_relaxed) : 140.0f;
        bp.mashAmt       = rawGlobal.mashAmount != nullptr ? juce::jlimit (0.0f, 1.0f, rawGlobal.mashAmount->load (std::memory_order_relaxed)) : 0.0f;

        bp.scaleMode     = rawGlobal.scaleMode != nullptr ? juce::roundToInt (rawGlobal.scaleMode->load (std::memory_order_relaxed)) : 0;
        bp.scaleRoot     = rawGlobal.scaleRoot != nullptr ? juce::roundToInt (rawGlobal.scaleRoot->load (std::memory_order_relaxed)) : 0;
        bp.octSubMix     = rawGlobal.octSubMix != nullptr ? rawGlobal.octSubMix->load (std::memory_order_relaxed) : 0.0f;
        bp.octUp1Mix     = rawGlobal.octUp1Mix != nullptr ? rawGlobal.octUp1Mix->load (std::memory_order_relaxed) : 0.0f;
        bp.octUp2Mix     = rawGlobal.octUp2Mix != nullptr ? rawGlobal.octUp2Mix->load (std::memory_order_relaxed) : 0.0f;

        bp.fbEqFreq      = rawGlobal.fbEqFreq != nullptr ? rawGlobal.fbEqFreq->load (std::memory_order_relaxed) : 1000.0f;
        bp.fbEqQ         = rawGlobal.fbEqQ != nullptr ? rawGlobal.fbEqQ->load (std::memory_order_relaxed) : 1.0f;
        bp.fbEqGainDb    = rawGlobal.fbEqGainDb != nullptr ? rawGlobal.fbEqGainDb->load (std::memory_order_relaxed) : 0.0f;
        bp.tiltEqDb      = rawGlobal.tiltEqDb != nullptr ? rawGlobal.tiltEqDb->load (std::memory_order_relaxed) : 0.0f;
        bp.sweepRateHz   = rawGlobal.sweepRateHz != nullptr ? rawGlobal.sweepRateHz->load (std::memory_order_relaxed) : 0.8f;
        bp.baseSweepD    = rawGlobal.sweepDepth != nullptr ? rawGlobal.sweepDepth->load (std::memory_order_relaxed) : 0.0f;
        bp.autopanRateHz = rawGlobal.autopanRateHz != nullptr ? rawGlobal.autopanRateHz->load (std::memory_order_relaxed) : 0.6f;
        bp.autopanDepth  = rawGlobal.autopanDepth != nullptr ? rawGlobal.autopanDepth->load (std::memory_order_relaxed) : 0.0f;
        bp.diffSize      = rawGlobal.diffSize != nullptr ? rawGlobal.diffSize->load (std::memory_order_relaxed) : 1.0f;
        bp.diffModRate   = rawGlobal.diffModRate != nullptr ? rawGlobal.diffModRate->load (std::memory_order_relaxed) : 0.51f;
        bp.diffModDepth  = rawGlobal.diffModDepth != nullptr ? rawGlobal.diffModDepth->load (std::memory_order_relaxed) : 0.25f;
        bp.slurmAmt      = rawGlobal.slurmAmt != nullptr ? rawGlobal.slurmAmt->load (std::memory_order_relaxed) : 0.0f;
        bp.recPanAmt     = rawGlobal.recPanAmt != nullptr ? rawGlobal.recPanAmt->load (std::memory_order_relaxed) : 0.0f;
        bp.stereoRatio   = rawGlobal.stereoRatio != nullptr ? rawGlobal.stereoRatio->load (std::memory_order_relaxed) : 1.0f;
        bp.stereoSpread  = rawGlobal.stereoSpreadMs != nullptr ? rawGlobal.stereoSpreadMs->load (std::memory_order_relaxed) : 0.0f;
        bp.wetPhaseMode  = rawGlobal.wetPhaseMode != nullptr ? juce::roundToInt (rawGlobal.wetPhaseMode->load (std::memory_order_relaxed)) : 0;

        bp.psModMode     = rawGlobal.psModMode != nullptr ? juce::roundToInt (rawGlobal.psModMode->load (std::memory_order_relaxed)) : 0;
        bp.psModRateHz   = rawGlobal.psModRateHz != nullptr ? rawGlobal.psModRateHz->load (std::memory_order_relaxed) : 0.4f;
        bp.psModDepth    = rawGlobal.psModDepth != nullptr ? rawGlobal.psModDepth->load (std::memory_order_relaxed) : 0.0f;
        bp.directLoopTopo = rawGlobal.loopTopology != nullptr && juce::roundToInt (rawGlobal.loopTopology->load (std::memory_order_relaxed)) == 1;
        bp.shThreshold   = rawGlobal.shThreshold != nullptr ? rawGlobal.shThreshold->load (std::memory_order_relaxed) : 0.15f;
        bp.looperPostFx  = rawGlobal.looperPostFx != nullptr && rawGlobal.looperPostFx->load (std::memory_order_relaxed) > 0.5f;
        bp.tapeAge       = rawGlobal.tapeAge != nullptr ? rawGlobal.tapeAge->load (std::memory_order_relaxed) : 0.0f;
        bp.driveNoise    = rawGlobal.driveNoise != nullptr ? rawGlobal.driveNoise->load (std::memory_order_relaxed) : 0.0f;
        bp.companderOn   = rawGlobal.companderOn != nullptr && rawGlobal.companderOn->load (std::memory_order_relaxed) > 0.5f;

        bp.envTarget     = rawGlobal.envFollowTarget != nullptr ? juce::roundToInt (rawGlobal.envFollowTarget->load (std::memory_order_relaxed)) : 0;
        bp.envDepth      = rawGlobal.envFollowDepth != nullptr ? rawGlobal.envFollowDepth->load (std::memory_order_relaxed) : 0.0f;
        bp.fbPolarity    = rawGlobal.fbPolarity != nullptr ? rawGlobal.fbPolarity->load (std::memory_order_relaxed) : 1.0f;
        bp.crossFb       = rawGlobal.crossFeedback != nullptr ? rawGlobal.crossFeedback->load (std::memory_order_relaxed) : 0.0f;
        const int leftDivIdx  = rawGlobal.leftClockDiv != nullptr ? juce::jlimit (0, kNumLrClockDivs - 1, juce::roundToInt (rawGlobal.leftClockDiv->load (std::memory_order_relaxed))) : 3;
        const int rightDivIdx = rawGlobal.rightClockDiv != nullptr ? juce::jlimit (0, kNumLrClockDivs - 1, juce::roundToInt (rawGlobal.rightClockDiv->load (std::memory_order_relaxed))) : 3;
        bp.leftClkRate   = kLrClockDivTable[static_cast<size_t> (leftDivIdx)].multiplier;
        bp.rightClkRate  = kLrClockDivTable[static_cast<size_t> (rightDivIdx)].multiplier;
        bp.fadeTimeMode  = rawGlobal.timeChangeMode != nullptr && juce::roundToInt (rawGlobal.timeChangeMode->load (std::memory_order_relaxed)) == 1;

        bp.clockModCfg.waveMode       = rawGlobal.clockModWave != nullptr ? juce::roundToInt (rawGlobal.clockModWave->load (std::memory_order_relaxed)) : 0;
        bp.clockModCfg.rateHz         = rawGlobal.clockModRate != nullptr ? rawGlobal.clockModRate->load (std::memory_order_relaxed) : 1.1f;
        bp.clockModCfg.depth          = rawGlobal.clockModDepth != nullptr ? rawGlobal.clockModDepth->load (std::memory_order_relaxed) : 0.0f;
        bp.clockModCfg.shape          = rawGlobal.clockModShape != nullptr ? rawGlobal.clockModShape->load (std::memory_order_relaxed) : 0.0f;
        bp.clockModCfg.randRatio      = rawGlobal.clockModRand != nullptr ? rawGlobal.clockModRand->load (std::memory_order_relaxed) : 0.0f;
        bp.clockModCfg.glideMs        = rawGlobal.clockModGlide != nullptr ? rawGlobal.clockModGlide->load (std::memory_order_relaxed) : 40.0f;
        bp.clockModCfg.overModIdx     = rawGlobal.overModScale != nullptr ? juce::roundToInt (rawGlobal.overModScale->load (std::memory_order_relaxed)) : 0;
        bp.clockModCfg.vcoFactor      = rawGlobal.vcoFactor != nullptr ? rawGlobal.vcoFactor->load (std::memory_order_relaxed) : 1.0f;
        bp.clockModCfg.selfFmAmt      = rawGlobal.selfFmAmt != nullptr ? rawGlobal.selfFmAmt->load (std::memory_order_relaxed) : 0.0f;
        bp.clockModCfg.stereoPhaseDeg = rawGlobal.clockModStereoPhase != nullptr ? rawGlobal.clockModStereoPhase->load (std::memory_order_relaxed) : 0.0f;

        bp.degradeCfg.envWarpAmt     = rawGlobal.envWarpAmt != nullptr ? rawGlobal.envWarpAmt->load (std::memory_order_relaxed) : 0.0f;
        bp.degradeCfg.envWarpThresh  = rawGlobal.envWarpThresh != nullptr ? rawGlobal.envWarpThresh->load (std::memory_order_relaxed) : 0.25f;
        bp.degradeCfg.envWarpRunaway = rawGlobal.envWarpRunaway != nullptr && rawGlobal.envWarpRunaway->load (std::memory_order_relaxed) > 0.5f;
        bp.degradeCfg.degradeAmt     = rawGlobal.degradeAmt != nullptr ? rawGlobal.degradeAmt->load (std::memory_order_relaxed) : 0.0f;
        bp.degradeCfg.bitCrushBits   = rawGlobal.bitCrushBits != nullptr ? rawGlobal.bitCrushBits->load (std::memory_order_relaxed) : 24.0f;
        bp.degradeCfg.vhsScrape      = rawGlobal.vhsScrape != nullptr ? rawGlobal.vhsScrape->load (std::memory_order_relaxed) : 0.0f;
        bp.degradeCfg.burnTape       = rawGlobal.burnTape != nullptr ? rawGlobal.burnTape->load (std::memory_order_relaxed) : 0.0f;
        bp.degradeCfg.revTremAmt     = rawGlobal.revTremAmt != nullptr ? rawGlobal.revTremAmt->load (std::memory_order_relaxed) : 0.0f;
        bp.degradeCfg.spliceClick    = rawGlobal.spliceClick != nullptr ? rawGlobal.spliceClick->load (std::memory_order_relaxed) : 0.0f;
        bp.degradeCfg.tapeDropouts   = rawGlobal.tapeDropouts != nullptr ? rawGlobal.tapeDropouts->load (std::memory_order_relaxed) : 0.0f;
        bp.degradeCfg.tapeDust       = rawGlobal.tapeDust != nullptr ? rawGlobal.tapeDust->load (std::memory_order_relaxed) : 0.0f;

        bp.spectralCfg.freqShiftHz   = rawGlobal.freqShiftHz != nullptr ? rawGlobal.freqShiftHz->load (std::memory_order_relaxed) : 0.0f;
        bp.spectralCfg.freqShiftMode = rawGlobal.freqShiftMode != nullptr ? juce::roundToInt (rawGlobal.freqShiftMode->load (std::memory_order_relaxed)) : 0;
        bp.spectralCfg.freqShiftMix  = rawGlobal.freqShiftMix != nullptr ? rawGlobal.freqShiftMix->load (std::memory_order_relaxed) : 1.0f;
        bp.spectralCfg.ghostAmt      = rawGlobal.ghostAmt != nullptr ? rawGlobal.ghostAmt->load (std::memory_order_relaxed) : 0.0f;
        bp.spectralCfg.ghostDetuneHz = rawGlobal.ghostDetuneHz != nullptr ? rawGlobal.ghostDetuneHz->load (std::memory_order_relaxed) : 6.5f;
        bp.spectralCfg.modMode       = rawGlobal.spectralModMode != nullptr ? juce::roundToInt (rawGlobal.spectralModMode->load (std::memory_order_relaxed)) : 0;
        bp.spectralCfg.modRateHz     = rawGlobal.spectralModRate != nullptr ? rawGlobal.spectralModRate->load (std::memory_order_relaxed) : 0.35f;
        bp.spectralCfg.modDepth      = rawGlobal.spectralModDepth != nullptr ? rawGlobal.spectralModDepth->load (std::memory_order_relaxed) : 0.0f;
        bp.spectralCfg.modFeedback   = rawGlobal.spectralModFb != nullptr ? rawGlobal.spectralModFb->load (std::memory_order_relaxed) : 0.45f;
        bp.spectralCfg.magicAmt      = rawGlobal.magicAmt != nullptr ? rawGlobal.magicAmt->load (std::memory_order_relaxed) : 0.0f;

        bp.runawayBoost    = (bp.degradeCfg.envWarpRunaway && bp.degradeCfg.envWarpAmt > 0.01f) ? (0.18f * bp.degradeCfg.envWarpAmt) : 0.0f;
        bp.netWarpAmt      = rawGlobal.netWarpAmt != nullptr ? rawGlobal.netWarpAmt->load (std::memory_order_relaxed) : 0.0f;
        bp.echorecSwellAmt = rawGlobal.echorecSwellAmt != nullptr ? rawGlobal.echorecSwellAmt->load (std::memory_order_relaxed) : 0.0f;
        bp.brokenTapAmt    = rawGlobal.brokenTapAmt != nullptr ? rawGlobal.brokenTapAmt->load (std::memory_order_relaxed) : 0.0f;
        bp.masterFuzz      = rawGlobal.masterFuzz != nullptr ? rawGlobal.masterFuzz->load (std::memory_order_relaxed) : 0.0f;

        bp.combCfg.combEnable      = rawGlobal.combEnable != nullptr && rawGlobal.combEnable->load (std::memory_order_relaxed) > 0.5f;
        bp.combCfg.combMidiNote    = rawGlobal.combMidiNote != nullptr ? juce::jlimit (24, 96, juce::roundToInt (rawGlobal.combMidiNote->load (std::memory_order_relaxed))) : 69;
        bp.combCfg.combDecay       = rawGlobal.combDecay != nullptr ? rawGlobal.combDecay->load (std::memory_order_relaxed) : 0.84f;
        bp.combCfg.combColor       = rawGlobal.combColor != nullptr ? rawGlobal.combColor->load (std::memory_order_relaxed) : 0.55f;
        bp.combCfg.combGlimmer     = rawGlobal.combGlimmer != nullptr ? rawGlobal.combGlimmer->load (std::memory_order_relaxed) : 0.0f;
        bp.combCfg.combModalAmt    = rawGlobal.combModalAmt != nullptr ? rawGlobal.combModalAmt->load (std::memory_order_relaxed) : 0.0f;
        bp.combCfg.bbdStages       = rawGlobal.bbdStages != nullptr ? juce::jlimit (0, 6, juce::roundToInt (rawGlobal.bbdStages->load (std::memory_order_relaxed))) : 0;
        bp.combCfg.bbdAaBypass     = rawGlobal.bbdAaBypass != nullptr && rawGlobal.bbdAaBypass->load (std::memory_order_relaxed) > 0.5f;
        bp.combCfg.bbdClockBleed   = rawGlobal.bbdClockBleed != nullptr ? rawGlobal.bbdClockBleed->load (std::memory_order_relaxed) : 0.0f;
        bp.combCfg.springMode      = rawGlobal.springMode != nullptr ? juce::jlimit (0, 2, juce::roundToInt (rawGlobal.springMode->load (std::memory_order_relaxed))) : 0;
        bp.combCfg.springAmt       = rawGlobal.springAmt != nullptr ? rawGlobal.springAmt->load (std::memory_order_relaxed) : 0.0f;
        bp.combCfg.tubeEnsembleAmt = rawGlobal.tubeEnsembleAmt != nullptr ? rawGlobal.tubeEnsembleAmt->load (std::memory_order_relaxed) : 0.0f;

        bp.bentCfg.cdSkipAmt       = rawGlobal.cdSkipAmt != nullptr ? rawGlobal.cdSkipAmt->load (std::memory_order_relaxed) : 0.0f;
        bp.bentCfg.cdSkipRateHz    = rawGlobal.cdSkipRateHz != nullptr ? rawGlobal.cdSkipRateHz->load (std::memory_order_relaxed) : 8.0f;
        bp.bentCfg.cmosBendAmt     = rawGlobal.cmosBendAmt != nullptr ? rawGlobal.cmosBendAmt->load (std::memory_order_relaxed) : 0.0f;
        bp.bentCfg.reelSplices     = rawGlobal.reelSplices != nullptr ? juce::jlimit (1, 8, juce::roundToInt (rawGlobal.reelSplices->load (std::memory_order_relaxed))) : 1;
        bp.bentCfg.geneSize        = rawGlobal.geneSize != nullptr ? rawGlobal.geneSize->load (std::memory_order_relaxed) : 0.45f;
        bp.bentCfg.geneSlide       = rawGlobal.geneSlide != nullptr ? rawGlobal.geneSlide->load (std::memory_order_relaxed) : 0.0f;
        bp.bentCfg.sparScatter     = rawGlobal.sparScatter != nullptr ? rawGlobal.sparScatter->load (std::memory_order_relaxed) : 0.0f;
        bp.bentCfg.ramMode         = rawGlobal.ramMode != nullptr ? juce::jlimit (0, 2, juce::roundToInt (rawGlobal.ramMode->load (std::memory_order_relaxed))) : 0;
        bp.bentCfg.ramScrub        = rawGlobal.ramScrub != nullptr ? rawGlobal.ramScrub->load (std::memory_order_relaxed) : 0.0f;
        bp.bentCfg.ramBend         = rawGlobal.ramBend != nullptr ? rawGlobal.ramBend->load (std::memory_order_relaxed) : 0.0f;
        bp.bentCfg.halfSpeedBlur   = rawGlobal.halfSpeedBlur != nullptr ? rawGlobal.halfSpeedBlur->load (std::memory_order_relaxed) : 0.0f;
        bp.bentCfg.overdubWear     = rawGlobal.overdubWear != nullptr ? rawGlobal.overdubWear->load (std::memory_order_relaxed) : 0.0f;
        bp.bentCfg.motorInertia    = rawGlobal.motorInertia != nullptr ? rawGlobal.motorInertia->load (std::memory_order_relaxed) : 0.0f;
        bp.bentCfg.dualPtChaos     = rawGlobal.dualPtChaos != nullptr ? rawGlobal.dualPtChaos->load (std::memory_order_relaxed) : 0.0f;
        bp.bentCfg.chromaAmt       = rawGlobal.chromaAmt != nullptr ? rawGlobal.chromaAmt->load (std::memory_order_relaxed) : 0.0f;

        bp.tapPitchResMode = rawGlobal.tapPitchResMode != nullptr ? juce::jlimit (0, 5, juce::roundToInt (rawGlobal.tapPitchResMode->load (std::memory_order_relaxed))) : 0;
        bp.tapPitchResMix  = rawGlobal.tapPitchResMix != nullptr ? rawGlobal.tapPitchResMix->load (std::memory_order_relaxed) : 0.0f;
        for (int p = 0; p < kNumPortals; ++p)
        {
            const auto pi = static_cast<size_t> (p);
            bp.pSrc[pi] = rawGlobal.portalSrc[pi] != nullptr ? juce::jlimit (0, kMaxTaps - 1, juce::roundToInt (rawGlobal.portalSrc[pi]->load (std::memory_order_relaxed))) : 0;
            bp.pDst[pi] = rawGlobal.portalDst[pi] != nullptr ? juce::jlimit (0, kMaxTaps - 1, juce::roundToInt (rawGlobal.portalDst[pi]->load (std::memory_order_relaxed))) : 0;
            bp.pLvl[pi] = rawGlobal.portalLvl[pi] != nullptr ? juce::jlimit (0.0f, 0.95f, rawGlobal.portalLvl[pi]->load (std::memory_order_relaxed)) : 0.0f;
            if (bp.pLvl[pi] > 0.001f)
                bp.anyPortalActive = true;
        }
        bp.fbGateThreshDb  = rawGlobal.fbGateThreshDb != nullptr ? rawGlobal.fbGateThreshDb->load (std::memory_order_relaxed) : -72.0f;
        bp.fbGateHoldMs    = rawGlobal.fbGateHoldMs != nullptr ? rawGlobal.fbGateHoldMs->load (std::memory_order_relaxed) : 45.0f;
        bp.fbGateRelMs     = rawGlobal.fbGateRelMs != nullptr ? rawGlobal.fbGateRelMs->load (std::memory_order_relaxed) : 120.0f;
        bp.fbReturnDelayMs = rawGlobal.fbReturnDelayMs != nullptr ? rawGlobal.fbReturnDelayMs->load (std::memory_order_relaxed) : 0.0f;
        bp.fbReturnFeel    = rawGlobal.fbReturnFeel != nullptr ? rawGlobal.fbReturnFeel->load (std::memory_order_relaxed) : 0.0f;

        bp.microCfg.microLoopMs      = rawGlobal.microLoopMs != nullptr ? rawGlobal.microLoopMs->load (std::memory_order_relaxed) : 60.0f;
        bp.microCfg.microLoopMix     = rawGlobal.microLoopMix != nullptr ? rawGlobal.microLoopMix->load (std::memory_order_relaxed) : 0.0f;
        bp.microCfg.dropperProb      = rawGlobal.dropperProb != nullptr ? rawGlobal.dropperProb->load (std::memory_order_relaxed) : 0.0f;
        bp.microCfg.trimmerAmt       = rawGlobal.trimmerAmt != nullptr ? rawGlobal.trimmerAmt->load (std::memory_order_relaxed) : 0.0f;
        bp.microCfg.stretchWeaveAmt  = rawGlobal.stretchWeaveAmt != nullptr ? rawGlobal.stretchWeaveAmt->load (std::memory_order_relaxed) : 0.0f;
        bp.microCfg.slicerMode       = rawGlobal.slicerMode != nullptr ? juce::jlimit (0, 7, juce::roundToInt (rawGlobal.slicerMode->load (std::memory_order_relaxed))) : 0;
        bp.microCfg.slicerDepth      = rawGlobal.slicerDepth != nullptr ? rawGlobal.slicerDepth->load (std::memory_order_relaxed) : 0.0f;
        bp.microCfg.slicerRateHz     = rawGlobal.slicerRateHz != nullptr ? rawGlobal.slicerRateHz->load (std::memory_order_relaxed) : 4.0f;
        bp.microCfg.tapScannerMode   = rawGlobal.tapScannerMode != nullptr ? juce::jlimit (0, 3, juce::roundToInt (rawGlobal.tapScannerMode->load (std::memory_order_relaxed))) : 0;
        bp.microCfg.tapScannerRateHz = rawGlobal.tapScannerRateHz != nullptr ? rawGlobal.tapScannerRateHz->load (std::memory_order_relaxed) : 2.0f;

        bp.playheadPitchMode = rawGlobal.playheadPitchMode != nullptr ? juce::jlimit (0, 4, juce::roundToInt (rawGlobal.playheadPitchMode->load (std::memory_order_relaxed))) : 0;
        bp.cooperMode        = rawGlobal.cooperMode != nullptr ? juce::jlimit (0, 4, juce::roundToInt (rawGlobal.cooperMode->load (std::memory_order_relaxed))) : 0;
        bp.cooperMix         = rawGlobal.cooperMix != nullptr ? rawGlobal.cooperMix->load (std::memory_order_relaxed) : 0.0f;
        bp.adtEnable         = rawGlobal.adtEnable != nullptr && rawGlobal.adtEnable->load (std::memory_order_relaxed) > 0.5f;
        bp.adtOffsetMs       = rawGlobal.adtOffsetMs != nullptr ? rawGlobal.adtOffsetMs->load (std::memory_order_relaxed) : 0.0f;
        bp.adtRateHz         = rawGlobal.adtRateHz != nullptr ? rawGlobal.adtRateHz->load (std::memory_order_relaxed) : 0.45f;
        bp.adtDepth          = rawGlobal.adtDepth != nullptr ? rawGlobal.adtDepth->load (std::memory_order_relaxed) : 0.35f;
        bp.steedEqAmt        = rawGlobal.steedEqAmt != nullptr ? rawGlobal.steedEqAmt->load (std::memory_order_relaxed) : 0.0f;
        bp.satinIps          = rawGlobal.satinIps != nullptr ? juce::jlimit (0, 5, juce::roundToInt (rawGlobal.satinIps->load (std::memory_order_relaxed))) : 0;
        bp.satinAzimuthMs    = rawGlobal.satinAzimuthMs != nullptr ? rawGlobal.satinAzimuthMs->load (std::memory_order_relaxed) : 0.0f;
        bp.satinCrosstalk    = rawGlobal.satinCrosstalk != nullptr ? rawGlobal.satinCrosstalk->load (std::memory_order_relaxed) : 0.0f;
        bp.satinDolbyA       = rawGlobal.satinDolbyA != nullptr && rawGlobal.satinDolbyA->load (std::memory_order_relaxed) > 0.5f;

        bp.memScanEnable     = rawGlobal.memScanEnable != nullptr && rawGlobal.memScanEnable->load (std::memory_order_relaxed) > 0.5f;
        bp.memScanPos        = rawGlobal.memScanPos != nullptr ? rawGlobal.memScanPos->load (std::memory_order_relaxed) : 0.25f;
        bp.memScanWander     = rawGlobal.memScanWander != nullptr ? rawGlobal.memScanWander->load (std::memory_order_relaxed) : 0.0f;
        bp.memScanMix        = rawGlobal.memScanMix != nullptr ? rawGlobal.memScanMix->load (std::memory_order_relaxed) : 0.0f;
        bp.midiPitchEnable   = rawGlobal.midiPitchEnable != nullptr && rawGlobal.midiPitchEnable->load (std::memory_order_relaxed) > 0.5f;
        bp.apvtsMidiNote     = rawGlobal.midiPitchNote != nullptr ? juce::jlimit (24, 96, juce::roundToInt (rawGlobal.midiPitchNote->load (std::memory_order_relaxed))) : 60;
        bp.midiPitchRoot     = rawGlobal.midiPitchRoot != nullptr ? juce::jlimit (24, 96, juce::roundToInt (rawGlobal.midiPitchRoot->load (std::memory_order_relaxed))) : 60;

        bp.loopMemCfg.loopEditWindow  = rawGlobal.loopEditWindow != nullptr && rawGlobal.loopEditWindow->load (std::memory_order_relaxed) > 0.5f;
        bp.fbInsertBypass   = rawGlobal.fbInsertBypass != nullptr && rawGlobal.fbInsertBypass->load (std::memory_order_relaxed) > 0.5f;
        bp.fbInsertMix      = juce::jlimit (0.0f, 1.0f, readModParam (rawGlobal.fbInsertMix, rawGlobal.modFbInsertMix, 1.0f));
        bp.fbInsertSleep    = rawGlobal.fbInsertSleep == nullptr || rawGlobal.fbInsertSleep->load (std::memory_order_relaxed) > 0.5f;
        bp.masterWetBypass  = rawGlobal.masterWetBypass != nullptr && rawGlobal.masterWetBypass->load (std::memory_order_relaxed) > 0.5f;
        bp.masterWetMix     = juce::jlimit (0.0f, 1.0f, readModParam (rawGlobal.masterWetMix, rawGlobal.modMasterWetMix, 1.0f));
        bp.masterWetSleep   = rawGlobal.masterWetSleep == nullptr || rawGlobal.masterWetSleep->load (std::memory_order_relaxed) > 0.5f;
        bp.oddInsertBypass  = rawGlobal.oddInsertBypass != nullptr && rawGlobal.oddInsertBypass->load (std::memory_order_relaxed) > 0.5f;
        bp.oddInsertMix     = juce::jlimit (0.0f, 1.0f, readModParam (rawGlobal.oddInsertMix, rawGlobal.modOddInsertMix, 1.0f));
        bp.oddInsertSleep   = rawGlobal.oddInsertSleep == nullptr || rawGlobal.oddInsertSleep->load (std::memory_order_relaxed) > 0.5f;
        bp.evenInsertBypass = rawGlobal.evenInsertBypass != nullptr && rawGlobal.evenInsertBypass->load (std::memory_order_relaxed) > 0.5f;
        bp.evenInsertMix    = juce::jlimit (0.0f, 1.0f, readModParam (rawGlobal.evenInsertMix, rawGlobal.modEvenInsertMix, 1.0f));
        bp.evenInsertSleep  = rawGlobal.evenInsertSleep == nullptr || rawGlobal.evenInsertSleep->load (std::memory_order_relaxed) > 0.5f;
        bp.hqMode           = rawGlobal.hqMode != nullptr && rawGlobal.hqMode->load (std::memory_order_relaxed) > 0.5f;
        bp.bassMonoHz       = juce::jlimit (0.0f, 300.0f, readModParam (rawGlobal.bassMonoHz, rawGlobal.modBassMonoHz, 0.0f));
        bp.duckMidFocus     = rawGlobal.duckMidFocus != nullptr && rawGlobal.duckMidFocus->load (std::memory_order_relaxed) > 0.5f;
        bp.outGainDb        = juce::jlimit (-24.0f, 12.0f, readModParam (rawGlobal.outGainDb, rawGlobal.modOutGainDb, 0.0f));
        bp.loopMemCfg.loopStartTrimMs = rawGlobal.loopStartTrimMs != nullptr ? rawGlobal.loopStartTrimMs->load (std::memory_order_relaxed) : 0.0f;
        bp.loopMemCfg.loopEndTrimMs   = rawGlobal.loopEndTrimMs != nullptr ? rawGlobal.loopEndTrimMs->load (std::memory_order_relaxed) : 0.0f;
        bp.loopMemCfg.bufJumpMode     = rawGlobal.bufJumpMode != nullptr ? juce::jlimit (0, 3, juce::roundToInt (rawGlobal.bufJumpMode->load (std::memory_order_relaxed))) : 0;
        bp.loopMemCfg.bufJumpRate     = rawGlobal.bufJumpRate != nullptr ? rawGlobal.bufJumpRate->load (std::memory_order_relaxed) : 2.0f;
        bp.loopMemCfg.bufJumpProb     = rawGlobal.bufJumpProb != nullptr ? rawGlobal.bufJumpProb->load (std::memory_order_relaxed) : 0.5f;

        bp.activeTaps = getActiveTapCount();
        for (int i = 0; i < bp.activeTaps; ++i)
        {
            if (rawTaps[static_cast<size_t> (i)].solo->load (std::memory_order_relaxed) > 0.5f)
            {
                bp.anySolo = true;
                break;
            }
        }
        const float invSqrtActiveTaps = 1.0f / juce::jmax (1.0f, std::sqrt (static_cast<float> (bp.activeTaps)));
        float echorecPow = 1.0f;
        for (int i = 0; i < bp.activeTaps; ++i)
        {
            const auto idx = static_cast<size_t> (i);
            const auto& rp = rawTaps[idx];
            auto& tp = bp.taps[idx];
            const int subdivIdx = juce::jlimit (0, kNumSubdivs - 1, juce::roundToInt (rp.subdiv->load (std::memory_order_relaxed)));
            const bool useFree = rp.freeTime != nullptr && rp.freeTime->load (std::memory_order_relaxed) > 0.5f;
            tp.subdivMult = (useFree && rp.freeRatio != nullptr)
                                ? rp.freeRatio->load (std::memory_order_relaxed)
                                : kSubdivTable[static_cast<size_t> (subdivIdx)].multiplier;
            const int clkIdx = rp.clkRate != nullptr ? juce::jlimit (0, kNumTapClockRates - 1, juce::roundToInt (rp.clkRate->load (std::memory_order_relaxed))) : 3;
            tp.tapClk     = kTapClockRateTable[static_cast<size_t> (clkIdx)].multiplier;
            tp.hostBypass = rp.bypass->load (std::memory_order_relaxed) > 0.5f;
            tp.muted      = rp.mute->load (std::memory_order_relaxed) > 0.5f;
            tp.soloed     = rp.solo->load (std::memory_order_relaxed) > 0.5f;
            tp.audible    = ! tp.muted && (! bp.anySolo || tp.soloed);
            tp.baseSb     = (i == 0 || rp.serial == nullptr) ? 0.0f : juce::jlimit (0.0f, 1.0f, rp.serial->load (std::memory_order_relaxed));

            tp.loCutHz    = readModParam (rp.loCut, rp.modLoCut, 20.0f);
            tp.hiCutHz    = readModParam (rp.hiCut, rp.modHiCut, 20000.0f);
            tp.pan        = readModParam (rp.pan, rp.modPan, 0.0f);
            tp.phaseFlip  = rp.phase->load (std::memory_order_relaxed) > 0.5f;
            const float rawGain = readModParam (rp.gain, rp.modGain, 0.75f);
            tp.autoSleep  = rp.autoSleep->load (std::memory_order_relaxed) > 0.5f;

            tp.revPlay    = rp.reverse != nullptr && rp.reverse->load (std::memory_order_relaxed) > 0.5f;
            const int pitchIdx  = rp.pitch != nullptr ? juce::jlimit (0, kNumPitchChoices - 1, juce::roundToInt (rp.pitch->load (std::memory_order_relaxed))) : 3;
            const int chromSemi = kPitchSemitoneTable[static_cast<size_t> (pitchIdx)];
            const int scaleDeg  = rp.scaleDeg != nullptr ? juce::jlimit (-7, 7, juce::roundToInt (rp.scaleDeg->load (std::memory_order_relaxed))) : 0;
            tp.scaleDeg = scaleDeg;
            tp.basePitchSemi = (bp.scaleMode > 0)
                                   ? ((scaleDeg != 0)
                                          ? juce::jlimit (-24, 24, chromSemi + Layer3TapStrip::computeScaleDegreeSemitones (bp.scaleMode, bp.scaleRoot, scaleDeg))
                                          : Layer3TapStrip::quantizeSemitoneToScale (chromSemi, bp.scaleMode, bp.scaleRoot))
                                   : chromSemi;
            tp.detuneCt   = rp.detune != nullptr ? rp.detune->load (std::memory_order_relaxed) : 0.0f;
            tp.transRev   = rp.transRev != nullptr && rp.transRev->load (std::memory_order_relaxed) > 0.5f;

            tp.fltMode    = rp.fltMode != nullptr ? juce::roundToInt (rp.fltMode->load (std::memory_order_relaxed)) : 0;
            tp.fltRes     = readModParam (rp.res, rp.modRes, 0.0f);
            tp.dispAmt    = readModParam (rp.disp, rp.modDisp, 0.0f);
            tp.atkAmt     = readModParam (rp.attack, rp.modAttack, 0.0f);
            const int bandChoice = rp.band != nullptr ? juce::roundToInt (rp.band->load (std::memory_order_relaxed)) : 0;
            const int msChoice   = rp.msMode != nullptr ? juce::roundToInt (rp.msMode->load (std::memory_order_relaxed)) : 0;

            int effXoverBand = 0;
            if (bandChoice == 1)      effXoverBand = 0;
            else if (bandChoice == 2) effXoverBand = 1;
            else if (bandChoice == 3) effXoverBand = 2;
            else if (bp.xoverMode == 1) effXoverBand = (i < juce::jmax (1, bp.activeTaps / 2)) ? 1 : 2;
            else if (bp.xoverMode == 2) effXoverBand = (i % 2 == 0) ? 1 : 2;
            tp.effXoverBand = effXoverBand;

            int effChanMode = 0;
            if (msChoice == 1)      effChanMode = 0;
            else if (msChoice == 2) effChanMode = 2;
            else if (msChoice == 3) effChanMode = 3;
            else if (msChoice == 4) effChanMode = 1;
            else if (bp.stereoMode == 1 || bp.stereoMode == 2) effChanMode = (i % 2 == 1) ? 1 : 0;
            else if (bp.stereoMode == 3) effChanMode = (i % 2 == 0) ? 2 : 3;
            else if (bp.stereoMode == 4) effChanMode = (i % 2 == 0) ? 4 : 5;
            tp.effChanMode = effChanMode;

            const float taperG  = Layer2Routing::computeTaperGain (bp.taperAmt, i, bp.activeTaps);
            const float accentG = Layer2Routing::computeAccentGain (bp.accentCurve, bp.accentDepth, i, bp.activeTaps);
            tp.taperedGain = juce::jlimit (0.0f, 2.0f, rawGain * taperG * accentG);

            tp.tModTgt = (rp.modTarget != nullptr) ? juce::roundToInt (rp.modTarget->load (std::memory_order_relaxed)) : 0;
            tp.tModWav = (rp.modWave != nullptr) ? juce::roundToInt (rp.modWave->load (std::memory_order_relaxed)) : 0;
            tp.tModRt  = (rp.modRate != nullptr) ? rp.modRate->load (std::memory_order_relaxed) : 1.2f;
            tp.tModDep = (rp.modDepth != nullptr) ? rp.modDepth->load (std::memory_order_relaxed) : 0.0f;
            tp.slotMix = readModParam (rp.vstMix, rp.modVstMix, 1.0f);
            tp.echorecWeight = echorecPow * invSqrtActiveTaps;
            echorecPow *= 0.86f;
        }
        bp.tapDelaysValid = false;

        for (int r = 0; r < kNumRobots; ++r)
        {
            const auto idx = static_cast<size_t> (r);
            const int rt = rawGlobal.robotTarget[idx] != nullptr ? juce::roundToInt (rawGlobal.robotTarget[idx]->load (std::memory_order_relaxed)) : 0;
            const int rw = rawGlobal.robotWave[idx] != nullptr ? juce::roundToInt (rawGlobal.robotWave[idx]->load (std::memory_order_relaxed)) : 0;
            const float rd = rawGlobal.robotDepth[idx] != nullptr ? rawGlobal.robotDepth[idx]->load (std::memory_order_relaxed) : 0.0f;
            if ((rt != 0 || robotHasCustomTarget[idx].load (std::memory_order_relaxed)) && (rw == 1 || rw == 2) && std::abs (rd) > 0.002f)
                bp.anyRobotUsesEnv = true;
        }

        cachedBpStateRev = curStateRev;
        cachedBpClapRev  = curClapRev;
        cachedBpValid    = true;
    }

    // During offline bounces, synchronously allocate any lazy buffers automated ON mid-render
    // (real-time audio threads stay 100% lock-free / allocation-free).
    if (isNonRealtime())
        ensureActiveLazyBuffersOffThread();

    bp.effectiveBpm = 120.0;
    bp.useHostSync  = false;
    bool gotPlayHeadBpm = false;
    juce::AudioPlayHead* activePlayHead = getPlayHead();
    if (activePlayHead != nullptr)
    {
        if (const auto pos = activePlayHead->getPosition())
        {
            if (const auto bpmOpt = pos->getBpm())
            {
                if (std::isfinite (*bpmOpt) && *bpmOpt >= 20.0 && *bpmOpt <= 400.0)
                {
                    bp.effectiveBpm = *bpmOpt;
                    lastHostBpm.store (bp.effectiveBpm, std::memory_order_relaxed);
                    hostBpmValid.store (true, std::memory_order_release);
                    hostBpmEverSeen = true;
                    bp.useHostSync = bp.tempoSync;
                    gotPlayHeadBpm = true;
                }
            }
        }
    }
    if (! gotPlayHeadBpm)
    {
        // Hold last valid host BPM across momentary playhead dropouts during offline bounces
        // (realtime playback intentionally falls back to manual Time when host transport stops reporting BPM).
        const double heldBpm = lastHostBpm.load (std::memory_order_relaxed);
        const bool canHoldBpm = isNonRealtime()
                                && bp.tempoSync && hostBpmEverSeen
                                && std::isfinite (heldBpm) && heldBpm >= 20.0 && heldBpm <= 400.0;
        if (canHoldBpm)
        {
            bp.effectiveBpm = heldBpm;
            bp.useHostSync = true;
            hostBpmValid.store (true, std::memory_order_release);
        }
        else
        {
            hostBpmValid.store (false, std::memory_order_release);
        }
    }

    // Refresh cached per-tap base delays only when params, host BPM/sync, or sample rate changed.
    {
        const double srNow = preparedSampleRate.load (std::memory_order_relaxed);
        const float maxDelaySampNow = clock.getMaxDelaySamples();
        const bool needTapDelayRecalc = ! bp.tapDelaysValid
                                     || bp.tapDelaysHostSync != bp.useHostSync
                                     || (bp.useHostSync && std::abs (bp.tapDelaysBpm - bp.effectiveBpm) > 1.0e-6)
                                     || std::abs (bp.tapDelaysSr - srNow) > 0.5;
        if (needTapDelayRecalc)
        {
            const bool delayModActive = (std::abs (bp.masterTimeMs - bp.baseTimeMs) > 1.0e-4f)
                                     || (std::abs (bp.dragAmt - bp.baseDragAmt) > 1.0e-5f);
            for (int i = 0; i < bp.activeTaps; ++i)
            {
                auto& tp = bp.taps[static_cast<size_t> (i)];
                tp.cachedStableBaseD = routing.computeTapDelaySamples (
                    srNow, bp.baseTimeMs, bp.useHostSync, bp.effectiveBpm, tp.subdivMult,
                    0, false, maxDelaySampNow,
                    bp.spacingMode, i, bp.activeTaps, bp.baseDragAmt, bp.delayOff, 1.0f,
                    bp.grooveSwing, bp.grooveFeel, bp.tapSpread, bp.tapSkew, bp.tapRandom, tp.tapClk, bp.netWarpAmt);
                tp.cachedModBaseD = (! delayModActive || bp.delayOff)
                                        ? tp.cachedStableBaseD
                                        : routing.computeTapDelaySamples (
                                              srNow, bp.masterTimeMs, bp.useHostSync, bp.effectiveBpm, tp.subdivMult,
                                              0, false, maxDelaySampNow,
                                              bp.spacingMode, i, bp.activeTaps, bp.dragAmt, bp.delayOff, 1.0f,
                                              bp.grooveSwing, bp.grooveFeel, bp.tapSpread, bp.tapSkew, bp.tapRandom, tp.tapClk, bp.netWarpAmt);
            }
            bp.tapDelaysValid    = true;
            bp.tapDelaysBpm      = bp.effectiveBpm;
            bp.tapDelaysHostSync = bp.useHostSync;
            bp.tapDelaysSr       = srNow;
        }
    }

    const bool useExtSc = rawGlobal.sidechainExt != nullptr
                          && rawGlobal.sidechainExt->load (std::memory_order_relaxed) > 0.5f;
    const int mainInChCount = juce::jmin (numHostCh, juce::jmax (1, getChannelCountOfBus (true, 0)));
    const int mainOutChCount = juce::jmin (numHostCh, juce::jmax (1, getChannelCountOfBus (false, 0)));
    const int scBusChannels = (getBusCount (true) > 1 && getBus (true, 1) != nullptr && getBus (true, 1)->isEnabled())
                                  ? getChannelCountOfBus (true, 1)
                                  : 0;
    const int scStartCh = (scBusChannels > 0) ? getChannelIndexInProcessBlockBuffer (true, 1, 0) : -1;
    const bool hasValidScBus = useExtSc && scBusChannels > 0 && scStartCh >= 0 && (scStartCh + scBusChannels) <= numHostCh;
    const bool hasMidi = ! midi.isEmpty();

    // Lightweight stack-allocated AudioPlayHead wrapper advancing sample/time/PPQ across 128-sample chunks
    // so tempo-synced hosted plugins never see frozen transport positions during large host buffers.
    struct OffsetPlayHead final : juce::AudioPlayHead
    {
        juce::AudioPlayHead* base = nullptr;
        int64_t sampleOffset = 0;
        double sr = 44100.0;
        mutable PositionInfo cached {};
        mutable bool hasBase = false;
        mutable bool cachedValid = false;

        juce::Optional<PositionInfo> getPosition() const override
        {
            if (base == nullptr)
                return juce::nullopt;
            if (! cachedValid)
            {
                if (auto opt = base->getPosition())
                {
                    cached = *opt;
                    hasBase = true;
                }
                cachedValid = true;
            }
            if (! hasBase)
                return juce::nullopt;
            PositionInfo info = cached;
            if (sampleOffset > 0 && sr > 0.0)
            {
                const double dtSec = static_cast<double> (sampleOffset) / sr;
                if (auto s = info.getTimeInSamples(); s.hasValue())
                    info.setTimeInSamples (*s + sampleOffset);
                if (auto sec = info.getTimeInSeconds(); sec.hasValue())
                    info.setTimeInSeconds (*sec + dtSec);
                if (auto ppq = info.getPpqPosition(); ppq.hasValue())
                {
                    if (auto bpm = info.getBpm(); bpm.hasValue() && std::isfinite (*bpm) && *bpm > 0.0 && info.getIsPlaying())
                        info.setPpqPosition (*ppq + dtSec * (*bpm / 60.0));
                }
            }
            return info;
        }
    };

    const double srForOffset = preparedSampleRate.load (std::memory_order_acquire);
    int offset = 0;
    while (offset < totalSamples)
    {
        const int chunk = juce::jmin (kMaxInternalChunk, totalSamples - offset);

        OffsetPlayHead offsetPh;
        offsetPh.base = activePlayHead;
        offsetPh.sampleOffset = static_cast<int64_t> (offset);
        offsetPh.sr = srForOffset > 0.0 ? srForOffset : 44100.0;
        juce::AudioPlayHead* chunkPlayHead = (activePlayHead != nullptr && offset > 0) ? &offsetPh : activePlayHead;

        if (hasMidi)
        {
            const int rangeStart = (offset == 0) ? std::numeric_limits<int>::min() : offset;
            const int rangeEnd   = (offset + chunk >= totalSamples) ? std::numeric_limits<int>::max() : (offset + chunk);
            processMidiRange (midi, rangeStart, rangeEnd, true);
        }

        const float* inL = buffer.getReadPointer (0, offset);
        const float* inR = mainInChCount >= 2 ? buffer.getReadPointer (1, offset) : inL;

        {
            float pkL = 0.0f, pkR = 0.0f;
            for (int s = 0; s < chunk; ++s)
            {
                pkL = juce::jmax (pkL, std::abs (inL[s]));
                pkR = juce::jmax (pkR, std::abs (inR[s]));
            }
            auto storeMax = [] (std::atomic<float>& atom, float val) noexcept
            {
                if (! std::isfinite (val) || val <= 0.0f) return;
                float prev = atom.load (std::memory_order_relaxed);
                while (val > prev && ! atom.compare_exchange_weak (prev, val, std::memory_order_release, std::memory_order_relaxed)) {}
            };
            storeMax (inputPeakLinearL, pkL);
            storeMax (inputPeakLinearR, pkR);
        }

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

        // Mono 1->1 output safety: prevent Dry+-Wet opposite-polarity cancellation when folded to mono.
        BlockParamsSnapshot chunkBp = bp;
        if (mainOutChCount == 1 && chunkBp.wetPhaseMode == 2)
            chunkBp.wetPhaseMode = 0;

        processChunk (chunk, chunkPlayHead, isBypassed, chunkBp);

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

void MegaDelayProcessor::processChunk (int n, juce::AudioPlayHead* activePlayHead, bool isBypassed, const BlockParamsSnapshot& bp)
{
    if (resetRequested.exchange (false, std::memory_order_acq_rel) || safety.consumePanic())
    {
        clearAllDelayState (true);
        wasBypassedLastBlock = false;
        inputSendNeedsSnap = true;
    }

    const bool rubHeld   = momentaryRubber.load (std::memory_order_relaxed);
    const bool brakeHeld = momentaryBrake.load (std::memory_order_relaxed);
    const bool warpHeld  = momentaryWarp.load (std::memory_order_relaxed);
    const bool fsrHeld   = momentaryFsrDrop.load (std::memory_order_relaxed);

    Layer1Clock::DegradeConfig degradeCfg = bp.degradeCfg;
    degradeCfg.fsrClockDrop = fsrHeld;

    const float mashFb      = juce::jlimit (0.0f, 1.18f, bp.baseFeedback + 0.35f * bp.mashAmt + bp.runawayBoost);
    // Zero-delay FX-rack mode (delayOff) must suppress feedback send so no parasitic 129-sample comb rings.
    const float feedbackAmt = bp.delayOff ? 0.0f : (warpHeld ? juce::jmax (mashFb, 1.12f) : mashFb);
    const float echoDensity = juce::jlimit (0.0f, 1.0f, juce::jmax (bp.baseDensity + 0.30f * bp.mashAmt, juce::jmax (bp.spectralCfg.ghostAmt * 0.55f, bp.netWarpAmt * 0.65f)));
    const float sweepDepth  = juce::jlimit (0.0f, 1.0f, bp.baseSweepD + 0.25f * bp.mashAmt);

    const double sr = clock.getSampleRate();
    const int activeTaps = bp.activeTaps;
    routing.setDelaySlewMs (bp.delaySlewMs);

    if (bp.apvtsMidiNote != lastApvtsMidiNote)
    {
        lastApvtsMidiNote = bp.apvtsMidiNote;
        useLiveMidiNote.store (false, std::memory_order_relaxed);
    }
    const int activeMidiNote = useLiveMidiNote.load (std::memory_order_relaxed)
                                   ? liveMidiNote.load (std::memory_order_relaxed)
                                   : bp.apvtsMidiNote;
    const int midiSemiDelta = bp.midiPitchEnable ? juce::jlimit (-24, 24, activeMidiNote - bp.midiPitchRoot) : 0;

    Layer1Clock::LoopMemoryConfig loopMemCfg = bp.loopMemCfg;
    loopMemCfg.midiPitchRatio = bp.midiPitchEnable
                                    ? static_cast<float> (std::pow (2.0, static_cast<double> (activeMidiNote - bp.midiPitchRoot) / 12.0))
                                    : 1.0f;

    // Keep pre-ADT raw input ring warm for click-free, phase-aligned hard bypass when total latency > 0.
    if (pendingReportedLatency.load (std::memory_order_acquire) > 0 || lastReportedHostLatency > 0 || bp.adtEnable)
    {
        if (auto* bypRingBuf = bypassPdcRing.getAudioThread();
            bypRingBuf != nullptr && bypRingBuf->getNumSamples() >= kMaxPdcRingSamples)
        {
            const float* preL = dryBuf.getReadPointer (0);
            const float* preR = dryBuf.getReadPointer (1);
            float* ringL = bypRingBuf->getWritePointer (0);
            float* ringR = bypRingBuf->getWritePointer (1);
            for (int s = 0; s < n; ++s)
            {
                ringL[bypassPdcWritePos] = preL[s];
                ringR[bypassPdcWritePos] = preR[s];
                if (++bypassPdcWritePos >= kMaxPdcRingSamples)
                    bypassPdcWritePos = 0;
            }
            bypassPdcValidSamples = juce::jmin (kMaxPdcRingSamples, bypassPdcValidSamples + n);
        }
    }

    juce::AudioBuffer<float> adtScratchView (adtScratchBuf.getArrayOfWritePointers(), 2, n);
    if (bp.adtEnable)
    {
        juce::AudioBuffer<float> dryPreView (dryBuf.getArrayOfWritePointers(), 2, n);
        adtSteed.processDryAndAdt (dryPreView, adtScratchView, n, bp.adtOffsetMs, bp.adtRateHz, bp.adtDepth, bp.steedEqAmt);
        wasAdtEnabled = true;
    }
    else if (wasAdtEnabled)
    {
        adtSteed.reset();
        wasAdtEnabled = false;
    }

    float* dryL = dryBuf.getWritePointer (0);
    float* dryR = dryBuf.getWritePointer (1);

    // Track key input envelope peak when a Robot uses Env / RevEnv OR Env Follow targets VST Macro (#10, P4)
    if (bp.anyRobotUsesEnv || (bp.envTarget == 4 && std::abs (bp.envDepth) > 0.005f))
    {
        const float* envSrcL = chunkHasExternalSidechain ? sidechainBuf.getReadPointer (0) : dryL;
        const float* envSrcR = chunkHasExternalSidechain ? sidechainBuf.getReadPointer (1) : dryR;
        float blkPk = 0.0f;
        for (int s = 0; s < n; ++s)
            blkPk = juce::jmax (blkPk, std::abs (envSrcL[s]), std::abs (envSrcR[s]));
        const float prevPk = liveInputEnvPeak.load (std::memory_order_relaxed);
        const double envSr = sr > 0.0 ? sr : 44100.0;
        const float attC = static_cast<float> (std::exp (-static_cast<double> (n) / (0.0025 * envSr)));
        const float relC = static_cast<float> (std::exp (-static_cast<double> (n) / (0.0165 * envSr)));
        const float smoothed = (blkPk > prevPk) ? (prevPk * attC + blkPk * (1.0f - attC))
                                                : (prevPk * relC + blkPk * (1.0f - relC));
        liveInputEnvPeak.store (juce::jlimit (0.0f, 1.0f, smoothed), std::memory_order_relaxed);
    }

    // Audio-Strummed Tap Pattern Capture (atomic state machine — only audio thread touches counters/arrays)
    {
        int curStrum = strumState.load (std::memory_order_acquire);
        if (curStrum == static_cast<int> (StrumState::ArmRequested))
        {
            strumCount.store (0, std::memory_order_relaxed);
            strumSampleCounter = 0;
            strumFirstHitSample = -1;
            strumLastHitSample = -1000000;
            strumSlowEnv = 0.0f;
            if (strumState.compare_exchange_strong (curStrum, static_cast<int> (StrumState::Armed), std::memory_order_acq_rel))
                curStrum = static_cast<int> (StrumState::Armed);
        }

        if (curStrum == static_cast<int> (StrumState::DisarmRequested))
        {
            const int cnt = strumCount.load (std::memory_order_relaxed);
            const int nextSt = (cnt >= 2) ? static_cast<int> (StrumState::ReadyToCommit)
                                          : static_cast<int> (StrumState::Idle);
            strumState.compare_exchange_strong (curStrum, nextSt, std::memory_order_acq_rel);
        }
        else if (curStrum == static_cast<int> (StrumState::Armed) && ! isBypassed && sr > 0.0)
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
                    if (count == 0)
                        strumFirstHitSample = strumSampleCounter;
                    const float ms = static_cast<float> ((static_cast<double> (strumSampleCounter) / sr) * 1000.0);
                    strumHitTimeMs[static_cast<size_t> (count)] = ms;
                    strumHitVel[static_cast<size_t> (count)] = juce::jlimit (0.15f, 1.0f, pk);
                    strumLastHitSample = strumSampleCounter;
                    ++count;
                    strumCount.store (count, std::memory_order_release);
                    if (count >= maxHits)
                    {
                        int expArmed = static_cast<int> (StrumState::Armed);
                        strumState.compare_exchange_strong (expArmed, static_cast<int> (StrumState::ReadyToCommit), std::memory_order_acq_rel);
                        break;
                    }
                }
                strumSlowEnv = slowDecay * strumSlowEnv + (1.0f - slowDecay) * pk;
                ++strumSampleCounter;

                if (count >= 2 && ((strumSampleCounter - strumLastHitSample) >= silenceEnd
                                   || (strumFirstHitSample >= 0 && (strumSampleCounter - strumFirstHitSample) >= maxWindow)))
                {
                    int expArmed = static_cast<int> (StrumState::Armed);
                    strumState.compare_exchange_strong (expArmed, static_cast<int> (StrumState::ReadyToCommit), std::memory_order_acq_rel);
                    break;
                }
            }
        }
    }

    // Update hybrid P/S blend modulator (LFO or input transient envelope)
    float psModOffset = 0.0f;
    if (bp.psModMode > 0 && bp.psModDepth > 0.001f && sr > 0.0)
    {
        if (bp.psModMode == 1) // LFO
        {
            psModLfoPhase += juce::MathConstants<double>::twoPi * juce::jlimit (0.05, 6.0, static_cast<double> (bp.psModRateHz)) * static_cast<double> (n) / sr;
            psModLfoPhase = std::fmod (psModLfoPhase, juce::MathConstants<double>::twoPi);
            psModOffset = bp.psModDepth * static_cast<float> (std::sin (psModLfoPhase));
        }
        else // Envelope follower on dry input
        {
            float pk = 0.0f;
            for (int s = 0; s < n; ++s)
                pk = juce::jmax (pk, std::abs (dryL[s]), std::abs (dryR[s]));
            const float att = static_cast<float> (std::exp (-static_cast<double> (n) / (0.008 * sr)));
            const float rel = static_cast<float> (std::exp (-static_cast<double> (n) / (0.140 * sr)));
            psModEnvState = (pk > psModEnvState) ? (att * psModEnvState + (1.0f - att) * pk) : (rel * psModEnvState + (1.0f - rel) * pk);
            psModOffset = juce::jlimit (0.0f, 1.0f, psModEnvState * 1.8f) * bp.psModDepth;
        }
    }

    const float effBaseMs = bp.useHostSync ? static_cast<float> (60000.0 / bp.effectiveBpm) : bp.masterTimeMs;
    float freezeLoopSamples = static_cast<float> (effBaseMs * 0.001 * sr);
    if (bp.freezeEnabled)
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
                sr, bp.masterTimeMs, bp.useHostSync, bp.effectiveBpm, subdivMult, 0, false,
                clock.getMaxDelaySamples(), bp.spacingMode, i, activeTaps, bp.dragAmt, false, 1.0f,
                bp.grooveSwing, bp.grooveFeel, bp.tapSpread, bp.tapSkew, bp.tapRandom, tapClk, bp.netWarpAmt);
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
    const bool sendSmoothing = inputSendSmoother.isSmoothing();
    const float constSendGain = sendSmoothing ? 0.0f : inputSendSmoother.getCurrentValue();
    if (! sendSmoothing)
        inputSendSmoother.skip (n);
    const float curSendGain = sendSmoothing ? targetInputSend : constSendGain;
    const bool needMemScan = bp.memScanEnable && rollingMemory.isAllocated() && (! isBypassed || curSendGain > 0.0005f);
    const bool needPreSpring = (bp.combCfg.springMode == 1 && bp.combCfg.springAmt > 0.001f);

    const float* sendL = dryL;
    const float* sendR = dryR;
    if (sendSmoothing || std::abs (constSendGain - 1.0f) > 1.0e-5f || needMemScan || needPreSpring)
    {
        float* cInL = clockInBuf.getWritePointer (0);
        float* cInR = clockInBuf.getWritePointer (1);
        if (sendSmoothing)
        {
            for (int i = 0; i < n; ++i)
            {
                const float s = inputSendSmoother.getNextValue();
                cInL[i] = dryL[i] * s;
                cInR[i] = dryR[i] * s;
            }
        }
        else if (std::abs (constSendGain - 1.0f) <= 1.0e-5f)
        {
            std::memcpy (cInL, dryL, static_cast<size_t> (n) * sizeof (float));
            std::memcpy (cInR, dryR, static_cast<size_t> (n) * sizeof (float));
        }
        else
        {
            for (int i = 0; i < n; ++i)
            {
                cInL[i] = dryL[i] * constSendGain;
                cInR[i] = dryR[i] * constSendGain;
            }
        }
        const float actualSendGain = inputSendSmoother.getCurrentValue();
        if (needMemScan)
            rollingMemory.processAudioThread (dryL, dryR, cInL, cInR, n, bp.memScanPos, bp.memScanWander,
                                              bp.memScanMix * actualSendGain);

        // Zone C (#27): Pre-delay Spring Tank dispersion (Strymon Magneto / Endorphin.es Ghost)
        if (needPreSpring)
        {
            juce::AudioBuffer<float> clockInView (clockInBuf.getArrayOfWritePointers(), 2, n);
            springEnsemble.processSpring (clockInView, n, bp.combCfg.springAmt);
        }
        sendL = cInL;
        sendR = cInR;
    }

    clock.beginBlock (sendL, sendR, n, 1.0f, bp.preampModel, bp.preampDrive, bp.inputSwell,
                      bp.dacModel, bp.clockMult, bp.freezeEnabled, rubHeld, brakeHeld, freezeLoopSamples,
                      bp.stereoMode, bp.freezeMode, bp.loopHalfSpeed, bp.loopReverse, bp.eraMode,
                      bp.tapeAge, bp.driveNoise, bp.companderOn, bp.shThreshold, bp.rubberSlewMs, bp.mashAmt, bp.looperPostFx,
                      bp.clockModCfg, degradeCfg, loopMemCfg, bp.hqMode, effBaseMs);

    juce::AudioBuffer<float> tapView (tapBuf.getArrayOfWritePointers(), 2, n);
    juce::AudioBuffer<float> preVstView (preVstTapBuf.getArrayOfWritePointers(), 2, n);
    juce::AudioBuffer<float> cleanWetView (cleanWetAccum.getArrayOfWritePointers(), 2, n);
    juce::AudioBuffer<float> cleanLastView (cleanLastTapBuf.getArrayOfWritePointers(), 2, n);
    juce::AudioBuffer<float> serialView (serialPrevBuf.getArrayOfWritePointers(), 2, n);
    juce::AudioBuffer<float> wetView (wetAccum.getArrayOfWritePointers(), 2, n);
    juce::AudioBuffer<float> oddView (oddBusAccum.getArrayOfWritePointers(), 2, n);
    juce::AudioBuffer<float> evenView (evenBusAccum.getArrayOfWritePointers(), 2, n);
    juce::AudioBuffer<float> lastView (lastTapBuf.getArrayOfWritePointers(), 2, n);
    juce::AudioBuffer<float> fbView (feedbackBuf.getArrayOfWritePointers(), 2, n);
    juce::AudioBuffer<float> dryView (dryBuf.getArrayOfWritePointers(), 2, n);
    juce::AudioBuffer<float> outView (outScratchBuf.getArrayOfWritePointers(), 2, n);
    juce::AudioBuffer<float> swellView (swellSumBuf.getArrayOfWritePointers(), 2, n);

    wetView.clear();
    if (! bp.fbAllTaps)
        lastView.clear();
    if (bp.echorecSwellAmt > 0.001f)
        swellView.clear();
    std::array<float, kMaxTaps> scannerTapGains {};
    microSlicer.advanceTapScanner (n, activeTaps, bp.microCfg.tapScannerMode, bp.microCfg.tapScannerRateHz, scannerTapGains);
    if (bp.directLoopTopo || bp.envTarget == 3)
    {
        cleanWetView.clear();
        cleanLastView.clear();
    }

    const float perfScale = clock.getPerformanceTimeScale();
    const double invBlockBudgetPct = (n > 0 && sr > 0.0) ? (100.0 * sr / static_cast<double> (n)) : 0.0;
    const float maxDelaySamp = clock.getMaxDelaySamples();
    const float halfSpreadSamp = static_cast<float> (0.5 * static_cast<double> (bp.stereoSpread) * 0.001 * sr);

    // Pre-pass: compute per-tap delays, stereo L/R delays, and stable PDC layout without calling setLatencySamples() on audio thread.
    std::array<float, kNumTaps> rawTapDelays {};
    std::array<float, kNumTaps> targetDelaysL {};
    std::array<float, kNumTaps> targetDelaysR {};
    std::array<float, kNumTaps> stableMinLrDelays {};
    std::array<float, kNumTaps> baseSerialBlends {};
    std::array<float, kNumTaps> tapSerialBlends {};
    std::array<int, kNumTaps> tapPluginLats {};
    std::array<int, kNumTaps> tapCompSubLat {};
    std::array<int, kNumTaps> tapWetAlignDelay {};
    std::array<int, kNumTaps> tapPrefixLats {};
    std::array<bool, kNumTaps> tapHostBypass {};
    std::array<bool, kNumTaps> tapMuted {};
    std::array<bool, kNumTaps> tapSoloed {};
    std::array<bool, kNumTaps> tapAudible {};

    for (int i = 0; i < activeTaps; ++i)
    {
        const auto idx = static_cast<size_t> (i);
        const auto& tp = bp.taps[idx];
        const bool hostBypass = tp.hostBypass;
        tapHostBypass[idx] = hostBypass;
        tapMuted[idx]      = tp.muted;
        tapSoloed[idx]     = tp.soloed;
        tapAudible[idx]    = tp.audible;

        auto& tap = taps[idx];
        const bool pluginActive = tap.getSlot().hasInstance() && ! hostBypass;
        tapPluginLats[idx] = pluginActive ? juce::jmax (0, tap.getSlot().getLatencySamples()) : 0;

        const float stableBaseD = tp.cachedStableBaseD;
        const float modBaseD    = tp.cachedModBaseD;

        const float rawD = (std::abs (perfScale - 1.0f) < 1.0e-5f || bp.delayOff)
                               ? modBaseD
                               : juce::jlimit (0.0f, maxDelaySamp, modBaseD * juce::jlimit (0.125f, 4.0f, perfScale));
        rawTapDelays[idx] = rawD;

        if (bp.delayOff)
        {
            targetDelaysL[idx] = 0.0f;
            targetDelaysR[idx] = 0.0f;
            stableMinLrDelays[idx] = 0.0f;
        }
        else
        {
            targetDelaysL[idx] = juce::jlimit (0.0f, maxDelaySamp, (rawD / bp.leftClkRate) - halfSpreadSamp);
            targetDelaysR[idx] = juce::jlimit (0.0f, maxDelaySamp, ((rawD * bp.stereoRatio) / bp.rightClkRate) + halfSpreadSamp);
            const float stL = juce::jlimit (0.0f, maxDelaySamp, (stableBaseD / bp.leftClkRate) - halfSpreadSamp);
            const float stR = juce::jlimit (0.0f, maxDelaySamp, ((stableBaseD * bp.stereoRatio) / bp.rightClkRate) + halfSpreadSamp);
            stableMinLrDelays[idx] = juce::jmin (stL, stR);
        }

        const float baseSb = tp.baseSb;
        baseSerialBlends[idx] = baseSb;
        tapSerialBlends[idx] = (i == 0) ? 0.0f : juce::jlimit (0.0f, 1.0f, baseSb + psModOffset);
    }

    int hostPdcSamples = 0;
    {
        int i = 0;
        while (i < activeTaps)
        {
            const int root = i;
            int end = root;
            while (end + 1 < activeTaps && baseSerialBlends[static_cast<size_t> (end + 1)] >= 0.5f)
                ++end;

            int prefixLat = 0;
            int firstAudiblePrefixLat = tapPluginLats[static_cast<size_t> (root)];
            int lastAudiblePrefixLat = firstAudiblePrefixLat;
            bool foundAudible = false;
            const int rootFloor = static_cast<int> (std::floor (stableMinLrDelays[static_cast<size_t> (root)]));

            for (int k = root; k <= end; ++k)
            {
                const auto ki = static_cast<size_t> (k);
                prefixLat += tapPluginLats[ki];
                tapPrefixLats[ki] = prefixLat;
                if (tapAudible[ki])
                {
                    if (! foundAudible)
                    {
                        firstAudiblePrefixLat = prefixLat;
                        foundAudible = true;
                    }
                    lastAudiblePrefixLat = prefixLat;
                    if (k == root)
                        hostPdcSamples = juce::jmax (hostPdcSamples, juce::jmax (0, tapPluginLats[ki] - rootFloor));
                    else
                    {
                        hostPdcSamples = juce::jmax (hostPdcSamples, juce::jmax (0, prefixLat - rootFloor));
                        if (baseSerialBlends[ki] < 0.999f)
                        {
                            const int kFloor = static_cast<int> (std::floor (stableMinLrDelays[ki]));
                            hostPdcSamples = juce::jmax (hostPdcSamples, juce::jmax (0, tapPluginLats[ki] - kFloor));
                        }
                    }
                }
            }

            // Compensate root by full audible serial chain latency (bounded by alignment ring) and delay earlier
            // audible taps' wet contributions so every audible tap in the chain stays time-aligned.
            const int effChainLat = foundAudible
                                        ? juce::jmin (lastAudiblePrefixLat, firstAudiblePrefixLat + kMaxSerialAlignSamples - 8)
                                        : tapPluginLats[static_cast<size_t> (root)];
            tapCompSubLat[static_cast<size_t> (root)] = effChainLat;
            for (int k = root; k <= end; ++k)
            {
                const auto ki = static_cast<size_t> (k);
                if (k > root)
                    tapCompSubLat[ki] = tapPluginLats[ki];
                if (foundAudible && tapAudible[ki] && (k == root || baseSerialBlends[ki] >= 0.5f))
                    tapWetAlignDelay[ki] = juce::jlimit (0, kMaxSerialAlignSamples - 8, effChainLat - tapPrefixLats[ki]);
            }

            i = end + 1;
        }
    }
    const int adtLa = bp.adtEnable ? adtSteed.getLookaheadSamples() : 0;
    const auto& masterWetSlot = globalSlots[static_cast<size_t> (kGlobalSlotMasterWet)];
    const int masterWetLat = (masterWetSlot.hasInstance() && ! bp.masterWetBypass)
                                 ? juce::jmax (0, masterWetSlot.getLatencySamples())
                                 : 0;
    const auto& oddSlot = globalSlots[static_cast<size_t> (kGlobalSlotOdd)];
    const auto& evenSlot = globalSlots[static_cast<size_t> (kGlobalSlotEven)];
    const bool oddInsertActive = oddSlot.hasInstance() && ! bp.oddInsertBypass;
    const bool evenInsertActive = evenSlot.hasInstance() && ! bp.evenInsertBypass;
    const bool splitOddEven = oddInsertActive || evenInsertActive;
    const int oddLat = oddInsertActive
                           ? juce::jlimit (0, kMaxSerialAlignSamples - 8, juce::jmax (0, oddSlot.getLatencySamples()))
                           : 0;
    const int evenLat = evenInsertActive
                            ? juce::jlimit (0, kMaxSerialAlignSamples - 8, juce::jmax (0, evenSlot.getLatencySamples()))
                            : 0;
    const int oddEvenLat = juce::jmax (oddLat, evenLat);
    if (splitOddEven)
    {
        oddView.clear();
        evenView.clear();
    }
    const int tapHostPdcSamples = juce::jlimit (0, juce::jmax (0, kMaxPdcRingSamples - 8 - adtLa), hostPdcSamples);
    const int dryPdcSamples = juce::jlimit (0, juce::jmax (0, kMaxPdcRingSamples - 8 - adtLa), tapHostPdcSamples + oddEvenLat + masterWetLat);
    hostPdcSamples = tapHostPdcSamples;
    const int totalReportedLatency = dryPdcSamples + adtLa;
    lastReportedHostLatency = totalReportedLatency;
    if (pendingReportedLatency.load (std::memory_order_relaxed) != totalReportedLatency)
    {
        pendingReportedLatency.store (totalReportedLatency, std::memory_order_release);
        latencySyncNeeded.store (true, std::memory_order_release);
    }

    // Snapshot active polyphonic / MPE MIDI chord voices on stack (zero allocations)
    int polyChordCount = 0;
    std::array<float, kMaxPolyVoices> polyChordNotes { 69.0f, 69.0f, 69.0f, 69.0f };
    std::array<float, kMaxPolyVoices> polyChordTimbre { 0.0f, 0.0f, 0.0f, 0.0f };
    std::array<float, kMaxPolyVoices> polyChordPressure { 0.0f, 0.0f, 0.0f, 0.0f };
    if (bp.midiPitchEnable)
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
    const uint32_t cpuSampleMask = (n <= 32) ? 63u : ((n <= 64) ? 31u : 15u);
    const bool sampleTapCpuThisChunk = (activeEditorCount.load (std::memory_order_relaxed) > 0)
                                    && ((tapCpuMeterTick++ & cpuSampleMask) == 0u);

    // Update portal level & broken-tap smoothers (eliminates zipper noise on automation/CLAP modulation)
    std::array<bool, kNumPortals> portalRunning {};
    bool anyPortalRunning = false;
    for (int p = 0; p < kNumPortals; ++p)
    {
        const auto pi = static_cast<size_t> (p);
        if (portalLvlNeedsSnap[pi])
        {
            portalLvlSmoothers[pi].setCurrentAndTargetValue (bp.pLvl[pi]);
            portalLvlNeedsSnap[pi] = false;
        }
        else
        {
            portalLvlSmoothers[pi].setTargetValue (bp.pLvl[pi]);
        }
        const bool activeP = (bp.pLvl[pi] > 0.001f
                              || portalLvlSmoothers[pi].isSmoothing()
                              || portalLvlSmoothers[pi].getCurrentValue() > 0.0005f)
                          && bp.pSrc[pi] < activeTaps && bp.pDst[pi] < activeTaps;
        portalRunning[pi] = activeP;
        if (activeP)
            anyPortalRunning = true;
        else
            portalLvlSmoothers[pi].skip (n);
    }

    if (brokenTapNeedsSnap)
    {
        brokenTapSmoother.setCurrentAndTargetValue (bp.brokenTapAmt);
        brokenTapNeedsSnap = false;
    }
    else
    {
        brokenTapSmoother.setTargetValue (bp.brokenTapAmt);
    }
    const float btStart = brokenTapSmoother.getCurrentValue();
    brokenTapSmoother.skip (n);
    const float btEnd = brokenTapSmoother.getCurrentValue();
    const bool brokenTapActive = (btStart > 0.001f) || (btEnd > 0.001f);

    // Precompute which taps actually need DSP this chunk: includes taps finishing a 20 ms mute ramp
    // so muting is click-free without altering serial-solo exclusion semantics.
    std::array<bool, kNumTaps> tapSumToWet {};
    std::array<bool, kNumTaps> tapNeeded {};
    int lastSumToWetIdx = -1;
    for (int i = 0; i < activeTaps; ++i)
    {
        const auto idx = static_cast<size_t> (i);
        const bool muteRamping = tapMuted[idx] && (! bp.anySolo || tapSoloed[idx]) && taps[idx].isGainActiveOrSmoothing();
        tapSumToWet[idx] = tapAudible[idx] || muteRamping;
        if (tapSumToWet[idx])
            lastSumToWetIdx = i;
    }

    const bool allTapsNeededGlobal = (bp.microCfg.stretchWeaveAmt > 0.001f) || (bp.microCfg.tapScannerMode > 0);
    for (int i = activeTaps - 1; i >= 0; --i)
    {
        const auto idx = static_cast<size_t> (i);
        bool needed = allTapsNeededGlobal || tapSumToWet[idx]
                   || taps[idx].getSlot().hasInstance();
        if (! needed && i + 1 < activeTaps && tapNeeded[static_cast<size_t> (i + 1)])
        {
            needed = (tapSerialBlends[static_cast<size_t> (i + 1)] > 0.0001f)
                  || routing.isTapSerialActive (i + 1)
                  || (bp.psModMode > 0);
        }
        if (! needed && anyPortalRunning)
        {
            for (int p = 0; p < kNumPortals; ++p)
            {
                const auto pi = static_cast<size_t> (p);
                if (portalRunning[pi] && bp.pSrc[pi] == i)
                {
                    needed = true;
                    break;
                }
            }
        }
        tapNeeded[idx] = needed;
    }

    for (int i = 0; i < activeTaps; ++i)
    {
        const auto idx = static_cast<size_t> (i);
        if (! tapNeeded[idx])
        {
            routing.advanceMutedTap (i, targetDelaysL[idx], targetDelaysR[idx], n);
            taps[idx].markSilentMuted();
            tapCpuSmoothed[idx] = 0.0f;
            tapCpuPct[idx].store (0.0f, std::memory_order_relaxed);
            continue;
        }

        const auto tStart = sampleTapCpuThisChunk ? std::chrono::steady_clock::now()
                                                  : std::chrono::steady_clock::time_point {};

        const auto& tp = bp.taps[idx];
        const bool hostBypass = tp.hostBypass;
        const float loCutHz   = tp.loCutHz;
        const float hiCutHz   = tp.hiCutHz;
        const float pan       = tp.pan;
        const bool phaseFlip  = tp.phaseFlip;
        const bool muted      = tp.muted;
        const bool autoSleep  = tp.autoSleep;
        const bool revPlay    = tp.revPlay;
        const int scaleDeg    = tp.scaleDeg;
        const int pitchSemi   = bp.freezeEnabled ? tp.basePitchSemi : juce::jlimit (-24, 24, tp.basePitchSemi + midiSemiDelta);
        const float detuneCt  = tp.detuneCt;
        const bool transRev   = tp.transRev;
        const int fltMode     = tp.fltMode;
        const float fltRes    = tp.fltRes;
        const float dispAmt   = tp.dispAmt;
        const float atkAmt    = tp.atkAmt;
        const int effXoverBand = tp.effXoverBand;
        const int effChanMode  = tp.effChanMode;
        const float taperedGain = tp.taperedGain;

        auto& tap = taps[idx];
        const float serialBlend = tapSerialBlends[idx];
        const float pdcClockOffset = static_cast<float> (hostPdcSamples - tapCompSubLat[idx]);
        routing.setTapSerialBlend (i, serialBlend);
        routing.fillTapInputStereo (i, clock, targetDelaysL[idx], targetDelaysR[idx], serialView, tapView, n, pdcClockOffset, bp.fadeTimeMode);

        // Zone C (#29): 3x Arbitrary / Nested Tap -> Tap Feedback Portals (recirculating at Dst tap's musical delay)
        if (anyPortalRunning && portalRingSize > n + 8)
        {
            for (int p = 0; p < kNumPortals; ++p)
            {
                const auto pi = static_cast<size_t> (p);
                if (! portalRunning[pi] || bp.pDst[pi] != i)
                    continue;
                auto* pRingBuf = portalDelayRings[pi].getAudioThread();
                if (pRingBuf != nullptr && pRingBuf->getNumSamples() >= portalRingSize)
                {
                    const int dSamp = juce::jlimit (n + 1, portalRingSize - 8,
                                                    juce::jmax (n + 1, static_cast<int> (std::round (rawTapDelays[idx]))));
                    const float* rL = pRingBuf->getReadPointer (0);
                    const float* rR = pRingBuf->getReadPointer (1);
                    float* dL = tapView.getWritePointer (0);
                    float* dR = tapView.getWritePointer (1);
                    int wp = portalRingWrite[pi];
                    auto& dcX = portalDcX1[pi];
                    auto& dcY = portalDcY1[pi];
                    const bool lvlSmoothing = portalLvlSmoothers[pi].isSmoothing();
                    const float constLvl = lvlSmoothing ? 0.0f : portalLvlSmoothers[pi].getCurrentValue();
                    if (! lvlSmoothing)
                        portalLvlSmoothers[pi].skip (n);
                    const int pValid = portalValidSamples[pi];
                    const float portalDcPole = static_cast<float> (std::exp (-juce::MathConstants<double>::twoPi * 20.0 / juce::jmax (8000.0, sr)));
                    for (int s = 0; s < n; ++s)
                    {
                        const bool rdOk = (pValid + s >= dSamp);
                        int rd = (wp + s) - dSamp;
                        if (rd < 0) rd += portalRingSize;
                        else if (rd >= portalRingSize) rd -= portalRingSize;
                        const float pInL = rdOk ? Layer4Safety::sanitizeSample (rL[rd]) : 0.0f;
                        const float pInR = rdOk ? Layer4Safety::sanitizeSample (rR[rd]) : 0.0f;
                        const float fL = pInL - dcX[0] + portalDcPole * dcY[0]; dcX[0] = pInL; dcY[0] = fL;
                        const float fR = pInR - dcX[1] + portalDcPole * dcY[1]; dcX[1] = pInR; dcY[1] = fR;
                        const float lvl = lvlSmoothing ? portalLvlSmoothers[pi].getNextValue() : constLvl;
                        dL[s] = fastTanh (dL[s] + fastTanh (fL) * lvl);
                        dR[s] = fastTanh (dR[s] + fastTanh (fR) * lvl);
                    }
                }
                else
                {
                    portalLvlSmoothers[pi].skip (n);
                }
            }
        }

        const int tModTgt = tp.tModTgt;
        const int tModWav = tp.tModWav;
        const float tModRt = tp.tModRt;
        const float tModDep = tp.tModDep;
        const float slotMix = tp.slotMix;

        tap.processBlock (tapView, scratchMidi, activePlayHead, hostBypass,
                          loCutHz, hiCutHz, phaseFlip, pan, taperedGain, muted, autoSleep,
                          revPlay, pitchSemi, fltMode, fltRes, dispAmt, atkAmt,
                          effXoverBand, bp.xoverFreqHz, effChanMode,
                          detuneCt, transRev, bp.envTarget, bp.envDepth, (i % 2 == 0) ? -1.0f : 1.0f,
                          bp.directLoopTopo ? &preVstView : nullptr,
                          bp.playheadPitchMode,
                          tModTgt, tModWav, tModRt, tModDep, slotMix);

        // Zone C (#29): Unified Note/Scale-Quantized 5-Mode Per-Tap Pitch Bank (with Polyphonic/MPE chord voicing)
        if (bp.tapPitchResMode > 0 && bp.tapPitchResMix > 0.0005f)
        {
            float rootHz = 261.6256f;
            float targetHz = 261.6256f;
            if (bp.midiPitchEnable && polyChordCount > 0)
            {
                const float rootNote = polyChordNotes[0];
                const float tapNote = polyChordNotes[static_cast<size_t> (i % polyChordCount)];
                rootHz = kMidiHzLut.eval (rootNote);
                targetHz = kMidiHzLut.eval (tapNote);
            }
            else
            {
                const int effScale = (bp.scaleMode > 0) ? bp.scaleMode : 1; // default Major chord spread if Chromatic
                const int deg = (scaleDeg != 0) ? scaleDeg : (i % 8);
                const int semi = Layer3TapStrip::computeScaleDegreeSemitones (effScale, bp.scaleRoot, deg);
                const int rootMidi = 60 + ((bp.scaleRoot % 12 + 12) % 12);
                rootHz = kMidiHzLut.hz[static_cast<size_t> (juce::jlimit (0, 128, rootMidi))];
                targetHz = kMidiHzLut.hz[static_cast<size_t> (juce::jlimit (0, 128, rootMidi + semi))];
            }
            tapPitchBank.processTap (i, tapView, n, bp.tapPitchResMode, bp.tapPitchResMix, targetHz, rootHz);
        }

        // Record tap output into portal history ring for arbitrary forward/backward/nested portals
        if (anyPortalRunning && portalTapHistory[idx].getNumSamples() >= n)
        {
            portalTapHistory[idx].copyFrom (0, 0, tapView, 0, 0, n);
            portalTapHistory[idx].copyFrom (1, 0, tapView, 1, 0, n);
        }

        // Zone C (#9): Cross-tap stretched grain weaving (Drolo Stamme[n] / Stretch Weaver)
        if (bp.microCfg.stretchWeaveAmt > 0.001f)
            microSlicer.processTapStretchWeave (i, activeTaps, tapView, n, bp.microCfg.stretchWeaveAmt);

        // Zone C (#9 & #10): Sequential Tap Scanner gating + Ursa Major SST-282 Broken Tap aging (smoothed)
        const float scanG = scannerTapGains[idx];
        if (brokenTapActive)
        {
            const bool dropL = (i % 4 == 2) || (i % 7 == 5);
            const bool dropR = (i % 4 == 1) || (i % 5 == 3);
            const float tapPos = static_cast<float> (i) / static_cast<float> (juce::jmax (1, activeTaps - 1));
            auto evalAge = [scanG, tapPos, dropL, dropR] (float bt, float& gL, float& gR) noexcept
            {
                const float c = juce::jlimit (0.0f, 1.0f, bt);
                const float hiD = 1.0f - c * 0.32f * tapPos;
                gL = scanG * hiD * (dropL ? (1.0f - 0.85f * c) : 1.0f);
                gR = scanG * hiD * (dropR ? (1.0f - 0.85f * c) : 1.0f);
            };
            float gL0 = scanG, gR0 = scanG, gL1 = scanG, gR1 = scanG;
            evalAge (btStart, gL0, gR0);
            evalAge (btEnd, gL1, gR1);
            if (std::abs (gL1 - gL0) > 1.0e-5f)
                tapView.applyGainRamp (0, 0, n, gL0, gL1);
            else if (std::abs (gL0 - 1.0f) > 1.0e-4f)
                tapView.applyGain (0, 0, n, gL0);
            if (std::abs (gR1 - gR0) > 1.0e-5f)
                tapView.applyGainRamp (1, 0, n, gR0, gR1);
            else if (std::abs (gR0 - 1.0f) > 1.0e-4f)
                tapView.applyGain (1, 0, n, gR0);
        }
        else if (std::abs (scanG - 1.0f) > 1.0e-4f)
        {
            tapView.applyGain (0, 0, n, scanG);
            tapView.applyGain (1, 0, n, scanG);
        }

        // Only copy into serialView when the next tap actually consumes any serial blend or is ramping out of serial (P4).
        if (i + 1 < activeTaps && (tapSerialBlends[static_cast<size_t> (i + 1)] > 0.0001f
                                   || routing.isTapSerialActive (i + 1)
                                   || bp.psModMode > 0))
        {
            serialView.copyFrom (0, 0, tapView, 0, 0, n);
            serialView.copyFrom (1, 0, tapView, 1, 0, n);
        }

        // Align earlier audible taps in a serial chain to the chain's downstream plugin latency without delaying serialView.
        const int alignDel = tapWetAlignDelay[idx];
        auto* tapAlignBuf = (alignDel > 0) ? tapAlignRings[idx].getAudioThread() : nullptr;
        if (alignDel > 0 && tapAlignBuf != nullptr && tapAlignBuf->getNumSamples() >= kMaxSerialAlignSamples)
        {
            float* rL = tapAlignBuf->getWritePointer (0);
            float* rR = tapAlignBuf->getWritePointer (1);
            float* tL = tapView.getWritePointer (0);
            float* tR = tapView.getWritePointer (1);
            int wp = tapAlignWritePos[idx];
            int valid = tapAlignValidSamples[idx];
            for (int s = 0; s < n; ++s)
            {
                rL[wp] = tL[s];
                rR[wp] = tR[s];
                const bool rdOk = (valid >= alignDel);
                if (valid < kMaxSerialAlignSamples)
                    ++valid;
                int rd = wp - alignDel;
                if (rd < 0)
                    rd += kMaxSerialAlignSamples;
                tL[s] = rdOk ? rL[rd] : 0.0f;
                tR[s] = rdOk ? rR[rd] : 0.0f;
                if (++wp >= kMaxSerialAlignSamples)
                    wp = 0;
            }
            tapAlignWritePos[idx] = wp;
            tapAlignValidSamples[idx] = valid;
        }

        if (tapSumToWet[idx])
        {
            if (tapAudible[idx])
                sumAudibleTapGain += taperedGain;
            if (splitOddEven)
            {
                // Verbos Multi-Delay Processor convention: Odd = T1, T3, T5... (i % 2 == 0); Even = T2, T4, T6... (i % 2 == 1)
                auto& busDest = ((i & 1) == 0) ? oddView : evenView;
                busDest.addFrom (0, 0, tapView, 0, 0, n);
                busDest.addFrom (1, 0, tapView, 1, 0, n);
            }
            else
            {
                wetView.addFrom (0, 0, tapView, 0, 0, n);
                wetView.addFrom (1, 0, tapView, 1, 0, n);
            }
            if (! bp.fbAllTaps && i == lastSumToWetIdx)
            {
                lastView.copyFrom (0, 0, tapView, 0, 0, n);
                lastView.copyFrom (1, 0, tapView, 1, 0, n);
            }
            if (bp.echorecSwellAmt > 0.001f)
            {
                const float headWeight = tp.echorecWeight;
                swellView.addFrom (0, 0, tapView, 0, 0, n, headWeight);
                swellView.addFrom (1, 0, tapView, 1, 0, n, headWeight);
            }

            if (bp.directLoopTopo || bp.envTarget == 3)
            {
                const auto& fbSrc = bp.directLoopTopo ? preVstView : tapView;
                const float envFbW = (bp.envTarget == 3)
                                         ? juce::jlimit (0.1f, 2.0f, 1.0f + bp.envDepth * (tap.getEnvelopeLevel() - 0.30f) * 1.8f)
                                         : 1.0f;
                cleanWetView.addFrom (0, 0, fbSrc, 0, 0, n, envFbW);
                cleanWetView.addFrom (1, 0, fbSrc, 1, 0, n, envFbW);
                if (! bp.fbAllTaps && i == lastSumToWetIdx)
                {
                    cleanLastView.copyFrom (0, 0, fbSrc, 0, 0, n);
                    cleanLastView.copyFrom (1, 0, fbSrc, 1, 0, n);
                    if (std::abs (envFbW - 1.0f) > 1.0e-4f)
                        cleanLastView.applyGain (0, n, envFbW);
                }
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
            auto& sm = tapCpuSmoothed[idx];
            sm = sm * 0.85f + instPct * 0.15f;
            tapCpuPct[idx].store (sm, std::memory_order_relaxed);
        }
    }

    for (int i = activeTaps; i < kNumTaps; ++i)
    {
        tapCpuSmoothed[static_cast<size_t> (i)] = 0.0f;
        tapCpuPct[static_cast<size_t> (i)].store (0.0f, std::memory_order_relaxed);
    }

    // Push processed source tap audio into each active Portal's musical delay ring (#29)
    if (splitOddEven)
    {
        processGlobalSlotAudio (kGlobalSlotOdd, oddView, n, bp.oddInsertBypass, bp.oddInsertMix, bp.oddInsertSleep,
                                activePlayHead, sampleTapCpuThisChunk, sr, true);
        processGlobalSlotAudio (kGlobalSlotEven, evenView, n, bp.evenInsertBypass, bp.evenInsertMix, bp.evenInsertSleep,
                                activePlayHead, sampleTapCpuThisChunk, sr, true);

        // Phase-align the lower-latency bus to oddEvenLat when Odd and Even plugins have different latencies
        auto alignPartnerBus = [this, n] (size_t busIdx, juce::AudioBuffer<float>& busView, int delaySamp) noexcept
        {
            if (delaySamp <= 0)
            {
                oddEvenAlignValidSamples[busIdx] = 0;
                oddEvenAlignLastDelay[busIdx] = 0;
                return;
            }
            if (oddEvenAlignLastDelay[busIdx] != delaySamp)
            {
                if (oddEvenAlignLastDelay[busIdx] == 0)
                    oddEvenAlignValidSamples[busIdx] = 0;
                oddEvenAlignLastDelay[busIdx] = delaySamp;
            }
            auto* alignBuf = oddEvenAlignRings[busIdx].getAudioThread();
            if (alignBuf == nullptr || alignBuf->getNumSamples() < kMaxSerialAlignSamples)
                return;
            float* rL = alignBuf->getWritePointer (0);
            float* rR = alignBuf->getWritePointer (1);
            float* bL = busView.getWritePointer (0);
            float* bR = busView.getWritePointer (1);
            int wp = oddEvenAlignWritePos[busIdx];
            int valid = oddEvenAlignValidSamples[busIdx];
            for (int s = 0; s < n; ++s)
            {
                rL[wp] = bL[s];
                rR[wp] = bR[s];
                const bool rdOk = (valid >= delaySamp);
                if (valid < kMaxSerialAlignSamples)
                    ++valid;
                int rd = wp - delaySamp;
                if (rd < 0)
                    rd += kMaxSerialAlignSamples;
                bL[s] = rdOk ? rL[rd] : 0.0f;
                bR[s] = rdOk ? rR[rd] : 0.0f;
                if (++wp >= kMaxSerialAlignSamples)
                    wp = 0;
            }
            oddEvenAlignWritePos[busIdx] = wp;
            oddEvenAlignValidSamples[busIdx] = valid;
        };
        alignPartnerBus (0u, oddView,  oddEvenLat - oddLat);
        alignPartnerBus (1u, evenView, oddEvenLat - evenLat);

        wetView.addFrom (0, 0, oddView,  0, 0, n);
        wetView.addFrom (1, 0, oddView,  1, 0, n);
        wetView.addFrom (0, 0, evenView, 0, 0, n);
        wetView.addFrom (1, 0, evenView, 1, 0, n);
    }
    else
    {
        // Keep sleep/CPU telemetry clean when Odd/Even inserts are bypassed or unloaded
        processGlobalSlotAudio (kGlobalSlotOdd, oddView, n, bp.oddInsertBypass, bp.oddInsertMix, bp.oddInsertSleep,
                                activePlayHead, false, sr, false);
        processGlobalSlotAudio (kGlobalSlotEven, evenView, n, bp.evenInsertBypass, bp.evenInsertMix, bp.evenInsertSleep,
                                activePlayHead, false, sr, false);
    }

    if (anyPortalRunning && portalRingSize > n + 8)
    {
        for (int p = 0; p < kNumPortals; ++p)
        {
            const auto pi = static_cast<size_t> (p);
            auto* pRingBuf = portalRunning[pi] ? portalDelayRings[pi].getAudioThread() : nullptr;
            if (pRingBuf != nullptr
                && pRingBuf->getNumSamples() >= portalRingSize
                && portalTapHistory[static_cast<size_t> (bp.pSrc[pi])].getNumSamples() >= n)
            {
                const float* sL = portalTapHistory[static_cast<size_t> (bp.pSrc[pi])].getReadPointer (0);
                const float* sR = portalTapHistory[static_cast<size_t> (bp.pSrc[pi])].getReadPointer (1);
                float* rL = pRingBuf->getWritePointer (0);
                float* rR = pRingBuf->getWritePointer (1);
                int wp = portalRingWrite[pi];
                for (int s = 0; s < n; ++s)
                {
                    rL[wp] = Layer4Safety::sanitizeSample (sL[s]);
                    rR[wp] = Layer4Safety::sanitizeSample (sR[s]);
                    if (++wp >= portalRingSize) wp = 0;
                }
                portalRingWrite[pi] = wp;
                portalValidSamples[pi] = juce::jmin (portalRingSize, portalValidSamples[pi] + n);
            }
        }
    }

    // Delay dryView (and adtScratchView if active) by dryPdcSamples (tap PDC + Master Wet Insert PDC) only when > 0 (P4).
    if (dryPdcSamples > 0 || lastReportedHostLatency > 0)
    {
        if (dryPdcLastDelay == 0 && dryPdcSamples > 0)
            dryPdcValidSamples = 0;
        dryPdcLastDelay = dryPdcSamples;
        if (auto* dryRingBuf = dryPdcRing.getAudioThread();
            dryRingBuf != nullptr && dryRingBuf->getNumSamples() >= kMaxPdcRingSamples)
        {
            float* ringL = dryRingBuf->getWritePointer (0);
            float* ringR = dryRingBuf->getWritePointer (1);
            float* dViewL = dryView.getWritePointer (0);
            float* dViewR = dryView.getWritePointer (1);
            for (int s = 0; s < n; ++s)
            {
                const float inL = dViewL[s];
                const float inR = dViewR[s];
                ringL[dryPdcWritePos] = inL;
                ringR[dryPdcWritePos] = inR;
                const bool rdOk = (dryPdcValidSamples >= dryPdcSamples);
                if (dryPdcValidSamples < kMaxPdcRingSamples)
                    ++dryPdcValidSamples;
                if (dryPdcSamples > 0)
                {
                    int rd = dryPdcWritePos - dryPdcSamples;
                    if (rd < 0)
                        rd += kMaxPdcRingSamples;
                    dViewL[s] = rdOk ? ringL[rd] : 0.0f;
                    dViewR[s] = rdOk ? ringR[rd] : 0.0f;
                }
                if (++dryPdcWritePos >= kMaxPdcRingSamples)
                    dryPdcWritePos = 0;
            }
        }
    }
    else
    {
        dryPdcValidSamples = 0;
        dryPdcLastDelay = 0;
    }
    if (bp.adtEnable && dryPdcSamples > 0)
    {
        if (adtPdcLastDelay == 0)
            adtPdcValidSamples = 0;
        adtPdcLastDelay = dryPdcSamples;
        if (auto* adtRingBuf = adtPdcRing.getAudioThread();
            adtRingBuf != nullptr && adtRingBuf->getNumSamples() >= kMaxPdcRingSamples)
        {
            float* ringL = adtRingBuf->getWritePointer (0);
            float* ringR = adtRingBuf->getWritePointer (1);
            float* aViewL = adtScratchView.getWritePointer (0);
            float* aViewR = adtScratchView.getWritePointer (1);
            for (int s = 0; s < n; ++s)
            {
                ringL[adtPdcWritePos] = aViewL[s];
                ringR[adtPdcWritePos] = aViewR[s];
                const bool rdOk = (adtPdcValidSamples >= dryPdcSamples);
                if (adtPdcValidSamples < kMaxPdcRingSamples)
                    ++adtPdcValidSamples;
                int rd = adtPdcWritePos - dryPdcSamples;
                if (rd < 0)
                    rd += kMaxPdcRingSamples;
                aViewL[s] = rdOk ? ringL[rd] : 0.0f;
                aViewR[s] = rdOk ? ringR[rd] : 0.0f;
                if (++adtPdcWritePos >= kMaxPdcRingSamples)
                    adtPdcWritePos = 0;
            }
        }
    }

    // Zone C (#4 & #27): Satin Tape Mechanics, Cooper Time Cube, Raw BBD Stages & Karplus-Strong 1V/Oct / Modal Comb
    satinTape.processBlock (wetView, n, bp.satinIps, bp.satinAzimuthMs, bp.satinCrosstalk, bp.satinDolbyA);
    cooperCube.processBlock (wetView, n, bp.cooperMode, bp.cooperMix);
    rawBbdStages.processBlock (wetView, n, effBaseMs, bp.combCfg.bbdStages, bp.combCfg.bbdAaBypass, bp.combCfg.bbdClockBleed);
    CombBbdSpringConfig combCfg = bp.combCfg;
    if (bp.midiPitchEnable)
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

    safety.processWetToneAndOctaves (wetView, n, bp.fbEqFreq, bp.fbEqQ, bp.fbEqGainDb, bp.tiltEqDb,
                                     bp.sweepRateHz, sweepDepth, bp.octSubMix, bp.octUp1Mix, bp.octUp2Mix, bp.slurmAmt);
    safety.processEchoVerbDiffusion (wetView, n, echoDensity, bp.diffSize, bp.diffModRate, bp.diffModDepth);

    const float allTapsNorm = 1.0f / juce::jmax (1.0f, sumAudibleTapGain);
    const bool separateFbBuf = bp.directLoopTopo || bp.envTarget == 3;
    if (bp.fbAllTaps)
    {
        // Grab feedback before wet Shift-Once SSB shift so Shift-Once does not compound across repeats
        const auto& src = separateFbBuf ? cleanWetView : wetView;
        fbView.copyFrom (0, 0, src, 0, 0, n);
        fbView.copyFrom (1, 0, src, 1, 0, n);
        fbView.applyGain (0, n, allTapsNorm);
        if (separateFbBuf)
            safety.processFeedbackTone (fbView, n, bp.fbEqFreq, bp.fbEqQ, bp.fbEqGainDb, bp.tiltEqDb, bp.sweepRateHz, sweepDepth);
    }
    else
    {
        const auto& src = separateFbBuf ? cleanLastView : lastView;
        fbView.copyFrom (0, 0, src, 0, 0, n);
        fbView.copyFrom (1, 0, src, 1, 0, n);
        safety.processFeedbackTone (fbView, n, bp.fbEqFreq, bp.fbEqQ, bp.fbEqGainDb, bp.tiltEqDb, bp.sweepRateHz, sweepDepth);

        const float maxOct = juce::jmax (bp.octSubMix, bp.octUp1Mix, bp.octUp2Mix);
        if (! bp.directLoopTopo && (echoDensity > 0.001f || maxOct > 0.001f))
        {
            const float fdnFeed = juce::jlimit (0.0f, 0.72f, 0.62f * echoDensity + 0.35f * maxOct) * allTapsNorm;
            fbView.addFrom (0, 0, wetView, 0, 0, n, fdnFeed);
            fbView.addFrom (1, 0, wetView, 1, 0, n, fdnFeed);
        }
    }
    // Apply Binson Echorec Swell Bus (#10), Overdub Wear / Dual-PT2399 / Chroma (#28),
    // Continuous spiral frequency shifting (#8), and Feedback Noise Gate + Return Delay (#29)
    if (bp.echorecSwellAmt > 0.001f)
        echorecSwell.processAddToFeedback (fbView, swellView, n, bp.echorecSwellAmt);
    circuitBentReel.processFeedbackBlock (fbView, n, bp.bentCfg);
    safety.processFeedbackSpectralFx (fbView, n, bp.spectralCfg);
    juce::AudioBuffer<float> scKeyView (sidechainBuf.getArrayOfWritePointers(), 2, n);
    const juce::AudioBuffer<float>* extKeyPtr = chunkHasExternalSidechain ? &scKeyView : nullptr;
    fbGateReturn.processBlock (fbView, n, bp.fbGateThreshDb, bp.fbGateHoldMs, bp.fbGateRelMs, bp.fbReturnDelayMs, bp.fbReturnFeel, extKeyPtr);
    processGlobalSlotAudio (kGlobalSlotFeedback, fbView, n, bp.fbInsertBypass, bp.fbInsertMix, bp.fbInsertSleep,
                            activePlayHead, sampleTapCpuThisChunk, sr, false);
    safety.processFeedbackReturn (fbView, n, feedbackAmt, bp.fbComp, bp.stereoMode, bp.fbPolarity, bp.crossFb, bp.recPanAmt,
                                  bp.hqMode, bp.bassMonoHz);
    clock.pushFeedback (fbView.getReadPointer (0), fbView.getReadPointer (1), n, bp.freezeEnabled && ! bp.looperPostFx);

    // Update scrolling magnetic tape-signal visualizer ring (chunk peak max -> O(n/4) SIMD when editor open or headless).
    {
        const float* fbL = fbView.getReadPointer (0);
        const float* fbR = fbView.getReadPointer (1);
        const int binSamples = juce::jmax (128, juce::roundToInt (sr / 60.0));
        int wp = tapeVisWritePos.load (std::memory_order_relaxed);
        int s = 0;
        while (s < n)
        {
            const int remBin = juce::jmax (1, binSamples - tapeVisSampAccum);
            const int take = juce::jmin (n - s, remBin);
            float blkPk = tapeVisBinPeak;
            int k = 0;
           #if MEGADELAY_NEON
            float32x4_t vPk = vdupq_n_f32 (blkPk);
            for (; k + 4 <= take; k += 4)
            {
                const float32x4_t aL = vabsq_f32 (vaddq_f32 (vld1q_f32 (sendL + s + k), vld1q_f32 (fbL + s + k)));
                const float32x4_t aR = vabsq_f32 (vaddq_f32 (vld1q_f32 (sendR + s + k), vld1q_f32 (fbR + s + k)));
                vPk = vmaxq_f32 (vPk, vmaxq_f32 (aL, aR));
            }
            blkPk = vmaxvq_f32 (vPk);
           #elif MEGADELAY_SSE2
            const __m128 signMask = _mm_set1_ps (-0.0f);
            __m128 vPk = _mm_set1_ps (blkPk);
            for (; k + 4 <= take; k += 4)
            {
                const __m128 aL = _mm_andnot_ps (signMask, _mm_add_ps (_mm_loadu_ps (sendL + s + k), _mm_loadu_ps (fbL + s + k)));
                const __m128 aR = _mm_andnot_ps (signMask, _mm_add_ps (_mm_loadu_ps (sendR + s + k), _mm_loadu_ps (fbR + s + k)));
                vPk = _mm_max_ps (vPk, _mm_max_ps (aL, aR));
            }
            const __m128 m1 = _mm_max_ps (vPk, _mm_movehl_ps (vPk, vPk));
            blkPk = _mm_cvtss_f32 (_mm_max_ss (m1, _mm_shuffle_ps (m1, m1, 1)));
           #endif
            for (; k < take; ++k)
            {
                const float sigL = std::abs (sendL[s + k] + fbL[s + k]);
                const float sigR = std::abs (sendR[s + k] + fbR[s + k]);
                blkPk = juce::jmax (blkPk, sigL, sigR);
            }
            tapeVisBinPeak = blkPk;
            tapeVisSampAccum += take;
            s += take;
            if (tapeVisSampAccum >= binSamples)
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
    safety.processSpectralFx (wetView, n, bp.spectralCfg);
    microSlicer.processWetBlock (wetView, n, bp.microCfg);
    circuitBentReel.processWetBlock (wetView, n, bp.bentCfg);
    if (bp.combCfg.springMode == 2 && bp.combCfg.springAmt > 0.001f)
        springEnsemble.processSpring (wetView, n, bp.combCfg.springAmt);
    if (bp.combCfg.tubeEnsembleAmt > 0.001f)
        springEnsemble.processTubeEnsemble (wetView, n, bp.combCfg.tubeEnsembleAmt);

    if (bp.looperPostFx)
    {
        clock.processPostFxLooper (wetView, dryView.getReadPointer (0), dryView.getReadPointer (1),
                                   n, bp.freezeEnabled, bp.freezeMode, bp.loopHalfSpeed, bp.loopReverse,
                                   freezeLoopSamples, bp.shThreshold, loopMemCfg);
    }

    // Zone C (#4): Blend Abbey Road Negative-Delay ADT voice or standalone RS127 S.T.E.E.D. EQ
    if (bp.adtEnable && (! isBypassed || curSendGain > 0.0005f))
    {
        const float adtGain = 0.78f * curSendGain;
        wetView.addFrom (0, 0, adtScratchView, 0, 0, n, adtGain);
        wetView.addFrom (1, 0, adtScratchView, 1, 0, n, adtGain);
    }
    else if (! bp.adtEnable && bp.steedEqAmt > 0.001f)
    {
        adtSteed.applySteedFilter (wetView, n, bp.steedEqAmt);
    }

    processGlobalSlotAudio (kGlobalSlotMasterWet, wetView, n, bp.masterWetBypass, bp.masterWetMix, bp.masterWetSleep,
                            activePlayHead, sampleTapCpuThisChunk, sr, true);

    const float effMasterFuzz = isBypassed ? (bp.masterFuzz * curSendGain) : bp.masterFuzz;
    safety.processMasterOutput (outView, dryView, wetView, n, bp.mixAmt, bp.killDry, bp.duckAmt,
                                bp.stereoMode, bp.stereoWidth, bp.wetPhaseMode, bp.autopanRateHz, bp.autopanDepth, bp.companderOn,
                                effMasterFuzz, extKeyPtr, bp.hqMode, bp.bassMonoHz, bp.duckMidFocus, bp.outGainDb);

    // Auto-sleep bypassed Trails=ON once wet & feedback tails decay completely to silence.
    if (isBypassed && ! bp.freezeEnabled && ! inputSendSmoother.isSmoothing())
    {
        float tailPk = 0.0f;
        const float* wPkL = wetView.getReadPointer (0);
        const float* wPkR = wetView.getReadPointer (1);
        const float* fPkL = fbView.getReadPointer (0);
        const float* fPkR = fbView.getReadPointer (1);
        for (int s = 0; s < n; ++s)
            tailPk = juce::jmax (tailPk, juce::jmax (std::abs (wPkL[s]), std::abs (wPkR[s])),
                                 juce::jmax (std::abs (fPkL[s]), std::abs (fPkR[s])));
        if (tailPk < 1.0e-5f)
        {
            float maxD = 0.0f;
            for (int t = 0; t < activeTaps; ++t)
                maxD = juce::jmax (maxD, targetDelaysL[static_cast<size_t> (t)], targetDelaysR[static_cast<size_t> (t)]);
            const int sleepThresh = juce::jlimit (juce::roundToInt (sr * 0.6), juce::roundToInt (sr * 12.0),
                                                  static_cast<int> (maxD) + juce::roundToInt (sr * 0.5));
            trailsSilentSamples += n;
            if (trailsSilentSamples >= sleepThresh)
            {
                trailsSleeping = true;
                for (size_t i = 0; i < kNumTaps; ++i)
                {
                    tapCpuSmoothed[i] = 0.0f;
                    tapCpuPct[i].store (0.0f, std::memory_order_relaxed);
                }
                for (size_t g = 0; g < kNumGlobalSlots; ++g)
                {
                    globalSlotCpuSmoothed[g] = 0.0f;
                    globalSlotCpuPct[g].store (0.0f, std::memory_order_relaxed);
                }
            }
        }
        else
        {
            trailsSilentSamples = 0;
        }
    }
}

void MegaDelayProcessor::processGlobalSlotAudio (int slotIndex,
                                                 juce::AudioBuffer<float>& ioView,
                                                 int numSamples,
                                                 bool bypassed,
                                                 float wetMix,
                                                 bool autoSleep,
                                                 juce::AudioPlayHead* activePlayHead,
                                                 bool sampleCpu,
                                                 double sr,
                                                 bool alignDryForLatency) noexcept
{
    if (slotIndex < 0 || slotIndex >= kNumGlobalSlots || numSamples <= 0)
        return;

    const auto idx = static_cast<size_t> (slotIndex);
    auto& slot = globalSlots[idx];
    const uint64_t tok = slot.getInstanceToken();
    if (tok != globalSlotSeenTokens[idx])
    {
        globalSlotSeenTokens[idx] = tok;
        globalSlotCpuSmoothed[idx] = 0.0f;
        globalSlotSilenceSamples[idx].store (0, std::memory_order_relaxed);
    }

    const bool active = slot.hasInstance() && ! bypassed;
    auto& mixSm = globalSlotMixSmoothers[idx];
    if (! active)
    {
        mixSm.setCurrentAndTargetValue (wetMix);
        globalSlotMixNeedsSnap[idx] = true;
        globalSlotSleeping[idx].store (false, std::memory_order_relaxed);
        globalSlotSilenceSamples[idx].store (0, std::memory_order_relaxed);
        globalSlotCpuSmoothed[idx] = 0.0f;
        globalSlotCpuPct[idx].store (0.0f, std::memory_order_relaxed);
        return;
    }

    if (globalSlotMixNeedsSnap[idx])
    {
        mixSm.setCurrentAndTargetValue (wetMix);
        globalSlotMixNeedsSnap[idx] = false;
    }
    else
    {
        mixSm.setTargetValue (wetMix);
    }

    float peak = 0.0f;
    const float* inL = ioView.getReadPointer (0);
    const float* inR = ioView.getReadPointer (1);
    for (int s = 0; s < numSamples; ++s)
        peak = juce::jmax (peak, std::abs (inL[s]), std::abs (inR[s]));

    if (autoSleep && peak < 5.6e-5f)
    {
        const int nextSilent = juce::jmin (globalSlotSilenceSamples[idx].load (std::memory_order_relaxed) + numSamples,
                                           static_cast<int> (sr * 30.0));
        globalSlotSilenceSamples[idx].store (nextSilent, std::memory_order_relaxed);
        const double tailSec = juce::jlimit (0.0, 5.0, slot.getTailLengthSeconds());
        const int sleepThresh = static_cast<int> ((1.5 + tailSec) * sr);
        if (nextSilent >= sleepThresh)
        {
            mixSm.skip (numSamples);
            globalSlotSleeping[idx].store (true, std::memory_order_relaxed);
            globalSlotCpuSmoothed[idx] *= 0.7f;
            globalSlotCpuPct[idx].store (globalSlotCpuSmoothed[idx], std::memory_order_relaxed);
            return;
        }
    }
    else
    {
        globalSlotSilenceSamples[idx].store (0, std::memory_order_relaxed);
        globalSlotSleeping[idx].store (false, std::memory_order_relaxed);
    }

    const bool mixSmoothing = mixSm.isSmoothing();
    const float curMix = mixSm.getCurrentValue();
    const bool needBlend = (mixSmoothing || curMix < 0.9995f) && (globalSlotPreBuf.getNumSamples() >= numSamples);
    const int slotLat = alignDryForLatency
                            ? juce::jlimit (0, kMaxSerialAlignSamples - 8, juce::jmax (0, slot.getLatencySamples()))
                            : 0;

    auto& alignRing = globalSlotDryAlignRings[idx];
    int& alignWp = globalSlotDryAlignWritePos[idx];
    int& alignValid = globalSlotDryAlignValidSamples[idx];
    int& alignLastDelay = globalSlotDryAlignLastDelay[idx];
    if (slotLat <= 0)
    {
        alignValid = 0;
        alignLastDelay = 0;
    }
    else if (alignLastDelay == 0)
    {
        alignValid = 0;
        alignLastDelay = slotLat;
    }
    else
    {
        alignLastDelay = slotLat;
    }
    auto* gAlignBuf = (alignDryForLatency && slotLat > 0) ? alignRing.getAudioThread() : nullptr;
    if (alignDryForLatency && slotLat > 0 && gAlignBuf != nullptr && gAlignBuf->getNumSamples() >= kMaxSerialAlignSamples)
    {
        float* rL = gAlignBuf->getWritePointer (0);
        float* rR = gAlignBuf->getWritePointer (1);
        float* preL = needBlend ? globalSlotPreBuf.getWritePointer (0) : nullptr;
        float* preR = needBlend ? globalSlotPreBuf.getWritePointer (1) : nullptr;
        for (int s = 0; s < numSamples; ++s)
        {
            rL[alignWp] = inL[s];
            rR[alignWp] = inR[s];
            const bool rdOk = (alignValid >= slotLat);
            if (alignValid < kMaxSerialAlignSamples)
                ++alignValid;
            if (needBlend)
            {
                int rd = alignWp - slotLat;
                if (rd < 0)
                    rd += kMaxSerialAlignSamples;
                preL[s] = rdOk ? rL[rd] : 0.0f;
                preR[s] = rdOk ? rR[rd] : 0.0f;
            }
            if (++alignWp >= kMaxSerialAlignSamples)
                alignWp = 0;
        }
    }
    else if (needBlend)
    {
        globalSlotPreBuf.copyFrom (0, 0, ioView, 0, 0, numSamples);
        globalSlotPreBuf.copyFrom (1, 0, ioView, 1, 0, numSamples);
    }

    const auto tStart = sampleCpu ? std::chrono::steady_clock::now()
                                  : std::chrono::steady_clock::time_point {};

    scratchMidi.clear();
    slot.processAudio (ioView, scratchMidi, activePlayHead);

    float* outL = ioView.getWritePointer (0);
    float* outR = ioView.getWritePointer (1);
    if (needBlend)
    {
        const float* preL = globalSlotPreBuf.getReadPointer (0);
        const float* preR = globalSlotPreBuf.getReadPointer (1);
        if (mixSmoothing)
        {
            for (int s = 0; s < numSamples; ++s)
            {
                const float w = mixSm.getNextValue();
                const float d = 1.0f - w;
                outL[s] = d * preL[s] + w * Layer4Safety::sanitizeSample (outL[s]);
                outR[s] = d * preR[s] + w * Layer4Safety::sanitizeSample (outR[s]);
            }
        }
        else
        {
            mixSm.skip (numSamples);
            const float dryG = 1.0f - curMix;
            for (int s = 0; s < numSamples; ++s)
            {
                outL[s] = dryG * preL[s] + curMix * Layer4Safety::sanitizeSample (outL[s]);
                outR[s] = dryG * preR[s] + curMix * Layer4Safety::sanitizeSample (outR[s]);
            }
        }
    }
    else
    {
        mixSm.skip (numSamples);
        for (int s = 0; s < numSamples; ++s)
        {
            outL[s] = Layer4Safety::sanitizeSample (outL[s]);
            outR[s] = Layer4Safety::sanitizeSample (outR[s]);
        }
    }

    if (sampleCpu && sr > 0.0)
    {
        const double elapsedUs = std::chrono::duration<double, std::micro> (
            std::chrono::steady_clock::now() - tStart).count();
        const double budgetUs = (static_cast<double> (numSamples) / sr) * 1.0e6;
        const float pct = (budgetUs > 1.0)
                              ? juce::jlimit (0.0f, 999.0f, static_cast<float> ((elapsedUs / budgetUs) * 100.0))
                              : 0.0f;
        globalSlotCpuSmoothed[idx] = 0.85f * globalSlotCpuSmoothed[idx] + 0.15f * pct;
        globalSlotCpuPct[idx].store (globalSlotCpuSmoothed[idx], std::memory_order_relaxed);
    }
}

