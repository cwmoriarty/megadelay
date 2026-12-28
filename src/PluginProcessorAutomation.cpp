#include "PluginProcessor.h"
#include "ProcessorHelpers.h"
#include <unordered_map>

namespace
{
uint32_t packMomentaryCcSpec (const MegaDelayProcessor::MidiCcMapping& m) noexcept
{
    const uint32_t cc   = static_cast<uint32_t> (juce::jlimit (0, 127, m.ccNumber));
    const uint32_t ch   = static_cast<uint32_t> (juce::jlimit (0, 16, m.channel));
    const uint32_t inv  = m.invert ? 1u : 0u;
    const uint32_t minQ = static_cast<uint32_t> (juce::jlimit (0, 255, juce::roundToInt (m.minVal * 255.0f)));
    const uint32_t maxQ = static_cast<uint32_t> (juce::jlimit (0, 255, juce::roundToInt (m.maxVal * 255.0f)));
    return cc | (ch << 7) | (1u << 14) | (inv << 15) | (minQ << 16) | (maxQ << 24);
}
} // namespace

void MegaDelayProcessor::applyVstMacroEscalation (float macroNormalized)
{
    const float clamped = std::isfinite (macroNormalized) ? juce::jlimit (0.0f, 1.0f, macroNormalized) : 0.0f;
    lastAppliedVstMacro.store (clamped, std::memory_order_relaxed);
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
    for (int g = 0; g < kNumGlobalSlots; ++g)
    {
        globalSlots[static_cast<size_t> (g)].applyMacroToParameter (
            getGlobalSlotMacroParamIndex (g),
            clamped,
            getGlobalSlotMacroMin (g),
            getGlobalSlotMacroMax (g));
    }
}

void MegaDelayProcessor::pollVstMacroAutomation()
{
    if (rawGlobal.vstMacro == nullptr)
        return;

    const float val = readModParam (rawGlobal.vstMacro, rawGlobal.modVstMacro, 0.0f);
    const int envTarget = rawGlobal.envFollowTarget != nullptr ? juce::roundToInt (rawGlobal.envFollowTarget->load (std::memory_order_relaxed)) : 0;
    const float envDepth = rawGlobal.envFollowDepth != nullptr ? rawGlobal.envFollowDepth->load (std::memory_order_relaxed) : 0.0f;

    if (envTarget == 4 && std::abs (envDepth) > 0.005f)
    {
        lastAppliedVstMacro.store (val, std::memory_order_relaxed);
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
        const float inEnv = liveInputEnvPeak.load (std::memory_order_relaxed);
        const float gEff = juce::jlimit (0.0f, 1.0f, val + inEnv * envDepth);
        for (int g = 0; g < kNumGlobalSlots; ++g)
        {
            globalSlots[static_cast<size_t> (g)].applyMacroToParameter (
                getGlobalSlotMacroParamIndex (g), gEff, getGlobalSlotMacroMin (g), getGlobalSlotMacroMax (g));
        }
        return;
    }

    if (std::abs (val - lastAppliedVstMacro.load (std::memory_order_relaxed)) > 1.0e-4f)
        applyVstMacroEscalation (val);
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
        // Only the audio thread resets counters/arrays when it observes ArmRequested -> Armed.
        // Never overwrite Committing while commitPendingStrumCapture() is snapshotting the arrays.
        int cur = strumState.load (std::memory_order_acquire);
        while (cur != static_cast<int> (StrumState::Committing))
        {
            if (strumState.compare_exchange_weak (cur, static_cast<int> (StrumState::ArmRequested), std::memory_order_acq_rel))
                break;
        }
    }
    else
    {
        int expected = static_cast<int> (StrumState::ArmRequested);
        if (strumState.compare_exchange_strong (expected, static_cast<int> (StrumState::Idle), std::memory_order_acq_rel))
            return;

        expected = static_cast<int> (StrumState::Armed);
        strumState.compare_exchange_strong (expected, static_cast<int> (StrumState::DisarmRequested), std::memory_order_acq_rel);
    }
}

