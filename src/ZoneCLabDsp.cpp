#include "ZoneCLabDsp.h"
#include <algorithm>
#include <cmath>

namespace
{
// High-precision cubic Lagrange ring reader: double delay split avoids Float32 mantissa collapse on 180s rings,
// guards against NaN/Inf, and eliminates modulo divisions.
inline float readRingLagrange (const float* buf, int size, int writeIdx, double delaySamp) noexcept
{
    if (size < 8 || ! std::isfinite (delaySamp))
        return 0.0f;
    const double clamped = juce::jlimit (1.0, static_cast<double> (size - 4), delaySamp);
    const int dInt = static_cast<int> (clamped);
    const float f = 1.0f - static_cast<float> (clamped - static_cast<double> (dInt));

    int i0 = writeIdx - dInt - 1;
    if (i0 < 0) i0 += size;
    if (i0 < 0) i0 += size;
    const int im1 = (i0 == 0) ? (size - 1) : (i0 - 1);
    const int i1  = (i0 + 1 == size) ? 0 : (i0 + 1);
    const int i2  = (i1 + 1 == size) ? 0 : (i1 + 1);

    const float xm1 = buf[im1];
    const float x0  = buf[i0];
    const float x1  = buf[i1];
    const float x2  = buf[i2];

    const float c0 = x0;
    const float c1 = x1 - (1.0f / 3.0f) * xm1 - 0.5f * x0 - (1.0f / 6.0f) * x2;
    const float c2 = 0.5f * (xm1 + x1) - x0;
    const float c3 = (1.0f / 6.0f) * (x2 - xm1) + 0.5f * (x0 - x1);
    const float y = ((c3 * f + c2) * f + c1) * f + c0;
    return std::isfinite (y) ? y : 0.0f;
}

inline void readRingLagrangeStereo (const float* bufL, const float* bufR, int size, int writeIdx, double delaySamp,
                                    float& outL, float& outR) noexcept
{
    if (size < 8 || ! std::isfinite (delaySamp))
    {
        outL = 0.0f;
        outR = 0.0f;
        return;
    }
    const double clamped = juce::jlimit (1.0, static_cast<double> (size - 4), delaySamp);
    const int dInt = static_cast<int> (clamped);
    const float f = 1.0f - static_cast<float> (clamped - static_cast<double> (dInt));

    int i0 = writeIdx - dInt - 1;
    if (i0 < 0) i0 += size;
    if (i0 < 0) i0 += size;
    const int im1 = (i0 == 0) ? (size - 1) : (i0 - 1);
    const int i1  = (i0 + 1 == size) ? 0 : (i0 + 1);
    const int i2  = (i1 + 1 == size) ? 0 : (i1 + 1);

    auto eval = [f] (float xm1, float x0, float x1, float x2) noexcept -> float
    {
        const float c1 = x1 - (1.0f / 3.0f) * xm1 - 0.5f * x0 - (1.0f / 6.0f) * x2;
        const float c2 = 0.5f * (xm1 + x1) - x0;
        const float c3 = (1.0f / 6.0f) * (x2 - xm1) + 0.5f * (x0 - x1);
        const float y = ((c3 * f + c2) * f + c1) * f + x0;
        return std::isfinite (y) ? y : 0.0f;
    };
    outL = eval (bufL[im1], bufL[i0], bufL[i1], bufL[i2]);
    outR = eval (bufR[im1], bufR[i0], bufR[i1], bufR[i2]);
}

inline float readRingLagrangePow2 (const float* buf, int sizeMask, int writeIdx, double delaySamp) noexcept
{
    if (sizeMask < 7 || ! std::isfinite (delaySamp))
        return 0.0f;
    const double clamped = juce::jlimit (1.0, static_cast<double> (sizeMask - 3), delaySamp);
    const int dInt = static_cast<int> (clamped);
    const float f = 1.0f - static_cast<float> (clamped - static_cast<double> (dInt));

    const int i0  = (writeIdx - dInt - 1) & sizeMask;
    const int im1 = (i0 - 1) & sizeMask;
    const int i1  = (i0 + 1) & sizeMask;
    const int i2  = (i0 + 2) & sizeMask;

    const float xm1 = buf[im1], x0 = buf[i0], x1 = buf[i1], x2 = buf[i2];
    const float c1 = x1 - (1.0f / 3.0f) * xm1 - 0.5f * x0 - (1.0f / 6.0f) * x2;
    const float c2 = 0.5f * (xm1 + x1) - x0;
    const float c3 = (1.0f / 6.0f) * (x2 - xm1) + 0.5f * (x0 - x1);
    return ((c3 * f + c2) * f + c1) * f + x0;
}

inline void readRingLagrangePow2Stereo (const float* bufL, const float* bufR, int sizeMask, int writeIdx, double delaySamp,
                                        float& outL, float& outR) noexcept
{
    if (sizeMask < 7 || ! std::isfinite (delaySamp))
    {
        outL = 0.0f;
        outR = 0.0f;
        return;
    }
    const double clamped = juce::jlimit (1.0, static_cast<double> (sizeMask - 3), delaySamp);
    const int dInt = static_cast<int> (clamped);
    const float f = 1.0f - static_cast<float> (clamped - static_cast<double> (dInt));

    const int i0  = (writeIdx - dInt - 1) & sizeMask;
    const int im1 = (i0 - 1) & sizeMask;
    const int i1  = (i0 + 1) & sizeMask;
    const int i2  = (i0 + 2) & sizeMask;

    auto eval = [f] (float xm1, float x0, float x1, float x2) noexcept -> float
    {
        const float c1 = x1 - (1.0f / 3.0f) * xm1 - 0.5f * x0 - (1.0f / 6.0f) * x2;
        const float c2 = 0.5f * (xm1 + x1) - x0;
        const float c3 = (1.0f / 6.0f) * (x2 - xm1) + 0.5f * (x0 - x1);
        const float y = ((c3 * f + c2) * f + c1) * f + x0;
        return std::isfinite (y) ? y : 0.0f;
    };
    outL = eval (bufL[im1], bufL[i0], bufL[i1], bufL[i2]);
    outR = eval (bufR[im1], bufR[i0], bufR[i1], bufR[i2]);
}
} // namespace

// =============================================================================
// CooperTimeCubeWaveguide (#4)
// =============================================================================
void CooperTimeCubeWaveguide::prepare (double sampleRate)
{
    sr = sampleRate > 0.0 ? sampleRate : 48000.0;
    ringSize = juce::jmax (2048, static_cast<int> (std::ceil (sr * 0.064)) + 32);
    ring.reclaimRetiredOffThread();
    ring.setSpec (2, ringSize, sr);
    preEmphBiquad.setPeaking (sr, 2400.0f, 1.15f, 4.5f);
    reset();
}

void CooperTimeCubeWaveguide::reset() noexcept
{
    ring.clearAudioThread();
    writeIdx = 0;
    for (auto& ch : apState)
        ch.fill (0.0f);
    preEmphBiquad.reset();
    airLpState = { 0.0f, 0.0f };
}

void CooperTimeCubeWaveguide::processBlock (juce::AudioBuffer<float>& buffer, int numSamples, int mode, float mix) noexcept
{
    const float safeMix = juce::jlimit (0.0f, 1.0f, mix);
    if (numSamples <= 0 || mode <= 0 || safeMix <= 0.0005f || ringSize < 32)
        return;

    auto* ringBuf = ring.getAudioThread();
    if (ringBuf == nullptr || ringBuf->getNumChannels() < 2 || ringBuf->getNumSamples() < ringSize)
        return;

    float delayMsL = 16.0f;
    float delayMsR = 16.0f;
    switch (mode)
    {
        case 1: delayMsL = 14.0f; delayMsR = 14.0f; break;
        case 2: delayMsL = 16.0f; delayMsR = 16.0f; break;
        case 3: delayMsL = 30.0f; delayMsR = 30.0f; break;
        case 4:
        default: delayMsL = 14.0f; delayMsR = 16.0f; break;
    }

    const float delaySampL = static_cast<float> (delayMsL * 0.001 * sr);
    const float delaySampR = static_cast<float> (delayMsR * 0.001 * sr);
    const float airLpCoeff = static_cast<float> (1.0 - std::exp (-juce::MathConstants<double>::twoPi * 6200.0 / sr));
    constexpr float kTubeAp = 0.56f;

    auto* outL = buffer.getWritePointer (0);
    auto* outR = buffer.getNumChannels() > 1 ? buffer.getWritePointer (1) : nullptr;
    auto* rL = ringBuf->getWritePointer (0);
    auto* rR = ringBuf->getWritePointer (1);

    for (int i = 0; i < numSamples; ++i)
    {
        const float inL = Layer4Safety::sanitizeSample (outL[i]);
        const float inR = outR != nullptr ? Layer4Safety::sanitizeSample (outR[i]) : inL;

        // Pre-emphasis + coiled tubing wall dispersion entering waveguide
        float feedL = preEmphBiquad.processSample (0, inL);
        float feedR = preEmphBiquad.processSample (1, inR);
        for (int s = 0; s < 3; ++s)
        {
            const float vL = feedL - kTubeAp * apState[0][static_cast<size_t> (s)];
            feedL = kTubeAp * vL + apState[0][static_cast<size_t> (s)];
            apState[0][static_cast<size_t> (s)] = vL;

            const float vR = feedR - kTubeAp * apState[1][static_cast<size_t> (s)];
            feedR = kTubeAp * vR + apState[1][static_cast<size_t> (s)];
            apState[1][static_cast<size_t> (s)] = vR;
        }

        rL[writeIdx] = feedL;
        rR[writeIdx] = feedR;

        float tubeL = readRingLagrange (rL, ringSize, writeIdx, delaySampL);
        float tubeR = readRingLagrange (rR, ringSize, writeIdx, delaySampR);

        // Air-column high-frequency attenuation along coiled hose
        airLpState[0] += airLpCoeff * (tubeL - airLpState[0]);
        airLpState[1] += airLpCoeff * (tubeR - airLpState[1]);
        tubeL = airLpState[0];
        tubeR = airLpState[1];

        outL[i] = inL * (1.0f - safeMix * 0.5f) + tubeL * safeMix;
        if (outR != nullptr)
            outR[i] = inR * (1.0f - safeMix * 0.5f) + tubeR * safeMix;

        if (++writeIdx >= ringSize)
            writeIdx = 0;
    }
}

// =============================================================================
// AbbeyRoadAdtSteed (#4)
// =============================================================================
void AbbeyRoadAdtSteed::prepare (double sampleRate)
{
    sr = sampleRate > 0.0 ? sampleRate : 48000.0;
    const int la = juce::jmax (16, static_cast<int> (std::round (sr * 0.025)));
    lookaheadSamples.store (la, std::memory_order_release);
    ringSize = juce::jmax (4096, la * 3 + 256);
    ring.reclaimRetiredOffThread();
    ring.setSpec (2, ringSize, sr);
    cachedSteedHpC = static_cast<float> (1.0 - std::exp (-juce::MathConstants<double>::twoPi * 165.0 / sr));
    cachedSteedLpC = static_cast<float> (1.0 - std::exp (-juce::MathConstants<double>::twoPi * 6800.0 / sr));
    rs127Bell.setPeaking (sr, 3200.0f, 1.8f, 6.0f);
    reset();
}

void AbbeyRoadAdtSteed::reset() noexcept
{
    ring.clearAudioThread();
    writeIdx = 0;
    lfoPhase = 0.0;
    steedHp = { 0.0f, 0.0f };
    steedLp = { 0.0f, 0.0f };
    rs127Bell.reset();
}

void AbbeyRoadAdtSteed::processDryAndAdt (juce::AudioBuffer<float>& dryBuf,
                                          juce::AudioBuffer<float>& adtOutBuf,
                                          int numSamples,
                                          float offsetMs,
                                          float rateHz,
                                          float depth,
                                          float steedEqAmt) noexcept
{
    const int la = lookaheadSamples.load (std::memory_order_acquire);
    if (numSamples <= 0 || ringSize < la + 8)
    {
        if (numSamples > 0) adtOutBuf.clear (0, numSamples);
        return;
    }

    auto* ringBuf = ring.getAudioThread();
    if (ringBuf == nullptr || ringBuf->getNumChannels() < 2 || ringBuf->getNumSamples() < ringSize)
    {
        // Always silence adtOutBuf while lazy ring allocates off-thread so stale scratch never buzzes.
        adtOutBuf.clear (0, numSamples);
        return;
    }

    const float baseOffsetSamp = static_cast<float> (juce::jlimit (-24.0f, 24.0f, offsetMs) * 0.001 * sr);
    const float swingSamp = juce::jlimit (0.0f, 1.0f, depth) * static_cast<float> (0.0065 * sr);
    const double phaseInc = juce::jlimit (0.05, 5.0, static_cast<double> (rateHz)) / sr;
    const double twoPi = juce::MathConstants<double>::twoPi;

    // Quadrature oscillator (eliminates 2x per-sample std::sin; +0.25 cycle = cos!)
    float lfoS = static_cast<float> (std::sin (twoPi * lfoPhase));
    float lfoC = static_cast<float> (std::cos (twoPi * lfoPhase));
    const float incS = static_cast<float> (std::sin (twoPi * phaseInc));
    const float incC = static_cast<float> (std::cos (twoPi * phaseInc));
    lfoPhase += phaseInc * static_cast<double> (numSamples);
    lfoPhase -= std::floor (lfoPhase);

    auto* dL = dryBuf.getWritePointer (0);
    auto* dR = dryBuf.getWritePointer (1);
    auto* aL = adtOutBuf.getWritePointer (0);
    auto* aR = adtOutBuf.getWritePointer (1);
    auto* rL = ringBuf->getWritePointer (0);
    auto* rR = ringBuf->getWritePointer (1);

    for (int i = 0; i < numSamples; ++i)
    {
        rL[writeIdx] = Layer4Safety::sanitizeSample (dL[i]);
        rR[writeIdx] = Layer4Safety::sanitizeSample (dR[i]);

        // PDC-aligned dry signal delayed by exact 25 ms lookahead
        int dryReadIdx = writeIdx - la;
        if (dryReadIdx < 0) dryReadIdx += ringSize;
        dL[i] = rL[dryReadIdx];
        dR[i] = rR[dryReadIdx];

        // Varispeed ADT voice can swing AHEAD of dry (delay < lookaheadSamples when offsetMs < 0)
        const float adtDelayL = juce::jlimit (1.0f, static_cast<float> (ringSize - 6),
                                              static_cast<float> (la) + baseOffsetSamp + lfoS * swingSamp);
        const float adtDelayR = juce::jlimit (1.0f, static_cast<float> (ringSize - 6),
                                              static_cast<float> (la) + baseOffsetSamp + lfoC * swingSamp);

        aL[i] = readRingLagrange (rL, ringSize, writeIdx, adtDelayL);
        aR[i] = readRingLagrange (rR, ringSize, writeIdx, adtDelayR);

        const float nextS = lfoS * incC + lfoC * incS;
        const float nextC = lfoC * incC - lfoS * incS;
        lfoS = nextS;
        lfoC = nextC;
        if (++writeIdx >= ringSize) writeIdx = 0;
    }

    if (steedEqAmt > 0.001f)
        applySteedFilter (adtOutBuf, numSamples, steedEqAmt);
}

