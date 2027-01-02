#include "DelayEngine.h"
#include <cmath>

//==============================================================================
// Layer2Routing
//==============================================================================
void Layer2Routing::prepare (double sampleRate)
{
    currentSampleRate = sampleRate > 0.0 ? sampleRate : 44100.0;
    const double slewSec = juce::jlimit (0.005, 1.0, static_cast<double> (currentDelaySlewMs) * 0.001);
    for (size_t i = 0; i < kNumTaps; ++i)
    {
        delaySmoothersL[i].reset (currentSampleRate, slewSec);
        delaySmoothersR[i].reset (currentSampleRate, slewSec);
        serialBlendSmoothers[i].reset (currentSampleRate, 0.02);
        serialBlendSmoothers[i].setCurrentAndTargetValue (serialBlendTargets[i]);
        needsDelaySnap[i] = true;
        fadeActive[i] = false;
        fadeHeadAL[i] = 0.0f;
        fadeHeadAR[i] = 0.0f;
        fadeHeadBL[i] = 0.0f;
        fadeHeadBR[i] = 0.0f;
        fadePos[i] = 0;
        fadeLen[i] = 512;
    }
}

void Layer2Routing::reset()
{
    for (size_t i = 0; i < kNumTaps; ++i)
    {
        needsDelaySnap[i] = true;
        fadeActive[i] = false;
        fadePos[i] = 0;
        serialBlendSmoothers[i].setCurrentAndTargetValue (serialBlendTargets[i]);
    }
}

void Layer2Routing::setDelaySlewMs (float slewMs) noexcept
{
    const float clamped = juce::jlimit (5.0f, 1000.0f, slewMs);
    if (std::abs (clamped - currentDelaySlewMs) <= 0.25f)
        return;

    currentDelaySlewMs = clamped;
    const double slewSec = static_cast<double> (clamped) * 0.001;
    const double sr = currentSampleRate > 0.0 ? currentSampleRate : 44100.0;
    for (size_t i = 0; i < kNumTaps; ++i)
    {
        const float curL = delaySmoothersL[i].getCurrentValue();
        const float tgtL = delaySmoothersL[i].getTargetValue();
        delaySmoothersL[i].reset (sr, slewSec);
        delaySmoothersL[i].setCurrentAndTargetValue (curL);
        delaySmoothersL[i].setTargetValue (tgtL);

        const float curR = delaySmoothersR[i].getCurrentValue();
        const float tgtR = delaySmoothersR[i].getTargetValue();
        delaySmoothersR[i].reset (sr, slewSec);
        delaySmoothersR[i].setCurrentAndTargetValue (curR);
        delaySmoothersR[i].setTargetValue (tgtR);
    }
}

void Layer2Routing::setTapSerialBlend (int tapIndex, float blend) noexcept
{
    if (tapIndex >= 0 && tapIndex < kNumTaps)
    {
        const auto idx = static_cast<size_t> (tapIndex);
        const float clamped = juce::jlimit (0.0f, 1.0f, blend);
        serialBlendTargets[idx] = clamped;
        serialBlendSmoothers[idx].setTargetValue (clamped);
    }
}

void Layer2Routing::setGlobalSerialMode (bool serialEnabled) noexcept
{
    const float target = serialEnabled ? 1.0f : 0.0f;
    for (int i = 0; i < kNumTaps; ++i)
        setTapSerialBlend (i, target);
}

float Layer2Routing::computeSpacingMultiplier (int spacingMode,
                                               int tapIndex,
                                               int activeTaps,
                                               float subdivMultiplier) noexcept
{
    const int n = juce::jlimit (1, kMaxTaps, activeTaps);
    const int k = juce::jlimit (0, n - 1, tapIndex);

    switch (spacingMode)
    {
        case 1: // Golden Ratio (phi-spaced non-periodic reflections around 1.0x)
        {
            static constexpr std::array<float, kMaxTaps> kGoldenMults {{
                0.25000000f, 0.31800491f, 0.40450850f, 0.51454276f,
                0.65450850f, 0.83254767f, 1.05901699f, 1.34709042f,
                1.71352549f, 2.17963810f, 2.77254249f, 3.52672852f,
                4.48606798f, 5.70636662f, 7.25861046f, 9.23309513f
            }};
            return kGoldenMults[static_cast<size_t> (k)];
        }
        case 2: // Bouncing-Ball (exponential gravity acceleration curve)
        {
            static constexpr std::array<float, kMaxTaps + 1> kBouncePow {{
                1.00000000f, 0.76000000f, 0.57760000f, 0.43897600f,
                0.33362176f, 0.25355254f, 0.19269993f, 0.14645195f,
                0.11130348f, 0.08459064f, 0.06428889f, 0.04885956f,
                0.03713326f, 0.02822128f, 0.02144817f, 0.01630061f,
                0.01238846f
            }};
            const float norm = (1.0f - kBouncePow[static_cast<size_t> (k + 1)])
                             / (1.0f - kBouncePow[static_cast<size_t> (n)]);
            return juce::jmax (0.08f, norm * 2.0f);
        }
        case 3: // Euclidean (Bresenham even pulse distribution across a 16-step grid)
        {
            constexpr int kTotalSteps = 16;
            const int step = ((k * kTotalSteps) / n) + 1;
            return static_cast<float> (step) * 0.25f;
        }
        case 4: // Quad Swell (Valhalla-style blooming 4-head swell spacing, expanding smoothly past 4 taps)
        {
            static constexpr std::array<float, 4> kQuadBase {{ 0.25f, 0.56f, 0.94f, 1.42f }};
            const int group = k / 4;
            const int pos   = k % 4;
            return kQuadBase[static_cast<size_t> (pos)] + static_cast<float> (group) * 1.42f * 0.92f;
        }
        case 5: // Prime Drift (#10 SOMA Cosmos pairwise coprime asynchronous loop ratios)
        {
            static constexpr std::array<float, kMaxTaps> kPrimeRatios {{
                0.13f, 0.19f, 0.31f, 0.43f, 0.67f, 0.83f, 1.07f, 1.27f,
                1.49f, 1.73f, 1.99f, 2.29f, 2.63f, 2.93f, 3.31f, 3.73f
            }};
            return kPrimeRatios[static_cast<size_t> (k)];
        }
        case 6: // SST-282 (#10 Ursa Major Space Station 16-tap early-reflection cluster)
        {
            static constexpr std::array<float, kMaxTaps> kSst282Ratios {{
                0.047f, 0.089f, 0.141f, 0.198f, 0.264f, 0.337f, 0.415f, 0.502f,
                0.596f, 0.695f, 0.803f, 0.918f, 1.041f, 1.172f, 1.311f, 1.460f
            }};
            return kSst282Ratios[static_cast<size_t> (k)];
        }
        default:
            return subdivMultiplier;
    }
}

float Layer2Routing::computeTaperGain (float taperAmount, int tapIndex, int activeTaps) noexcept
{
    if (std::abs (taperAmount) <= 0.005f || activeTaps <= 1)
        return 1.0f;

    const float norm = static_cast<float> (juce::jlimit (0, activeTaps - 1, tapIndex))
                     / static_cast<float> (activeTaps - 1);

    if (taperAmount < 0.0f)
    {
        const float amt = juce::jlimit (0.0f, 1.0f, -taperAmount);
        return std::pow (1.0f - norm * 0.84f, amt * 1.8f);
    }

    const float amt = juce::jlimit (0.0f, 1.0f, taperAmount);
    return std::pow (0.16f + norm * 0.84f, amt * 1.8f);
}

float Layer2Routing::computeAccentGain (int accentCurve, float accentDepth, int tapIndex, int activeTaps) noexcept
{
    if (accentCurve <= 0 || accentDepth <= 0.001f || activeTaps <= 1)
        return 1.0f;

    const int k = juce::jmax (0, tapIndex);
    float pattern = 1.0f;

    switch (accentCurve)
    {
        case 1: // Downbeat (1 > 3 > 2,4)
            pattern = (k % 4 == 0) ? 1.22f : ((k % 4 == 2) ? 0.82f : 0.48f);
            break;
        case 2: // Backbeat (2,4 > 1,3)
            pattern = (k % 2 == 1) ? 1.22f : 0.48f;
            break;
        case 3: // Ramp Up (4-step crescendo)
            pattern = 0.36f + 0.28f * static_cast<float> (k % 4);
            break;
        case 4: // Ramp Down (4-step decrescendo)
            pattern = 1.20f - 0.28f * static_cast<float> (k % 4);
            break;
        case 5: // Pulse 3 (3-against-4 accent)
            pattern = (k % 3 == 0) ? 1.22f : 0.50f;
            break;
        case 6: // Syncopated tresillo (3-3-2)
        {
            const int m = k % 8;
            pattern = (m == 0 || m == 3 || m == 6) ? 1.22f : 0.46f;
            break;
        }
        default:
            return 1.0f;
    }

    const float d = juce::jlimit (0.0f, 1.0f, accentDepth);
    return juce::jlimit (0.15f, 1.35f, 1.0f + d * (pattern - 1.0f));
}

float Layer2Routing::computeTapDelaySamples (double sampleRate,
                                             float masterTimeMs,
                                             bool syncEnabled,
                                             double bpm,
                                             float subdivMultiplier,
                                             int pluginLatencySamples,
                                             bool pluginLatencyActive,
                                             float maxDelaySamples,
                                             int spacingMode,
                                             int tapIndex,
                                             int activeTaps,
                                             float dragAmount,
                                             bool delayOff,
                                             float perfTimeScale,
                                             float grooveSwing,
                                             float grooveFeel,
                                             float tapSpread,
                                             float tapSkew,
                                             float tapRandom,
                                             float tapClockRate,
                                             float netWarpAmt) const noexcept
{
    if (delayOff)
        return 0.0f;

    const double safeBpm = juce::jlimit (20.0, 400.0, bpm);
    const double baseMs = syncEnabled ? (60000.0 / safeBpm) : static_cast<double> (masterTimeMs);
    const float effMult = computeSpacingMultiplier (spacingMode, tapIndex, activeTaps, subdivMultiplier);
    const double safeClk = juce::jlimit (0.25, 4.0, static_cast<double> (tapClockRate));
    double tapMs = juce::jlimit (0.0, kMaxDelaySec * 1000.0, (baseMs * static_cast<double> (effMult)) / safeClk);

    // ÜberMod Skew: crowds interior taps toward early reflections (< 0) or late bloom (> 0) while keeping endpoints anchored
    if (std::abs (tapSkew) > 0.001f && activeTaps > 2)
    {
        const double skew = static_cast<double> (juce::jlimit (-1.0f, 1.0f, tapSkew));
        const double u = static_cast<double> (juce::jlimit (0, activeTaps - 1, tapIndex))
                       / static_cast<double> (activeTaps - 1);
        const double arch = 4.0 * u * (1.0 - u);
        tapMs = juce::jmax (1.0, tapMs + skew * arch * (0.34 * baseMs));
    }

    // ÜberMod Spread: 1.0 = full multi-tap span, 0.0 = stacked unison/flange cluster
    const double spread = static_cast<double> (juce::jlimit (0.0f, 1.0f, tapSpread));
    if (spread < 0.999)
    {
        const double centerMs = juce::jmax (2.0, 0.62 * baseMs);
        tapMs = juce::jmax (1.0, centerMs + (tapMs - centerMs) * spread);
    }

    // EchoBoy Groove Swing: shifts odd-indexed taps earlier (< 0) or later (> 0)
    if (std::abs (grooveSwing) > 0.001f && (tapIndex % 2 == 1))
    {
        const double sw = static_cast<double> (juce::jlimit (-1.0f, 1.0f, grooveSwing));
        tapMs = juce::jmax (1.0, tapMs + sw * (0.14 * baseMs));
    }

    // EchoBoy Groove Feel: Rushing (< 0) vs Dragging (> 0) pocket offset up to +-35 ms across all taps
    if (std::abs (grooveFeel) > 0.001f)
    {
        const double fl = static_cast<double> (juce::jlimit (-1.0f, 1.0f, grooveFeel));
        tapMs = juce::jmax (1.0, tapMs + fl * 35.0);
    }

    // ÜberMod Random: deterministic signed per-tap micro-time jitter (zero audio-thread state jumps)
    if (tapRandom > 0.001f)
    {
        static constexpr std::array<double, kMaxTaps> kTapJitter {{
            -0.62,  0.79, -0.47,  0.91, -0.83,  0.53, -0.71,  0.66,
            -0.55,  0.86, -0.74,  0.44, -0.89,  0.61, -0.49,  0.77
        }};
        const double rnd = static_cast<double> (juce::jlimit (0.0f, 1.0f, tapRandom));
        const double jit = kTapJitter[static_cast<size_t> (juce::jlimit (0, kMaxTaps - 1, tapIndex))];
        tapMs = juce::jmax (1.0, tapMs * (1.0 + rnd * 0.14 * jit));
    }

    // "Drag" macro: compresses all active taps smoothly into a 5..40 ms short-reflection cluster
    if (dragAmount > 0.001f)
    {
        const float dAmt = juce::jlimit (0.0f, 1.0f, dragAmount);
        const double clusterMs = 5.0 + 35.0 * (static_cast<double> (tapIndex + 1) / static_cast<double> (juce::jmax (1, activeTaps)));
        const double safeTapMs = juce::jmax (1.0, tapMs);
        tapMs = std::exp (std::log (safeTapMs) * (1.0 - dAmt) + std::log (clusterMs) * dAmt);
    }

    // Zone C (#10) Supermassive Network Warp: exponential early compression + late cloud expansion
    if (netWarpAmt > 0.001f && activeTaps > 1)
    {
        const double w = static_cast<double> (juce::jlimit (0.0f, 1.0f, netWarpAmt));
        const double u = static_cast<double> (juce::jlimit (0, activeTaps - 1, tapIndex))
                       / static_cast<double> (activeTaps - 1);
        const double warpCurve = std::pow (u, 1.0 + 2.2 * w);
        const double warpedMs = juce::jmax (2.0, (0.08 + 2.6 * warpCurve) * baseMs);
        tapMs = tapMs * (1.0 - w) + warpedMs * w;
    }

    tapMs = juce::jlimit (0.0, kMaxDelaySec * 1000.0, tapMs * static_cast<double> (juce::jlimit (0.125f, 4.0f, perfTimeScale)));

    double tapSamples = (tapMs * 0.001) * sampleRate;

    if (pluginLatencyActive && pluginLatencySamples > 0 && tapSamples >= static_cast<double> (pluginLatencySamples))
        tapSamples -= static_cast<double> (pluginLatencySamples);

    return juce::jlimit (0.0f, maxDelaySamples, static_cast<float> (tapSamples));
}