bool MegaDelayProcessor::commitPendingStrumCapture()
{
    if (strumState.load (std::memory_order_relaxed) != static_cast<int> (StrumState::ReadyToCommit))
        return false;

    int expected = static_cast<int> (StrumState::ReadyToCommit);
    if (! strumState.compare_exchange_strong (expected, static_cast<int> (StrumState::Committing), std::memory_order_acq_rel))
        return false;

    const int count = juce::jlimit (0, kMaxTaps + 1, strumCount.load (std::memory_order_acquire));
    std::array<float, kMaxTaps + 1> hitTimeCopy {};
    std::array<float, kMaxTaps + 1> hitVelCopy {};
    for (int i = 0; i < count; ++i)
    {
        hitTimeCopy[static_cast<size_t> (i)] = strumHitTimeMs[static_cast<size_t> (i)];
        hitVelCopy[static_cast<size_t> (i)] = strumHitVel[static_cast<size_t> (i)];
    }

    int commExp = static_cast<int> (StrumState::Committing);
    strumState.compare_exchange_strong (commExp, static_cast<int> (StrumState::Idle), std::memory_order_acq_rel);

    if (count < 2)
        return false;

    const int numTapsCaptured = juce::jlimit (kMinTaps, kMaxTaps, count - 1);
    const float t0 = hitTimeCopy[0];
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
        const float relMs = juce::jlimit (10.0f, 9000.0f, hitTimeCopy[static_cast<size_t> (i + 1)] - t0);
        setTapFreeDelayMs (i, relMs);
        const float vel = juce::jlimit (0.15f, 1.0f, hitVelCopy[static_cast<size_t> (i + 1)]);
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
void applyBlendedParamValue (juce::RangedAudioParameter* ranged, float v0, float v1, float clampedT)
{
    if (ranged == nullptr)
        return;
    const auto& r = ranged->getNormalisableRange();
    const float defPlain = ranged->convertFrom0to1 (ranged->getDefaultValue());
    const float s0 = std::isfinite (v0) ? juce::jlimit (r.start, r.end, v0) : defPlain;
    const float s1 = std::isfinite (v1) ? juce::jlimit (r.start, r.end, v1) : s0;
    const float targetPlain = (dynamic_cast<juce::AudioParameterFloat*> (ranged) != nullptr)
                                  ? juce::jlimit (r.start, r.end, s0 + clampedT * (s1 - s0))
                                  : ((clampedT < 0.5f) ? s0 : s1);
    const float targetNorm = juce::jlimit (0.0f, 1.0f, ranged->convertTo0to1 (targetPlain));
    if (std::abs (targetNorm - ranged->getValue()) > 1.0e-6f)
        ranged->setValueNotifyingHost (targetNorm);
}

void blendSnapshotPairsById (juce::AudioProcessorValueTreeState& apvts,
                             const std::vector<std::pair<juce::String, float>>& a,
                             const std::vector<std::pair<juce::String, float>>& b,
                             float t)
{
    const float clampedT = std::isfinite (t) ? juce::jlimit (0.0f, 1.0f, t) : 0.0f;
    bool aligned = (a.size() == b.size());
    if (aligned)
    {
        for (size_t i = 0; i < a.size(); ++i)
        {
            if (a[i].first != b[i].first)
            {
                aligned = false;
                break;
            }
        }
    }

    if (aligned)
    {
        for (size_t i = 0; i < a.size(); ++i)
            applyBlendedParamValue (apvts.getParameter (a[i].first), a[i].second, b[i].second, clampedT);
        return;
    }

    // Fallback for XML snapshots whose parameter lists differ in size or order.
    std::unordered_map<std::string, float> bMap;
    bMap.reserve (b.size());
    for (const auto& kv : b)
        bMap[kv.first.toStdString()] = kv.second;

    for (const auto& kv : a)
    {
        if (auto* ranged = apvts.getParameter (kv.first))
        {
            const float v0 = kv.second;
            const auto it = bMap.find (kv.first.toStdString());
            const float v1 = (it != bMap.end()) ? it->second : v0;
            if (it != bMap.end())
                bMap.erase (it);
            applyBlendedParamValue (ranged, v0, v1, clampedT);
        }
    }

    // Also blend any keys present only in B against their default plain value.
    for (const auto& kv : bMap)
    {
        if (auto* ranged = apvts.getParameter (kv.first))
        {
            const float defPlain = ranged->convertFrom0to1 (ranged->getDefaultValue());
            applyBlendedParamValue (ranged, defPlain, kv.second, clampedT);
        }
    }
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

    {
        const ScopedPollSuppress morphGuard (suppressMorphPoll);
        const float targetPos = (slotIndex == 0) ? 0.0f : 1.0f;
        lastAppliedAbMorph.store (targetPos, std::memory_order_relaxed);
        if (auto* morphParam = apvts.getParameter ("abMorph"))
            morphParam->setValueNotifyingHost (targetPos);
    }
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
    const float t = std::isfinite (morphNormalized) ? juce::jlimit (0.0f, 1.0f, morphNormalized) : 0.0f;

    MorphSnapshot snapA, snapB;
    {
        const juce::ScopedLock sl (morphLock);
        snapA = morphSnapshots[0];
        snapB = morphSnapshots[1];
    }

    {
        const ScopedPollSuppress morphGuard (suppressMorphPoll);
        lastAppliedAbMorph.store (t, std::memory_order_relaxed);
        if (auto* morphParam = apvts.getParameter ("abMorph"))
            morphParam->setValueNotifyingHost (t);
    }

    if (! snapA.valid || ! snapB.valid || snapA.values.empty() || snapB.values.empty())
        return;

    {
        const ScopedPollSuppress paramSyncGuard (suppressParamSync);
        const ScopedPollSuppress rigGuard (suppressRigMacroPoll);
        blendSnapshotPairsById (apvts, snapA.values, snapB.values, t);
        for (int m = 0; m < kNumRigMacros; ++m)
            if (auto* raw = rawGlobal.rigMacros[static_cast<size_t> (m)])
                lastAppliedRigMacros[static_cast<size_t> (m)].store (raw->load (std::memory_order_relaxed), std::memory_order_relaxed);
    }

    ensureActiveLazyBuffersOffThread();
    if (latencySyncNeeded.load (std::memory_order_acquire))
        syncReportedLatencyOnMessageThread();
    if (rawGlobal.vstMacro != nullptr)
        applyVstMacroEscalation (rawGlobal.vstMacro->load (std::memory_order_relaxed));
}

void MegaDelayProcessor::pollMorphAutomation()
{
    if (suppressMorphPoll.load (std::memory_order_acquire) > 0 || rawGlobal.abMorph == nullptr)
        return;

    const float val = rawGlobal.abMorph->load (std::memory_order_relaxed);
    if (std::abs (val - lastAppliedAbMorph.load (std::memory_order_relaxed)) > 1.0e-4f)
    {
        if (hasMorphSnapshot (0) && hasMorphSnapshot (1))
            applyMorphPosition (val);
        else
            lastAppliedAbMorph.store (val, std::memory_order_relaxed);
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
    // Purely in-memory factory preset snapshots — never mutates live APVTS parameters or disturbs audio playback.
    constexpr std::array<int, kNumMetaSlots> kSrcPrograms { 0, 1, 3, 6 };
    std::array<MorphSnapshot, kNumMetaSlots> built;
    for (int s = 0; s < kNumMetaSlots; ++s)
    {
        MorphSnapshot snap;
        snap.values = buildFactoryPresetSnapshotValues (kSrcPrograms[static_cast<size_t> (s)]);
        snap.valid = ! snap.values.empty();
        built[static_cast<size_t> (s)] = std::move (snap);
    }

    const juce::ScopedLock sl (morphLock);
    metaSnapshots = std::move (built);
}

void MegaDelayProcessor::applyMetaScanPosition (float scanNormalized)
{
    const float pos = std::isfinite (scanNormalized) ? juce::jlimit (0.0f, 1.0f, scanNormalized) : 0.0f;

    std::vector<MorphSnapshot> activeSnaps;
    {
        const juce::ScopedLock sl (morphLock);
        for (const auto& ms : metaSnapshots)
            if (ms.valid && ! ms.values.empty())
                activeSnaps.push_back (ms);
    }

    {
        const ScopedPollSuppress metaGuard (suppressMetaPoll);
        lastAppliedMetaScan.store (pos, std::memory_order_relaxed);
        if (auto* scanParam = apvts.getParameter ("metaScan"))
            scanParam->setValueNotifyingHost (pos);
    }

    if (activeSnaps.size() < 2)
        return;

    const float scaled = pos * static_cast<float> (activeSnaps.size() - 1);
    const size_t i0 = juce::jmin (activeSnaps.size() - 2, static_cast<size_t> (std::floor (scaled)));
    const size_t i1 = i0 + 1;
    const float localT = juce::jlimit (0.0f, 1.0f, scaled - static_cast<float> (i0));

    const auto& s0 = activeSnaps[i0];
    const auto& s1 = activeSnaps[i1];

    {
        const ScopedPollSuppress paramSyncGuard (suppressParamSync);
        const ScopedPollSuppress morphGuard (suppressMorphPoll);
        const ScopedPollSuppress rigGuard (suppressRigMacroPoll);
        blendSnapshotPairsById (apvts, s0.values, s1.values, localT);
        for (int m = 0; m < kNumRigMacros; ++m)
            if (auto* raw = rawGlobal.rigMacros[static_cast<size_t> (m)])
                lastAppliedRigMacros[static_cast<size_t> (m)].store (raw->load (std::memory_order_relaxed), std::memory_order_relaxed);
    }

    ensureActiveLazyBuffersOffThread();
    if (latencySyncNeeded.load (std::memory_order_acquire))
        syncReportedLatencyOnMessageThread();
    if (rawGlobal.vstMacro != nullptr)
        applyVstMacroEscalation (rawGlobal.vstMacro->load (std::memory_order_relaxed));
}

void MegaDelayProcessor::pollMetaScanAutomation()
{
    if (suppressMetaPoll.load (std::memory_order_acquire) > 0 || rawGlobal.metaScan == nullptr)
        return;

    const float val = rawGlobal.metaScan->load (std::memory_order_relaxed);
    if (std::abs (val - lastAppliedMetaScan.load (std::memory_order_relaxed)) > 1.0e-4f)
    {
        int validCount = 0;
        for (int s = 0; s < kNumMetaSlots; ++s)
            if (hasMetaSnapshot (s))
                ++validCount;
        if (validCount < 2 && val > 1.0e-4f)
        {
            populateDefaultMetaSnapshots();
            validCount = kNumMetaSlots;
        }
        if (validCount >= 2)
            applyMetaScanPosition (val);
        else
            lastAppliedMetaScan.store (val, std::memory_order_relaxed);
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
    {
        const ScopedPollSuppress paramSyncGuard (suppressParamSync);
        const ScopedPollSuppress morphGuard (suppressMorphPoll);
        const ScopedPollSuppress metaGuard (suppressMetaPoll);
        const ScopedPollSuppress rigGuard (suppressRigMacroPoll);
        for (const auto& kv : snap.values)
        {
            if (auto* ranged = apvts.getParameter (kv.first))
            {
                if (std::isfinite (kv.second))
                {
                    const auto& r = ranged->getNormalisableRange();
                    const float clamped = juce::jlimit (r.start, r.end, kv.second);
                    const float targetNorm = juce::jlimit (0.0f, 1.0f, ranged->convertTo0to1 (clamped));
                    if (std::abs (targetNorm - ranged->getValue()) > 1.0e-6f)
                        ranged->setValueNotifyingHost (targetNorm);
                }
            }
        }
        for (int m = 0; m < kNumRigMacros; ++m)
            if (auto* raw = rawGlobal.rigMacros[static_cast<size_t> (m)])
                lastAppliedRigMacros[static_cast<size_t> (m)].store (raw->load (std::memory_order_relaxed), std::memory_order_relaxed);
    }
    ensureActiveLazyBuffersOffThread();
    if (latencySyncNeeded.load (std::memory_order_acquire))
        syncReportedLatencyOnMessageThread();
}

void MegaDelayProcessor::populateDefaultSeqSnapshots()
{
    // Purely in-memory snapshot construction — zero live APVTS parameter mutations while audio is running.
    std::vector<std::pair<juce::String, float>> baseValues;
    for (auto* p : getParameters())
    {
        if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (p))
        {
            const auto id = ranged->getParameterID();
            if (! isMorphExcludedParamId (id))
                baseValues.emplace_back (id, ranged->convertFrom0to1 (ranged->getValue()));
        }
    }

    constexpr std::array<float, kNumSeqSlots> kTimes   { 180.0f, 240.0f, 320.0f, 440.0f, 520.0f, 360.0f, 260.0f, 150.0f };
    constexpr std::array<float, kNumSeqSlots> kHiCuts  { 12000.0f, 8000.0f, 5400.0f, 3600.0f, 2400.0f, 4800.0f, 9200.0f, 15000.0f };
    constexpr std::array<float, kNumSeqSlots> kPans    { -0.7f, -0.45f, -0.2f, 0.2f, 0.55f, 0.75f, 0.3f, -0.3f };
    std::array<MorphSnapshot, kNumSeqSlots> built;

    for (int s = 0; s < kNumSeqSlots; ++s)
    {
        MorphSnapshot snap;
        snap.values = baseValues;
        for (auto& kv : snap.values)
        {
            if (kv.first == "timeMs")           kv.second = kTimes[static_cast<size_t> (s)];
            else if (kv.first == "tap0hiCut")   kv.second = kHiCuts[static_cast<size_t> (s)];
            else if (kv.first == "tap0pan")     kv.second = kPans[static_cast<size_t> (s)];
            else if (kv.first == "tap0reverse") kv.second = (s % 4 == 3) ? 1.0f : 0.0f;
        }
        snap.valid = ! snap.values.empty();
        built[static_cast<size_t> (s)] = std::move (snap);
    }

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
    const auto clean = paramId.trim();
    if (clean.isNotEmpty() && (apvts.getParameter (clean) == nullptr || isMorphExcludedParamId (clean)))
        return;
    {
        const juce::ScopedLock sl (morphLock);
        robotCustomParamId[static_cast<size_t> (slotIndex)] = clean;
    }
    robotHasCustomTarget[static_cast<size_t> (slotIndex)].store (clean.isNotEmpty(), std::memory_order_release);
    bumpStateRevision();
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
    if (modulatorResetPending.exchange (false, std::memory_order_acq_rel))
        resetModulatorRuntimeTracking();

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
            if (sPrev.valid && sCur.valid && ! sPrev.values.empty() && ! sCur.values.empty())
            {
                const ScopedPollSuppress paramSyncGuard (suppressParamSync);
                const ScopedPollSuppress morphGuard (suppressMorphPoll);
                const ScopedPollSuppress metaGuard (suppressMetaPoll);
                const ScopedPollSuppress rigGuard (suppressRigMacroPoll);
                blendSnapshotPairsById (apvts, sPrev.values, sCur.values, seqGlideAlpha);
                for (int m = 0; m < kNumRigMacros; ++m)
                    if (auto* raw = rawGlobal.rigMacros[static_cast<size_t> (m)])
                        lastAppliedRigMacros[static_cast<size_t> (m)].store (raw->load (std::memory_order_relaxed), std::memory_order_relaxed);
            }
        }
    }

    // 2. Per-Knob "Robot" Modulators (LFO / Env / RevEnv / Ramp)
    const float envVal = juce::jlimit (0.0f, 1.0f, liveInputEnvPeak.load (std::memory_order_relaxed) * 1.8f);
    std::array<juce::String, kNumRobots> claimedTargets;
    for (int r = 0; r < kNumRobots; ++r)
    {
        const auto idx = static_cast<size_t> (r);
        const int targetChoice = rawGlobal.robotTarget[idx] != nullptr ? juce::roundToInt (rawGlobal.robotTarget[idx]->load (std::memory_order_relaxed)) : 0;
        const float depth      = rawGlobal.robotDepth[idx] != nullptr ? juce::jlimit (-1.0f, 1.0f, rawGlobal.robotDepth[idx]->load (std::memory_order_relaxed)) : 0.0f;
        const bool hasCustom   = robotHasCustomTarget[idx].load (std::memory_order_acquire);
        if ((targetChoice == 0 && ! hasCustom) || std::abs (depth) <= 0.002f)
        {
            robotActiveParamId[idx].clear();
            robotLastWrittenNorm[idx] = -1.0f;
            continue;
        }

        const int waveMode  = rawGlobal.robotWave[idx] != nullptr ? juce::jlimit (0, 3, juce::roundToInt (rawGlobal.robotWave[idx]->load (std::memory_order_relaxed))) : 0;
        const double rateHz = rawGlobal.robotRate[idx] != nullptr ? juce::jlimit (0.05, 10.0, static_cast<double> (rawGlobal.robotRate[idx]->load (std::memory_order_relaxed))) : 0.75;

        juce::String customId;
        if (hasCustom)
        {
            const juce::ScopedLock sl (morphLock);
            customId = robotCustomParamId[idx];
        }
        const juce::String targetId = customId.isNotEmpty() ? customId : getRobotTargetParamId (targetChoice);
        bool duplicateTarget = false;
        if (targetId.isNotEmpty())
        {
            for (int prev = 0; prev < r; ++prev)
            {
                if (claimedTargets[static_cast<size_t> (prev)] == targetId)
                {
                    duplicateTarget = true;
                    break;
                }
            }
        }
        if (targetId.isEmpty() || duplicateTarget || std::abs (depth) <= 0.002f)
        {
            robotActiveParamId[idx].clear();
            robotLastWrittenNorm[idx] = -1.0f;
            continue;
        }
        claimedTargets[idx] = targetId;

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
        ranged->setValueNotifyingHost (targetNorm);
        // Read back quantized value so discrete Choice/Int/Bool parameters never trigger false manual-drag recentering.
        robotLastWrittenNorm[idx] = ranged->getValue();
    }
}