void AbbeyRoadAdtSteed::applySteedFilter (juce::AudioBuffer<float>& buf, int numSamples, float steedEqAmt) noexcept
{
    const float amt = juce::jlimit (0.0f, 1.0f, steedEqAmt);
    if (amt <= 0.001f)
        return;

    const float hpCoeff = cachedSteedHpC;
    const float lpCoeff = cachedSteedLpC;
    auto* L = buf.getWritePointer (0);
    auto* R = buf.getNumChannels() > 1 ? buf.getWritePointer (1) : nullptr;

    for (int i = 0; i < numSamples; ++i)
    {
        const float inL = Layer4Safety::sanitizeSample (L[i]);
        steedHp[0] += hpCoeff * (inL - steedHp[0]);
        float sL = inL - steedHp[0];
        sL = rs127Bell.processSample (0, sL);
        steedLp[0] += lpCoeff * (sL - steedLp[0]);
        L[i] = Layer4Safety::sanitizeSample (inL + amt * (steedLp[0] - inL));

        if (R != nullptr)
        {
            const float inR = Layer4Safety::sanitizeSample (R[i]);
            steedHp[1] += hpCoeff * (inR - steedHp[1]);
            float sR = inR - steedHp[1];
            sR = rs127Bell.processSample (1, sR);
            steedLp[1] += lpCoeff * (sR - steedLp[1]);
            R[i] = Layer4Safety::sanitizeSample (inR + amt * (steedLp[1] - inR));
        }
    }
}

// =============================================================================
// SatinTapeMechanics (#4)
// =============================================================================
void SatinTapeMechanics::prepare (double sampleRate)
{
    sr = sampleRate > 0.0 ? sampleRate : 48000.0;
    lastIps = -1;
    reset();
}

void SatinTapeMechanics::reset() noexcept
{
    headBump.reset();
    gapLp1 = { 0.0f, 0.0f };
    gapLp2 = { 0.0f, 0.0f };
    xtalkHp = { 0.0f, 0.0f };
    dolbyHpMid = { 0.0f, 0.0f };
    dolbyHpHigh = { 0.0f, 0.0f };
    dolbyEnvMid = { 0.0f, 0.0f };
    dolbyEnvHigh = { 0.0f, 0.0f };
    for (auto& ch : azimRing)
        ch.fill (0.0f);
    azimWrite = 0;
}

void SatinTapeMechanics::processBlock (juce::AudioBuffer<float>& buffer,
                                       int numSamples,
                                       int ipsMode,
                                       float azimuthMs,
                                       float crosstalk,
                                       bool dolbyA) noexcept
{
    const bool hasAzim = std::abs (azimuthMs) > 0.005f;
    const bool hasXtalk = crosstalk > 0.002f;
    if (ipsMode <= 0 && ! hasAzim && ! hasXtalk && ! dolbyA)
        return;

    static constexpr std::array<float, 6> kBumpHz   { 60.0f, 46.0f, 62.0f, 84.0f, 102.0f, 122.0f };
    static constexpr std::array<float, 6> kBumpDb   { 0.0f,  2.2f,  3.2f,  4.4f,  5.2f,   5.8f };
    static constexpr std::array<float, 6> kGapCutHz { 20000.0f, 18000.0f, 13800.0f, 9200.0f, 6100.0f, 3800.0f };

    const int ips = juce::jlimit (0, 5, ipsMode);
    if (ips != lastIps)
    {
        lastIps = ips;
        if (ips > 0)
            headBump.setPeaking (sr, kBumpHz[static_cast<size_t> (ips)], 1.35f, kBumpDb[static_cast<size_t> (ips)]);
        else
            headBump.setBypass();
    }

    const float gapCoeff = (ips > 0)
                               ? static_cast<float> (1.0 - std::exp (-juce::MathConstants<double>::twoPi * static_cast<double> (kGapCutHz[static_cast<size_t> (ips)]) / sr))
                               : 1.0f;
    const float xtalkCoeff = static_cast<float> (1.0 - std::exp (-juce::MathConstants<double>::twoPi * 600.0 / sr));
    const float safeXtalk = juce::jlimit (0.0f, 0.35f, crosstalk);
    const float azimSamp = static_cast<float> (juce::jlimit (-0.5f, 0.5f, azimuthMs) * 0.001 * sr);
    const float azimDelayL = (azimSamp < 0.0f) ? (-azimSamp + 1.0f) : 1.0f;
    const float azimDelayR = (azimSamp > 0.0f) ? (azimSamp + 1.0f) : 1.0f;

    const float dolbyMidC  = static_cast<float> (1.0 - std::exp (-juce::MathConstants<double>::twoPi * 3000.0 / sr));
    const float dolbyHighC = static_cast<float> (1.0 - std::exp (-juce::MathConstants<double>::twoPi * 9000.0 / sr));
    const float dolbyEnvC  = static_cast<float> (1.0 - std::exp (-1.0 / (0.018 * sr)));

    auto* L = buffer.getWritePointer (0);
    auto* R = buffer.getNumChannels() > 1 ? buffer.getWritePointer (1) : nullptr;

    for (int i = 0; i < numSamples; ++i)
    {
        float sL = Layer4Safety::sanitizeSample (L[i]);
        float sR = R != nullptr ? Layer4Safety::sanitizeSample (R[i]) : sL;

        if (ips > 0)
        {
            // Head-bump resonance + 2nd-order repro gap-width HF rolloff
            sL = headBump.processSample (0, sL);
            sR = headBump.processSample (1, sR);
            gapLp1[0] += gapCoeff * (sL - gapLp1[0]);
            gapLp2[0] += gapCoeff * (gapLp1[0] - gapLp2[0]);
            gapLp1[1] += gapCoeff * (sR - gapLp1[1]);
            gapLp2[1] += gapCoeff * (gapLp1[1] - gapLp2[1]);
            sL = gapLp2[0];
            sR = gapLp2[1];
        }

        if (hasAzim)
        {
            azimRing[0][static_cast<size_t> (azimWrite)] = sL;
            azimRing[1][static_cast<size_t> (azimWrite)] = sR;
            sL = readRingLagrange (azimRing[0].data(), kAzimRingSize, azimWrite, azimDelayL);
            sR = readRingLagrange (azimRing[1].data(), kAzimRingSize, azimWrite, azimDelayR);
            if (++azimWrite >= kAzimRingSize)
                azimWrite = 0;
        }

        if (hasXtalk && R != nullptr)
        {
            xtalkHp[0] += xtalkCoeff * (sL - xtalkHp[0]);
            xtalkHp[1] += xtalkCoeff * (sR - xtalkHp[1]);
            const float bleedL = (sL - xtalkHp[0]) * safeXtalk;
            const float bleedR = (sR - xtalkHp[1]) * safeXtalk;
            sL += bleedR;
            sR += bleedL;
        }

        if (dolbyA)
        {
            // Dolby A encode-only exciter: quiet-signal upward compression on >3kHz & >9kHz air bands
            for (int ch = 0; ch < 2; ++ch)
            {
                float& sample = (ch == 0) ? sL : sR;
                const auto c = static_cast<size_t> (ch);
                dolbyHpMid[c]  += dolbyMidC  * (sample - dolbyHpMid[c]);
                dolbyHpHigh[c] += dolbyHighC * (sample - dolbyHpHigh[c]);
                const float bandMid  = sample - dolbyHpMid[c];
                const float bandHigh = sample - dolbyHpHigh[c];
                dolbyEnvMid[c]  += dolbyEnvC * (std::abs (bandMid) - dolbyEnvMid[c]);
                dolbyEnvHigh[c] += dolbyEnvC * (std::abs (bandHigh) - dolbyEnvHigh[c]);
                const float boostMid  = juce::jlimit (0.0f, 1.2f, 0.28f / (0.14f + dolbyEnvMid[c] * 4.5f));
                const float boostHigh = juce::jlimit (0.0f, 1.6f, 0.36f / (0.10f + dolbyEnvHigh[c] * 5.5f));
                sample += bandMid * boostMid * 0.45f + bandHigh * boostHigh * 0.55f;
            }
        }

        L[i] = Layer4Safety::sanitizeSample (sL);
        if (R != nullptr)
            R[i] = Layer4Safety::sanitizeSample (sR);
    }
}

// =============================================================================
// RollingMemoryScanner (#5 - Chase Bliss Habit 3-minute history)
// =============================================================================
void RollingMemoryScanner::prepare (double sampleRate) noexcept
{
    sr.store (sampleRate > 0.0 ? sampleRate : 48000.0, std::memory_order_release);
    wanderPhaseA = 0.0;
    wanderPhaseB = 0.27;
    smoothedDelaySamp = 0.0;
    clear();
}

bool RollingMemoryScanner::needsReallocForSampleRate() const noexcept
{
    auto* b = activeBuf.load (std::memory_order_acquire);
    if (b == nullptr)
        return false;
    const double curSr = sr.load (std::memory_order_acquire);
    const int needed = juce::jmax (4096, static_cast<int> (std::ceil (curSr * static_cast<double> (maxSeconds))) + 32);
    return (b->totalSamples != needed || std::abs (b->sampleRate - curSr) >= 1.0);
}

void RollingMemoryScanner::ensureAllocatedOffThread()
{
    const juce::ScopedLock sl (allocLock);
    const double curSr = sr.load (std::memory_order_acquire);
    const int needed = juce::jmax (4096, static_cast<int> (std::ceil (curSr * static_cast<double> (maxSeconds))) + 32);
    if (ownedBuf != nullptr && ownedBuf->totalSamples == needed && std::abs (ownedBuf->sampleRate - curSr) < 1.0)
        return;

    auto next = std::make_shared<HistoryBuffer>();
    next->audio.setSize (2, needed, false, true, false);
    next->audio.clear();
    next->totalSamples = needed;
    next->writePos = 0;
    next->validSamples.store (0, std::memory_order_relaxed);
    next->sampleRate = curSr;

    if (ownedBuf != nullptr)
        retiredBufs.push_back (ownedBuf); // keep old buffer alive until audio stops / teardown
    ownedBuf = next;
    activeBuf.store (ownedBuf.get(), std::memory_order_release);
}

void RollingMemoryScanner::reclaimRetiredOffThread() noexcept
{
    const juce::ScopedLock sl (allocLock);
    retiredBufs.clear();
}

void RollingMemoryScanner::clear() noexcept
{
    // O(1) audio-thread clear: resetting validSamples prevents reading any prior samples (no 69-276 MB memset stall)
    if (auto* b = activeBuf.load (std::memory_order_acquire))
    {
        b->writePos = 0;
        b->validSamples.store (0, std::memory_order_release);
    }
    smoothedDelaySamp = 0.0;
}

int RollingMemoryScanner::getValidSamples() const noexcept
{
    if (auto* b = activeBuf.load (std::memory_order_acquire))
        return b->validSamples.load (std::memory_order_acquire);
    return 0;
}

void RollingMemoryScanner::processAudioThread (const float* inL,
                                               const float* inR,
                                               float* destL,
                                               float* destR,
                                               int numSamples,
                                               float scanPos,
                                               float wander,
                                               float mix) noexcept
{
    auto* b = activeBuf.load (std::memory_order_acquire);
    if (b == nullptr || b->totalSamples < 16)
        return;

    const float safePos = juce::jlimit (0.0f, 1.0f, scanPos);
    const float safeWander = juce::jlimit (0.0f, 1.0f, wander);
    const float safeMix = juce::jlimit (0.0f, 1.0f, mix);
    const bool useWander = (safeWander > 0.0005f);
    const double wanderIncA = (0.07 + 0.35 * static_cast<double> (safeWander)) / b->sampleRate;
    const double wanderIncB = wanderIncA * 1.6180339887;
    const double delaySlew = 1.0 - std::exp (-1.0 / (0.035 * b->sampleRate));

    auto* rL = b->audio.getWritePointer (0);
    auto* rR = b->audio.getWritePointer (1);
    const int size = b->totalSamples;
    int valid = b->validSamples.load (std::memory_order_relaxed);
    int wp = b->writePos;

    const double twoPi = juce::MathConstants<double>::twoPi;
    double sA = useWander ? std::sin (twoPi * wanderPhaseA) : 0.0;
    double cA = useWander ? std::cos (twoPi * wanderPhaseA) : 1.0;
    const double incSA = useWander ? std::sin (twoPi * wanderIncA) : 0.0;
    const double incCA = useWander ? std::cos (twoPi * wanderIncA) : 1.0;
    double sB = useWander ? std::sin (twoPi * wanderPhaseB + 1.1) : 0.0;
    double cB = useWander ? std::cos (twoPi * wanderPhaseB + 1.1) : 1.0;
    const double incSB = useWander ? std::sin (twoPi * wanderIncB) : 0.0;
    const double incCB = useWander ? std::cos (twoPi * wanderIncB) : 1.0;
    if (useWander)
    {
        wanderPhaseA += wanderIncA * static_cast<double> (numSamples); wanderPhaseA -= std::floor (wanderPhaseA);
        wanderPhaseB += wanderIncB * static_cast<double> (numSamples); wanderPhaseB -= std::floor (wanderPhaseB);
    }

    for (int i = 0; i < numSamples; ++i)
    {
        const float dryL = Layer4Safety::sanitizeSample (inL[i]);
        const float dryR = Layer4Safety::sanitizeSample (inR[i]);

        rL[wp] = dryL;
        rR[wp] = dryR;
        if (valid < size - 8)
            ++valid;

        if (safeMix > 0.0005f && valid > 16)
        {
            const double lfo = useWander ? (0.5 * sA + 0.3 * sB) : 0.0;
            const double effPos = juce::jlimit (0.01, 0.99, static_cast<double> (safePos) + static_cast<double> (safeWander) * 0.38 * lfo);
            const double maxValidD = static_cast<double> (valid - 4);
            const double targetDelay = juce::jlimit (4.0, maxValidD, effPos * maxValidD);
            if (smoothedDelaySamp < 1.0)
                smoothedDelaySamp = targetDelay;
            else
                smoothedDelaySamp += delaySlew * (targetDelay - smoothedDelaySamp);

            float memL, memR;
            readRingLagrangeStereo (rL, rR, size, wp, smoothedDelaySamp, memL, memR);

            destL[i] = Layer4Safety::sanitizeSample (destL[i] + memL * safeMix);
            destR[i] = Layer4Safety::sanitizeSample (destR[i] + memR * safeMix);
        }

        if (useWander)
        {
            const double nSA = sA * incCA + cA * incSA;
            const double nCA = cA * incCA - sA * incSA;
            sA = nSA; cA = nCA;
            const double nSB = sB * incCB + cB * incSB;
            const double nCB = cB * incCB - sB * incSB;
            sB = nSB; cB = nCB;
        }
        if (++wp >= size) wp = 0;
    }

    b->writePos = wp;
    b->validSamples.store (valid, std::memory_order_release);
}

// =============================================================================
// MicroLoopAndSlicerEngine (#9)
// =============================================================================
void MicroLoopAndSlicerEngine::prepare (double sampleRate)
{
    sr = sampleRate > 0.0 ? sampleRate : 48000.0;
    // >= 650 ms so a 150 ms micro-loop slice held for 3 repeats (450 ms) never overwrites itself
    microRingSize = juce::jmax (8192, static_cast<int> (std::ceil (sr * 0.65)) + 64);
    reclaimRetiredOffThread();
    microRing.setSpec (2, microRingSize, sr);
    weaveRingL.setSpec (kMaxTaps, kWeaveLen, sr);
    weaveRingR.setSpec (kMaxTaps, kWeaveLen, sr);
    reset();
}

void MicroLoopAndSlicerEngine::reset() noexcept
{
    microRing.clearAudioThread();
    weaveRingL.clearAudioThread();
    weaveRingR.clearAudioThread();
    microWriteIdx = 0;
    microGrainPhase = 0.0;
    microTargetAnchor = 0;
    microFreezeAnchorA = 0;
    microFreezeAnchorB = 0;
    microRepeatCount = 0;
    dropClockPhase = 0.0;
    dropTargetGain = 1.0f;
    dropSmoothGain = 1.0f;
    trimEnv = 0.0f;
    trimGateTimer = 1.0f;
    slicerPhase = 0.0;
    lastSlicerStep = -1;
    slicerRandL = 1.0f;
    slicerRandR = 1.0f;
    slicerGainL = 1.0f;
    slicerGainR = 1.0f;
    scannerPhase = 0.0;
    scannerIdx = 0;
    scannerDir = 1;
    scannerSmoothedGains.fill (1.0f);
    scannerCurrentTap.store (0, std::memory_order_relaxed);
    weaveWriteIdx.fill (0);
    weavePhase.fill (0.0);
}