void Layer2Routing::fillTapInputStereo (int tapIndex,
                                        const Layer1Clock& clock,
                                        float targetDelaySamplesL,
                                        float targetDelaySamplesR,
                                        const juce::AudioBuffer<float>& serialPrevBuf,
                                        juce::AudioBuffer<float>& destTapBuf,
                                        int numSamples,
                                        float pdcClockOffsetSamples,
                                        bool crossfadeTimeMode) noexcept
{
    if (tapIndex < 0 || tapIndex >= kNumTaps || numSamples <= 0)
        return;

    const auto idx = static_cast<size_t> (tapIndex);
    auto& smoothL = delaySmoothersL[idx];
    auto& smoothR = delaySmoothersR[idx];
    auto& serialSmoother = serialBlendSmoothers[idx];

    if (needsDelaySnap[idx])
    {
        smoothL.setCurrentAndTargetValue (targetDelaySamplesL);
        smoothR.setCurrentAndTargetValue (targetDelaySamplesR);
        fadeHeadAL[idx] = targetDelaySamplesL;
        fadeHeadAR[idx] = targetDelaySamplesR;
        fadeHeadBL[idx] = targetDelaySamplesL;
        fadeHeadBR[idx] = targetDelaySamplesR;
        fadeActive[idx] = false;
        fadePos[idx] = 0;
        needsDelaySnap[idx] = false;
    }
    else
    {
        smoothL.setTargetValue (targetDelaySamplesL);
        smoothR.setTargetValue (targetDelaySamplesR);
    }

    float* outL = destTapBuf.getWritePointer (0);
    float* outR = destTapBuf.getWritePointer (1);
    const float* prevL = (tapIndex > 0) ? serialPrevBuf.getReadPointer (0) : nullptr;
    const float* prevR = (tapIndex > 0) ? serialPrevBuf.getReadPointer (1) : nullptr;

    // Fast path: 100% Serial tap receives exclusively from previous tap; skip wasted clock ring reads!
    if (tapIndex > 0 && ! serialSmoother.isSmoothing() && serialSmoother.getCurrentValue() >= 0.9999f)
    {
        smoothL.skip (numSamples);
        smoothR.skip (numSamples);
        fadeActive[idx] = false;
        fadeHeadAL[idx] = smoothL.getCurrentValue();
        fadeHeadAR[idx] = smoothR.getCurrentValue();
        std::copy (prevL, prevL + numSamples, outL);
        std::copy (prevR, prevR + numSamples, outR);
        return;
    }

    if (crossfadeTimeMode)
    {
        // Fast path: when Fade mode is steady (not currently crossfading and target is unchanged),
        // use the vectorized block reader instead of scalar per-sample readTapSampleStereo!
        if (! fadeActive[idx]
            && std::abs (targetDelaySamplesL - fadeHeadAL[idx]) <= 1.5f
            && std::abs (targetDelaySamplesR - fadeHeadAR[idx]) <= 1.5f
            && numSamples <= kMaxInternalChunk)
        {
            const float cL = fadeHeadAL[idx] + pdcClockOffsetSamples;
            const float cR = fadeHeadAR[idx] + pdcClockOffsetSamples;
            if (! clock.hasBlockModLag())
            {
                clock.readTapBlockStereoConst (numSamples, cL, cR, outL, outR);
            }
            else
            {
                float dLBuf[kMaxInternalChunk];
                float dRBuf[kMaxInternalChunk];
                for (int s = 0; s < numSamples; ++s) { dLBuf[s] = cL; dRBuf[s] = cR; }
                clock.readTapBlockStereo (numSamples, dLBuf, dRBuf, outL, outR);
            }
            if (tapIndex == 0)
            {
                serialSmoother.skip (numSamples);
            }
            else if (! serialSmoother.isSmoothing())
            {
                const float sb = serialSmoother.getCurrentValue();
                if (sb > 0.0001f)
                {
                    const float invSb = 1.0f - sb;
                    for (int s = 0; s < numSamples; ++s)
                    {
                        outL[s] = outL[s] * invSb + prevL[s] * sb;
                        outR[s] = outR[s] * invSb + prevR[s] * sb;
                    }
                }
            }
            else
            {
                for (int s = 0; s < numSamples; ++s)
                {
                    const float sb = serialSmoother.getNextValue();
                    const float invSb = 1.0f - sb;
                    outL[s] = outL[s] * invSb + prevL[s] * sb;
                    outR[s] = outR[s] * invSb + prevR[s] * sb;
                }
            }
            smoothL.setCurrentAndTargetValue (fadeHeadAL[idx]);
            smoothR.setCurrentAndTargetValue (fadeHeadAR[idx]);
            return;
        }

        const int targetFadeSamp = juce::jlimit (
            128,
            juce::jmax (256, static_cast<int> (std::round (currentSampleRate * 0.25))),
            static_cast<int> (std::round (currentSampleRate * juce::jlimit (0.012, 0.25, static_cast<double> (currentDelaySlewMs) * 0.001))));

        // Quadrature cosine/sine phasor for click-free crossfade (eliminates per-sample std::sin/std::cos)
        float gA = 1.0f, gB = 0.0f, incC = 1.0f, incS = 0.0f;
        auto initFadePhasor = [&] () noexcept
        {
            const double lenD = static_cast<double> (juce::jmax (1, fadeLen[idx]));
            const double ang = juce::MathConstants<double>::halfPi * static_cast<double> (fadePos[idx]) / lenD;
            const double dAng = juce::MathConstants<double>::halfPi / lenD;
            gA = static_cast<float> (std::cos (ang));
            gB = static_cast<float> (std::sin (ang));
            incC = static_cast<float> (std::cos (dAng));
            incS = static_cast<float> (std::sin (dAng));
        };
        if (fadeActive[idx])
            initFadePhasor();

        for (int s = 0; s < numSamples; ++s)
        {
            if (! fadeActive[idx]
                && (std::abs (targetDelaySamplesL - fadeHeadAL[idx]) > 1.5f
                    || std::abs (targetDelaySamplesR - fadeHeadAR[idx]) > 1.5f))
            {
                fadeHeadBL[idx] = targetDelaySamplesL;
                fadeHeadBR[idx] = targetDelaySamplesR;
                fadeLen[idx] = targetFadeSamp;
                fadePos[idx] = 0;
                fadeActive[idx] = true;
                initFadePhasor();
            }

            float clockL = 0.0f;
            float clockR = 0.0f;
            if (fadeActive[idx])
            {
                float aL = 0.0f, aR = 0.0f, bL = 0.0f, bR = 0.0f;
                clock.readTapSampleStereo (s, numSamples, fadeHeadAL[idx] + pdcClockOffsetSamples, fadeHeadAR[idx] + pdcClockOffsetSamples, aL, aR);
                clock.readTapSampleStereo (s, numSamples, fadeHeadBL[idx] + pdcClockOffsetSamples, fadeHeadBR[idx] + pdcClockOffsetSamples, bL, bR);
                clockL = aL * gA + bL * gB;
                clockR = aR * gA + bR * gB;

                const float nextGA = gA * incC - gB * incS;
                const float nextGB = gB * incC + gA * incS;
                gA = juce::jmax (0.0f, nextGA);
                gB = juce::jmin (1.0f, nextGB);

                if (++fadePos[idx] >= fadeLen[idx])
                {
                    fadeHeadAL[idx] = fadeHeadBL[idx];
                    fadeHeadAR[idx] = fadeHeadBR[idx];
                    fadeActive[idx] = false;
                }
            }
            else
            {
                clock.readTapSampleStereo (s, numSamples, fadeHeadAL[idx] + pdcClockOffsetSamples, fadeHeadAR[idx] + pdcClockOffsetSamples, clockL, clockR);
            }

            if (tapIndex == 0)
            {
                outL[s] = clockL;
                outR[s] = clockR;
            }
            else
            {
                const float sb = serialSmoother.getNextValue();
                outL[s] = clockL * (1.0f - sb) + prevL[s] * sb;
                outR[s] = clockR * (1.0f - sb) + prevR[s] * sb;
            }
        }

        // Keep varispeed smoothers aligned if user flips back to Tape mode
        smoothL.setCurrentAndTargetValue (fadeActive[idx] ? fadeHeadBL[idx] : fadeHeadAL[idx]);
        smoothR.setCurrentAndTargetValue (fadeActive[idx] ? fadeHeadBR[idx] : fadeHeadAR[idx]);
        if (tapIndex == 0)
            serialSmoother.skip (numSamples);
        return;
    }

    fadeActive[idx] = false;

    if (numSamples <= kMaxInternalChunk)
    {
        if (! smoothL.isSmoothing() && ! smoothR.isSmoothing() && ! clock.hasBlockModLag())
        {
            const float cL = smoothL.getCurrentValue() + pdcClockOffsetSamples;
            const float cR = smoothR.getCurrentValue() + pdcClockOffsetSamples;
            clock.readTapBlockStereoConst (numSamples, cL, cR, outL, outR);
        }
        else
        {
            float dLBuf[kMaxInternalChunk];
            float dRBuf[kMaxInternalChunk];
            if (! smoothL.isSmoothing() && ! smoothR.isSmoothing())
            {
                const float cL = smoothL.getCurrentValue() + pdcClockOffsetSamples;
                const float cR = smoothR.getCurrentValue() + pdcClockOffsetSamples;
                for (int s = 0; s < numSamples; ++s)
                {
                    dLBuf[s] = cL;
                    dRBuf[s] = cR;
                }
            }
            else
            {
                for (int s = 0; s < numSamples; ++s)
                {
                    dLBuf[s] = smoothL.getNextValue() + pdcClockOffsetSamples;
                    dRBuf[s] = smoothR.getNextValue() + pdcClockOffsetSamples;
                }
            }
            clock.readTapBlockStereo (numSamples, dLBuf, dRBuf, outL, outR);
        }

        if (tapIndex == 0)
        {
            serialSmoother.skip (numSamples);
        }
        else if (! serialSmoother.isSmoothing())
        {
            const float sb = serialSmoother.getCurrentValue();
            if (sb >= 0.9999f)
            {
                std::copy (prevL, prevL + numSamples, outL);
                std::copy (prevR, prevR + numSamples, outR);
            }
            else if (sb > 0.0001f)
            {
                const float invSb = 1.0f - sb;
                for (int s = 0; s < numSamples; ++s)
                {
                    outL[s] = outL[s] * invSb + prevL[s] * sb;
                    outR[s] = outR[s] * invSb + prevR[s] * sb;
                }
            }
        }
        else
        {
            for (int s = 0; s < numSamples; ++s)
            {
                const float sb = serialSmoother.getNextValue();
                const float invSb = 1.0f - sb;
                outL[s] = outL[s] * invSb + prevL[s] * sb;
                outR[s] = outR[s] * invSb + prevR[s] * sb;
            }
        }

        fadeHeadAL[idx] = smoothL.getCurrentValue();
        fadeHeadAR[idx] = smoothR.getCurrentValue();
        return;
    }

    if (tapIndex == 0)
    {
        for (int s = 0; s < numSamples; ++s)
        {
            const float dL = smoothL.getNextValue() + pdcClockOffsetSamples;
            const float dR = smoothR.getNextValue() + pdcClockOffsetSamples;
            clock.readTapSampleStereo (s, numSamples, dL, dR, outL[s], outR[s]);
        }
        fadeHeadAL[idx] = smoothL.getCurrentValue();
        fadeHeadAR[idx] = smoothR.getCurrentValue();
        serialSmoother.skip (numSamples);
        return;
    }

    for (int s = 0; s < numSamples; ++s)
    {
        const float dL = smoothL.getNextValue() + pdcClockOffsetSamples;
        const float dR = smoothR.getNextValue() + pdcClockOffsetSamples;
        const float sb = serialSmoother.getNextValue();

        float clockL = 0.0f;
        float clockR = 0.0f;
        clock.readTapSampleStereo (s, numSamples, dL, dR, clockL, clockR);

        outL[s] = clockL * (1.0f - sb) + prevL[s] * sb;
        outR[s] = clockR * (1.0f - sb) + prevR[s] * sb;
    }
    fadeHeadAL[idx] = smoothL.getCurrentValue();
    fadeHeadAR[idx] = smoothR.getCurrentValue();
}

void Layer2Routing::fillTapInput (int tapIndex,
                                  const Layer1Clock& clock,
                                  float targetDelaySamples,
                                  const juce::AudioBuffer<float>& serialPrevBuf,
                                  juce::AudioBuffer<float>& destTapBuf,
                                  int numSamples,
                                  float pdcClockOffsetSamples) noexcept
{
    fillTapInputStereo (tapIndex, clock, targetDelaySamples, targetDelaySamples,
                        serialPrevBuf, destTapBuf, numSamples, pdcClockOffsetSamples, false);
}

float Layer2Routing::getEffectiveDelayMs (int tapIndex, double sampleRate) const noexcept
{
    if (tapIndex < 0 || tapIndex >= kNumTaps || sampleRate <= 0.0)
        return 0.0f;

    return static_cast<float> ((delaySmoothersL[static_cast<size_t> (tapIndex)].getTargetValue() / sampleRate) * 1000.0);
}

float Layer2Routing::getCurrentDelaySamples (int tapIndex) const noexcept
{
    if (tapIndex < 0 || tapIndex >= kNumTaps)
        return 0.0f;
    return delaySmoothersL[static_cast<size_t> (tapIndex)].getCurrentValue();
}

void Layer2Routing::advanceMutedTap (int tapIndex, float targetDelaySamplesL, float targetDelaySamplesR, int numSamples) noexcept
{
    if (tapIndex < 0 || tapIndex >= kNumTaps || numSamples <= 0)
        return;
    const auto idx = static_cast<size_t> (tapIndex);
    auto& smoothL = delaySmoothersL[idx];
    auto& smoothR = delaySmoothersR[idx];
    if (needsDelaySnap[idx])
    {
        smoothL.setCurrentAndTargetValue (targetDelaySamplesL);
        smoothR.setCurrentAndTargetValue (targetDelaySamplesR);
        fadeHeadAL[idx] = targetDelaySamplesL;
        fadeHeadAR[idx] = targetDelaySamplesR;
        fadeActive[idx] = false;
        needsDelaySnap[idx] = false;
    }
    else
    {
        smoothL.setTargetValue (targetDelaySamplesL);
        smoothR.setTargetValue (targetDelaySamplesR);
        smoothL.skip (numSamples);
        smoothR.skip (numSamples);
        fadeHeadAL[idx] = smoothL.getCurrentValue();
        fadeHeadAR[idx] = smoothR.getCurrentValue();
        fadeActive[idx] = false;
    }
    serialBlendSmoothers[idx].skip (numSamples);
}