juce::String MegaDelayProcessor::getMidiTargetDisplayName (const juce::String& targetId)
{
    if (targetId == "__warp")     return "WARP (Hold)";
    if (targetId == "__rubber")   return "Rubber (Hold)";
    if (targetId == "__brake")    return "Brake (Hold)";
    if (targetId == "__abToggle") return "A/B Channel Switch";
    if (targetId == "__tapTempo") return "Tap Tempo";
    if (targetId == "timeMs")     return "Time (ms)";
    if (targetId == "feedback")   return "Feedback";
    if (targetId == "mix")        return "Mix";
    if (targetId == "rigMacro0")  return "Rig Macro 1";
    if (targetId == "rigMacro1")  return "Rig Macro 2";
    if (targetId == "rigMacro2")  return "Rig Macro 3";
    if (targetId == "rigMacro3")  return "Rig Macro 4";
    if (targetId == "vstMacro")   return "VST Macro";
    if (targetId == "abMorph")    return "A/B Morph";
    if (targetId == "duck")       return "Duck";
    if (targetId == "preampDrive") return "Preamp Drive";
    if (targetId == "echoDensity") return "Echo Density";
    if (targetId == "clockModDepth") return "Clock Mod Depth";
    if (targetId == "freqShiftHz") return "Freq Shift Hz";
    if (targetId == "masterFuzz") return "Master Fuzz";
    if (targetId == "combDecay")  return "Comb Decay";
    return targetId;
}