float MicroLoopAndSlicerEngine::nextNoise01() noexcept
{
    uint32_t x = rng;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    rng = x != 0u ? x : 0x2468ace1u;
    return static_cast<float> (rng & 0x00ffffffu) / 16777216.0f;
}

void MicroLoopAndSlicerEngine::processTapStretchWeave (int tapIndex,
                                                      int activeTaps,
                                                      juce::AudioBuffer<float>& tapBuf,
                                                      int numSamples,
                                                      float amount) noexcept
{
    if (tapIndex < 0 || tapIndex >= kMaxTaps || activeTaps < 2)
        return;

    const float safeAmt = juce::jlimit (0.0f, 1.0f, amount);
    auto* wvBufL = (safeAmt > 0.001f) ? weaveRingL.getAudioThread() : weaveRingL.peekAudioThread();
    auto* wvBufR = (safeAmt > 0.001f) ? weaveRingR.getAudioThread() : weaveRingR.peekAudioThread();
    if (wvBufL == nullptr || wvBufR == nullptr || wvBufL->getNumSamples() < kWeaveLen || wvBufR->getNumSamples() < kWeaveLen)
        return;

    auto* curL = tapBuf.getWritePointer (0);
    auto* curR = tapBuf.getWritePointer (1);
    auto* dstRingL = wvBufL->getWritePointer (tapIndex);
    auto* dstRingR = wvBufR->getWritePointer (tapIndex);
    int wPos = weaveWriteIdx[static_cast<size_t> (tapIndex)];

    if (safeAmt <= 0.001f)
    {
        // Keep weave rings warm once allocated so turning Stretch Weave up is instant & click-free
        for (int i = 0; i < numSamples; ++i)
        {
            dstRingL[wPos] = Layer4Safety::sanitizeSample (curL[i]);
            dstRingR[wPos] = Layer4Safety::sanitizeSample (curR[i]);
            if (++wPos >= kWeaveLen) wPos = 0;
        }
        weaveWriteIdx[static_cast<size_t> (tapIndex)] = wPos;
        return;
    }

    const int nTaps = juce::jlimit (kMinTaps, kMaxTaps, activeTaps);
    const int neighborIdx = (tapIndex + nTaps - 1) % nTaps;
    const auto* nbrRingL = wvBufL->getReadPointer (neighborIdx);
    const auto* nbrRingR = wvBufR->getReadPointer (neighborIdx);
    constexpr int kWeaveMask = kWeaveLen - 1;
    // Start neighbor read anchor at the beginning of this chunk's neighbor span and advance +1/sample
    // (continuous forward 0.5x time-stretch with zero block-boundary teleportation)
    int nbrWPos = (weaveWriteIdx[static_cast<size_t> (neighborIdx)] - numSamples) & kWeaveMask;
    constexpr double kGrainWin = 1024.0;
    double ph = weavePhase[static_cast<size_t> (tapIndex)];

    for (int i = 0; i < numSamples; ++i)
    {
        const float inL = Layer4Safety::sanitizeSample (curL[i]);
        const float inR = Layer4Safety::sanitizeSample (curR[i]);
        dstRingL[wPos] = inL;
        dstRingR[wPos] = inR;

        // 0.5x half-speed Hann-windowed cross-tap grain from neighbor tap (sin^2(pi*(p+0.5)) == 1 - sin^2(pi*p))
        ph += 0.5 / kGrainWin;
        if (ph >= 1.0) ph -= 1.0;
        const double pA = ph;
        const double pB = (pA >= 0.5) ? (pA - 0.5) : (pA + 0.5);
        const float wA = fastHannSq (pA);
        const float wB = 1.0f - wA;
        const double dA = 16.0 + pA * kGrainWin;
        const double dB = 16.0 + pB * kGrainWin;

        float aL, aR, bL, bR;
        readRingLagrangePow2Stereo (nbrRingL, nbrRingR, kWeaveMask, nbrWPos, dA, aL, aR);
        readRingLagrangePow2Stereo (nbrRingL, nbrRingR, kWeaveMask, nbrWPos, dB, bL, bR);
        const float wvL = aL * wA + bL * wB;
        const float wvR = aR * wA + bR * wB;

        // Interleave neighbor's stretched texture across L/R for lush woven stereo motion
        curL[i] = inL * (1.0f - safeAmt * 0.55f) + wvR * (safeAmt * 0.78f);
        curR[i] = inR * (1.0f - safeAmt * 0.55f) + wvL * (safeAmt * 0.78f);

        wPos = (wPos + 1) & kWeaveMask;
        nbrWPos = (nbrWPos + 1) & kWeaveMask;
    }

    weaveWriteIdx[static_cast<size_t> (tapIndex)] = wPos;
    weavePhase[static_cast<size_t> (tapIndex)] = ph;
}

void MicroLoopAndSlicerEngine::advanceTapScanner (int numSamples,
                                                  int activeTaps,
                                                  int mode,
                                                  float rateHz,
                                                  std::array<float, kMaxTaps>& outTapGains) noexcept
{
    const int nTaps = juce::jlimit (kMinTaps, kMaxTaps, activeTaps);
    if (mode <= 0)
    {
        outTapGains.fill (1.0f);
        scannerSmoothedGains.fill (1.0f);
        scannerCurrentTap.store (0, std::memory_order_relaxed);
        return;
    }

    const double stepInc = juce::jlimit (0.25, 16.0, static_cast<double> (rateHz)) * static_cast<double> (numSamples) / sr;
    scannerPhase += stepInc;
    while (scannerPhase >= 1.0)
    {
        scannerPhase -= 1.0;
        if (mode == 1) // Forward
        {
            scannerIdx = (scannerIdx + 1) % nTaps;
        }
        else if (mode == 2) // Pendulum
        {
            scannerIdx += scannerDir;
            if (scannerIdx >= nTaps - 1)
            {
                scannerIdx = nTaps - 1;
                scannerDir = -1;
            }
            else if (scannerIdx <= 0)
            {
                scannerIdx = 0;
                scannerDir = 1;
            }
        }
        else // Random
        {
            scannerIdx = static_cast<int> (std::floor (nextNoise01() * static_cast<float> (nTaps))) % nTaps;
        }
    }
    scannerIdx = juce::jlimit (0, nTaps - 1, scannerIdx);
    scannerCurrentTap.store (scannerIdx, std::memory_order_relaxed);

    const float slew = static_cast<float> (1.0 - std::exp (-static_cast<double> (numSamples) / (0.010 * sr)));
    for (int t = 0; t < kMaxTaps; ++t)
    {
        const float target = (t == scannerIdx) ? 1.0f : 0.04f;
        auto& g = scannerSmoothedGains[static_cast<size_t> (t)];
        g += slew * (target - g);
        outTapGains[static_cast<size_t> (t)] = g;
    }
}

void MicroLoopAndSlicerEngine::processWetBlock (juce::AudioBuffer<float>& wetBuf,
                                                int numSamples,
                                                const MicroLoopSlicerConfig& cfg) noexcept
{
    if (microRingSize < 64 || numSamples <= 0)
        return;

    const float safeMicroMix = juce::jlimit (0.0f, 1.0f, cfg.microLoopMix);
    const float safeDrop     = juce::jlimit (0.0f, 1.0f, cfg.dropperProb);
    const float safeTrim     = juce::jlimit (0.0f, 1.0f, cfg.trimmerAmt);
    const int safeSliceMode  = juce::jlimit (0, 7, cfg.slicerMode);
    const float safeSliceDep = juce::jlimit (0.0f, 1.0f, cfg.slicerDepth);

    const bool microRequested = (safeMicroMix > 0.0005f);
    auto* microBufPtr = microRequested ? microRing.getAudioThread() : microRing.peekAudioThread();
    const bool hasMicroBuf = (microBufPtr != nullptr && microBufPtr->getNumChannels() >= 2 && microBufPtr->getNumSamples() >= microRingSize);

    auto* L = wetBuf.getWritePointer (0);
    auto* R = wetBuf.getWritePointer (1);
    auto* rL = hasMicroBuf ? microBufPtr->getWritePointer (0) : nullptr;
    auto* rR = hasMicroBuf ? microBufPtr->getWritePointer (1) : nullptr;

    const bool microActive = microRequested && hasMicroBuf;
    const bool dropActive  = (safeDrop > 0.001f);
    const bool trimActive  = (safeTrim > 0.001f);
    const bool sliceActive = (safeSliceMode > 0 && safeSliceDep > 0.001f);

    if (! microActive && ! dropActive && ! trimActive && ! sliceActive)
    {
        if (hasMicroBuf)
        {
            // Fast path: keep micro-loop ring warm once allocated with zero std::exp() calls
            int wp = microWriteIdx;
            for (int i = 0; i < numSamples; ++i)
            {
                rL[wp] = Layer4Safety::sanitizeSample (L[i]);
                rR[wp] = Layer4Safety::sanitizeSample (R[i]);
                if (++wp >= microRingSize)
                    wp = 0;
            }
            microWriteIdx = wp;
            microTargetAnchor = wp;
            microFreezeAnchorA = wp;
            microFreezeAnchorB = wp;
        }
        dropSmoothGain = 1.0f;
        slicerGainL = 1.0f;
        slicerGainR = 1.0f;
        return;
    }

    const double grainSamples = juce::jlimit (static_cast<double> (sr * 0.015),
                                              static_cast<double> (juce::jmin (microRingSize / 4, static_cast<int> (std::round (sr * 0.150)))),
                                              static_cast<double> (juce::jlimit (15.0f, 150.0f, cfg.microLoopMs)) * 0.001 * sr);
    const double grainInc = 1.0 / grainSamples;
    const double dropInc = (2.5 + 9.5 * static_cast<double> (safeDrop)) / sr;
    const float dropSlew = dropActive ? static_cast<float> (1.0 - std::exp (-1.0 / (0.010 * sr))) : 1.0f;
    const float trimRel  = trimActive ? static_cast<float> (std::exp (-1.0 / (0.040 * sr))) : 0.0f;
    const float trimLenSec = 0.240f - 0.215f * safeTrim; // 240 ms down to 25 ms crisp tail chop
    const float trimTimerStep = static_cast<float> (1.0 / (juce::jmax (0.020, static_cast<double> (trimLenSec)) * sr));

    // 16-step Boss SL-20 style slicer gate tables
    static constexpr std::array<std::array<float, 16>, 7> kSlicerPatterns {{
        { 1,0,1,0, 1,0,1,0, 1,0,1,0, 1,0,1,0 },             // 1: Pulse (8th gate)
        { 1,1,0,1, 0,1,1,0, 1,0,1,1, 0,1,0,1 },             // 2: Trance
        { 1,0,0,1, 0,0,1,0, 1,0,0,1, 0,1,0,0 },             // 3: Syncop (tresillo)
        { 1,0,0,1, 0,0,1,0, 0,1,0,0, 1,0,0,0 },             // 4: Triplet
        { 1,0,1,0, 1,1,0,1, 0,1,0,1, 1,0,1,0 },             // 5: Altern (stereo L/R ping-pong)
        { 0.15f,0.28f,0.42f,0.56f, 0.70f,0.82f,0.92f,1.0f,
          0.15f,0.28f,0.42f,0.56f, 0.70f,0.82f,0.92f,1.0f },// 6: Ramp
        { 1,0,1,0, 1,0,1,0, 1,0,1,0, 1,0,1,0 }              // 7: Random (dynamic per-step)
    }};
    const double slicerInc = juce::jlimit (0.5, 32.0, static_cast<double> (cfg.slicerRateHz)) / sr;
    const float sliceEdgeSlew = sliceActive ? static_cast<float> (1.0 - std::exp (-1.0 / (0.003 * sr))) : 1.0f;

    for (int i = 0; i < numSamples; ++i)
    {
        float sL = Layer4Safety::sanitizeSample (L[i]);
        float sR = Layer4Safety::sanitizeSample (R[i]);

        // Keep micro-loop buffer warm only if allocated
        if (hasMicroBuf)
        {
            rL[microWriteIdx] = sL;
            rR[microWriteIdx] = sR;
        }

        if (microActive)
        {
            const double prevPhase = microGrainPhase;
            microGrainPhase += grainInc;
            if (microGrainPhase >= 1.0)
            {
                microGrainPhase -= 1.0;
                if (++microRepeatCount >= 3)
                {
                    microRepeatCount = 0;
                    microTargetAnchor = microWriteIdx;
                }
                // Update Grain A only at pA == 0 (where Hann weight wA == 0)
                microFreezeAnchorA = microTargetAnchor;
            }
            if (prevPhase < 0.5 && microGrainPhase >= 0.5)
            {
                // Update Grain B only at pB == 0 (where Hann weight wB == 0)
                microFreezeAnchorB = microTargetAnchor;
            }
            const double pA = microGrainPhase;
            const double pB = (pA >= 0.5) ? (pA - 0.5) : (pA + 0.5);
            const float wA = fastHannSq (pA);
            const float wB = 1.0f - wA;
            const double dA = grainSamples - pA * grainSamples + 4.0;
            const double dB = grainSamples - pB * grainSamples + 4.0;

            float aL, aR, bL, bR;
            readRingLagrangeStereo (rL, rR, microRingSize, microFreezeAnchorA, dA, aL, aR);
            readRingLagrangeStereo (rL, rR, microRingSize, microFreezeAnchorB, dB, bL, bR);
            const float mL = aL * wA + bL * wB;
            const float mR = aR * wA + bR * wB;

            sL = sL * (1.0f - safeMicroMix) + mL * safeMicroMix;
            sR = sR * (1.0f - safeMicroMix) + mR * safeMicroMix;
        }
        else
        {
            microTargetAnchor = microWriteIdx;
            microFreezeAnchorA = microWriteIdx;
            microFreezeAnchorB = microWriteIdx;
        }

        if (safeDrop > 0.001f)
        {
            dropClockPhase += dropInc;
            if (dropClockPhase >= 1.0)
            {
                dropClockPhase -= 1.0;
                dropTargetGain = (nextNoise01() < safeDrop * 0.72f) ? 0.0f : 1.0f;
            }
            dropSmoothGain += dropSlew * (dropTargetGain - dropSmoothGain);
            sL *= dropSmoothGain;
            sR *= dropSmoothGain;
        }
        else
        {
            dropSmoothGain = 1.0f;
        }

        if (safeTrim > 0.001f)
        {
            const float pk = juce::jmax (std::abs (sL), std::abs (sR));
            if (pk > trimEnv * 1.9f + 0.025f)
                trimGateTimer = 1.0f;
            trimEnv = juce::jmax (pk, trimEnv * trimRel);
            trimGateTimer = juce::jmax (0.0f, trimGateTimer - trimTimerStep);
            const float openWin = juce::jlimit (0.0f, 1.0f, trimGateTimer * 4.0f);
            const float riseWin = juce::jlimit (0.0f, 1.0f, (1.0f - trimGateTimer) * 16.0f);
            const float trimWin = juce::jmin (openWin, riseWin);
            const float tGain = (1.0f - safeTrim) + safeTrim * trimWin;
            sL *= tGain;
            sR *= tGain;
        }

        if (safeSliceMode > 0 && safeSliceDep > 0.001f)
        {
            slicerPhase += slicerInc;
            if (slicerPhase >= 16.0)
                slicerPhase -= std::floor (slicerPhase / 16.0) * 16.0;
            const int step = juce::jlimit (0, 15, static_cast<int> (std::floor (slicerPhase)));
            if (step != lastSlicerStep)
            {
                lastSlicerStep = step;
                if (safeSliceMode == 7)
                {
                    slicerRandL = nextNoise01() > 0.45f ? 1.0f : 0.0f;
                    slicerRandR = nextNoise01() > 0.45f ? 1.0f : 0.0f;
                }
            }

            float gTargetL = 1.0f;
            float gTargetR = 1.0f;
            if (safeSliceMode == 7)
            {
                gTargetL = slicerRandL;
                gTargetR = slicerRandR;
            }
            else if (safeSliceMode == 5) // Alternating stereo L/R
            {
                const float pat = kSlicerPatterns[4][static_cast<size_t> (step)];
                gTargetL = (step % 2 == 0) ? pat : (1.0f - pat * 0.85f);
                gTargetR = (step % 2 == 1) ? pat : (1.0f - pat * 0.85f);
            }
            else
            {
                const float pat = kSlicerPatterns[static_cast<size_t> (safeSliceMode - 1)][static_cast<size_t> (step)];
                gTargetL = pat;
                gTargetR = pat;
            }

            const float effL = (1.0f - safeSliceDep) + safeSliceDep * gTargetL;
            const float effR = (1.0f - safeSliceDep) + safeSliceDep * gTargetR;
            slicerGainL += sliceEdgeSlew * (effL - slicerGainL);
            slicerGainR += sliceEdgeSlew * (effR - slicerGainR);
            sL *= slicerGainL;
            sR *= slicerGainR;
        }
        else
        {
            slicerGainL = 1.0f;
            slicerGainR = 1.0f;
        }

        L[i] = Layer4Safety::sanitizeSample (sL);
        R[i] = Layer4Safety::sanitizeSample (sR);
        if (++microWriteIdx >= microRingSize)
            microWriteIdx = 0;
    }
}