//==============================================================================
// Layer3TapStrip
//==============================================================================
int Layer3TapStrip::computeScaleDegreeSemitones (int scaleMode, int /*scaleRoot*/, int degree) noexcept
{
    if (scaleMode <= 0 || degree == 0)
        return 0;

    static constexpr int kMajor[7]    = { 0, 2, 4, 5, 7, 9, 11 };
    static constexpr int kMinor[7]    = { 0, 2, 3, 5, 7, 8, 10 };
    static constexpr int kDorian[7]   = { 0, 2, 3, 5, 7, 9, 10 };
    static constexpr int kPhrygian[7] = { 0, 1, 3, 5, 7, 8, 10 };
    static constexpr int kLydian[7]   = { 0, 2, 4, 6, 7, 9, 11 };
    static constexpr int kMixo[7]     = { 0, 2, 4, 5, 7, 9, 10 };
    static constexpr int kPentaMaj[5] = { 0, 2, 4, 7, 9 };
    static constexpr int kPentaMin[5] = { 0, 3, 5, 7, 10 };

    const int* table = kMajor;
    int len = 7;
    switch (scaleMode)
    {
        case 1: table = kMajor;    len = 7; break;
        case 2: table = kMinor;    len = 7; break;
        case 3: table = kDorian;   len = 7; break;
        case 4: table = kPhrygian; len = 7; break;
        case 5: table = kLydian;   len = 7; break;
        case 6: table = kMixo;     len = 7; break;
        case 7: table = kPentaMaj; len = 5; break;
        case 8: table = kPentaMin; len = 5; break;
        default: return 0;
    }

    const int d = juce::jlimit (-14, 14, degree);
    const int oct = (d >= 0) ? (d / len) : ((d - len + 1) / len);
    const int rem = d - oct * len;
    return juce::jlimit (-24, 24, oct * 12 + table[rem]);
}

int Layer3TapStrip::quantizeSemitoneToScale (int semitone, int scaleMode, int scaleRoot) noexcept
{
    if (scaleMode <= 0 || semitone == 0)
        return semitone;

    const int rootPc = ((scaleRoot % 12) + 12) % 12;
    const int absNote = rootPc + semitone;
    int bestNote = absNote;
    int bestDist = 999;

    for (int deg = -14; deg <= 14; ++deg)
    {
        const int cand = rootPc + computeScaleDegreeSemitones (scaleMode, scaleRoot, deg);
        const int dist = std::abs (cand - absNote);
        if (dist < bestDist)
        {
            bestDist = dist;
            bestNote = cand;
        }
    }
    return juce::jlimit (-24, 24, bestNote - rootPc);
}

void Layer3TapStrip::prepare (double sr, int maxBlock)
{
    sampleRate = sr > 0.0 ? sr : 44100.0;
    const int safeMaxBlock = juce::jmax (64, maxBlock);

    juce::dsp::ProcessSpec spec { sampleRate, static_cast<juce::uint32> (safeMaxBlock), 2 };
    xoverFilter.prepare (spec);
    xoverFilter.setType (juce::dsp::LinkwitzRileyFilterType::lowpass);
    xoverFilter.setCutoffFrequency (350.0f);
    lastXoverBand = 0;
    cachedXoverFreqHz = 350.0f;
    lastChanMode = 0;
    loCutFilter.prepare (sampleRate);
    hiCutFilter.prepare (sampleRate);
    synthFilter2.prepare (sampleRate);
    pitchAaFilter.prepare (sampleRate);
    cachedPitchAaCutHz = -1.0f;

    drySlotBuffer.setSize (2, safeMaxBlock, false, true, false);
    grainWindowSamples = juce::jmax (512, static_cast<int> (std::round (sampleRate * (2048.0 / 48000.0))));
    grainBufLen = nextPowerOfTwo (grainWindowSamples * 4);
    grainBufMask = grainBufLen - 1;
    xingFadeLen = juce::jmax (64, static_cast<int> (std::round (sampleRate * 0.006)));
    haasBufLen = juce::jmax (2048, static_cast<int> (std::ceil (sampleRate * 0.025)));
    grainBuffer.setSize (2, grainBufLen, false, true, false);
    haasBuffer.setSize (1, haasBufLen, false, true, false);
    grainWritePos = 0;
    haasWritePos = 0;

    // Prime-length stereo all-pass stages for Tera-style transient dispersion
    constexpr std::array<int, kNumAllpassStages> kBasePrimeLens { 113, 197, 337, 541 };
    const double srScale = juce::jlimit (0.5, 4.0, sampleRate / 48000.0);
    int totalApSamples = 0;
    for (size_t st = 0; st < kNumAllpassStages; ++st)
    {
        apStageOffset[st] = totalApSamples;
        apStageLen[st] = juce::jmax (16, static_cast<int> (std::round (static_cast<double> (kBasePrimeLens[st]) * srScale)));
        apWriteIdx[st] = 0;
        totalApSamples += apStageLen[st];
    }
    allpassBuffer.setSize (2, juce::jmax (64, totalApSamples), false, true, false);
    const size_t dryBytes   = static_cast<size_t> (drySlotBuffer.getNumChannels() * drySlotBuffer.getNumSamples()) * sizeof (float);
    const size_t grainBytes = static_cast<size_t> (grainBuffer.getNumChannels() * grainBuffer.getNumSamples()) * sizeof (float);
    const size_t apBytes    = static_cast<size_t> (allpassBuffer.getNumChannels() * allpassBuffer.getNumSamples()) * sizeof (float);
    const size_t haasBytes  = static_cast<size_t> (haasBuffer.getNumChannels() * haasBuffer.getNumSamples()) * sizeof (float);
    cachedBufferBytes.store (dryBytes + grainBytes + apBytes + haasBytes + sizeof (Layer3TapStrip), std::memory_order_release);

    smoothGain.reset (sampleRate, 0.02);
    smoothPan.reset (sampleRate, 0.02);
    slotWetMix.reset (sampleRate, 0.015);
    slotWetMix.setCurrentAndTargetValue (slot.hasInstance() ? 1.0f : 0.0f);

    cachedTrSlowRel   = static_cast<float> (std::exp (-1.0 / (0.045 * sampleRate)));
    cachedTrGateDecay = static_cast<float> (std::exp (-1.0 / (0.32 * sampleRate)));
    cachedTapFastAtt  = static_cast<float> (std::exp (-1.0 / (0.000128 * sampleRate)));
    cachedTapFastRel  = static_cast<float> (std::exp (-1.0 / (0.0260 * sampleRate)));
    cachedAttackAmt   = -1.0f;
    cachedAttackRiseCoeff = 1.0f;
    cachedEnvBlockLen = 0;

    reset();
    slot.prepare (sampleRate, safeMaxBlock);
}

void Layer3TapStrip::reset()
{
    xoverFilter.reset();
    lastXoverBand = 0;
    cachedXoverFreqHz = -1.0f;
    lastChanMode = 0;
    loCutFilter.reset();
    hiCutFilter.reset();
    synthFilter2.reset();
    pitchAaFilter.reset();
    cachedPitchAaCutHz = -1.0f;
    lastPlayheadPitchMode = -1;
    smoothDelayAL = smoothDelayBL = static_cast<double> (grainWindowSamples);
    smoothDelayAR = smoothDelayBR = static_cast<double> (grainWindowSamples);
    psolaPeriodL = juce::jmax (64.0, sampleRate / 220.0);
    psolaPeriodR = psolaPeriodL;
    // Stagger WSOLA/PSOLA search phases across taps so 16 taps never fire correlation searches on the same block.
    psolaAnalyzeCounter = 32 * (tapIndex & 15);
    drySlotBuffer.clear();
    if (grainDirty)
        grainNeedsClearOnRead = true;
    grainDirty = false;
    grainValidSamples = 0;
    if (apDirty)
    {
        allpassBuffer.clear();
        apDirty = false;
    }
    if (haasDirty)
    {
        haasBuffer.clear();
        haasDirty = false;
    }
    haasWritePos = 0;
    grainWritePos = 0;
    grainPhaseL = 0.0;
    grainPhaseR = 0.0;
    xingDelayL = static_cast<double> (grainWindowSamples / 2);
    xingDelayR = static_cast<double> (grainWindowSamples / 2);
    xingOldDelayL = xingDelayL;
    xingOldDelayR = xingDelayR;
    xingFadePosL = xingFadeLen;
    xingFadePosR = xingFadeLen;
    transRevSlowEnv = 0.0f;
    transRevGate = 0.0f;
    apWriteIdx = { 0, 0, 0, 0 };
    tapFastEnv = 0.0f;
    tapModPhase = 0.0;
    tapModShVal = 0.0f;
    tapModRng = 0x51a7c3d1u;
    tapAttackGain = 1.0f;
    envFollowState = 0.0f;
    silentSamples = 0;
    needsSnap = true;
    cachedFltMode = -1;
    cachedLoCutHz = -1.0f;
    cachedHiCutHz = -1.0f;
    cachedLoQ = -1.0f;
    cachedHiQ = -1.0f;
    cachedLoActive = false;
    cachedHiActive = false;
    sleeping.store (false, std::memory_order_release);
    outputPeakLinear.store (0.0f, std::memory_order_release);
    envelopeLevel.store (0.0f, std::memory_order_relaxed);
}

float Layer3TapStrip::computeRms (const juce::AudioBuffer<float>& buf, int numSamples) noexcept
{
    if (numSamples <= 0 || buf.getNumChannels() <= 0)
        return 0.0f;

    float sumSq = 0.0f;
    const int chCount = juce::jmin (2, buf.getNumChannels());
    for (int ch = 0; ch < chCount; ++ch)
    {
        const float* data = buf.getReadPointer (ch);
        for (int i = 0; i < numSamples; ++i)
            sumSq += data[i] * data[i];
    }
    if (! std::isfinite (sumSq))
    {
        double safeSum = 0.0;
        for (int ch = 0; ch < chCount; ++ch)
        {
            const float* data = buf.getReadPointer (ch);
            for (int i = 0; i < numSamples; ++i)
            {
                const float v = Layer4Safety::sanitizeSample (data[i]);
                safeSum += static_cast<double> (v) * static_cast<double> (v);
            }
        }
        return static_cast<float> (std::sqrt (safeSum / static_cast<double> (numSamples * chCount)));
    }

    return std::sqrt (sumSq / static_cast<float> (numSamples * chCount));
}