void MegaDelayProcessor::syncMomentaryMidiCcAtomics()
{
    uint32_t wSpec = 0u, rSpec = 0u, bSpec = 0u;
    {
        const juce::ScopedLock sl (midiMapLock);
        for (const auto& m : midiMappings)
        {
            if (m.targetId == "__warp")   wSpec = packMomentaryCcSpec (m);
            if (m.targetId == "__rubber") rSpec = packMomentaryCcSpec (m);
            if (m.targetId == "__brake")  bSpec = packMomentaryCcSpec (m);
        }
    }
    const uint32_t prevW = midiWarpCc.exchange (wSpec, std::memory_order_relaxed);
    const uint32_t prevR = midiRubberCc.exchange (rSpec, std::memory_order_relaxed);
    const uint32_t prevB = midiBrakeCc.exchange (bSpec, std::memory_order_relaxed);
    if (prevW != 0u && wSpec == 0u) momentaryWarp.store (false, std::memory_order_relaxed);
    if (prevR != 0u && rSpec == 0u) momentaryRubber.store (false, std::memory_order_relaxed);
    if (prevB != 0u && bSpec == 0u) momentaryBrake.store (false, std::memory_order_relaxed);
    midiAbTriggerHigh.store (false, std::memory_order_relaxed);
    midiTapTriggerHigh.store (false, std::memory_order_relaxed);
    bumpMidiMapVersion();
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
        midiLearnActive.store (false, std::memory_order_release);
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
    {
        const juce::ScopedLock sl (midiMapLock);
        midiLearnTargetId = targetId.trim();
        midiLearnStartCounter = lastMidiCcCounter.load (std::memory_order_acquire);
        midiLearnActive.store (midiLearnTargetId.isNotEmpty(), std::memory_order_release);
    }
    bumpMidiMapVersion();
}