// =============================================================================
// EchorecSwellBus (#10)
// =============================================================================
void EchorecSwellBus::prepare (double sampleRate)
{
    sr = sampleRate > 0.0 ? sampleRate : 48000.0;
    reset();
}

void EchorecSwellBus::reset() noexcept
{
    hpState = { 0.0f, 0.0f };
    lpState = { 0.0f, 0.0f };
}

void EchorecSwellBus::processAddToFeedback (juce::AudioBuffer<float>& fbBuf,
                                            const juce::AudioBuffer<float>& swellSumBuf,
                                            int numSamples,
                                            float swellAmt) noexcept
{
    const float amt = juce::jlimit (0.0f, 1.0f, swellAmt);
    if (amt <= 0.001f || numSamples <= 0)
        return;

    const float hpC = static_cast<float> (1.0 - std::exp (-juce::MathConstants<double>::twoPi * 180.0 / sr));
    const float lpC = static_cast<float> (1.0 - std::exp (-juce::MathConstants<double>::twoPi * 4200.0 / sr));
    auto* fL = fbBuf.getWritePointer (0);
    auto* fR = fbBuf.getWritePointer (1);
    const auto* sL = swellSumBuf.getReadPointer (0);
    const auto* sR = swellSumBuf.getReadPointer (1);

    for (int i = 0; i < numSamples; ++i)
    {
        const float inL = Layer4Safety::sanitizeSample (sL[i]);
        const float inR = Layer4Safety::sanitizeSample (sR[i]);

        hpState[0] += hpC * (inL - hpState[0]);
        hpState[1] += hpC * (inR - hpState[1]);
        const float hL = inL - hpState[0];
        const float hR = inR - hpState[1];
        lpState[0] += lpC * (fastTanh (hL * 1.35f) - lpState[0]);
        lpState[1] += lpC * (fastTanh (hR * 1.35f) - lpState[1]);

        fL[i] = Layer4Safety::sanitizeSample (fL[i] + lpState[0] * (amt * 0.72f));
        fR[i] = Layer4Safety::sanitizeSample (fR[i] + lpState[1] * (amt * 0.72f));
    }
}

// =============================================================================
// KarplusModalCombEngine (#27 - 1V/Oct Karplus-Strong 0.2..50ms + 16-Tap Modal Comb)
// =============================================================================
void KarplusModalCombEngine::prepare (double sampleRate)
{
    sr = sampleRate > 0.0 ? sampleRate : 48000.0;
    const int minSize = juce::jmax (4096, static_cast<int> (std::ceil (sr * 0.065)) + 32);
    ringSize = nextPowerOfTwo (minSize);
    ringMask = ringSize - 1;
    cachedScaleSlew = static_cast<float> (1.0 - std::exp (-1.0 / (0.008 * sr)));
    reclaimRetiredOffThread();
    ringL.setSpec (kMaxCombVoices, ringSize, sr);
    ringR.setSpec (kMaxCombVoices, ringSize, sr);
    reset();
}

void KarplusModalCombEngine::reset() noexcept
{
    writeIdx = 0;
    lastVoiceCount = 1;
    voiceValidSamples.fill (0);
    smoothedVoiceScale = 1.0f;
    for (size_t v = 0; v < kMaxCombVoices; ++v)
    {
        prevDelayed[v] = { 0.0f, 0.0f };
        dcX1[v] = { 0.0f, 0.0f };
        dcY1[v] = { 0.0f, 0.0f };
    }
}

void KarplusModalCombEngine::processBlock (juce::AudioBuffer<float>& buffer,
                                           int numSamples,
                                           const CombBbdSpringConfig& cfg) noexcept
{
    if (! cfg.combEnable || ringSize < 64 || numSamples <= 0)
        return;

    auto* bufL = ringL.getAudioThread();
    auto* bufR = ringR.getAudioThread();
    if (bufL == nullptr || bufR == nullptr
        || bufL->getNumChannels() < kMaxCombVoices || bufL->getNumSamples() < ringSize
        || bufR->getNumChannels() < kMaxCombVoices || bufR->getNumSamples() < ringSize)
        return;

    const float baseDecay = juce::jlimit (0.0f, 0.985f, cfg.combDecay);
    const float baseColor = juce::jlimit (0.0f, 1.0f, cfg.combColor);
    const float baseGlimmer = juce::jlimit (0.0f, 1.0f, cfg.combGlimmer);
    const float modalAmt = juce::jlimit (0.0f, 1.0f, cfg.combModalAmt);

    const int voiceCount = juce::jlimit (1, kMaxCombVoices, cfg.polyVoiceCount > 0 ? cfg.polyVoiceCount : 1);
    const bool usePolyNotes = (cfg.polyVoiceCount > 0);
    const float targetVoiceScale = (voiceCount > 1) ? (1.0f / std::sqrt (static_cast<float> (voiceCount))) : 1.0f;
    const float scaleSlew = cachedScaleSlew;

    // O(1) voice ring reset on release (zero audio-thread memset stall)
    if (voiceCount < lastVoiceCount)
    {
        for (int v = voiceCount; v < lastVoiceCount; ++v)
        {
            const auto vi = static_cast<size_t> (v);
            voiceValidSamples[vi] = 0;
            prevDelayed[vi] = { 0.0f, 0.0f };
            dcX1[vi] = { 0.0f, 0.0f };
            dcY1[vi] = { 0.0f, 0.0f };
        }
    }
    lastVoiceCount = voiceCount;

    std::array<float, kMaxCombVoices> vDelaySamp {};
    std::array<float, kMaxCombVoices> vHalfDelaySamp {};
    std::array<float, kMaxCombVoices> vDampA {};
    std::array<float, kMaxCombVoices> vDecay {};
    std::array<float, kMaxCombVoices> vGlimmer {};
    std::array<float*, kMaxCombVoices> vRingL {};
    std::array<float*, kMaxCombVoices> vRingR {};

    for (int v = 0; v < voiceCount; ++v)
    {
        const auto vi = static_cast<size_t> (v);
        vRingL[vi] = bufL->getWritePointer (v);
        vRingR[vi] = bufR->getWritePointer (v);
        const float noteVal = usePolyNotes
                                  ? juce::jlimit (24.0f, 96.0f, cfg.polyNotes[vi])
                                  : static_cast<float> (juce::jlimit (24, 96, cfg.combMidiNote));
        const float timbre = usePolyNotes ? juce::jlimit (0.0f, 1.0f, cfg.polyTimbre[vi]) : 0.0f;
        const float press  = usePolyNotes ? juce::jlimit (0.0f, 1.0f, cfg.polyPressure[vi]) : 0.0f;

        const double f0 = 440.0 * std::pow (2.0, (static_cast<double> (noteVal) - 69.0) / 12.0);
        const float color = juce::jlimit (0.0f, 1.0f, baseColor + timbre * (1.0f - baseColor) * 0.75f);
        const float dampA = (1.0f - color) * 0.48f;
        // 0.2 ms min period (5 kHz) preserves exact 1V/Oct tuning through MIDI 96 (C7 = 2093 Hz)
        const double periodSamp = juce::jlimit (sr * 0.0002, juce::jmin (sr * 0.050, static_cast<double> (ringSize - 8)), sr / f0);
        vDampA[vi] = dampA;
        vDelaySamp[vi] = juce::jmax (2.0f, static_cast<float> (periodSamp - static_cast<double> (dampA)));
        vHalfDelaySamp[vi] = juce::jmax (2.0f, vDelaySamp[vi] * 0.5f);
        vDecay[vi] = juce::jlimit (0.0f, 0.985f, baseDecay + press * 0.12f * (0.985f - baseDecay));
        vGlimmer[vi] = juce::jlimit (0.0f, 1.0f, baseGlimmer + press * 0.45f);
    }

    // 16-tap harmonic/modal comb overtone weights (fundamental + octave + 5th + 3rd + metallic partials)
    static constexpr std::array<float, 4> kModalDivs { 1.0f, 0.75f, 0.6667f, 0.5f };

    // Precompute block-constant Lagrange coefficients per voice (zero per-sample polynomial math!)
    struct CombTapSpec { int dOff = 2; float w0 = 0.0f, w1 = 1.0f, w2 = 0.0f, w3 = 0.0f; };
    const int mask = ringMask;
    auto makeSpec = [maxD = static_cast<double> (ringSize - 5)] (double dSamp) noexcept -> CombTapSpec
    {
        const double clamped = juce::jlimit (2.0, maxD, dSamp);
        const int dInt = static_cast<int> (clamped);
        const float f = 1.0f - static_cast<float> (clamped - static_cast<double> (dInt));
        const float f2 = f * f;
        const float f3 = f2 * f;
        CombTapSpec sp;
        sp.dOff = dInt + 1;
        sp.w0 = (-1.0f / 3.0f) * f + 0.5f * f2 - (1.0f / 6.0f) * f3;
        sp.w1 = 1.0f - 0.5f * f - f2 + 0.5f * f3;
        sp.w2 = f + 0.5f * f2 - 0.5f * f3;
        sp.w3 = (-1.0f / 6.0f) * f + (1.0f / 6.0f) * f3;
        return sp;
    };
    auto readSpec = [mask] (const float* ring, int wp, const CombTapSpec& sp, int validSamp) noexcept -> float
    {
        if (validSamp < sp.dOff + 2)
            return 0.0f;
        const int i0 = (wp - sp.dOff) & mask;
        if (i0 >= 1 && i0 + 2 <= mask)
        {
            const float* p = ring + (i0 - 1);
            return p[0] * sp.w0 + p[1] * sp.w1 + p[2] * sp.w2 + p[3] * sp.w3;
        }
        return ring[(i0 - 1) & mask] * sp.w0 + ring[i0] * sp.w1
             + ring[(i0 + 1) & mask] * sp.w2 + ring[(i0 + 2) & mask] * sp.w3;
    };
    auto readSpecStereo = [mask] (const float* rL, const float* rR, int wp, const CombTapSpec& sp, int validSamp, float& oL, float& oR) noexcept
    {
        if (validSamp < sp.dOff + 2)
        {
            oL = 0.0f;
            oR = 0.0f;
            return;
        }
        const int i0 = (wp - sp.dOff) & mask;
        if (i0 >= 1 && i0 + 2 <= mask)
        {
            const float* pL = rL + (i0 - 1);
            const float* pR = rR + (i0 - 1);
            oL = pL[0] * sp.w0 + pL[1] * sp.w1 + pL[2] * sp.w2 + pL[3] * sp.w3;
            oR = pR[0] * sp.w0 + pR[1] * sp.w1 + pR[2] * sp.w2 + pR[3] * sp.w3;
            return;
        }
        const int im1 = (i0 - 1) & mask, i1 = (i0 + 1) & mask, i2 = (i0 + 2) & mask;
        oL = rL[im1] * sp.w0 + rL[i0] * sp.w1 + rL[i1] * sp.w2 + rL[i2] * sp.w3;
        oR = rR[im1] * sp.w0 + rR[i0] * sp.w1 + rR[i1] * sp.w2 + rR[i2] * sp.w3;
    };

    std::array<CombTapSpec, kMaxCombVoices> vMainSpec {}, vHalfSpec {};
    std::array<std::array<CombTapSpec, 4>, kMaxCombVoices> vModSpecL {}, vModSpecR {};
    const bool useModal = (modalAmt > 0.001f);
    for (int v = 0; v < voiceCount; ++v)
    {
        const auto vi = static_cast<size_t> (v);
        vMainSpec[vi] = makeSpec (static_cast<double> (vDelaySamp[vi]));
        if (vGlimmer[vi] > 0.001f)
            vHalfSpec[vi] = makeSpec (static_cast<double> (vHalfDelaySamp[vi]));
        if (useModal)
        {
            vModSpecR[vi][0] = makeSpec (static_cast<double> (vDelaySamp[vi]) * 1.003);
            for (int m = 1; m < 4; ++m)
            {
                const double dM = juce::jmax (2.0, static_cast<double> (vDelaySamp[vi] * kModalDivs[static_cast<size_t> (m)]));
                vModSpecL[vi][static_cast<size_t> (m)] = makeSpec (dM);
                vModSpecR[vi][static_cast<size_t> (m)] = makeSpec (dM * 1.003);
            }
        }
    }

    auto* outL = buffer.getWritePointer (0);
    auto* outR = buffer.getNumChannels() > 1 ? buffer.getWritePointer (1) : nullptr;
    int wp = writeIdx & mask;

    for (int i = 0; i < numSamples; ++i)
    {
        const float inL = Layer4Safety::sanitizeSample (outL[i]);
        const float inR = outR != nullptr ? Layer4Safety::sanitizeSample (outR[i]) : inL;
        smoothedVoiceScale += scaleSlew * (targetVoiceScale - smoothedVoiceScale);

        float sumL = 0.0f;
        float sumR = 0.0f;

        for (int v = 0; v < voiceCount; ++v)
        {
            const auto vi = static_cast<size_t> (v);
            float* rL = vRingL[vi];
            float* rR = vRingR[vi];
            const float dampA = vDampA[vi];
            const float decay = vDecay[vi];
            const float glimmer = vGlimmer[vi];

            const int vValid = voiceValidSamples[vi];
            float rawDelL, rawDelR;
            readSpecStereo (rL, rR, wp, vMainSpec[vi], vValid, rawDelL, rawDelR);

            // Linear-phase Karplus string damping
            float filtL = (1.0f - dampA) * rawDelL + dampA * prevDelayed[vi][0];
            float filtR = (1.0f - dampA) * rawDelR + dampA * prevDelayed[vi][1];
            prevDelayed[vi][0] = rawDelL;
            prevDelayed[vi][1] = rawDelR;

            // Glimmer: octave harmonic (+12 st) secondary regeneration tap
            if (glimmer > 0.001f)
            {
                float octL, octR;
                readSpecStereo (rL, rR, wp, vHalfSpec[vi], vValid, octL, octR);
                filtL = filtL * (1.0f - 0.35f * glimmer) + octL * (0.42f * glimmer);
                filtR = filtR * (1.0f - 0.35f * glimmer) + octR * (0.42f * glimmer);
            }

            // SR-scaled DC blocker inside comb loop (3.8 Hz cutoff at all sample rates for exact 1V/Oct tuning)
            const float dcPole = static_cast<float> (std::exp (-juce::MathConstants<double>::twoPi * 3.8 / juce::jmax (8000.0, sr)));
            float dcL = filtL - dcX1[vi][0] + dcPole * dcY1[vi][0];
            if (! std::isfinite (dcL) || std::abs (dcL) < 1.0e-20f) dcL = 0.0f;
            dcX1[vi][0] = filtL; dcY1[vi][0] = dcL;
            float dcR = filtR - dcX1[vi][1] + dcPole * dcY1[vi][1];
            if (! std::isfinite (dcR) || std::abs (dcR) < 1.0e-20f) dcR = 0.0f;
            dcX1[vi][1] = filtR; dcY1[vi][1] = dcR;

            const float writeL = fastTanh (inL * 0.82f + dcL * decay);
            const float writeR = fastTanh (inR * 0.82f + dcR * decay);
            rL[wp] = writeL;
            rR[wp] = writeR;
            if (vValid < ringSize)
                voiceValidSamples[vi] = vValid + 1;

            float resL = dcL;
            float resR = dcR;
            if (useModal)
            {
                float mL = rawDelL * 0.36f;
                float mR = readSpec (rR, wp, vModSpecR[vi][0], vValid) * -0.36f;
                for (int m = 1; m < 4; ++m)
                {
                    const auto mi = static_cast<size_t> (m);
                    const float sgn = (m % 2 == 0) ? 1.0f : -1.0f;
                    mL += readSpec (rL, wp, vModSpecL[vi][mi], vValid) * (0.36f * sgn);
                    mR += readSpec (rR, wp, vModSpecR[vi][mi], vValid) * (0.36f * -sgn);
                }
                resL = resL * (1.0f - 0.45f * modalAmt) + mL * modalAmt;
                resR = resR * (1.0f - 0.45f * modalAmt) + mR * modalAmt;
            }

            sumL += resL;
            sumR += resR;
        }

        outL[i] = Layer4Safety::sanitizeSample (inL * 0.32f + sumL * smoothedVoiceScale * 0.85f);
        if (outR != nullptr)
            outR[i] = Layer4Safety::sanitizeSample (inR * 0.32f + sumR * smoothedVoiceScale * 0.85f);

        wp = (wp + 1) & mask;
    }
    writeIdx = wp;
}