void Layer3TapStrip::processPlayheadPitchAndReverse (juce::AudioBuffer<float>& buf,
                                                     int numSamples,
                                                     bool reverse,
                                                     int pitchSemitones,
                                                     float detuneCents,
                                                     bool transientReverse,
                                                     int playheadPitchMode,
                                                     bool keepPitchEngineActive) noexcept
{
    if (grainBuffer.getNumSamples() < grainBufLen || grainBufLen <= 8)
        return;

    float* gL = grainBuffer.getWritePointer (0);
    float* gR = grainBuffer.getWritePointer (1);
    float* ioL = buf.getWritePointer (0);
    float* ioR = buf.getWritePointer (1);

    const float safeDetune = juce::jlimit (-100.0f, 100.0f, std::isfinite (detuneCents) ? detuneCents : 0.0f);
    const bool hasDetune = std::abs (safeDetune) > 0.05f;

    // Always keep the circular grain buffer warm so enabling Reverse/Pitch/Detune is click-free
    if (! reverse && ! transientReverse && pitchSemitones == 0 && ! hasDetune && ! keepPitchEngineActive)
    {
        const int wp = grainWritePos;
        const int first = juce::jmin (numSamples, grainBufLen - wp);
        std::copy (ioL, ioL + first, gL + wp);
        std::copy (ioR, ioR + first, gR + wp);
        const int rem = numSamples - first;
        if (rem > 0)
        {
            std::copy (ioL + first, ioL + numSamples, gL);
            std::copy (ioR + first, ioR + numSamples, gR);
        }
        grainWritePos = (wp + numSamples) & grainBufMask;
        grainDirty = true;
        grainValidSamples = juce::jmin (grainBufLen, grainValidSamples + numSamples);
        if (grainValidSamples >= grainBufLen)
            grainNeedsClearOnRead = false;
        transRevGate = 0.0f;
        lastPlayheadPitchMode = -1;
        return;
    }

    if (grainNeedsClearOnRead)
    {
        if (grainValidSamples <= 0)
        {
            grainBuffer.clear();
        }
        else if (grainValidSamples < grainBufLen)
        {
            const int unreadCount = grainBufLen - grainValidSamples;
            const int first = juce::jmin (unreadCount, grainBufLen - grainWritePos);
            std::memset (gL + grainWritePos, 0, static_cast<size_t> (first) * sizeof (float));
            std::memset (gR + grainWritePos, 0, static_cast<size_t> (first) * sizeof (float));
            const int rem = unreadCount - first;
            if (rem > 0)
            {
                std::memset (gL, 0, static_cast<size_t> (rem) * sizeof (float));
                std::memset (gR, 0, static_cast<size_t> (rem) * sizeof (float));
            }
        }
        grainNeedsClearOnRead = false;
    }
    grainDirty = true;
    grainValidSamples = juce::jmin (grainBufLen, grainValidSamples + numSamples);

    const double baseSemi = static_cast<double> (juce::jlimit (-24, 24, pitchSemitones));
    const double ratioL = std::pow (2.0, (baseSemi + static_cast<double> (safeDetune) * 0.01) / 12.0);
    const double ratioR = std::pow (2.0, (baseSemi - static_cast<double> (safeDetune) * 0.01) / 12.0);
    const double maxUpRatio = juce::jmax (ratioL, ratioR);
    const double invWin = 1.0 / static_cast<double> (grainWindowSamples);

    const float trSlowRel = cachedTrSlowRel;
    const float trGateDecay = cachedTrGateDecay;

    // Pre-shift anti-aliasing low-pass when shifting upward (> 1.05x) to prevent Nyquist foldback
    const bool needPreAa = (maxUpRatio > 1.05) && (sampleRate > 0.0);
    if (needPreAa)
    {
        const float targetCut = juce::jlimit (1200.0f,
                                              static_cast<float> (sampleRate * 0.44),
                                              static_cast<float> ((sampleRate * 0.43) / maxUpRatio));
        if (std::abs (targetCut - cachedPitchAaCutHz) > 25.0f)
        {
            pitchAaFilter.setParams (targetCut, 0.70710678f);
            cachedPitchAaCutHz = targetCut;
        }
    }
    else if (cachedPitchAaCutHz > 0.0f)
    {
        pitchAaFilter.reset();
        cachedPitchAaCutHz = -1.0f;
    }

    const int bufLen = grainBufLen;
    const int bufMask = grainBufMask;
    const double maxSafeDelay = static_cast<double> (bufLen - 5);
    // 4-point cubic Lagrange ring readers with zero-branch power-of-2 bitmasking
    auto readGrainInterp = [bufMask, maxSafeDelay] (const float* ring, int writePos, double delaySamp) noexcept -> float
    {
        const double clamped = juce::jlimit (2.0, maxSafeDelay, delaySamp);
        const int dInt = static_cast<int> (clamped);
        const float f = 1.0f - static_cast<float> (clamped - static_cast<double> (dInt));

        const int i0  = (writePos - dInt - 1) & bufMask;
        const int im1 = (i0 - 1) & bufMask;
        const int i1  = (i0 + 1) & bufMask;
        const int i2  = (i0 + 2) & bufMask;

        const float xm1 = ring[im1];
        const float x0  = ring[i0];
        const float x1  = ring[i1];
        const float x2  = ring[i2];
        const float c1 = x1 - (1.0f / 3.0f) * xm1 - 0.5f * x0 - (1.0f / 6.0f) * x2;
        const float c2 = 0.5f * (xm1 + x1) - x0;
        const float c3 = (1.0f / 6.0f) * (x2 - xm1) + 0.5f * (x0 - x1);
        return ((c3 * f + c2) * f + c1) * f + x0;
    };

    auto readGrainCubicStereo = [bufMask, maxSafeDelay] (const float* rL, const float* rR, int writePos, double delaySamp,
                                                         float& outL, float& outR) noexcept
    {
        const double clamped = juce::jlimit (2.0, maxSafeDelay, delaySamp);
        const int dInt = static_cast<int> (clamped);
        const float f = 1.0f - static_cast<float> (clamped - static_cast<double> (dInt));
        const int i0 = (writePos - dInt - 1) & bufMask;

        const float f2 = f * f;
        const float f3 = f2 * f;
        const float wm1 = (-1.0f / 3.0f) * f + 0.5f * f2 - (1.0f / 6.0f) * f3;
        const float w0  = 1.0f - 0.5f * f - f2 + 0.5f * f3;
        const float w1  = f + 0.5f * f2 - 0.5f * f3;
        const float w2  = (-1.0f / 6.0f) * f + (1.0f / 6.0f) * f3;

        if (i0 >= 1 && i0 + 2 <= bufMask)
        {
            const float* pL = rL + (i0 - 1);
            const float* pR = rR + (i0 - 1);
           #if MEGADELAY_NEON
            const float32x4_t vW = { wm1, w0, w1, w2 };
            outL = vaddvq_f32 (vmulq_f32 (vld1q_f32 (pL), vW));
            outR = vaddvq_f32 (vmulq_f32 (vld1q_f32 (pR), vW));
           #elif MEGADELAY_SSE2
            const __m128 vW = _mm_setr_ps (wm1, w0, w1, w2);
            __m128 sL = _mm_mul_ps (_mm_loadu_ps (pL), vW);
            __m128 sR = _mm_mul_ps (_mm_loadu_ps (pR), vW);
            sL = _mm_add_ps (sL, _mm_movehl_ps (sL, sL));
            sL = _mm_add_ss (sL, _mm_shuffle_ps (sL, sL, 1));
            sR = _mm_add_ps (sR, _mm_movehl_ps (sR, sR));
            sR = _mm_add_ss (sR, _mm_shuffle_ps (sR, sR, 1));
            outL = _mm_cvtss_f32 (sL);
            outR = _mm_cvtss_f32 (sR);
           #else
            outL = pL[0] * wm1 + pL[1] * w0 + pL[2] * w1 + pL[3] * w2;
            outR = pR[0] * wm1 + pR[1] * w0 + pR[2] * w1 + pR[3] * w2;
           #endif
            return;
        }
        const int im1 = (i0 - 1) & bufMask;
        const int i1  = (i0 + 1) & bufMask;
        const int i2  = (i0 + 2) & bufMask;
        outL = rL[im1] * wm1 + rL[i0] * w0 + rL[i1] * w1 + rL[i2] * w2;
        outR = rR[im1] * wm1 + rR[i0] * w0 + rR[i1] * w1 + rR[i2] * w2;
    };

    // Fast bounded SIMD AMDF pitch-period estimator for PSOLA mode (zero allocations)
    auto estimatePitchPeriod = [bufLen, bufMask, sr = sampleRate] (const float* ring, int writePos, double prevPeriod) noexcept -> double
    {
        const int minLag = juce::jmax (24, static_cast<int> (std::round (sr / 850.0)));
        const int maxLag = juce::jmin (bufLen / 3, juce::jmax (minLag + 16, static_cast<int> (std::round (sr / 65.0))));
        alignas (16) float ref[48];
        float energy = 0.0f;
        for (int k = 0; k < 48; ++k)
        {
            const float v = ring[(writePos - (k << 1)) & bufMask];
            ref[k] = v;
            energy += std::abs (v);
        }
        if (energy < 0.5e-3f)
            return prevPeriod;

        auto evalSad48 = [&] (int lag) noexcept -> float
        {
            const int endIdx = (writePos - lag) & bufMask;
            if (endIdx >= 94)
            {
               #if MEGADELAY_NEON
                float32x4_t acc = vdupq_n_f32 (0.0f);
                for (int k = 0; k < 48; k += 4)
                {
                    const int o = endIdx - (k << 1);
                    const float32x4_t c = { ring[o], ring[o - 2], ring[o - 4], ring[o - 6] };
                    acc = vaddq_f32 (acc, vabdq_f32 (c, vld1q_f32 (ref + k)));
                }
                return vaddvq_f32 (acc);
               #elif MEGADELAY_SSE2
                const __m128 signMask = _mm_set1_ps (-0.0f);
                __m128 acc = _mm_setzero_ps();
                for (int k = 0; k < 48; k += 4)
                {
                    const int o = endIdx - (k << 1);
                    const __m128 c = _mm_setr_ps (ring[o], ring[o - 2], ring[o - 4], ring[o - 6]);
                    acc = _mm_add_ps (acc, _mm_andnot_ps (signMask, _mm_sub_ps (c, _mm_load_ps (ref + k))));
                }
                const __m128 s1 = _mm_add_ps (acc, _mm_movehl_ps (acc, acc));
                return _mm_cvtss_f32 (_mm_add_ss (s1, _mm_shuffle_ps (s1, s1, 1)));
               #endif
            }
            float diff = 0.0f;
            for (int k = 0; k < 48; ++k)
                diff += std::abs (ref[k] - ring[(writePos - (k << 1) - lag) & bufMask]);
            return diff;
        };

        int bestLag = static_cast<int> (std::round (juce::jlimit (static_cast<double> (minLag), static_cast<double> (maxLag), prevPeriod)));
        float bestDiff = 1.0e9f;
        for (int lag = minLag; lag <= maxLag; lag += 4)
        {
            const float diff = evalSad48 (lag);
            if (diff < bestDiff)
            {
                bestDiff = diff;
                bestLag = lag;
            }
        }
        // Refine +/- 3 samples around coarse minimum
        for (int lag = juce::jmax (minLag, bestLag - 3); lag <= juce::jmin (maxLag, bestLag + 3); ++lag)
        {
            const float diff = evalSad48 (lag);
            if (diff < bestDiff)
            {
                bestDiff = diff;
                bestLag = lag;
            }
        }
        return static_cast<double> (bestLag);
    };

    // Hoist Smooth WSOLA block-invariant geometry outside the per-sample loop
    const double smoothWin = static_cast<double> (juce::jmax (384, static_cast<int> (std::round (sampleRate * (1280.0 / 48000.0)))));
    const double invSmoothWin = 1.0 / smoothWin;
    const double smoothSearchRad = juce::jmax (192.0, sampleRate * (720.0 / 48000.0));
    const double smoothMinD = 48.0;
    const double smoothMaxD = static_cast<double> (bufLen) - 96.0 - 32.0;

    // Dedicated hoisted branch-free fast loop for Default dual-Hann granular pitch/reverse (mode == 0, !transientReverse)
    const double signedBaseL = reverse ? -ratioL : ratioL;
    const double signedBaseR = reverse ? -ratioR : ratioR;
    if (playheadPitchMode == 0 && ! transientReverse)
    {
        const double incL = (1.0 - signedBaseL) * invWin;
        const double incR = (1.0 - signedBaseR) * invWin;
        const double winD = static_cast<double> (grainWindowSamples);
        const bool stereoLinked = (! hasDetune && std::abs (incR - incL) < 1.0e-12 && std::abs (grainPhaseR - grainPhaseL) < 1.0e-9);
        double phL = grainPhaseL;
        double phR = stereoLinked ? phL : grainPhaseR;
        int wp = grainWritePos;
        int chunkOff = 0;
        float aaChunkL[kMaxInternalChunk];
        float aaChunkR[kMaxInternalChunk];
        while (chunkOff < numSamples)
        {
            const int chunkN = juce::jmin (kMaxInternalChunk, numSamples - chunkOff);
            const float* srcL = ioL + chunkOff;
            const float* srcR = ioR + chunkOff;
            if (needPreAa)
            {
                std::copy (srcL, srcL + chunkN, aaChunkL);
                std::copy (srcR, srcR + chunkN, aaChunkR);
                pitchAaFilter.processLowpass (aaChunkL, aaChunkR, chunkN, true);
                srcL = aaChunkL;
                srcR = aaChunkR;
            }
            float* dstL = ioL + chunkOff;
            float* dstR = ioR + chunkOff;
            if (stereoLinked)
            {
                for (int k = 0; k < chunkN; ++k)
                {
                    gL[wp] = srcL[k];
                    gR[wp] = srcR[k];
                    phL += incL;
                    if (phL >= 1.0) phL -= 1.0;
                    else if (phL < 0.0) phL += 1.0;
                    if (phL >= 1.0 || phL < 0.0) phL -= std::floor (phL);
                    const double pB = (phL >= 0.5) ? (phL - 0.5) : (phL + 0.5);
                    const float wA = fastHannSq01 (phL);
                    const float wB = 1.0f - wA;
                    float aL, aR, bL, bR;
                    readGrainCubicStereo (gL, gR, wp, 32.0 + phL * winD, aL, aR);
                    readGrainCubicStereo (gL, gR, wp, 32.0 + pB * winD, bL, bR);
                    dstL[k] = aL * wA + bL * wB;
                    dstR[k] = aR * wA + bR * wB;
                    wp = (wp + 1) & bufMask;
                }
            }
            else
            {
                for (int k = 0; k < chunkN; ++k)
                {
                    gL[wp] = srcL[k];
                    gR[wp] = srcR[k];
                    phL += incL;
                    if (phL >= 1.0) phL -= 1.0;
                    else if (phL < 0.0) phL += 1.0;
                    if (phL >= 1.0 || phL < 0.0) phL -= std::floor (phL);
                    phR += incR;
                    if (phR >= 1.0) phR -= 1.0;
                    else if (phR < 0.0) phR += 1.0;
                    if (phR >= 1.0 || phR < 0.0) phR -= std::floor (phR);
                    const double pBL = (phL >= 0.5) ? (phL - 0.5) : (phL + 0.5);
                    const float wAL = fastHannSq01 (phL);
                    const float wBL = 1.0f - wAL;
                    dstL[k] = readGrainInterp (gL, wp, 32.0 + phL * winD) * wAL
                            + readGrainInterp (gL, wp, 32.0 + pBL * winD) * wBL;
                    const double pBR = (phR >= 0.5) ? (phR - 0.5) : (phR + 0.5);
                    const float wAR = fastHannSq01 (phR);
                    const float wBR = 1.0f - wAR;
                    dstR[k] = readGrainInterp (gR, wp, 32.0 + phR * winD) * wAR
                            + readGrainInterp (gR, wp, 32.0 + pBR * winD) * wBR;
                    wp = (wp + 1) & bufMask;
                }
            }
            chunkOff += chunkN;
        }
        grainWritePos = wp;
        grainPhaseL = phL;
        grainPhaseR = stereoLinked ? phL : phR;
        lastPlayheadPitchMode = 0;
        return;
    }

    // Dedicated hoisted branch-free Smooth WSOLA fast loop (playheadPitchMode == 3, !transientReverse; handles both stereo-linked AND detuned with SIMD SAD!)
    if (playheadPitchMode == 3 && ! transientReverse)
    {
        auto findMatchFastCh = [bufLen, bufMask, smoothMinD, smoothMaxD] (const float* ring, int wp, double refD, double baseTarget, double matchLo, double matchHi) noexcept -> double
        {
            if (matchLo >= matchHi)
                return juce::jlimit (smoothMinD, smoothMaxD, baseTarget);
            const int loI = static_cast<int> (std::ceil (matchLo));
            const int hiI = static_cast<int> (std::floor (matchHi));
            const int refInt = juce::jlimit (0, bufLen - 72, static_cast<int> (refD));
            float refProbe[16];
            for (int j = 0; j < 16; ++j)
                refProbe[j] = ring[(wp - (refInt + (j << 2))) & bufMask];

            auto evalCand = [ring, bufMask, wp, &refProbe] (int cand) noexcept -> float
            {
                const int newestIdx = (wp - cand) & bufMask;
                if (newestIdx >= 60)
                {
                   #if MEGADELAY_NEON
                    float32x4_t vErr = vdupq_n_f32 (0.0f);
                    for (int j = 0; j < 16; j += 4)
                    {
                        const int base = newestIdx - (j << 2);
                        const float32x4_t vc = { ring[base], ring[base - 4], ring[base - 8], ring[base - 12] };
                        const float32x4_t vr = vld1q_f32 (refProbe + j);
                        vErr = vaddq_f32 (vErr, vabdq_f32 (vc, vr));
                    }
                    return vaddvq_f32 (vErr);
                   #elif MEGADELAY_SSE2
                    __m128 vErr = _mm_setzero_ps();
                    const __m128 vSignMask = _mm_set1_ps (-0.0f);
                    for (int j = 0; j < 16; j += 4)
                    {
                        const int base = newestIdx - (j << 2);
                        const __m128 vc = _mm_setr_ps (ring[base], ring[base - 4], ring[base - 8], ring[base - 12]);
                        const __m128 vr = _mm_loadu_ps (refProbe + j);
                        vErr = _mm_add_ps (vErr, _mm_andnot_ps (vSignMask, _mm_sub_ps (vc, vr)));
                    }
                    __m128 s2 = _mm_add_ps (vErr, _mm_movehl_ps (vErr, vErr));
                    s2 = _mm_add_ss (s2, _mm_shuffle_ps (s2, s2, 1));
                    return _mm_cvtss_f32 (s2);
                   #else
                    float e = 0.0f;
                    for (int j = 0; j < 16; ++j)
                        e += std::abs (ring[newestIdx - (j << 2)] - refProbe[j]);
                    return e;
                   #endif
                }
                float e = 0.0f;
                for (int j = 0; j < 16; ++j)
                    e += std::abs (ring[(wp - (cand + (j << 2))) & bufMask] - refProbe[j]);
                return e;
            };

            int bestI = juce::jlimit (loI, juce::jmax (loI, hiI), static_cast<int> (baseTarget));
            float bestE = 1.0e18f;
            for (int cand = loI; cand <= hiI; cand += 8)
            {
                const float e = evalCand (cand);
                if (e < bestE) { bestE = e; bestI = cand; }
            }
            const int rLo = juce::jmax (loI, bestI - 6);
            const int rHi = juce::jmin (hiI, bestI + 6);
            for (int cand = rLo; cand <= rHi; ++cand)
            {
                const float e = evalCand (cand);
                if (e < bestE) { bestE = e; bestI = cand; }
            }
            return static_cast<double> (bestI);
        };

        const double stepL = 1.0 - signedBaseL;
        const double spanL = std::abs (stepL) * smoothWin;
        const double loBaseL = smoothMinD + (stepL < 0.0 ? spanL : 0.0);
        const double hiBaseL = juce::jmax (loBaseL, smoothMaxD - (stepL > 0.0 ? spanL : 0.0));
        const double baseTargetL = (stepL > 0.0)
                                       ? juce::jlimit (loBaseL, hiBaseL, smoothMinD + smoothSearchRad + 64.0)
                                       : juce::jlimit (loBaseL, hiBaseL, smoothMinD + spanL + smoothSearchRad + 64.0);
        const double matchLoL = juce::jmax (loBaseL, baseTargetL - smoothSearchRad);
        const double matchHiL = juce::jmin (hiBaseL, baseTargetL + smoothSearchRad);

        const bool stereoLinked = (! hasDetune && std::abs (signedBaseR - signedBaseL) < 1.0e-9);
        const double stepR = 1.0 - signedBaseR;
        const double spanR = std::abs (stepR) * smoothWin;
        const double loBaseR = smoothMinD + (stepR < 0.0 ? spanR : 0.0);
        const double hiBaseR = juce::jmax (loBaseR, smoothMaxD - (stepR > 0.0 ? spanR : 0.0));
        const double baseTargetR = (stepR > 0.0)
                                       ? juce::jlimit (loBaseR, hiBaseR, smoothMinD + smoothSearchRad + 64.0)
                                       : juce::jlimit (loBaseR, hiBaseR, smoothMinD + spanR + smoothSearchRad + 64.0);
        const double matchLoR = juce::jmax (loBaseR, baseTargetR - smoothSearchRad);
        const double matchHiR = juce::jmin (hiBaseR, baseTargetR + smoothSearchRad);

        double curPhaseL = grainPhaseL;
        double curPhaseR = stereoLinked ? curPhaseL : grainPhaseR;
        double dAL = smoothDelayAL, dBL = smoothDelayBL;
        double dAR = smoothDelayAR, dBR = smoothDelayBR;
        if (lastPlayheadPitchMode != 3 || dAL < smoothMinD || dAL > smoothMaxD || dBL < smoothMinD || dBL > smoothMaxD)
        {
            if (lastPlayheadPitchMode != 3)
            {
                curPhaseL = static_cast<double> (tapIndex & 15) * (1.0 / 16.0);
                curPhaseR = curPhaseL;
            }
            dAL = baseTargetL; dBL = baseTargetL;
        }
        if (! stereoLinked && (lastPlayheadPitchMode != 3 || dAR < smoothMinD || dAR > smoothMaxD || dBR < smoothMinD || dBR > smoothMaxD))
        {
            dAR = baseTargetR; dBR = baseTargetR;
        }

        int wp = grainWritePos;
        int chunkOff = 0;
        float aaChunkL[kMaxInternalChunk];
        float aaChunkR[kMaxInternalChunk];
        while (chunkOff < numSamples)
        {
            const int chunkN = juce::jmin (kMaxInternalChunk, numSamples - chunkOff);
            const float* srcL = ioL + chunkOff;
            const float* srcR = ioR + chunkOff;
            if (needPreAa)
            {
                std::copy (srcL, srcL + chunkN, aaChunkL);
                std::copy (srcR, srcR + chunkN, aaChunkR);
                pitchAaFilter.processLowpass (aaChunkL, aaChunkR, chunkN, true);
                srcL = aaChunkL;
                srcR = aaChunkR;
            }
            float* dstL = ioL + chunkOff;
            float* dstR = ioR + chunkOff;
            if (stereoLinked)
            {
                for (int k = 0; k < chunkN; ++k)
                {
                    gL[wp] = srcL[k];
                    gR[wp] = srcR[k];

                    const double prevP = curPhaseL;
                    curPhaseL += invSmoothWin;
                    const bool wrapA = (curPhaseL >= 1.0);
                    if (wrapA) curPhaseL -= 1.0;
                    const bool wrapB = (prevP < 0.5 && curPhaseL >= 0.5);

                    dAL = juce::jlimit (smoothMinD, smoothMaxD, dAL + stepL);
                    dBL = juce::jlimit (smoothMinD, smoothMaxD, dBL + stepL);
                    if (wrapA) dAL = findMatchFastCh (gL, wp, dBL, baseTargetL, matchLoL, matchHiL);
                    if (wrapB) dBL = findMatchFastCh (gL, wp, dAL, baseTargetL, matchLoL, matchHiL);

                    const float wA = fastHannSq01 (curPhaseL);
                    const float wB = 1.0f - wA;
                    float aL, aR, bL, bR;
                    readGrainCubicStereo (gL, gR, wp, dAL, aL, aR);
                    readGrainCubicStereo (gL, gR, wp, dBL, bL, bR);
                    dstL[k] = aL * wA + bL * wB;
                    dstR[k] = aR * wA + bR * wB;
                    wp = (wp + 1) & bufMask;
                }
            }
            else
            {
                for (int k = 0; k < chunkN; ++k)
                {
                    gL[wp] = srcL[k];
                    gR[wp] = srcR[k];

                    const double prevL = curPhaseL;
                    curPhaseL += invSmoothWin;
                    const bool wrapAL = (curPhaseL >= 1.0);
                    if (wrapAL) curPhaseL -= 1.0;
                    const bool wrapBL = (prevL < 0.5 && curPhaseL >= 0.5);
                    dAL = juce::jlimit (smoothMinD, smoothMaxD, dAL + stepL);
                    dBL = juce::jlimit (smoothMinD, smoothMaxD, dBL + stepL);
                    if (wrapAL) dAL = findMatchFastCh (gL, wp, dBL, baseTargetL, matchLoL, matchHiL);
                    if (wrapBL) dBL = findMatchFastCh (gL, wp, dAL, baseTargetL, matchLoL, matchHiL);
                    const float wAL = fastHannSq01 (curPhaseL);
                    const float wBL = 1.0f - wAL;
                    dstL[k] = readGrainInterp (gL, wp, dAL) * wAL + readGrainInterp (gL, wp, dBL) * wBL;

                    const double prevR = curPhaseR;
                    curPhaseR += invSmoothWin;
                    const bool wrapAR = (curPhaseR >= 1.0);
                    if (wrapAR) curPhaseR -= 1.0;
                    const bool wrapBR = (prevR < 0.5 && curPhaseR >= 0.5);
                    dAR = juce::jlimit (smoothMinD, smoothMaxD, dAR + stepR);
                    dBR = juce::jlimit (smoothMinD, smoothMaxD, dBR + stepR);
                    if (wrapAR) dAR = findMatchFastCh (gR, wp, dBR, baseTargetR, matchLoR, matchHiR);
                    if (wrapBR) dBR = findMatchFastCh (gR, wp, dAR, baseTargetR, matchLoR, matchHiR);
                    const float wAR = fastHannSq01 (curPhaseR);
                    const float wBR = 1.0f - wAR;
                    dstR[k] = readGrainInterp (gR, wp, dAR) * wAR + readGrainInterp (gR, wp, dBR) * wBR;
                    wp = (wp + 1) & bufMask;
                }
            }
            chunkOff += chunkN;
        }
        grainWritePos = wp;
        grainPhaseL = curPhaseL;
        grainPhaseR = stereoLinked ? curPhaseL : curPhaseR;
        smoothDelayAL = dAL; smoothDelayBL = dBL;
        smoothDelayAR = stereoLinked ? dAL : dAR;
        smoothDelayBR = stereoLinked ? dBL : dBR;
        lastPlayheadPitchMode = 3;
        return;
    }

    // Pre-filter input into chunked scratch only when upward pitch-shifting so the circular grain ring is bandlimited
    int chunkOff = 0;
    float aaChunkL[kMaxInternalChunk];
    float aaChunkR[kMaxInternalChunk];
    while (chunkOff < numSamples)
    {
        const int chunkN = juce::jmin (kMaxInternalChunk, numSamples - chunkOff);
        const float* srcL = ioL + chunkOff;
        const float* srcR = ioR + chunkOff;
        if (needPreAa)
        {
            std::copy (srcL, srcL + chunkN, aaChunkL);
            std::copy (srcR, srcR + chunkN, aaChunkR);
            pitchAaFilter.processLowpass (aaChunkL, aaChunkR, chunkN, true);
            srcL = aaChunkL;
            srcR = aaChunkR;
        }

        for (int k = 0; k < chunkN; ++k)
        {
            const int i = chunkOff + k;
            const float inL = ioL[i];
            const float inR = ioR[i];
            gL[grainWritePos] = srcL[k];
            gR[grainWritePos] = srcR[k];

        bool revNow = reverse;
        float revBlend = 1.0f;
        if (transientReverse && ! reverse)
        {
            const float pk = juce::jmax (std::abs (inL), std::abs (inR));
            if (pk > transRevSlowEnv * 2.3f + 0.02f && transRevGate < 0.35f)
            {
                transRevGate = 1.0f;
                if (pitchSemitones == 0 && ! hasDetune)
                {
                    grainPhaseL = 0.0;
                    grainPhaseR = 0.0;
                }
            }
            transRevSlowEnv = trSlowRel * transRevSlowEnv + (1.0f - trSlowRel) * pk;
            transRevGate *= trGateDecay;
            if (transRevGate > 0.01f)
            {
                revNow = true;
                revBlend = juce::jlimit (0.0f, 1.0f, transRevGate * 1.45f);
            }
        }

        const double signedL = revNow ? -ratioL : ratioL;
        const double signedR = revNow ? -ratioR : ratioR;
        float outGL = 0.0f;
        float outGR = 0.0f;

        if (playheadPitchMode == 1) // Eltro Mark II 4-head rotary magnetic drum splice (2 active quadrature heads, division-free)
        {
            grainPhaseL += (1.0 - signedL) * invWin;
            grainPhaseL -= std::floor (grainPhaseL);
            grainPhaseR += (1.0 - signedR) * invWin;
            grainPhaseR -= std::floor (grainPhaseR);

            // Quadrature 4-head trapezoids active over [0, 0.5) always overlap by at most 2 heads summing to 1.0f.
            const double winD = static_cast<double> (grainWindowSamples);
            const auto evalTwoHeads = [] (double ph, double& p0Out, float& w0Out, double& p1Out, float& w1Out) noexcept
            {
                // Map ph in [0, 1) to the unique quadrant phase q in [0, 0.25)
                const double q = ph - 0.25 * std::floor (ph * 4.0);
                // Active heads in [0, 0.5) are q and q + 0.25
                p0Out = q;
                p1Out = q + 0.25;
                if (q < 0.125)
                {
                    w0Out = static_cast<float> (q * 8.0);
                    w1Out = 1.0f - w0Out;
                }
                else
                {
                    w0Out = 1.0f;
                    w1Out = 0.0f;
                }
            };

            double p0L, p1L; float w0L, w1L;
            evalTwoHeads (grainPhaseL, p0L, w0L, p1L, w1L);
            if (! hasDetune && std::abs (grainPhaseL - grainPhaseR) < 1.0e-7)
            {
                float aL, aR;
                readGrainCubicStereo (gL, gR, grainWritePos, 32.0 + p0L * winD, aL, aR);
                if (w1L > 0.0001f)
                {
                    float bL, bR;
                    readGrainCubicStereo (gL, gR, grainWritePos, 32.0 + p1L * winD, bL, bR);
                    outGL = aL * w0L + bL * w1L;
                    outGR = aR * w0L + bR * w1L;
                }
                else
                {
                    outGL = aL;
                    outGR = aR;
                }
            }
            else
            {
                outGL = readGrainInterp (gL, grainWritePos, 32.0 + p0L * winD) * w0L;
                if (w1L > 0.0001f)
                    outGL += readGrainInterp (gL, grainWritePos, 32.0 + p1L * winD) * w1L;

                double p0R, p1R; float w0R, w1R;
                evalTwoHeads (grainPhaseR, p0R, w0R, p1R, w1R);
                outGR = readGrainInterp (gR, grainWritePos, 32.0 + p0R * winD) * w0R;
                if (w1R > 0.0001f)
                    outGR += readGrainInterp (gR, grainWritePos, 32.0 + p1R * winD) * w1R;
            }
        }
        else if (playheadPitchMode == 2) // Publison DHM 89 / AMS DMX autocorrelation zero-crossing splicer
        {
            const double rateL = 1.0 - signedL;
            const double rateR = 1.0 - signedR;
            const double maxUpRate = juce::jmax (0.0, -juce::jmin (rateL, rateR));
            const double maxAbsRate = juce::jmax (std::abs (rateL), std::abs (rateR));
            const int effXingFade = juce::jmin (xingFadeLen,
                                                juce::jmax (32, static_cast<int> ((grainWindowSamples - 320.0)
                                                                                  / juce::jmax (2.0, maxUpRate + 2.4 * maxAbsRate + 1.0))));
            const double minD = 16.0 + static_cast<double> (effXingFade) * maxUpRate;
            const double maxD = juce::jmax (minD + 96.0, static_cast<double> (grainWindowSamples) - 64.0);
            const double midD = 0.5 * (minD + maxD);

            auto findBestXingLag = [&] (const float* ring, double curDelay, double targetCenter) noexcept -> double
            {
                const float ref0 = readGrainInterp (ring, grainWritePos, curDelay);
                const float ref1 = readGrainInterp (ring, grainWritePos, curDelay + 1.0);
                const float ref2 = readGrainInterp (ring, grainWritePos, curDelay + 2.0);
                const float refSlope = ref0 - ref1;
                const int loLag = juce::jmax (4, static_cast<int> (std::ceil (minD + 16.0)));
                const int hiLag = juce::jmin (bufLen - 8, juce::jmax (loLag, static_cast<int> (std::floor (maxD - 16.0))));
                const int centerLag = juce::jlimit (loLag, hiLag, static_cast<int> (std::round (targetCenter)));
                int bestLag = centerLag;
                float bestErr = 1.0e9f;
                const int searchSpan = 96;
                for (int off = -searchSpan; off <= searchSpan; off += 2)
                {
                    const int candLag = juce::jlimit (loLag, hiLag, centerLag + off);
                    int i0 = grainWritePos - candLag;
                    if (i0 < 0) i0 += bufLen;
                    const int i1 = (i0 == 0) ? (bufLen - 1) : (i0 - 1);
                    const int i2 = (i1 == 0) ? (bufLen - 1) : (i1 - 1);
                    const float c0 = ring[i0];
                    const float c1 = ring[i1];
                    const float c2 = ring[i2];
                    const float cSlope = c0 - c1;
                    float err = std::abs (c0 - ref0) + std::abs (c1 - ref1) + std::abs (c2 - ref2)
                              + 0.75f * std::abs (cSlope - refSlope);
                    if (refSlope * cSlope < 0.0f)
                        err += 0.25f; // penalize opposite slope polarity at splice
                    if (err < bestErr)
                    {
                        bestErr = err;
                        bestLag = candLag;
                    }
                }
                return static_cast<double> (bestLag);
            };

            auto stepXingChannel = [&] (const float* ring, double& curD, double& oldD, int& fadePos, double rate) noexcept -> float
            {
                curD += rate;
                if (fadePos < effXingFade)
                    oldD += rate;
                if (curD < minD || curD > maxD)
                {
                    oldD = juce::jlimit (minD, maxD, curD);
                    const double targetC = (curD < minD) ? (midD + 0.35 * (maxD - midD)) : (midD - 0.35 * (midD - minD));
                    curD = findBestXingLag (ring, oldD, targetC);
                    fadePos = 0;
                }
                float y = readGrainInterp (ring, grainWritePos, curD);
                if (fadePos < effXingFade)
                {
                    const float yOld = readGrainInterp (ring, grainWritePos, oldD);
                    const double u = static_cast<double> (fadePos) / static_cast<double> (juce::jmax (1, effXingFade));
                    const float wNew = fastHannSq (u * 0.5);
                    y = yOld * (1.0f - wNew) + y * wNew;
                    ++fadePos;
                }
                return y;
            };

            outGL = stepXingChannel (gL, xingDelayL, xingOldDelayL, xingFadePosL, rateL);
            outGR = stepXingChannel (gR, xingDelayR, xingOldDelayR, xingFadePosR, rateR);
            lastPlayheadPitchMode = 2;
        }
        else if (playheadPitchMode == 3) // Smooth: phase-aligned 2-grain Hann WSOLA (zero AM ripple, zero comb cancellation)
        {
            const double minD = smoothMinD;
            const double maxD = smoothMaxD;

            auto stepSmoothWsola = [&] (const float* ring, double step, double& curD, double& altD, bool wrapA, bool wrapB) noexcept
            {
                if (lastPlayheadPitchMode != 3 || curD < minD || curD > maxD || altD < minD || altD > maxD)
                {
                    const double span = std::abs (step) * smoothWin;
                    const double loBase = minD + (step < 0.0 ? span : 0.0);
                    const double hiBase = juce::jmax (loBase, maxD - (step > 0.0 ? span : 0.0));
                    const double baseTarget = (step > 0.0)
                                                  ? juce::jlimit (loBase, hiBase, minD + smoothSearchRad + 64.0)
                                                  : juce::jlimit (loBase, hiBase, minD + span + smoothSearchRad + 64.0);
                    curD = baseTarget;
                    altD = baseTarget;
                }

                curD = juce::jlimit (minD, maxD, curD + step);
                altD = juce::jlimit (minD, maxD, altD + step);

                if (wrapA || wrapB)
                {
                    const double span = std::abs (step) * smoothWin;
                    const double loBase = minD + (step < 0.0 ? span : 0.0);
                    const double hiBase = juce::jmax (loBase, maxD - (step > 0.0 ? span : 0.0));
                    const double baseTarget = (step > 0.0)
                                                  ? juce::jlimit (loBase, hiBase, minD + smoothSearchRad + 64.0)
                                                  : juce::jlimit (loBase, hiBase, minD + span + smoothSearchRad + 64.0);
                    const double lo = juce::jmax (loBase, baseTarget - smoothSearchRad);
                    const double hi = juce::jmin (hiBase, baseTarget + smoothSearchRad);

                    auto findMatch = [&] (double refD) noexcept -> double
                    {
                        if (lo >= hi)
                            return juce::jlimit (minD, maxD, baseTarget);
                        const int loI = static_cast<int> (std::ceil (lo));
                        const int hiI = static_cast<int> (std::floor (hi));
                        const int refInt = juce::jlimit (0, bufLen - 72, static_cast<int> (refD));
                        int bestI = juce::jlimit (loI, juce::jmax (loI, hiI), static_cast<int> (baseTarget));
                        float bestE = 1.0e18f;
                        for (int cand = loI; cand <= hiI; cand += 8)
                        {
                            float e = 0.0f;
                            for (int m = 0; m < 64; m += 4)
                                e += std::abs (ring[(grainWritePos - (cand + m)) & bufMask]
                                             - ring[(grainWritePos - (refInt + m)) & bufMask]);
                            if (e < bestE)
                            {
                                bestE = e;
                                bestI = cand;
                            }
                        }
                        const int rLo = juce::jmax (loI, bestI - 6);
                        const int rHi = juce::jmin (hiI, bestI + 6);
                        for (int cand = rLo; cand <= rHi; ++cand)
                        {
                            float e = 0.0f;
                            for (int m = 0; m < 64; m += 4)
                                e += std::abs (ring[(grainWritePos - (cand + m)) & bufMask]
                                             - ring[(grainWritePos - (refInt + m)) & bufMask]);
                            if (e < bestE)
                            {
                                bestE = e;
                                bestI = cand;
                            }
                        }
                        return static_cast<double> (bestI);
                    };

                    if (wrapA)
                        curD = findMatch (altD);
                    if (wrapB)
                        altD = findMatch (curD);
                }
            };

            const double prevL = grainPhaseL;
            grainPhaseL += invSmoothWin;
            const bool wrapAL = (grainPhaseL >= 1.0);
            if (wrapAL) grainPhaseL -= std::floor (grainPhaseL);
            const bool wrapBL = (prevL < 0.5 && grainPhaseL >= 0.5);

            const double stepL = 1.0 - signedL;
            stepSmoothWsola (gL, stepL, smoothDelayAL, smoothDelayBL, wrapAL, wrapBL);
            const float wAL = fastHannSq01 (grainPhaseL);
            const float wBL = 1.0f - wAL;

            if (! hasDetune && std::abs (signedR - signedL) < 1.0e-9)
            {
                grainPhaseR = grainPhaseL;
                smoothDelayAR = smoothDelayAL;
                smoothDelayBR = smoothDelayBL;
                float aL, aR, bL, bR;
                readGrainCubicStereo (gL, gR, grainWritePos, smoothDelayAL, aL, aR);
                readGrainCubicStereo (gL, gR, grainWritePos, smoothDelayBL, bL, bR);
                outGL = aL * wAL + bL * wBL;
                outGR = aR * wAL + bR * wBL;
            }
            else
            {
                outGL = readGrainInterp (gL, grainWritePos, smoothDelayAL) * wAL
                      + readGrainInterp (gL, grainWritePos, smoothDelayBL) * wBL;
                const double prevR = grainPhaseR;
                grainPhaseR += invSmoothWin;
                const bool wrapAR = (grainPhaseR >= 1.0);
                if (wrapAR) grainPhaseR -= std::floor (grainPhaseR);
                const bool wrapBR = (prevR < 0.5 && grainPhaseR >= 0.5);
                stepSmoothWsola (gR, 1.0 - signedR, smoothDelayAR, smoothDelayBR, wrapAR, wrapBR);
                const float wAR = fastHannSq01 (grainPhaseR);
                const float wBR = 1.0f - wAR;
                outGR = readGrainInterp (gR, grainWritePos, smoothDelayAR) * wAR
                      + readGrainInterp (gR, grainWritePos, smoothDelayBR) * wBR;
            }
            lastPlayheadPitchMode = 3;
        }
        else if (playheadPitchMode == 4) // PSOLA: pitch-synchronous autocorrelation period-locked dual-Hann overlap
        {
            if (--psolaAnalyzeCounter <= 0)
            {
                psolaAnalyzeCounter = 512;
                const double estL = estimatePitchPeriod (gL, grainWritePos, psolaPeriodL);
                psolaPeriodL = psolaPeriodL * 0.55 + estL * 0.45;
                if (hasDetune)
                {
                    const double estR = estimatePitchPeriod (gR, grainWritePos, psolaPeriodR);
                    psolaPeriodR = psolaPeriodR * 0.55 + estR * 0.45;
                }
                else
                {
                    psolaPeriodR = psolaPeriodL;
                }
            }
            // Window span = 2x fundamental pitch period -> overlapping grains align in phase (zero comb cancellation)
            const double maxWinD = static_cast<double> (grainWindowSamples);
            const double winL = juce::jlimit (128.0, maxWinD, psolaPeriodL * 2.0);
            const double winR = juce::jlimit (128.0, maxWinD, psolaPeriodR * 2.0);

            grainPhaseL += (1.0 - signedL) / winL;
            grainPhaseL -= std::floor (grainPhaseL);
            grainPhaseR += (1.0 - signedR) / winR;
            grainPhaseR -= std::floor (grainPhaseR);

            const double pAL = grainPhaseL;
            const double pBL = (pAL >= 0.5) ? (pAL - 0.5) : (pAL + 0.5);
            const float wAL = fastHannSq (pAL);
            const float wBL = 1.0f - wAL;
            outGL = readGrainInterp (gL, grainWritePos, 32.0 + pAL * winL) * wAL
                  + readGrainInterp (gL, grainWritePos, 32.0 + pBL * winL) * wBL;

            const double pAR = grainPhaseR;
            const double pBR = (pAR >= 0.5) ? (pAR - 0.5) : (pAR + 0.5);
            const float wAR = fastHannSq (pAR);
            const float wBR = 1.0f - wAR;
            outGR = readGrainInterp (gR, grainWritePos, 32.0 + pAR * winR) * wAR
                  + readGrainInterp (gR, grainWritePos, 32.0 + pBR * winR) * wBR;
            lastPlayheadPitchMode = 4;
        }
        else // Default dual-Hann granular pitch/reverse (sin^2(pi*(p+0.5)) == 1 - sin^2(pi*p))
        {
            grainPhaseL += (1.0 - signedL) * invWin;
            if (grainPhaseL >= 1.0) grainPhaseL -= std::floor (grainPhaseL);
            else if (grainPhaseL < 0.0) grainPhaseL -= std::floor (grainPhaseL);
            grainPhaseR += (1.0 - signedR) * invWin;
            if (grainPhaseR >= 1.0) grainPhaseR -= std::floor (grainPhaseR);
            else if (grainPhaseR < 0.0) grainPhaseR -= std::floor (grainPhaseR);

            const double winD = static_cast<double> (grainWindowSamples);
            const double pAL = grainPhaseL;
            const double pBL = (pAL >= 0.5) ? (pAL - 0.5) : (pAL + 0.5);
            const float wAL = fastHannSq01 (pAL);
            const float wBL = 1.0f - wAL;
            const double dAL = 32.0 + pAL * winD;
            const double dBL = 32.0 + pBL * winD;

            if (! hasDetune && std::abs (grainPhaseR - grainPhaseL) < 1.0e-9)
            {
                float aL, aR, bL, bR;
                readGrainCubicStereo (gL, gR, grainWritePos, dAL, aL, aR);
                readGrainCubicStereo (gL, gR, grainWritePos, dBL, bL, bR);
                outGL = aL * wAL + bL * wBL;
                outGR = aR * wAL + bR * wBL;
            }
            else
            {
                outGL = readGrainInterp (gL, grainWritePos, dAL) * wAL
                      + readGrainInterp (gL, grainWritePos, dBL) * wBL;
                const double pAR = grainPhaseR;
                const double pBR = (pAR >= 0.5) ? (pAR - 0.5) : (pAR + 0.5);
                const float wAR = fastHannSq01 (pAR);
                const float wBR = 1.0f - wAR;
                outGR = readGrainInterp (gR, grainWritePos, 32.0 + pAR * winD) * wAR
                      + readGrainInterp (gR, grainWritePos, 32.0 + pBR * winD) * wBR;
            }
        }

        if (transientReverse && ! reverse && pitchSemitones == 0 && ! hasDetune)
        {
            const float mixAmt = revNow ? revBlend : 0.0f;
            ioL[i] = inL * (1.0f - mixAmt) + outGL * mixAmt;
            ioR[i] = inR * (1.0f - mixAmt) + outGR * mixAmt;
        }
        else
        {
            ioL[i] = outGL;
            ioR[i] = outGR;
        }

        grainWritePos = (grainWritePos + 1) & bufMask;
        }
        chunkOff += chunkN;
    }
}