void MegaDelayProcessor::cancelMidiLearn()
{
    {
        const juce::ScopedLock sl (midiMapLock);
        midiLearnTargetId.clear();
        midiLearnActive.store (false, std::memory_order_release);
    }
    bumpMidiMapVersion();
}

bool MegaDelayProcessor::isMidiLearning() const
{
    return midiLearnActive.load (std::memory_order_acquire);
}

juce::String MegaDelayProcessor::getMidiLearnTargetId() const
{
    const juce::ScopedLock sl (midiMapLock);
    return midiLearnTargetId;
}

void MegaDelayProcessor::pollMidiMappings()
{
    const bool learning = midiLearnActive.load (std::memory_order_acquire);
    if (! learning && midiCcDirtyChMask.load (std::memory_order_acquire) == 0u)
        return;

    // 1. Check pending MIDI Learn capture
    juce::String learnedTarget;
    int learnedCc = -1;
    if (learning)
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
                midiLearnActive.store (false, std::memory_order_release);
            }
        }
        else
        {
            midiLearnActive.store (false, std::memory_order_release);
        }
    }
    if (learnedTarget.isNotEmpty() && learnedCc >= 0 && learnedCc < 120)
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
    const uint32_t dirtyMask = midiCcDirtyChMask.exchange (0u, std::memory_order_acq_rel);
    if (dirtyMask == 0u)
        return;

    std::vector<MidiCcMapping> snapshot;
    {
        const juce::ScopedLock sl (midiMapLock);
        if (midiMappings.empty())
            return;
        snapshot = midiMappings;
    }

    for (size_t chIdx = 0; chIdx < 16; ++chIdx)
    {
        if ((dirtyMask & (1u << static_cast<uint32_t> (chIdx))) == 0u)
            continue;
        const int rxCh = static_cast<int> (chIdx) + 1;

        for (size_t cc = 0; cc < 128; ++cc)
        {
            const uint32_t packed = midiCcPacked[chIdx][cc].load (std::memory_order_acquire);
            const uint32_t seq = packed >> 7;
            if (seq == lastProcessedMidiCcSeq[chIdx][cc])
                continue;
            lastProcessedMidiCcSeq[chIdx][cc] = seq;

            const float rawNorm = static_cast<float> (packed & 0x7fu) / 127.0f;

            for (const auto& m : snapshot)
            {
                if (m.ccNumber != static_cast<int> (cc))
                    continue;
                if (m.channel > 0 && m.channel != rxCh)
                    continue;
                // __warp, __rubber, and __brake are evaluated sample-accurately on the audio thread in processMidiRange().
                if (m.targetId == "__warp" || m.targetId == "__rubber" || m.targetId == "__brake")
                    continue;

                const float shaped = m.invert ? (1.0f - rawNorm) : rawNorm;
                const float outNorm = juce::jlimit (0.0f, 1.0f, m.minVal + shaped * (m.maxVal - m.minVal));

                if (m.targetId == "__abToggle")
                {
                    const bool isHigh = (outNorm >= 0.5f);
                    if (isHigh && ! midiAbTriggerHigh.load (std::memory_order_relaxed))
                        switchCompareSlot (1 - getActiveCompareSlot());
                    midiAbTriggerHigh.store (isHigh, std::memory_order_relaxed);
                }
                else if (m.targetId == "__tapTempo")
                {
                    const bool isHigh = (outNorm >= 0.5f);
                    if (isHigh && ! midiTapTriggerHigh.load (std::memory_order_relaxed))
                        triggerTapTempo (getSelectedTapForTempo());
                    midiTapTriggerHigh.store (isHigh, std::memory_order_relaxed);
                }
                else if (auto* param = apvts.getParameter (m.targetId))
                    param->setValueNotifyingHost (outNorm);
            }
        }
    }
}