// =============================================================================
// RawBbdStageEngine (#27 - 128..4096 BBD Stages + Optional AA Bypass + Clock Bleed)
// =============================================================================
void RawBbdStageEngine::prepare (double sampleRate)
{
    sr = sampleRate > 0.0 ? sampleRate : 48000.0;
    reset();
}

void RawBbdStageEngine::reset() noexcept
{
    clockAccum = 0.0;
    bleedPhase = 0.0;
    aaLp1 = { 0.0f, 0.0f };
    aaLp2 = { 0.0f, 0.0f };
    held  = { 0.0f, 0.0f };
    recLp1 = { 0.0f, 0.0f };
    recLp2 = { 0.0f, 0.0f };
}

void RawBbdStageEngine::processBlock (juce::AudioBuffer<float>& buffer,
                                      int numSamples,
                                      float delayMs,
                                      int stagesChoice,
                                      bool aaBypass,
                                      float clockBleed) noexcept
{
    if (stagesChoice <= 0 || numSamples <= 0)
        return;

    static constexpr std::array<double, 7> kStageCounts { 0.0, 128.0, 256.0, 512.0, 1024.0, 2048.0, 4096.0 };
    const double stages = kStageCounts[static_cast<size_t> (juce::jlimit (1, 6, stagesChoice))];
    const double delaySec = juce::jlimit (0.004, 1.2, static_cast<double> (delayMs) * 0.001);
    // Physical BBD clock frequency: f_clk = stages / (2 * delaySec) (2 clock phases per bucket pair)
    const double fClk = juce::jlimit (1400.0, sr * 0.92, stages / (2.0 * delaySec));
    const double stepRatio = juce::jlimit (0.03, 1.0, fClk / sr);
    const double aaCutHz = juce::jlimit (450.0, sr * 0.42, fClk * 0.36);
    const float aaC = static_cast<float> (1.0 - std::exp (-juce::MathConstants<double>::twoPi * aaCutHz / sr));
    const float safeBleed = juce::jlimit (0.0f, 1.0f, clockBleed);
    const double bleedInc = juce::jmin (fClk, sr * 0.45) / sr;
    const bool useBleed = (safeBleed > 0.001f);
    const double twoPi = juce::MathConstants<double>::twoPi;
    float bleedS = useBleed ? static_cast<float> (std::sin (twoPi * bleedPhase)) : 0.0f;
    float bleedC = useBleed ? static_cast<float> (std::cos (twoPi * bleedPhase)) : 1.0f;
    const float bleedIncS = useBleed ? static_cast<float> (std::sin (twoPi * bleedInc)) : 0.0f;
    const float bleedIncC = useBleed ? static_cast<float> (std::cos (twoPi * bleedInc)) : 1.0f;
    if (useBleed)
    {
        bleedPhase += bleedInc * static_cast<double> (numSamples);
        bleedPhase -= std::floor (bleedPhase);
    }

    auto* L = buffer.getWritePointer (0);
    auto* R = buffer.getNumChannels() > 1 ? buffer.getWritePointer (1) : nullptr;

    for (int i = 0; i < numSamples; ++i)
    {
        float sL = Layer4Safety::sanitizeSample (L[i]);
        float sR = R != nullptr ? Layer4Safety::sanitizeSample (R[i]) : sL;

        if (! aaBypass)
        {
            aaLp1[0] += aaC * (sL - aaLp1[0]);
            aaLp2[0] += aaC * (aaLp1[0] - aaLp2[0]);
            aaLp1[1] += aaC * (sR - aaLp1[1]);
            aaLp2[1] += aaC * (aaLp1[1] - aaLp2[1]);
            sL = aaLp2[0];
            sR = aaLp2[1];
        }

        clockAccum += stepRatio;
        if (clockAccum >= 1.0)
        {
            clockAccum -= std::floor (clockAccum);
            held[0] = fastTanh (sL * 1.15f);
            held[1] = fastTanh (sR * 1.15f);
        }

        float yL = held[0];
        float yR = held[1];
        if (! aaBypass)
        {
            recLp1[0] += aaC * (yL - recLp1[0]);
            recLp2[0] += aaC * (recLp1[0] - recLp2[0]);
            recLp1[1] += aaC * (yR - recLp1[1]);
            recLp2[1] += aaC * (recLp1[1] - recLp2[1]);
            yL = recLp2[0];
            yR = recLp2[1];
        }

        if (useBleed)
        {
            const float nS = bleedS * bleedIncC + bleedC * bleedIncS;
            const float nC = bleedC * bleedIncC - bleedS * bleedIncS;
            bleedS = nS; bleedC = nC;
            const float whine = bleedS * (0.045f * safeBleed);
            yL += whine;
            yR -= whine * 0.85f;
        }

        L[i] = Layer4Safety::sanitizeSample (yL);
        if (R != nullptr)
            R[i] = Layer4Safety::sanitizeSample (yR);
    }
}

// =============================================================================
// SpringTankAndEnsemble (#27 - 8-Stage Chirped Spring Tank + Tube Ensemble)
// =============================================================================
void SpringTankAndEnsemble::prepare (double sampleRate)
{
    sr = sampleRate > 0.0 ? sampleRate : 48000.0;
    cachedSpringHpC = static_cast<float> (1.0 - std::exp (-juce::MathConstants<double>::twoPi * 150.0 / sr));
    cachedSpringLpC = static_cast<float> (1.0 - std::exp (-juce::MathConstants<double>::twoPi * 4400.0 / sr));
    const double scale = juce::jlimit (0.5, 4.0, sr / 48000.0);
    static constexpr std::array<int, kNumSpringAp> kBaseLens { 47, 53, 61, 71, 83, 97, 113, 131 };
    int total = 0;
    for (size_t s = 0; s < kNumSpringAp; ++s)
    {
        apOffset[s] = total;
        apLen[s] = juce::jmax (12, static_cast<int> (std::round (static_cast<double> (kBaseLens[s]) * scale)));
        total += apLen[s];
    }
    reclaimRetiredOffThread();
    springApBuf.setSpec (2, juce::jmax (64, total), sr);
    tankLen = nextPowerOfTwo (juce::jmax (2048, static_cast<int> (std::round (sr * 0.042)) + 32));
    tankRing.setSpec (2, tankLen, sr);
    ensLen = nextPowerOfTwo (juce::jmax (2048, static_cast<int> (std::round (sr * 0.032)) + 32));
    ensRing.setSpec (2, ensLen, sr);
    reset();
}

void SpringTankAndEnsemble::reset() noexcept
{
    springApBuf.clearAudioThread();
    tankRing.clearAudioThread();
    ensRing.clearAudioThread();
    apWrite.fill (0);
    for (auto& ch : chirpState)
        ch.fill (0.0f);
    for (auto& a : springAdaa)
        a.reset();
    for (auto& a : ensTubeAdaa)
        a.reset();
    tankWrite = 0;
    springHp = { 0.0f, 0.0f };
    springLp = { 0.0f, 0.0f };
    ensWrite = 0;
    ensPhaseA = 0.0;
    ensPhaseB = 0.33;
    subOctPhase = 0.0;
    subHigh = { false, false };
    subFlip = { 1.0f, 1.0f };
    subLp = { 0.0f, 0.0f };
}

void SpringTankAndEnsemble::processSpring (juce::AudioBuffer<float>& buffer, int numSamples, float amount) noexcept
{
    const float amt = juce::jlimit (0.0f, 1.0f, amount);
    if (numSamples <= 0 || amt <= 0.001f || tankLen < 64)
        return;

    auto* apBuf = springApBuf.getAudioThread();
    auto* tBuf = tankRing.getAudioThread();
    if (apBuf == nullptr || tBuf == nullptr
        || apBuf->getNumChannels() < 2 || apBuf->getNumSamples() <= 0
        || tBuf->getNumChannels() < 2 || tBuf->getNumSamples() < tankLen)
        return;

    const float hpC = cachedSpringHpC;
    const float lpC = cachedSpringLpC;
    const double tankDelayL = sr * 0.031;
    const double tankDelayR = sr * 0.035;
    constexpr float kG = 0.68f;
    const float tankFb = 0.42f + 0.38f * amt;

    auto* outL = buffer.getWritePointer (0);
    auto* outR = buffer.getNumChannels() > 1 ? buffer.getWritePointer (1) : nullptr;
    auto* tL = tBuf->getWritePointer (0);
    auto* tR = tBuf->getWritePointer (1);
    float* apBaseL = apBuf->getWritePointer (0);
    float* apBaseR = apBuf->getWritePointer (1);

    const int tankMask = tankLen - 1;
    // Block-constant Lagrange coefficients for fixed tankDelayL & tankDelayR
    auto makeLagrangeConst = [] (double delay, int& dIntOut, float& w0, float& w1, float& w2, float& w3) noexcept
    {
        int dInt = static_cast<int> (delay);
        float f = 1.0f - static_cast<float> (delay - static_cast<double> (dInt));
        dIntOut = dInt + 1;
        const float f2 = f * f;
        const float f3 = f2 * f;
        // Horner form: ((c3*f + c2)*f + c1)*f + x0 = wm1*xm1 + w0*x0 + w1*x1 + w2*x2
        w0 = (-1.0f / 3.0f) * f + 0.5f * f2 - (1.0f / 6.0f) * f3; // weight on xm1 (i0 - 1)
        w1 = 1.0f - 0.5f * f - f2 + 0.5f * f3;                    // weight on x0  (i0)
        w2 = f + 0.5f * f2 - 0.5f * f3;                           // weight on x1  (i0 + 1)
        w3 = (-1.0f / 6.0f) * f + (1.0f / 6.0f) * f3;             // weight on x2  (i0 + 2)
    };
    int dIntL = 0, dIntR = 0;
    float lw0, lw1, lw2, lw3, rw0, rw1, rw2, rw3;
    makeLagrangeConst (juce::jlimit (2.0, static_cast<double> (tankLen - 4), tankDelayL), dIntL, lw0, lw1, lw2, lw3);
    makeLagrangeConst (juce::jlimit (2.0, static_cast<double> (tankLen - 4), tankDelayR), dIntR, rw0, rw1, rw2, rw3);

    if (outR != nullptr)
        sanitizeBlockIfNeeded (outL, outR, numSamples);

    // Hoist 16-stage chirp states & 8-stage allpass pointers into register-resident locals
    // SR-scaled first-order chirp allpass pole (matches -0.62f @ 48 kHz; keeps spring drip frequency constant at 96/192 kHz)
    constexpr double kRefTan = (1.0 - 0.62) / (1.0 + 0.62); // tan(pi*fc/48000)
    const double scaledTan = kRefTan * (48000.0 / juce::jmax (8000.0, sr));
    const float chirpA = static_cast<float> ((scaledTan - 1.0) / (scaledTan + 1.0));
   #if MEGADELAY_NEON
    float32x2_t cSt[kNumChirpAp];
    for (size_t c = 0; c < kNumChirpAp; ++c)
        cSt[c] = { chirpState[0][c], chirpState[1][c] };
    const float32x2_t vChirpA = vdup_n_f32 (chirpA);
    const float32x2_t vG = vdup_n_f32 (kG);
   #else
    float cStL[kNumChirpAp], cStR[kNumChirpAp];
    for (size_t c = 0; c < kNumChirpAp; ++c)
    {
        cStL[c] = chirpState[0][c];
        cStR[c] = chirpState[1][c];
    }
   #endif
    int locApWrite[kNumSpringAp];
    float* locApL[kNumSpringAp];
    float* locApR[kNumSpringAp];
    for (size_t st = 0; st < kNumSpringAp; ++st)
    {
        locApWrite[st] = apWrite[st];
        locApL[st] = apBaseL + apOffset[st];
        locApR[st] = apBaseR + apOffset[st];
    }
    int tW = tankWrite & tankMask;
    float sHpL = springHp[0], sHpR = springHp[1];
    float sLpL = springLp[0], sLpR = springLp[1];
    const float dryKeep = 1.0f - amt * 0.45f;

    for (int i = 0; i < numSamples; ++i)
    {
        const float inL = outL[i];
        const float inR = outR != nullptr ? outR[i] : inL;

        const int i0L = (tW - dIntL) & tankMask;
        const float fbL = (tL[(i0L - 1) & tankMask] * lw0 + tL[i0L] * lw1
                         + tL[(i0L + 1) & tankMask] * lw2 + tL[(i0L + 2) & tankMask] * lw3) * tankFb;
        const int i0R = (tW - dIntR) & tankMask;
        const float fbR = (tR[(i0R - 1) & tankMask] * rw0 + tR[i0R] * rw1
                         + tR[(i0R + 1) & tankMask] * rw2 + tR[(i0R + 2) & tankMask] * rw3) * tankFb;

       #if MEGADELAY_NEON
        float32x2_t vSig = { inL + fbR * 0.35f + fbL * 0.65f,
                             inR + fbL * 0.35f + fbR * 0.65f };
        for (size_t c = 0; c < kNumChirpAp; ++c)
        {
            const float32x2_t vY = vfma_f32 (cSt[c], vChirpA, vSig);
            cSt[c] = vfms_f32 (vSig, vChirpA, vY);
            vSig = vY;
        }
        for (size_t st = 0; st < kNumSpringAp; ++st)
        {
            int idx = locApWrite[st];
            const float32x2_t vD = { locApL[st][idx], locApR[st][idx] };
            const float32x2_t vV = vfms_f32 (vSig, vD, vG);
            locApL[st][idx] = vget_lane_f32 (vV, 0);
            locApR[st][idx] = vget_lane_f32 (vV, 1);
            vSig = vfma_f32 (vD, vV, vG);
            if (++idx >= apLen[st]) idx = 0;
            locApWrite[st] = idx;
        }
        const float sigL = vget_lane_f32 (vSig, 0);
        const float sigR = vget_lane_f32 (vSig, 1);
       #else
        float sigL = inL + fbR * 0.35f + fbL * 0.65f;
        float sigR = inR + fbL * 0.35f + fbR * 0.65f;
        const float kChirpA = chirpA;
        for (size_t c = 0; c < kNumChirpAp; ++c)
        {
            const float yL = kChirpA * sigL + cStL[c];
            cStL[c] = sigL - kChirpA * yL;
            sigL = yL;
            const float yR = kChirpA * sigR + cStR[c];
            cStR[c] = sigR - kChirpA * yR;
            sigR = yR;
        }
        for (size_t st = 0; st < kNumSpringAp; ++st)
        {
            int idx = locApWrite[st];
            const float dL = locApL[st][idx];
            const float vL = sigL - kG * dL;
            locApL[st][idx] = vL;
            sigL = dL + kG * vL;
            const float dR = locApR[st][idx];
            const float vR = sigR - kG * dR;
            locApR[st][idx] = vR;
            sigR = dR + kG * vR;
            if (++idx >= apLen[st]) idx = 0;
            locApWrite[st] = idx;
        }
       #endif

        // Band-limited magnetic pickup tone with ADAA1 coil saturation
        sHpL += hpC * (sigL - sHpL);
        sHpR += hpC * (sigR - sHpR);
        sLpL += lpC * (springAdaa[0].process ((sigL - sHpL) * 1.15f) - sLpL);
        sLpR += lpC * (springAdaa[1].process ((sigR - sHpR) * 1.15f) - sLpR);

        tL[tW] = sLpL;
        tR[tW] = sLpR;
        tW = (tW + 1) & tankMask;

        outL[i] = inL * dryKeep + sLpL * amt;
        if (outR != nullptr)
            outR[i] = inR * dryKeep + sLpR * amt;
    }

    tankWrite = tW;
    springHp[0] = sHpL; springHp[1] = sHpR;
    springLp[0] = sLpL; springLp[1] = sLpR;
    for (size_t st = 0; st < kNumSpringAp; ++st)
        apWrite[st] = locApWrite[st];
   #if MEGADELAY_NEON
    for (size_t c = 0; c < kNumChirpAp; ++c)
    {
        chirpState[0][c] = vget_lane_f32 (cSt[c], 0);
        chirpState[1][c] = vget_lane_f32 (cSt[c], 1);
    }
   #else
    for (size_t c = 0; c < kNumChirpAp; ++c)
    {
        chirpState[0][c] = cStL[c];
        chirpState[1][c] = cStR[c];
    }
   #endif
    if (outR != nullptr)
        sanitizeBlockIfNeeded (outL, outR, numSamples);

    for (auto& ch : chirpState)
        for (auto& s : ch)
            if (std::abs (s) < 1.0e-20f || ! std::isfinite (s))
                s = 0.0f;
}