void Layer3TapStrip::processAllpassDispersion (juce::AudioBuffer<float>& buf, int numSamples, float amount) noexcept
{
    if (amount <= 0.001f || allpassBuffer.getNumSamples() <= 0 || numSamples <= 0)
        return;

    const float mix = juce::jlimit (0.0f, 1.0f, amount);
    const float invMix = 1.0f - mix;
    constexpr float gCoeff = 0.66f;

    float* ioL = buf.getWritePointer (0);
    float* ioR = buf.getWritePointer (1);
    float* apBaseL = allpassBuffer.getWritePointer (0);
    float* apBaseR = allpassBuffer.getWritePointer (1);
    apDirty = true;

    int offset = 0;
    while (offset < numSamples)
    {
        const int chunk = juce::jmin (kMaxInternalChunk, numSamples - offset);
        float dryL[kMaxInternalChunk];
        float dryR[kMaxInternalChunk];
        float* sigL = ioL + offset;
        float* sigR = ioR + offset;

        std::copy (sigL, sigL + chunk, dryL);
        std::copy (sigR, sigR + chunk, dryR);

        // Stage-outermost in-place loop with wrap-free contiguous spans (NEON stereo L+R in lockstep)
        for (size_t st = 0; st < kNumAllpassStages; ++st)
        {
            float* lineL = apBaseL + apStageOffset[st];
            float* lineR = apBaseR + apStageOffset[st];
            const int len = apStageLen[st];
            int idx = apWriteIdx[st];
            int done = 0;
            while (done < chunk)
            {
                const int run = juce::jmin (chunk - done, len - idx);
                float* pL = lineL + idx;
                float* pR = lineR + idx;
                float* sL = sigL + done;
                float* sR = sigR + done;
               #if MEGADELAY_NEON
                // Every allpass stage delay len >= 12 samples -> 4 consecutive samples have zero feedback dependency!
                const float32x4_t vg4 = vdupq_n_f32 (gCoeff);
                int k = 0;
                for (; k + 4 <= run; k += 4)
                {
                    const float32x4_t vdL = vld1q_f32 (pL + k);
                    const float32x4_t vsL = vld1q_f32 (sL + k);
                    const float32x4_t vvL = vfmsq_f32 (vsL, vdL, vg4);
                    const float32x4_t voL = vfmaq_f32 (vdL, vvL, vg4);
                    vst1q_f32 (pL + k, vvL);
                    vst1q_f32 (sL + k, voL);

                    const float32x4_t vdR = vld1q_f32 (pR + k);
                    const float32x4_t vsR = vld1q_f32 (sR + k);
                    const float32x4_t vvR = vfmsq_f32 (vsR, vdR, vg4);
                    const float32x4_t voR = vfmaq_f32 (vdR, vvR, vg4);
                    vst1q_f32 (pR + k, vvR);
                    vst1q_f32 (sR + k, voR);
                }
                for (; k < run; ++k)
                {
                    const float dL = pL[k];
                    const float vL = sL[k] - gCoeff * dL;
                    pL[k] = vL;
                    sL[k] = dL + gCoeff * vL;

                    const float dR = pR[k];
                    const float vR = sR[k] - gCoeff * dR;
                    pR[k] = vR;
                    sR[k] = dR + gCoeff * vR;
                }
               #elif MEGADELAY_SSE2
                const __m128 vg4 = _mm_set1_ps (gCoeff);
                int k = 0;
                for (; k + 4 <= run; k += 4)
                {
                    const __m128 vdL = _mm_loadu_ps (pL + k);
                    const __m128 vsL = _mm_loadu_ps (sL + k);
                    const __m128 vvL = _mm_sub_ps (vsL, _mm_mul_ps (vdL, vg4));
                    const __m128 voL = _mm_add_ps (vdL, _mm_mul_ps (vvL, vg4));
                    _mm_storeu_ps (pL + k, vvL);
                    _mm_storeu_ps (sL + k, voL);

                    const __m128 vdR = _mm_loadu_ps (pR + k);
                    const __m128 vsR = _mm_loadu_ps (sR + k);
                    const __m128 vvR = _mm_sub_ps (vsR, _mm_mul_ps (vdR, vg4));
                    const __m128 voR = _mm_add_ps (vdR, _mm_mul_ps (vvR, vg4));
                    _mm_storeu_ps (pR + k, vvR);
                    _mm_storeu_ps (sR + k, voR);
                }
                for (; k < run; ++k)
                {
                    const float dL = pL[k];
                    const float vL = sL[k] - gCoeff * dL;
                    pL[k] = vL;
                    sL[k] = dL + gCoeff * vL;

                    const float dR = pR[k];
                    const float vR = sR[k] - gCoeff * dR;
                    pR[k] = vR;
                    sR[k] = dR + gCoeff * vR;
                }
               #else
                for (int k = 0; k < run; ++k)
                {
                    const float dL = pL[k];
                    const float vL = sL[k] - gCoeff * dL;
                    pL[k] = vL;
                    sL[k] = dL + gCoeff * vL;

                    const float dR = pR[k];
                    const float vR = sR[k] - gCoeff * dR;
                    pR[k] = vR;
                    sR[k] = dR + gCoeff * vR;
                }
               #endif
                done += run;
                idx += run;
                if (idx >= len)
                    idx = 0;
            }
            apWriteIdx[st] = idx;
        }

        for (int i = 0; i < chunk; ++i)
        {
            sigL[i] = dryL[i] * invMix + sigL[i] * mix;
            sigR[i] = dryR[i] * invMix + sigR[i] * mix;
        }
        offset += chunk;
    }
}