void SpringTankAndEnsemble::processTubeEnsemble (juce::AudioBuffer<float>& buffer, int numSamples, float amount) noexcept
{
    const float amt = juce::jlimit (0.0f, 1.0f, amount);
    if (numSamples <= 0 || amt <= 0.001f || ensLen < 64)
        return;

    auto* eBuf = ensRing.getAudioThread();
    if (eBuf == nullptr || eBuf->getNumChannels() < 2 || eBuf->getNumSamples() < ensLen)
        return;

    const double incA = 0.62 / sr;
    const double incB = 5.4 / sr;
    const float subLpC = static_cast<float> (1.0 - std::exp (-juce::MathConstants<double>::twoPi * 260.0 / sr));
    const float baseSamp = static_cast<float> (sr * 0.0085);
    const float slowDep = static_cast<float> (sr * 0.0036) * amt;
    const float fastDep = static_cast<float> (sr * 0.00055) * amt;
    const float tubeDrive = 1.0f + 0.65f * amt;
    const float tubeBias = 0.08f * amt;
    const float tubeDcRef = fastTanh (tubeBias);

    auto* outL = buffer.getWritePointer (0);
    auto* outR = buffer.getNumChannels() > 1 ? buffer.getWritePointer (1) : nullptr;
    auto* eL = eBuf->getWritePointer (0);
    auto* eR = eBuf->getWritePointer (1);

    const double twoPi = juce::MathConstants<double>::twoPi;
    float sA = static_cast<float> (std::sin (twoPi * ensPhaseA));
    float cA = static_cast<float> (std::cos (twoPi * ensPhaseA));
    const float incSA = static_cast<float> (std::sin (twoPi * incA));
    const float incCA = static_cast<float> (std::cos (twoPi * incA));
    float sB = static_cast<float> (std::sin (twoPi * ensPhaseB));
    float cB = static_cast<float> (std::cos (twoPi * ensPhaseB));
    const float incSB = static_cast<float> (std::sin (twoPi * incB));
    const float incCB = static_cast<float> (std::cos (twoPi * incB));
    ensPhaseA += incA * static_cast<double> (numSamples);
    ensPhaseA -= std::floor (ensPhaseA);
    ensPhaseB += incB * static_cast<double> (numSamples);
    ensPhaseB -= std::floor (ensPhaseB);
    constexpr float kCos120 = -0.5f;
    constexpr float kSin120 = 0.86602540378f;
    const int ensMask = ensLen - 1;

    for (int i = 0; i < numSamples; ++i)
    {
        const float inL = Layer4Safety::sanitizeSample (outL[i]);
        const float inR = outR != nullptr ? Layer4Safety::sanitizeSample (outR[i]) : inL;

        // DC-compensated asymmetric triode tube warmth (ADAA1 antialiased) entering ensemble bucket line
        const float tubeL = ensTubeAdaa[0].process (inL * tubeDrive + tubeBias) - tubeDcRef;
        const float tubeR = ensTubeAdaa[1].process (inR * tubeDrive + tubeBias) - tubeDcRef;
        eL[ensWrite] = tubeL;
        eR[ensWrite] = tubeR;

        const float nsA = sA * incCA + cA * incSA;
        const float ncA = cA * incCA - sA * incSA;
        sA = nsA; cA = ncA;
        const float nsB = sB * incCB + cB * incSB;
        const float ncB = cB * incCB - sB * incSB;
        sB = nsB; cB = ncB;
        const float sAR = sA * kCos120 + cA * kSin120;
        const float sBR = sB * kCos120 + cB * kSin120;
        const float dL = baseSamp + slowDep * sA + fastDep * sB;
        const float dR = baseSamp + slowDep * sAR + fastDep * sBR;

        const float chL = readRingLagrangePow2 (eL, ensMask, ensWrite, static_cast<double> (dL));
        const float chR = readRingLagrangePow2 (eR, ensMask, ensWrite, static_cast<double> (dR));

        // Analog divide-by-2 sub-oscillator with Schmitt-trigger hysteresis (tracks quiet & low notes cleanly)
        constexpr float kHyst = 0.0005f;
        for (int ch = 0; ch < 2; ++ch)
        {
            const float x = (ch == 0) ? inL : inR;
            const auto c = static_cast<size_t> (ch);
            if (! subHigh[c] && x > kHyst)
            {
                subHigh[c] = true;
                subFlip[c] = -subFlip[c];
            }
            else if (subHigh[c] && x < -kHyst)
            {
                subHigh[c] = false;
            }
            const float subRaw = subFlip[c] * std::abs (x) * 0.45f;
            subLp[c] += subLpC * (subRaw - subLp[c]);
        }

        outL[i] = Layer4Safety::sanitizeSample (inL * (1.0f - 0.35f * amt) + chL * (0.62f * amt) + subLp[0] * (0.38f * amt));
        if (outR != nullptr)
            outR[i] = Layer4Safety::sanitizeSample (inR * (1.0f - 0.35f * amt) + chR * (0.62f * amt) + subLp[1] * (0.38f * amt));

        ensWrite = (ensWrite + 1) & ensMask;
    }
}

// =============================================================================
// CircuitBentReelEngine (#28 - CD-Skip, CMOS Bend, Reel Splices/Genes/Spar,
//                        A-Law RAM/Scrub/Bend/Blur, Overdub Wear, Inertia, Dual-PT2399 & Chroma)
// =============================================================================
void CircuitBentReelEngine::prepare (double sampleRate)
{
    sr = sampleRate > 0.0 ? sampleRate : 48000.0;
    reelSize = juce::jmax (16384, static_cast<int> (std::ceil (sr * 2.0)) + 64);
    reelRing.reclaimRetiredOffThread();
    reelRing.setSpec (2, reelSize, sr);
    reset();
}

void CircuitBentReelEngine::reset() noexcept
{
    reelRing.clearAudioThread();
    reelWrite = 0;
    cdPhase = 0.0;
    cdSkipAnchor = 0;
    cdSkipLen = 1024;
    cdSkipReadOff = 0;
    cdSkipping = false;
    genePhase = 0.0;
    geneDirA = 1.0;
    geneDirB = 1.0;
    geneJitterOffA = 0.0f;
    geneJitterOffB = 0.0f;
    halfSpeedRead = 0.0;
    inertiaVel = 1.0f;
    inertiaLag = 0.0f;
    wearLp = { 0.0f, 0.0f };
    for (auto& a : wearAdaa) a.reset();
    for (auto& a : chromaAdaa) a.reset();
    ptPhaseA = 0.0;
    ptPhaseB = 0.41;
    ptHeld = { 0.0f, 0.0f };
    ptClockAccumA = 0.0f;
    ptClockAccumB = 0.0f;
}

float CircuitBentReelEngine::nextNoise01() noexcept
{
    uint32_t x = rng;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    rng = x != 0u ? x : 0x9e3779b9u;
    return static_cast<float> (rng & 0x00ffffffu) / 16777216.0f;
}

namespace
{
consteval std::array<float, 128> makeALawDecodeLut() noexcept
{
    constexpr double kA = 87.6;
    constexpr double kInvA = 1.0 / kA;
    constexpr double kOnePlusLnA = 5.472780872721916; // 1 + ln(87.6)
    constexpr double kInvDen = 1.0 / kOnePlusLnA;

    auto ceExp = [] (double x) constexpr noexcept -> double
    {
        // Range-reduce x / 16 so Taylor series converges to < 1e-15 on [0, 4.5]
        const double y = x * 0.0625;
        double term = 1.0;
        double sum = 1.0;
        for (int k = 1; k <= 14; ++k)
        {
            term *= y / static_cast<double> (k);
            sum += term;
        }
        // Square 4 times: sum^16
        sum *= sum;
        sum *= sum;
        sum *= sum;
        sum *= sum;
        return sum;
    };

    std::array<float, 128> t {};
    for (int c = 0; c < 128; ++c)
    {
        const double qComp = static_cast<double> (c) / 127.0;
        const double v = (qComp < kInvDen) ? ((qComp * kOnePlusLnA) * kInvA)
                                           : (ceExp (qComp * kOnePlusLnA - 1.0) * kInvA);
        const double clamped = (v < 0.0) ? 0.0 : ((v > 1.0) ? 1.0 : v);
        t[static_cast<size_t> (c)] = static_cast<float> (clamped);
    }
    return t;
}

constexpr std::array<float, 128> kALawDecodeLut = makeALawDecodeLut();
} // namespace

float CircuitBentReelEngine::quantizeALaw (float x, float bitFlipProb, uint32_t& rngState) noexcept
{
    // True ITU-T G.711 A-Law companding (A = 87.6) quantized to 8-bit signed code with compile-time LUT decode
    constexpr float kA = 87.6f;
    constexpr float kInvA = 1.0f / kA;
    constexpr float kOnePlusLnA = 5.47278087f; // 1 + ln(87.6)
    constexpr float kInvDen = 1.0f / kOnePlusLnA;

    const float sign = (x >= 0.0f) ? 1.0f : -1.0f;
    const float ax = juce::jlimit (0.0f, 1.0f, std::abs (x));
    float comp;
    if (ax < kInvA)
    {
        comp = kA * ax * kInvDen;
    }
    else
    {
        // Fast IEEE-754 log(y) (< 0.002 max err across [1, 87.6] -> < 0.05 of 1 A-law code step, zero libm std::log)
        const float y = kA * ax;
        uint32_t bits = 0;
        std::memcpy (&bits, &y, sizeof (bits));
        const int exp2 = static_cast<int> ((bits >> 23) & 0xffu) - 127;
        const uint32_t mantBits = (bits & 0x007fffffu) | 0x3f800000u;
        float m = 1.0f;
        std::memcpy (&m, &mantBits, sizeof (m));
        const float d = m - 1.0f;
        // Padé/minimax log2(1+d) on [0, 1] -> multiply by ln(2)
        const float log2M = d * (1.442695f + d * (-0.7213475f + d * (0.4808983f - 0.202246f * d)));
        const float fastLnY = (static_cast<float> (exp2) + log2M) * 0.69314718f;
        comp = (1.0f + fastLnY) * kInvDen;
    }
    int code = juce::jlimit (0, 127, static_cast<int> (std::round (comp * 127.0f)));

    if (bitFlipProb > 0.001f)
    {
        uint32_t r = rngState; r ^= r << 13; r ^= r >> 17; r ^= r << 5; rngState = r != 0u ? r : 0x13572468u;
        const float u = static_cast<float> (r & 0xffffu) / 65535.0f;
        if (u < bitFlipProb * 0.25f)
        {
            const int bit = static_cast<int> ((r >> 16) % 6u); // uniformly corrupt bits 0..5
            code ^= (1 << bit);
        }
    }

    return sign * kALawDecodeLut[static_cast<size_t> (code & 127)];
}

void CircuitBentReelEngine::processWetBlock (juce::AudioBuffer<float>& wetBuf,
                                             int numSamples,
                                             const CircuitBentReelConfig& cfg) noexcept
{
    if (reelSize < 256 || numSamples <= 0)
        return;

    const float safeCd      = juce::jlimit (0.0f, 1.0f, cfg.cdSkipAmt);
    const float safeCmos    = juce::jlimit (0.0f, 1.0f, cfg.cmosBendAmt);
    const int splices       = juce::jlimit (1, 8, cfg.reelSplices);
    const float safeGeneSz  = juce::jlimit (0.05f, 1.0f, cfg.geneSize);
    const float safeSlide   = juce::jlimit (0.0f, 1.0f, cfg.geneSlide);
    const float safeSpar    = juce::jlimit (0.0f, 1.0f, cfg.sparScatter);
    const int safeRamMode   = juce::jlimit (0, 2, cfg.ramMode);
    const float safeScrub   = juce::jlimit (0.0f, 1.0f, cfg.ramScrub);
    const float safeRamBend = juce::jlimit (0.0f, 1.0f, cfg.ramBend);
    const float safeBlur    = juce::jlimit (0.0f, 1.0f, cfg.halfSpeedBlur);
    const float safeInertia = juce::jlimit (0.0f, 1.0f, cfg.motorInertia);

    const bool reelMicroActive = (splices > 1) || (safeSlide > 0.005f) || (safeSpar > 0.005f);
    const bool needReelRing = (safeCd > 0.001f) || reelMicroActive
                           || (safeScrub > 0.001f) || (safeBlur > 0.001f) || (safeInertia > 0.001f);
    const bool anyWetActive = needReelRing || (safeCmos > 0.001f) || (safeRamMode > 0);

    if (! anyWetActive)
        return;

    auto* rBuf = needReelRing ? reelRing.getAudioThread() : nullptr;
    const bool hasReelBuf = (rBuf != nullptr && rBuf->getNumChannels() >= 2 && rBuf->getNumSamples() >= reelSize);
    if (! hasReelBuf && safeCmos <= 0.001f && safeRamMode == 0)
        return;

    auto* L = wetBuf.getWritePointer (0);
    auto* R = wetBuf.getWritePointer (1);
    float* rL = hasReelBuf ? rBuf->getWritePointer (0) : nullptr;
    float* rR = hasReelBuf ? rBuf->getWritePointer (1) : nullptr;

    const double cdInc = juce::jlimit (1.0, 32.0, static_cast<double> (cfg.cdSkipRateHz)) / sr;
    const float sliceSpan = static_cast<float> (reelSize / splices);
    const int activeSlice = juce::jlimit (0, splices - 1, static_cast<int> (std::floor (safeSlide * static_cast<float> (splices))));
    const float baseSliceDelay = 16.0f + static_cast<float> (activeSlice) * (sliceSpan * 0.45f) + safeSlide * (sliceSpan * 0.35f);
    const double geneWinSamp = juce::jmax (128.0, static_cast<double> (safeGeneSz * juce::jmin (sliceSpan * 0.45f, static_cast<float> (sr * 0.16))));
    const float inertiaSlew = (safeInertia > 0.001f)
                                  ? static_cast<float> (1.0 - std::exp (-1.0 / ((0.06 + 0.55 * static_cast<double> (safeInertia)) * sr)))
                                  : 0.0f;
    const float inertiaTargetLag = juce::jmin (static_cast<float> (reelSize - 64), static_cast<float> (sr * 0.32) * safeInertia);
    const double blurModSpan = juce::jmax (16.0, sr * 0.18);

    for (int i = 0; i < numSamples; ++i)
    {
        float sL = Layer4Safety::sanitizeSample (L[i]);
        float sR = Layer4Safety::sanitizeSample (R[i]);
        if (hasReelBuf)
        {
            rL[reelWrite] = sL;
            rR[reelWrite] = sR;
        }

        // 1. Motor Inertia flywheel lag (Instruo Lubadh / Stardust — smooth asymptotic slew, zero snap oscillation)
        if (hasReelBuf && safeInertia > 0.001f)
        {
            const float targetVel = (safeInertia > 0.88f) ? 0.12f : (1.0f - 0.35f * safeInertia);
            inertiaVel += inertiaSlew * (targetVel - inertiaVel);
            const float lagStep = juce::jlimit (-0.75f, 0.75f, (inertiaTargetLag - inertiaLag) * inertiaSlew * (2.2f - inertiaVel));
            inertiaLag = juce::jlimit (0.0f, static_cast<float> (reelSize - 64), inertiaLag + lagStep);
            float inrL, inrR;
            readRingLagrangeStereo (rL, rR, reelSize, reelWrite, 2.0 + static_cast<double> (inertiaLag), inrL, inrR);
            sL = sL * (1.0f - safeInertia * 0.65f) + inrL * (safeInertia * 0.65f);
            sR = sR * (1.0f - safeInertia * 0.65f) + inrR * (safeInertia * 0.65f);
        }
        else
        {
            inertiaVel = 1.0f;
            if (inertiaLag > 0.0f)
                inertiaLag = juce::jmax (0.0f, inertiaLag - juce::jmin (0.75f, inertiaLag * 0.005f + 0.02f));
        }

        // 2. Morphagene / Beads Reel Splice Markers, Gene-Size, Slide & Bidirectional Spar/Attenurandomizer
        if (hasReelBuf && reelMicroActive)
        {
            const double prevGenePhase = genePhase;
            genePhase += 1.0 / geneWinSamp;
            if (genePhase >= 1.0)
            {
                genePhase -= 1.0;
                // Update Grain A direction & jitter only at pA == 0 (where Hann weight wA == 0)
                geneDirA = (safeSpar > 0.05f && nextNoise01() < safeSpar * 0.5f) ? -1.0 : 1.0;
                geneJitterOffA = (nextNoise01() - 0.5f) * safeSpar * sliceSpan * 0.35f;
            }
            if (prevGenePhase < 0.5 && genePhase >= 0.5)
            {
                // Update Grain B direction & jitter only at pB == 0 (where Hann weight wB == 0)
                geneDirB = (safeSpar > 0.05f && nextNoise01() < safeSpar * 0.5f) ? -1.0 : 1.0;
                geneJitterOffB = (nextNoise01() - 0.5f) * safeSpar * sliceSpan * 0.35f;
            }
            const double pA = genePhase;
            const double pB = (pA >= 0.5) ? (pA - 0.5) : (pA + 0.5);
            const float wA = fastHannSq (pA);
            const float wB = 1.0f - wA;
            const double scanA = (geneDirA > 0.0 ? pA : (1.0 - pA)) * geneWinSamp;
            const double scanB = (geneDirB > 0.0 ? pB : (1.0 - pB)) * geneWinSamp;
            const double dA = juce::jlimit (4.0, static_cast<double> (reelSize - 16), static_cast<double> (baseSliceDelay + geneJitterOffA) + scanA);
            const double dB = juce::jlimit (4.0, static_cast<double> (reelSize - 16), static_cast<double> (baseSliceDelay + geneJitterOffB) + scanB);
            float aL, aR, bL, bR;
            readRingLagrangeStereo (rL, rR, reelSize, reelWrite, dA, aL, aR);
            readRingLagrangeStereo (rL, rR, reelSize, reelWrite, dB, bL, bR);
            const float gL = aL * wA + bL * wB;
            const float gR = aR * wA + bR * wB;
            const float mixG = juce::jlimit (0.35f, 0.85f, 0.45f + 0.40f * safeSpar + 0.25f * safeSlide);
            sL = sL * (1.0f - mixG) + gL * mixG;
            sR = sR * (1.0f - mixG) + gR * mixG;
        }

        // 3. Qu-Bit Data Bender Clocked CD-Skip Laser Stutter
        if (hasReelBuf && safeCd > 0.001f)
        {
            cdPhase += cdInc;
            if (cdPhase >= 1.0)
            {
                cdPhase -= 1.0;
                cdSkipping = (nextNoise01() < safeCd * 0.80f);
                if (cdSkipping)
                {
                    cdSkipAnchor = reelWrite;
                    const int maxCdLen = juce::jmin (reelSize / 8, juce::jmax (128, juce::roundToInt (sr * 0.085)));
                    cdSkipLen = juce::jlimit (128, maxCdLen,
                                              static_cast<int> (std::round (sr / juce::jmax (2.0f, cfg.cdSkipRateHz * 1.8f))));
                    cdSkipReadOff = 0;
                }
            }
            if (cdSkipping)
            {
                int rd = cdSkipAnchor - cdSkipLen + cdSkipReadOff;
                while (rd < 0) rd += reelSize;
                if (rd >= reelSize) rd %= reelSize;
                const float skipL = rL[rd];
                const float skipR = rR[rd];
                sL = sL * (1.0f - safeCd) + skipL * safeCd;
                sR = sR * (1.0f - safeCd) + skipR * safeCd;
                if (++cdSkipReadOff >= cdSkipLen)
                    cdSkipReadOff = 0;
            }
        }

        // 4. Dual Hann-windowed 0.5x half-speed blur + RAM scrub (click-free wrap instead of 360 ms hard jump)
        if (hasReelBuf && (safeBlur > 0.001f || safeScrub > 0.001f))
        {
            halfSpeedRead += 0.5;
            if (halfSpeedRead >= blurModSpan)
                halfSpeedRead -= blurModSpan;
            const double pA = halfSpeedRead / blurModSpan;
            const double pB = (pA >= 0.5) ? (pA - 0.5) : (pA + 0.5);
            const float wA = fastHannSq (pA);
            const float wB = 1.0f - wA;
            const float scrubOff = safeScrub * static_cast<float> (sr * 0.45);
            const float dA = juce::jlimit (2.0f, static_cast<float> (reelSize - 16), scrubOff + static_cast<float> (pA * blurModSpan));
            const float dB = juce::jlimit (2.0f, static_cast<float> (reelSize - 16), scrubOff + static_cast<float> (pB * blurModSpan));
            int iA = reelWrite - static_cast<int> (dA);
            while (iA < 0) iA += reelSize;
            if (iA >= reelSize) iA %= reelSize;
            int iB = reelWrite - static_cast<int> (dB);
            while (iB < 0) iB += reelSize;
            if (iB >= reelSize) iB %= reelSize;
            const float bL = rL[iA] * wA + rL[iB] * wB;
            const float bR = rR[iA] * wA + rR[iB] * wB;
            const float bMix = juce::jmax (safeBlur, safeScrub * 0.75f);
            sL = sL * (1.0f - bMix) + bL * bMix;
            sR = sR * (1.0f - bMix) + bR * bMix;
        }

        // 5. IME Tyme Sefari 8-Bit Linear / ITU-T G.711 A-Law Companded RAM + Bit-Flip Bend
        if (safeRamMode == 1) // 8-Bit Linear RAM
        {
            int qL = juce::jlimit (-127, 127, static_cast<int> (std::round (juce::jlimit (-1.0f, 1.0f, sL) * 127.0f)));
            int qR = juce::jlimit (-127, 127, static_cast<int> (std::round (juce::jlimit (-1.0f, 1.0f, sR) * 127.0f)));
            if (safeRamBend > 0.001f && nextNoise01() < safeRamBend * 0.25f)
            {
                const int mask = 1 << (static_cast<int> (rng % 6u));
                qL ^= mask;
                qR ^= mask;
            }
            sL = static_cast<float> (qL) / 127.0f;
            sR = static_cast<float> (qR) / 127.0f;
        }
        else if (safeRamMode == 2) // A-Law Companded RAM
        {
            sL = quantizeALaw (sL, safeRamBend, rng);
            sR = quantizeALaw (sR, safeRamBend, rng);
        }

        // 6. Befaco Crush Delay / Per4mer CMOS XOR Bus-Bend Hash
        if (safeCmos > 0.001f)
        {
            const int iL = juce::jlimit (-127, 127, static_cast<int> (sL * 127.0f));
            const int iR = juce::jlimit (-127, 127, static_cast<int> (sR * 127.0f));
            const int xorMask = static_cast<int> (safeCmos * 63.0f);
            const float bentL = static_cast<float> ((iL ^ (iR & xorMask))) / 127.0f;
            const float bentR = static_cast<float> ((iR ^ (iL & xorMask))) / 127.0f;
            sL = sL * (1.0f - safeCmos * 0.72f) + bentL * (safeCmos * 0.72f);
            sR = sR * (1.0f - safeCmos * 0.72f) + bentR * (safeCmos * 0.72f);
        }

        L[i] = Layer4Safety::sanitizeSample (sL);
        R[i] = Layer4Safety::sanitizeSample (sR);
        if (hasReelBuf && ++reelWrite >= reelSize)
            reelWrite = 0;
    }
}

void CircuitBentReelEngine::processFeedbackBlock (juce::AudioBuffer<float>& fbBuf,
                                                  int numSamples,
                                                  const CircuitBentReelConfig& cfg) noexcept
{
    const float safeWear   = juce::jlimit (0.0f, 1.0f, cfg.overdubWear);
    const float safePt     = juce::jlimit (0.0f, 1.0f, cfg.dualPtChaos);
    const float safeChroma = juce::jlimit (0.0f, 1.0f, cfg.chromaAmt);
    if ((safeWear <= 0.001f && safePt <= 0.001f && safeChroma <= 0.001f) || numSamples <= 0)
        return;

    float wearLpC = 1.0f;
    if (safeWear > 0.001f)
    {
        const double wearCut = 12000.0 * std::pow (1800.0 / 12000.0, static_cast<double> (safeWear));
        wearLpC = static_cast<float> (1.0 - std::exp (-juce::MathConstants<double>::twoPi * wearCut / sr));
    }
    auto* fL = fbBuf.getWritePointer (0);
    auto* fR = fbBuf.getWritePointer (1);

    const double twoPi = juce::MathConstants<double>::twoPi;
    const double incPtA = (18.0 + 95.0 * static_cast<double> (safePt)) / sr;
    const double incPtB = (29.0 + 130.0 * static_cast<double> (safePt)) / sr;
    float sPtA = (safePt > 0.001f) ? static_cast<float> (std::sin (twoPi * ptPhaseA)) : 0.0f;
    float cPtA = (safePt > 0.001f) ? static_cast<float> (std::cos (twoPi * ptPhaseA)) : 1.0f;
    const float incSPtA = (safePt > 0.001f) ? static_cast<float> (std::sin (twoPi * incPtA)) : 0.0f;
    const float incCPtA = (safePt > 0.001f) ? static_cast<float> (std::cos (twoPi * incPtA)) : 1.0f;
    float sPtB = (safePt > 0.001f) ? static_cast<float> (std::sin (twoPi * ptPhaseB)) : 0.0f;
    float cPtB = (safePt > 0.001f) ? static_cast<float> (std::cos (twoPi * ptPhaseB)) : 1.0f;
    const float incSPtB = (safePt > 0.001f) ? static_cast<float> (std::sin (twoPi * incPtB)) : 0.0f;
    const float incCPtB = (safePt > 0.001f) ? static_cast<float> (std::cos (twoPi * incPtB)) : 1.0f;
    if (safePt > 0.001f)
    {
        ptPhaseA += incPtA * static_cast<double> (numSamples); ptPhaseA -= std::floor (ptPhaseA);
        ptPhaseB += incPtB * static_cast<double> (numSamples); ptPhaseB -= std::floor (ptPhaseB);
    }

    for (int i = 0; i < numSamples; ++i)
    {
        float sL = Layer4Safety::sanitizeSample (fL[i]);
        float sR = Layer4Safety::sanitizeSample (fR[i]);

        // 1. Progressive Per-Pass Overdub Tape Wear (Instruo Lubadh, ADAA1 saturation)
        if (safeWear > 0.001f)
        {
            wearLp[0] += wearLpC * (sL - wearLp[0]);
            wearLp[1] += wearLpC * (sR - wearLp[1]);
            const float hiss = (nextNoise01() - 0.5f) * (0.012f * safeWear * safeWear);
            sL = wearAdaa[0].process ((sL * (1.0f - 0.55f * safeWear) + wearLp[0] * (0.55f * safeWear)) * (1.0f + 0.35f * safeWear)) + hiss;
            sR = wearAdaa[1].process ((sR * (1.0f - 0.55f * safeWear) + wearLp[1] * (0.55f * safeWear)) * (1.0f + 0.35f * safeWear)) - hiss;
        }

        // 2. Dual-PT2399 Cross-Modulated Subharmonic Chaos (Make Noise Strega / NLC Delay No More)
        if (safePt > 0.001f)
        {
            const float modA = 0.09f + 0.25f * std::abs (sR) + 0.14f * sPtB;
            const float modB = 0.08f + 0.25f * std::abs (sL) + 0.14f * sPtA;
            const float nSA = sPtA * incCPtA + cPtA * incSPtA;
            const float nCA = cPtA * incCPtA - sPtA * incSPtA;
            sPtA = nSA; cPtA = nCA;
            const float nSB = sPtB * incCPtB + cPtB * incSPtB;
            const float nCB = cPtB * incCPtB - sPtB * incSPtB;
            sPtB = nSB; cPtB = nCB;

            ptClockAccumA += juce::jlimit (0.04f, 1.0f, 1.0f - safePt * 0.85f + modA * safePt);
            ptClockAccumB += juce::jlimit (0.04f, 1.0f, 1.0f - safePt * 0.85f + modB * safePt);
            if (ptClockAccumA >= 1.0f) { ptClockAccumA -= 1.0f; ptHeld[0] = fastTanh (sL * (1.2f + 1.4f * safePt)); }
            if (ptClockAccumB >= 1.0f) { ptClockAccumB -= 1.0f; ptHeld[1] = fastTanh (sR * (1.2f + 1.4f * safePt)); }
            sL = sL * (1.0f - safePt * 0.70f) + ptHeld[0] * (safePt * 0.70f);
            sR = sR * (1.0f - safePt * 0.70f) + ptHeld[1] * (safePt * 0.70f);
        }

        // 3. Qu-Bit Nautilus Chroma Wavefolder (ADAA1 antialiased) + Bitcrush in Feedback Path
        if (safeChroma > 0.001f)
        {
            const float foldGain = 1.0f + safeChroma * 4.5f;
            const float wfL = chromaAdaa[0].process (sL * foldGain);
            const float wfR = chromaAdaa[1].process (sR * foldGain);
            const float steps = 24.0f - 18.0f * safeChroma; // 24 down to 6 quantization levels
            const float crL = std::round (wfL * steps) / juce::jmax (2.0f, steps);
            const float crR = std::round (wfR * steps) / juce::jmax (2.0f, steps);
            sL = sL * (1.0f - safeChroma * 0.65f) + crL * (safeChroma * 0.65f);
            sR = sR * (1.0f - safeChroma * 0.65f) + crR * (safeChroma * 0.65f);
        }

        fL[i] = Layer4Safety::sanitizeSample (sL);
        fR[i] = Layer4Safety::sanitizeSample (sR);
    }
}