void Layer3TapStrip::processAttackSoftener (juce::AudioBuffer<float>& buf, int numSamples, float attackAmt) noexcept
{
    if (attackAmt <= 0.001f)
        return;

    const float amt = juce::jlimit (0.0f, 1.0f, attackAmt);
    if (std::abs (amt - cachedAttackAmt) > 1.0e-4f)
    {
        const double riseSec = 0.008 + static_cast<double> (amt) * 0.34;
        cachedAttackRiseCoeff = static_cast<float> (1.0 - std::exp (-1.0 / (riseSec * sampleRate)));
        cachedAttackAmt = amt;
    }
    const float riseCoeff = cachedAttackRiseCoeff;
    const float tapFastAtt = cachedTapFastAtt;
    const float tapFastRel = cachedTapFastRel;
    const float oneMinusAmt = 1.0f - amt;
    const float oneMinusAtt = 1.0f - tapFastAtt;
    const float oneMinusRel = 1.0f - tapFastRel;

    float* l = buf.getWritePointer (0);
    float* r = buf.getWritePointer (1);
    float fastEnv = tapFastEnv;
    float atkGain = tapAttackGain;

    for (int i = 0; i < numSamples; ++i)
    {
        const float sL = l[i];
        const float sR = r[i];
        const float pk = juce::jmax (std::abs (sL), std::abs (sR));
        if (pk > fastEnv * 2.3f + 0.012f)
            atkGain *= 0.65f; // Smooth ~3 ms attack softening instead of 1-sample click to 0.0f
        fastEnv = (pk > fastEnv) ? (tapFastAtt * fastEnv + oneMinusAtt * pk)
                                 : (tapFastRel * fastEnv + oneMinusRel * pk);
        atkGain += riseCoeff * (1.0f - atkGain);

        const float envG = oneMinusAmt + amt * atkGain;
        l[i] = sL * envG;
        r[i] = sR * envG;
    }
    tapFastEnv = fastEnv;
    tapAttackGain = atkGain;
}