// =============================================================================
// TapPitchResBank (#29 - Lunacy Taps & Portals 5-Mode Note-Tuned Pitch Bank)
// =============================================================================
void TapPitchResBank::prepare (double sampleRate)
{
    sr = sampleRate > 0.0 ? sampleRate : 48000.0;
    cachedToneAtt = static_cast<float> (std::exp (-1.0 / (0.004 * sr)));
    cachedToneRel = static_cast<float> (std::exp (-1.0 / (0.095 * sr)));
    // Scale power-of-2 comb buffer with sampleRate so 40 Hz works even at 192 kHz (192000 / 40 = 4800 -> 8192)
    int needed = 2048;
    const int minLen = static_cast<int> (std::ceil (sr / 40.0)) + 16;
    while (needed < minLen && needed < 16384)
        needed <<= 1;
    tapCombLen = needed;
    reclaimRetiredOffThread();
    tapCombL.setSpec (kMaxTaps, tapCombLen, sr);
    tapCombR.setSpec (kMaxTaps, tapCombLen, sr);
    reset();
}

void TapPitchResBank::reset() noexcept
{
    for (auto& f : bpFilters) f.reset();
    for (auto& h : tapHilbert) h.reset();
    lastFreqHz.fill (0.0f);
    lastMode.fill (-1);
    tonePhase.fill (0.0);
    toneEnv.fill (0.0f);
    tapCombL.clearAudioThread();
    tapCombR.clearAudioThread();
    tapCombWrite.fill (0);
}

void TapPitchResBank::processTap (int tapIndex,
                                  juce::AudioBuffer<float>& tapBuf,
                                  int numSamples,
                                  int mode,
                                  float mix,
                                  float targetFreqHz,
                                  float rootFreqHz) noexcept
{
    const float safeMix = juce::jlimit (0.0f, 1.0f, mix);
    if (tapIndex < 0 || tapIndex >= kMaxTaps || mode <= 0 || safeMix <= 0.0005f || numSamples <= 0)
        return;

    const auto idx = static_cast<size_t> (tapIndex);
    const float freq = juce::jlimit (40.0f, static_cast<float> (sr * 0.42), targetFreqHz);
    auto* L = tapBuf.getWritePointer (0);
    auto* R = tapBuf.getWritePointer (1);

    if (mode == 1 || mode == 2) // Wide BPF (Q=2.2) or Narrow Resonant BPF (Q=14.0)
    {
        if (lastMode[idx] != mode || std::abs (lastFreqHz[idx] - freq) > 0.25f)
        {
            const double q = (mode == 1) ? 2.2 : 14.0;
            const double omega = juce::MathConstants<double>::twoPi * static_cast<double> (freq) / sr;
            const double sn = std::sin (omega);
            const double cs = std::cos (omega);
            const double alpha = sn / (2.0 * q);
            const double a0 = 1.0 + alpha;
            const double invA0 = 1.0 / juce::jmax (1.0e-12, a0);
            auto& bq = bpFilters[idx];
            // Constant 0 dB peak gain BPF so resonant note sings cleanly without clipping
            bq.b0 = static_cast<float> (alpha * invA0);
            bq.b1 = 0.0f;
            bq.b2 = static_cast<float> (-alpha * invA0);
            bq.a1 = static_cast<float> ((-2.0 * cs) * invA0);
            bq.a2 = static_cast<float> ((1.0 - alpha) * invA0);
            lastMode[idx] = mode;
            lastFreqHz[idx] = freq;
        }
        const float makeup = (mode == 1) ? 1.45f : 2.35f;
        bpFilters[idx].processBlockMix (L, R, numSamples, 1.0f - safeMix, safeMix * makeup);
    }
    else if (mode == 3) // Per-Tap Tuned Comb Resonator
    {
        if (tapCombLen < 16)
            return;
        auto* combBufL = tapCombL.getAudioThread();
        auto* combBufR = tapCombR.getAudioThread();
        if (combBufL == nullptr || combBufR == nullptr || combBufL->getNumSamples() < tapCombLen || combBufR->getNumSamples() < tapCombLen)
            return;
        sanitizeBlockIfNeeded (L, R, numSamples);
        auto* cL = combBufL->getWritePointer (tapIndex);
        auto* cR = combBufR->getWritePointer (tapIndex);
        const int mask = tapCombLen - 1;
        int wp = tapCombWrite[idx] & mask;
        const double dSamp = juce::jlimit (4.0, static_cast<double> (tapCombLen - 8), sr / static_cast<double> (freq));
        const int dInt = static_cast<int> (dSamp);
        const float f = 1.0f - static_cast<float> (dSamp - static_cast<double> (dInt));
        const float f2 = f * f;
        const float f3 = f2 * f;
        const int dOff = dInt + 1;
        const float w0 = (-1.0f / 3.0f) * f + 0.5f * f2 - (1.0f / 6.0f) * f3;
        const float w1 = 1.0f - 0.5f * f - f2 + 0.5f * f3;
        const float w2 = f + 0.5f * f2 - 0.5f * f3;
        const float w3 = (-1.0f / 6.0f) * f + (1.0f / 6.0f) * f3;
        constexpr float kFb = 0.84f;
        const float invMix = 1.0f - safeMix;
        for (int i = 0; i < numSamples; ++i)
        {
            const float inL = L[i];
            const float inR = R[i];
            const int i0 = (wp - dOff) & mask;
            float delL, delR;
            if (i0 >= 1 && i0 + 2 <= mask)
            {
                const float* pL = cL + (i0 - 1);
                const float* pR = cR + (i0 - 1);
                delL = pL[0] * w0 + pL[1] * w1 + pL[2] * w2 + pL[3] * w3;
                delR = pR[0] * w0 + pR[1] * w1 + pR[2] * w2 + pR[3] * w3;
            }
            else
            {
                const int im1 = (i0 - 1) & mask, i1 = (i0 + 1) & mask, i2 = (i0 + 2) & mask;
                delL = cL[im1] * w0 + cL[i0] * w1 + cL[i1] * w2 + cL[i2] * w3;
                delR = cR[im1] * w0 + cR[i0] * w1 + cR[i1] * w2 + cR[i2] * w3;
            }
            cL[wp] = fastSoftClipNoDiv (inL * 0.55f + delL * kFb);
            cR[wp] = fastSoftClipNoDiv (inR * 0.55f + delR * kFb);
            L[i] = inL * invMix + delL * safeMix;
            R[i] = inR * invMix + delR * safeMix;
            wp = (wp + 1) & mask;
        }
        tapCombWrite[idx] = wp;
    }
    else if (mode == 4) // Per-Tap Hilbert SSB Frequency Shifter (tuned delta from scale root)
    {
        const double shiftHz = juce::jlimit (-2000.0, 2000.0, static_cast<double> (freq - rootFreqHz));
        tapHilbert[idx].processStereoBlock (L, R, numSamples, shiftHz, shiftHz, sr, 1.0f - safeMix, safeMix);
    }
    else if (mode == 5) // Per-Tap Envelope-Followed Harmonic Tone Generator
    {
        sanitizeBlockIfNeeded (L, R, numSamples);
        const double inc = static_cast<double> (freq) / sr;
        const float att = cachedToneAtt;
        const float rel = cachedToneRel;
        const double twoPi = juce::MathConstants<double>::twoPi;
        float s1 = static_cast<float> (std::sin (twoPi * tonePhase[idx]));
        float c1 = static_cast<float> (std::cos (twoPi * tonePhase[idx]));
        const float incS = static_cast<float> (std::sin (twoPi * inc));
        const float incC = static_cast<float> (std::cos (twoPi * inc));
        double ph = tonePhase[idx] + inc * static_cast<double> (numSamples);
        ph -= std::floor (ph);
        float env = toneEnv[idx];
        const float invMix = 1.0f - safeMix;
        for (int i = 0; i < numSamples; ++i)
        {
            const float inL = L[i];
            const float inR = R[i];
            const float pk = juce::jmax (std::abs (inL), std::abs (inR));
            env = (pk > env) ? (att * env + (1.0f - att) * pk) : (rel * env + (1.0f - rel) * pk);
            const float ns = s1 * incC + c1 * incS;
            const float nc = c1 * incC - s1 * incS;
            s1 = ns; c1 = nc;
            const float s2 = 2.0f * s1 * c1;
            const float osc = (0.78f * s1 + 0.22f * s2) * env * 1.15f;
            L[i] = inL * invMix + osc * safeMix;
            R[i] = inR * invMix + osc * safeMix;
        }
        tonePhase[idx] = ph;
        toneEnv[idx] = env;
    }
}

// =============================================================================
// FeedbackGateAndReturnDelay (#29 - Dedicated Feedback Noise Gate + Return Delay >= 20ms & Feel)
// =============================================================================
void FeedbackGateAndReturnDelay::prepare (double sampleRate)
{
    sr = sampleRate > 0.0 ? sampleRate : 48000.0;
    retRingSize = juce::jmax (4096, static_cast<int> (std::ceil (sr * 1.12)) + 64);
    retRing.reclaimRetiredOffThread();
    retRing.setSpec (2, retRingSize, sr);
    reset();
}

void FeedbackGateAndReturnDelay::reset() noexcept
{
    gateEnv = 0.0f;
    gateGain = 0.0f;
    gateHoldSamplesLeft = 0;
    retRing.clearAudioThread();
    retWriteIdx = 0;
    retValidSamples = 0;
    smoothedRetDelay = 0.0f;
}

void FeedbackGateAndReturnDelay::processBlock (juce::AudioBuffer<float>& fbBuf,
                                               int numSamples,
                                               float gateThreshDb,
                                               float gateHoldMs,
                                               float gateRelMs,
                                               float returnDelayMs,
                                               float returnFeel,
                                               const juce::AudioBuffer<float>* gateKeyBuf) noexcept
{
    if (numSamples <= 0 || retRingSize < 64)
        return;

    const bool gateActive = gateThreshDb > -71.5f;
    bool retActive = returnDelayMs > 0.5f;
    if (! retActive)
    {
        retValidSamples = 0;
        smoothedRetDelay = 0.0f;
    }
    if (! gateActive && ! retActive)
        return;

    auto* retBuf = retActive ? retRing.getAudioThread() : nullptr;
    if (retActive && (retBuf == nullptr || retBuf->getNumChannels() < 2 || retBuf->getNumSamples() < retRingSize))
        retActive = false;
    if (! gateActive && ! retActive)
        return;

    const float threshLin = std::pow (10.0f, juce::jlimit (-72.0f, 0.0f, gateThreshDb) / 20.0f);
    const int holdSamples = juce::jmax (1, static_cast<int> (std::round (juce::jlimit (5.0f, 500.0f, gateHoldMs) * 0.001 * sr)));
    const float gateAtt = static_cast<float> (1.0 - std::exp (-1.0 / (0.002 * sr)));
    const float gateRel = static_cast<float> (1.0 - std::exp (-1.0 / (juce::jlimit (0.010, 0.800, static_cast<double> (gateRelMs) * 0.001) * sr)));
    const float envDec  = static_cast<float> (std::exp (-1.0 / (0.008 * sr)));

    // Minimum 20 ms return delay per Lunacy Taps & Portals spec, plus +-18 ms Feel pocket offset
    const float effRetMs = retActive ? juce::jlimit (20.0f, 1050.0f, juce::jmax (20.0f, returnDelayMs) + juce::jlimit (-1.0f, 1.0f, returnFeel) * 18.0f) : 0.0f;
    const float targetRetSamp = static_cast<float> (static_cast<double> (effRetMs) * 0.001 * sr);
    const float retSlew = static_cast<float> (1.0 - std::exp (-1.0 / (0.025 * sr)));

    auto* fL = fbBuf.getWritePointer (0);
    auto* fR = fbBuf.getWritePointer (1);
    const bool useExtKey = (gateKeyBuf != nullptr
                            && gateKeyBuf->getNumChannels() >= 2
                            && gateKeyBuf->getNumSamples() >= numSamples);
    const float* kL = useExtKey ? gateKeyBuf->getReadPointer (0) : nullptr;
    const float* kR = useExtKey ? gateKeyBuf->getReadPointer (1) : nullptr;
    auto* rL = retActive ? retBuf->getWritePointer (0) : nullptr;
    auto* rR = retActive ? retBuf->getWritePointer (1) : nullptr;

    for (int i = 0; i < numSamples; ++i)
    {
        float sL = Layer4Safety::sanitizeSample (fL[i]);
        float sR = Layer4Safety::sanitizeSample (fR[i]);

        if (gateActive)
        {
            const float pk = useExtKey
                                 ? juce::jmax (std::abs (Layer4Safety::sanitizeSample (kL[i])),
                                               std::abs (Layer4Safety::sanitizeSample (kR[i])))
                                 : juce::jmax (std::abs (sL), std::abs (sR));
            gateEnv = juce::jmax (pk, gateEnv * envDec);
            if (gateEnv >= threshLin)
            {
                gateHoldSamplesLeft = holdSamples;
                gateGain += gateAtt * (1.0f - gateGain);
            }
            else if (gateHoldSamplesLeft > 0)
            {
                --gateHoldSamplesLeft;
                gateGain += gateAtt * (1.0f - gateGain);
            }
            else
            {
                gateGain += gateRel * (0.0f - gateGain);
            }
            sL *= gateGain;
            sR *= gateGain;
        }

        if (retActive)
        {
            rL[retWriteIdx] = sL;
            rR[retWriteIdx] = sR;
            if (retValidSamples < retRingSize)
                ++retValidSamples;
            if (smoothedRetDelay < 1.0f)
                smoothedRetDelay = targetRetSamp;
            else
                smoothedRetDelay += retSlew * (targetRetSamp - smoothedRetDelay);
            if (static_cast<double> (smoothedRetDelay) + 3.0 < static_cast<double> (retValidSamples))
                readRingLagrangeStereo (rL, rR, retRingSize, retWriteIdx, static_cast<double> (smoothedRetDelay), sL, sR);
            else
            {
                sL = 0.0f;
                sR = 0.0f;
            }
            if (++retWriteIdx >= retRingSize)
                retWriteIdx = 0;
        }

        fL[i] = Layer4Safety::sanitizeSample (sL);
        fR[i] = Layer4Safety::sanitizeSample (sR);
    }
}