void Layer3TapStrip::processHaasOffset (juce::AudioBuffer<float>& buf, int numSamples, bool lagRightChannel) noexcept
{
    if (haasBuffer.getNumSamples() < haasBufLen || haasBufLen <= 16)
        return;

    float* ring = haasBuffer.getWritePointer (0);
    haasDirty = true;
    float* lagCh = buf.getWritePointer (lagRightChannel ? 1 : 0);
    const double targetMs = lagRightChannel ? 9.5 : 13.5;
    const int lagSamples = juce::jlimit (8, haasBufLen - 8, static_cast<int> (std::round (sampleRate * targetMs * 0.001)));

    for (int i = 0; i < numSamples; ++i)
    {
        ring[haasWritePos] = Layer4Safety::sanitizeSample (lagCh[i]);
        int rd = haasWritePos - lagSamples;
        if (rd < 0)
            rd += haasBufLen;
        lagCh[i] = ring[rd];
        if (++haasWritePos >= haasBufLen)
            haasWritePos = 0;
    }
}

void Layer3TapStrip::processBlock (juce::AudioBuffer<float>& stereoBuffer,
                                   juce::MidiBuffer& scratchMidi,
                                   juce::AudioPlayHead* playHead,
                                   bool hostBypass,
                                   float loCutHz,
                                   float hiCutHz,
                                   bool phaseFlip,
                                   float pan,
                                   float gain,
                                   bool muted,
                                   bool autoSleepEnabled,
                                   bool reversePlayhead,
                                   int pitchSemitones,
                                   int filterMode,
                                   float filterResonance,
                                   float dispersionAmount,
                                   float attackAmount,
                                   int xoverBand,
                                   float xoverFreqHz,
                                   int chanMode,
                                   float detuneCents,
                                   bool transientReverse,
                                   int envFollowTarget,
                                   float envFollowDepth,
                                   float envPanSign,
                                   juce::AudioBuffer<float>* outPreVstClean,
                                   int playheadPitchMode,
                                   int tapModTarget,
                                   int tapModWave,
                                   float tapModRateHz,
                                   float tapModDepth,
                                   float slotMix)
{
    const int n = stereoBuffer.getNumSamples();
    if (n <= 0)
        return;

    const float inPeak = sanitizeBlockIfNeeded (stereoBuffer.getWritePointer (0), stereoBuffer.getWritePointer (1), n);

    constexpr float kSleepThresholdLin = 1.0e-4f; // -80 dBFS
    const bool needEnvRms = (envFollowTarget > 0) || (tapModTarget > 0 && tapModWave == 2);
    const float inRms = needEnvRms ? computeRms (stereoBuffer, n) : inPeak;

    // Update Verbos-style per-tap envelope follower (smooth attack ~5 ms, release ~120 ms)
    if (needEnvRms)
    {
        if (cachedEnvBlockLen != n)
        {
            cachedEnvAtt = static_cast<float> (std::exp (-static_cast<double> (n) / (0.005 * sampleRate)));
            cachedEnvRel = static_cast<float> (std::exp (-static_cast<double> (n) / (0.120 * sampleRate)));
            cachedEnvBlockLen = n;
        }
        const float targetEnv = juce::jlimit (0.0f, 1.0f, inRms * 2.2f);
        envFollowState = (targetEnv > envFollowState)
                             ? (cachedEnvAtt * envFollowState + (1.0f - cachedEnvAtt) * targetEnv)
                             : (cachedEnvRel * envFollowState + (1.0f - cachedEnvRel) * targetEnv);
        envelopeLevel.store (envFollowState, std::memory_order_relaxed);
    }

    if (! autoSleepEnabled || inPeak >= kSleepThresholdLin)
    {
        sleeping.store (false, std::memory_order_release);
        silentSamples = 0;
    }

    // Per-tap assignable modulator (LFO Sine / Tri / Env / S&H -> LPF / Pan / Gain / Pitch / Disp)
    const float safeTapModDepth = juce::jlimit (0.0f, 1.0f, tapModDepth);
    float tapModSig = 0.0f;
    if (tapModTarget > 0 && safeTapModDepth > 0.001f && sampleRate > 0.0)
    {
        const double rate = juce::jlimit (0.05, 12.0, static_cast<double> (tapModRateHz));
        const double prevPh = tapModPhase;
        tapModPhase += rate * static_cast<double> (n) / sampleRate;
        if (tapModPhase >= 1.0)
        {
            tapModPhase -= std::floor (tapModPhase);
            tapModRng = tapModRng * 1664525u + 1013904223u;
            tapModShVal = static_cast<float> ((tapModRng >> 8) & 0xffffu) / 32767.5f - 1.0f;
        }
        else if (prevPh == 0.0 && tapModShVal == 0.0f)
        {
            tapModRng = tapModRng * 1664525u + 1013904223u;
            tapModShVal = static_cast<float> ((tapModRng >> 8) & 0xffffu) / 32767.5f - 1.0f;
        }

        switch (tapModWave)
        {
            case 1: // Triangle
                tapModSig = static_cast<float> (1.0 - 4.0 * std::abs (tapModPhase - 0.5));
                break;
            case 2: // Envelope (unipolar mapped to bipolar [-0.2..+1.0])
                tapModSig = juce::jlimit (-1.0f, 1.0f, envFollowState * 1.2f - 0.1f);
                break;
            case 3: // Sample & Hold
                tapModSig = tapModShVal;
                break;
            case 0: // Sine
            default:
                tapModSig = static_cast<float> (std::sin (juce::MathConstants<double>::twoPi * tapModPhase));
                break;
        }
    }
    const float tapModVal = tapModSig * safeTapModDepth;

    const float effEnvDepth = juce::jlimit (-1.0f, 1.0f, envFollowDepth);
    float modPan = pan;
    if (envFollowTarget == 2 && std::abs (effEnvDepth) > 0.001f)
        modPan = juce::jlimit (-1.0f, 1.0f, modPan + envFollowState * effEnvDepth * envPanSign * 0.90f);
    if (tapModTarget == 2 && safeTapModDepth > 0.001f)
        modPan = juce::jlimit (-1.0f, 1.0f, modPan + tapModVal * 0.92f);

    float modGain = gain;
    if (tapModTarget == 3 && safeTapModDepth > 0.001f)
        modGain = juce::jlimit (0.0f, 2.0f, gain * juce::jlimit (0.05f, 1.75f, 1.0f + tapModVal * 0.72f));

    const bool hasPlugin = slot.hasInstance();
    const float targetSlotWet = (hasPlugin && ! hostBypass) ? juce::jlimit (0.0f, 1.0f, slotMix) : 0.0f;
    const float targetGain = muted ? 0.0f : modGain;
    const float targetPan = juce::jlimit (-1.0f, 1.0f, modPan);

    if (needsSnap)
    {
        slotWetMix.setCurrentAndTargetValue (targetSlotWet);
        smoothGain.setCurrentAndTargetValue (targetGain);
        smoothPan.setCurrentAndTargetValue (targetPan);
        needsSnap = false;
    }
    else
    {
        slotWetMix.setTargetValue (targetSlotWet);
        smoothGain.setTargetValue (targetGain);
        smoothPan.setTargetValue (targetPan);
    }

    if (autoSleepEnabled && sleeping.load (std::memory_order_acquire))
    {
        stereoBuffer.clear();
        if (outPreVstClean != nullptr && outPreVstClean->getNumSamples() >= n)
            outPreVstClean->clear (0, n);
        slotWetMix.skip (n);
        smoothGain.skip (n);
        smoothPan.skip (n);
        return;
    }

    // 0a. Pre-tap Frequency Crossover (Linkwitz-Riley 24 dB/oct Low or High band)
    const bool xoverBandChanged = (xoverBand != lastXoverBand);
    if (xoverBandChanged)
    {
        xoverFilter.reset();
        lastXoverBand = xoverBand;
    }
    if (xoverBand == 1 || xoverBand == 2)
    {
        const float maxXover = static_cast<float> (sampleRate * 0.42);
        const float clampedXover = juce::jlimit (40.0f, maxXover, xoverFreqHz);
        if (xoverBandChanged || std::abs (clampedXover - cachedXoverFreqHz) > 0.1f)
        {
            xoverFilter.setType (xoverBand == 1 ? juce::dsp::LinkwitzRileyFilterType::lowpass
                                                : juce::dsp::LinkwitzRileyFilterType::highpass);
            xoverFilter.setCutoffFrequency (clampedXover);
            cachedXoverFreqHz = clampedXover;
        }
        juce::dsp::AudioBlock<float> xBlock (stereoBuffer);
        juce::dsp::ProcessContextReplacing<float> xCtx (xBlock);
        xoverFilter.process (xCtx);
    }

    // 0b. Pre-tap Channel / M-S / Ping-Pong Input Matrix
    if (chanMode == 1) // Swap L <-> R
    {
        float* cL = stereoBuffer.getWritePointer (0);
        float* cR = stereoBuffer.getWritePointer (1);
        for (int i = 0; i < n; ++i)
            std::swap (cL[i], cR[i]);
    }
    else if (chanMode == 2) // Mid-Only
    {
        float* cL = stereoBuffer.getWritePointer (0);
        float* cR = stereoBuffer.getWritePointer (1);
        for (int i = 0; i < n; ++i)
        {
            const float m = 0.5f * (Layer4Safety::sanitizeSample (cL[i]) + Layer4Safety::sanitizeSample (cR[i]));
            cL[i] = m;
            cR[i] = m;
        }
    }
    else if (chanMode == 3) // Side-Only
    {
        float* cL = stereoBuffer.getWritePointer (0);
        float* cR = stereoBuffer.getWritePointer (1);
        for (int i = 0; i < n; ++i)
        {
            const float s = 0.5f * (Layer4Safety::sanitizeSample (cL[i]) - Layer4Safety::sanitizeSample (cR[i]));
            cL[i] = s;
            cR[i] = -s;
        }
    }

    // 1. Per-tap Playhead Reverse, Transient-Reverse, Pitch & Stereo Micro-Pitch Detune (Grain / Eltro / Xing)
    const bool pitchLfoActive = (tapModTarget == 4 && safeTapModDepth > 0.001f);
    const float effDetuneCents = pitchLfoActive
                                     ? juce::jlimit (-100.0f, 100.0f, detuneCents + tapModVal * 50.0f)
                                     : detuneCents;
    processPlayheadPitchAndReverse (stereoBuffer, n, reversePlayhead, pitchSemitones, effDetuneCents, transientReverse, playheadPitchMode, pitchLfoActive);

    // 2. Per-tap Filter (with optional Verbos envelope-follower & per-tap LFO cutoff modulation)
    const float maxCutoff = static_cast<float> (sampleRate * 0.45);
    float effHiCut = hiCutHz;
    float effLoCut = loCutHz;
    if (envFollowTarget == 1 && std::abs (effEnvDepth) > 0.001f)
    {
        const float octShift = envFollowState * effEnvDepth * 3.0f;
        const float mult = std::pow (2.0f, octShift);
        if (filterMode == 3)
            effLoCut = juce::jlimit (20.0f, maxCutoff, loCutHz * mult);
        else
            effHiCut = juce::jlimit (20.0f, maxCutoff, hiCutHz * mult);
    }
    if (tapModTarget == 1 && safeTapModDepth > 0.001f)
    {
        const float mult = std::pow (2.0f, tapModVal * 2.5f);
        if (filterMode == 3)
            effLoCut = juce::jlimit (20.0f, maxCutoff, effLoCut * mult);
        else
            effHiCut = juce::jlimit (20.0f, maxCutoff, effHiCut * mult);
    }

    const float safeRes = juce::jlimit (0.0f, 0.92f, filterResonance);
    const float qVal = 0.70710678f + safeRes * 8.5f;

    float* fltL = stereoBuffer.getWritePointer (0);
    float* fltR = stereoBuffer.getWritePointer (1);

    if (filterMode <= 0)
    {
        const bool lpfActive = effHiCut < 19500.0f;
        const bool hpfActive = effLoCut > 25.0f;
        const bool hpfOnlyActive = (! lpfActive) && hpfActive;
        const float clampedLo = juce::jlimit (20.0f, maxCutoff, effLoCut);
        const float clampedHi = juce::jlimit (20.0f, maxCutoff, effHiCut);
        const float loQ = hpfOnlyActive ? qVal : 0.70710678f;
        const float hiQ = lpfActive ? qVal : 0.70710678f;

        if (cachedFltMode != 0)
        {
            loCutFilter.reset();
            hiCutFilter.reset();
            cachedFltMode = 0;
            cachedLoCutHz = -1.0f;
            cachedHiCutHz = -1.0f;
            cachedLoQ = -1.0f;
            cachedHiQ = -1.0f;
        }

        if (hpfActive)
        {
            if (! cachedLoActive)
                loCutFilter.reset();
            if (std::abs (clampedLo - cachedLoCutHz) > 0.1f || std::abs (loQ - cachedLoQ) > 0.002f)
            {
                loCutFilter.setParams (clampedLo, loQ);
                cachedLoCutHz = clampedLo;
                cachedLoQ = loQ;
            }
            loCutFilter.processHighpass (fltL, fltR, n, true);
        }
        else if (cachedLoActive)
        {
            loCutFilter.reset();
        }
        cachedLoActive = hpfActive;

        if (lpfActive)
        {
            if (! cachedHiActive)
                hiCutFilter.reset();
            if (std::abs (clampedHi - cachedHiCutHz) > 0.1f || std::abs (hiQ - cachedHiQ) > 0.002f)
            {
                hiCutFilter.setParams (clampedHi, hiQ);
                cachedHiCutHz = clampedHi;
                cachedHiQ = hiQ;
            }
            hiCutFilter.processLowpass (fltL, fltR, n, true);
        }
        else if (cachedHiActive)
        {
            hiCutFilter.reset();
        }
        cachedHiActive = lpfActive;
    }
    else
    {
        const float cutoffHz = juce::jlimit (20.0f, maxCutoff, (filterMode == 3) ? effLoCut : effHiCut);
        if (cachedFltMode != filterMode)
        {
            hiCutFilter.reset();
            synthFilter2.reset();
            cachedFltMode = filterMode;
            cachedHiCutHz = -1.0f;
            cachedHiQ = -1.0f;
            cachedLoActive = false;
            cachedHiActive = true;
        }

        if (std::abs (cutoffHz - cachedHiCutHz) > 0.1f || std::abs (qVal - cachedHiQ) > 0.002f)
        {
            hiCutFilter.setParams (cutoffHz, qVal * 0.75f);
            synthFilter2.setParams (cutoffHz, qVal);
            cachedHiCutHz = cutoffHz;
            cachedHiQ = qVal;
        }

        const int outMode = (filterMode == 3) ? 1 : ((filterMode == 2) ? 2 : 0);
        if (safeRes > 0.01f)
            hiCutFilter.processCascadedSaturatedMode (synthFilter2, fltL, fltR, n, outMode, 0.25f + safeRes * 1.45f, true);
        else
            hiCutFilter.processCascadedLinearMode (synthFilter2, fltL, fltR, n, outMode, true);
        if (outMode == 2)
        {
            // Normalize cascaded 24 dB/oct bandpass peak gain (Q1 * Q2) so resonance sweeps stay at ~0 dB peak.
            const float bpNorm = juce::jlimit (0.01f, 2.8f, 1.0f / juce::jmax (0.35f, qVal * qVal * 0.75f));
            for (int s = 0; s < n; ++s)
            {
                fltL[s] *= bpNorm;
                fltR[s] *= bpNorm;
            }
        }
    }

    // 3. Tera-style All-Pass Dispersion
    const float effDisp = (tapModTarget == 5 && safeTapModDepth > 0.001f)
                              ? juce::jlimit (0.0f, 1.0f, dispersionAmount + tapModVal * 0.50f)
                              : dispersionAmount;
    processAllpassDispersion (stereoBuffer, n, effDisp);

    // Optional clean pre-VST copy for Pladask Tåken "Direct" external loop topology (VST colors direct output only)
    const bool captureCleanPreVst = (outPreVstClean != nullptr && outPreVstClean->getNumChannels() >= 2 && outPreVstClean->getNumSamples() >= n);
    if (captureCleanPreVst)
    {
        outPreVstClean->copyFrom (0, 0, stereoBuffer, 0, 0, n);
        outPreVstClean->copyFrom (1, 0, stereoBuffer, 1, 0, n);
    }

    // 4. Hosted VST3/AU slot with click-free crossfade bypass
    const bool runSlot = hasPlugin && (targetSlotWet > 0.0f || slotWetMix.isSmoothing() || slotWetMix.getCurrentValue() > 1.0e-4f);
    if (runSlot && n <= drySlotBuffer.getNumSamples())
    {
        drySlotBuffer.copyFrom (0, 0, stereoBuffer, 0, 0, n);
        drySlotBuffer.copyFrom (1, 0, stereoBuffer, 1, 0, n);

        slot.processAudio (stereoBuffer, scratchMidi, playHead);

        float* l = stereoBuffer.getWritePointer (0);
        float* r = stereoBuffer.getWritePointer (1);
        const float* dl = drySlotBuffer.getReadPointer (0);
        const float* dr = drySlotBuffer.getReadPointer (1);

        for (int i = 0; i < n; ++i)
        {
            const float w = slotWetMix.getNextValue();
            const float wl = Layer4Safety::sanitizeSample (l[i]);
            const float wr = Layer4Safety::sanitizeSample (r[i]);
            l[i] = dl[i] * (1.0f - w) + wl * w;
            r[i] = dr[i] * (1.0f - w) + wr * w;
        }
    }
    else
    {
        slotWetMix.skip (n);
    }

    // 5. Per-tap Attack Envelope Softener
    processAttackSoftener (stereoBuffer, n, attackAmount);

    // 5b. Post-slot M/S purity & Haas micro-delay stereo placement
    if (chanMode == 2)
    {
        float* cL = stereoBuffer.getWritePointer (0);
        float* cR = stereoBuffer.getWritePointer (1);
        for (int i = 0; i < n; ++i)
        {
            const float m = 0.5f * (Layer4Safety::sanitizeSample (cL[i]) + Layer4Safety::sanitizeSample (cR[i]));
            cL[i] = m;
            cR[i] = m;
        }
    }
    else if (chanMode == 3)
    {
        float* cL = stereoBuffer.getWritePointer (0);
        float* cR = stereoBuffer.getWritePointer (1);
        for (int i = 0; i < n; ++i)
        {
            const float s = 0.5f * (Layer4Safety::sanitizeSample (cL[i]) - Layer4Safety::sanitizeSample (cR[i]));
            cL[i] = s;
            cR[i] = -s;
        }
    }
    else if (chanMode == 4 || chanMode == 5)
    {
        if (lastChanMode != chanMode)
        {
            haasBuffer.clear();
            haasWritePos = 0;
        }
        processHaasOffset (stereoBuffer, n, chanMode == 4);
    }
    lastChanMode = chanMode;

    // 6. Auto-sleep check (in + out < -80dB for 500ms; skip post-RMS scan completely whenever input is active!)
    if (autoSleepEnabled)
    {
        if (inPeak < kSleepThresholdLin)
        {
            const float outRms = computeRms (stereoBuffer, n);
            if (outRms < kSleepThresholdLin)
            {
                silentSamples += n;
                if (silentSamples >= static_cast<int> (sampleRate * 0.5))
                    sleeping.store (true, std::memory_order_release);
            }
            else
            {
                silentSamples = 0;
            }
        }
        else
        {
            silentSamples = 0;
        }
    }

    // 7. Phase, C1-Smooth Cosine Stereo Balance Pan, Gain, Mute + Output Peak Capture
    auto calcSmoothPanGains = [] (float p, float& outLScale, float& outRScale) noexcept
    {
        const float ap = std::abs (p);
        if (ap < 1.0e-5f)
        {
            outLScale = 1.0f;
            outRScale = 1.0f;
            return;
        }
        float opp = 0.0f;
        if (ap < 0.9999f)
        {
            const float a = ap * 1.57079633f;
            const float a2 = a * a;
            opp = juce::jlimit (0.0f, 1.0f, 1.0f - a2 * (0.5f - a2 * (0.04166667f - a2 * 0.00138889f)));
        }
        if (p >= 0.0f) { outLScale = opp;  outRScale = 1.0f; }
        else           { outLScale = 1.0f; outRScale = opp;  }
    };

    const float phaseSign = phaseFlip ? -1.0f : 1.0f;
    float* l = stereoBuffer.getWritePointer (0);
    float* r = stereoBuffer.getWritePointer (1);
    float* clL = captureCleanPreVst ? outPreVstClean->getWritePointer (0) : nullptr;
    float* clR = captureCleanPreVst ? outPreVstClean->getWritePointer (1) : nullptr;
    float postPeak = 0.0f;

    if (! smoothGain.isSmoothing() && ! smoothPan.isSmoothing())
    {
        const float g = smoothGain.getCurrentValue() * phaseSign;
        float panL = 1.0f, panR = 1.0f;
        calcSmoothPanGains (smoothPan.getCurrentValue(), panL, panR);
        const float gL = g * panL;
        const float gR = g * panR;
        if (! captureCleanPreVst)
        {
            int i = 0;
           #if MEGADELAY_NEON
            const float32x4_t vgL = vdupq_n_f32 (gL);
            const float32x4_t vgR = vdupq_n_f32 (gR);
            float32x4_t vPk = vdupq_n_f32 (0.0f);
            for (; i + 4 <= n; i += 4)
            {
                const float32x4_t oL = vmulq_f32 (vld1q_f32 (l + i), vgL);
                const float32x4_t oR = vmulq_f32 (vld1q_f32 (r + i), vgR);
                vst1q_f32 (l + i, oL);
                vst1q_f32 (r + i, oR);
                vPk = vmaxq_f32 (vPk, vmaxq_f32 (vabsq_f32 (oL), vabsq_f32 (oR)));
            }
            postPeak = vmaxvq_f32 (vPk);
           #elif MEGADELAY_SSE2
            const __m128 vgL = _mm_set1_ps (gL);
            const __m128 vgR = _mm_set1_ps (gR);
            const __m128 signMask = _mm_set1_ps (-0.0f);
            __m128 vPk = _mm_setzero_ps();
            for (; i + 4 <= n; i += 4)
            {
                const __m128 oL = _mm_mul_ps (_mm_loadu_ps (l + i), vgL);
                const __m128 oR = _mm_mul_ps (_mm_loadu_ps (r + i), vgR);
                _mm_storeu_ps (l + i, oL);
                _mm_storeu_ps (r + i, oR);
                vPk = _mm_max_ps (vPk, _mm_max_ps (_mm_andnot_ps (signMask, oL), _mm_andnot_ps (signMask, oR)));
            }
            const __m128 m1 = _mm_max_ps (vPk, _mm_movehl_ps (vPk, vPk));
            postPeak = _mm_cvtss_f32 (_mm_max_ss (m1, _mm_shuffle_ps (m1, m1, 1)));
           #endif
            for (; i < n; ++i)
            {
                const float outL = l[i] * gL;
                const float outR = r[i] * gR;
                l[i] = outL;
                r[i] = outR;
                const float pk = juce::jmax (std::abs (outL), std::abs (outR));
                if (pk > postPeak) postPeak = pk;
            }
        }
        else
        {
            for (int i = 0; i < n; ++i)
            {
                const float outL = l[i] * gL;
                const float outR = r[i] * gR;
                l[i] = outL;
                r[i] = outR;
                clL[i] *= gL;
                clR[i] *= gR;
                const float pk = juce::jmax (std::abs (outL), std::abs (outR));
                if (pk > postPeak) postPeak = pk;
            }
        }
    }
    else
    {
        for (int i = 0; i < n; ++i)
        {
            const float g = smoothGain.getNextValue() * phaseSign;
            float panL = 1.0f, panR = 1.0f;
            calcSmoothPanGains (smoothPan.getNextValue(), panL, panR);
            const float gL = g * panL;
            const float gR = g * panR;

            const float outL = Layer4Safety::sanitizeSample (l[i]) * gL;
            const float outR = Layer4Safety::sanitizeSample (r[i]) * gR;
            l[i] = outL;
            r[i] = outR;
            if (captureCleanPreVst)
            {
                clL[i] = Layer4Safety::sanitizeSample (clL[i]) * gL;
                clR[i] = Layer4Safety::sanitizeSample (clR[i]) * gR;
            }
            postPeak = juce::jmax (postPeak, std::abs (outL), std::abs (outR));
        }
    }

    if (std::isfinite (postPeak) && postPeak > 0.0f)
    {
        float prev = outputPeakLinear.load (std::memory_order_relaxed);
        while (postPeak > prev
               && ! outputPeakLinear.compare_exchange_weak (prev, postPeak, std::memory_order_release, std::memory_order_relaxed))
        {}
    }
}

