#pragma once

#include <vector>

#include "LazyAudioBuffer.h"
#include "PluginHostSlot.h"
#include <juce_dsp/juce_dsp.h>
#include <array>
#include <atomic>
#include <cstdint>

#if defined(__aarch64__) || defined(_M_ARM64)
 #include <arm_neon.h>
 #define MEGADELAY_NEON 1
 #define MEGADELAY_SSE2 0
#elif defined(__SSE2__) || defined(_M_X64) || (defined(_M_IX86_FP) && _M_IX86_FP >= 2)
 #include <emmintrin.h>
 #define MEGADELAY_NEON 0
 #define MEGADELAY_SSE2 1
#else
 #define MEGADELAY_NEON 0
 #define MEGADELAY_SSE2 0
#endif

static constexpr int kMinTaps = 2;
static constexpr int kDefaultTaps = 8;
static constexpr int kMaxTaps = 16;
static constexpr int kNumTaps = kMaxTaps;
static constexpr double kMaxDelaySec = 9.0;
// Audio is processed in chunks of at most this many samples, so feedback timing does not depend on the host buffer size.
static constexpr int kMaxInternalChunk = 128;
static constexpr int kNumSubdivs = 15;
static constexpr int kNumPitchChoices = 7;
static constexpr int kNumTapClockRates = 8;
static constexpr int kNumLrClockDivs = 7;
static constexpr int kNumScaleModes = 9;
static constexpr int kNumAccentCurves = 7;

struct SubdivOption
{
    const char* label;
    float multiplier;
};

inline constexpr std::array<SubdivOption, kNumSubdivs> kSubdivTable {{
    { "1/32",  0.125f },
    { "1/16T", 1.0f / 6.0f },
    { "1/16",  0.25f },
    { "1/8T",  1.0f / 3.0f },
    { "1/16.", 0.375f },
    { "1/8",   0.5f },
    { "1/4T",  2.0f / 3.0f },
    { "1/8.",  0.75f },
    { "1/4",   1.0f },
    { "1/2T",  4.0f / 3.0f },
    { "1/4.",  1.5f },
    { "1/2",   2.0f },
    { "1/2.",  3.0f },
    { "1/1",   4.0f },
    { "2/1",   8.0f }
}};

inline constexpr std::array<int, kNumPitchChoices> kPitchSemitoneTable {
    -12, -7, -5, 0, 5, 7, 12
};

// Per-tap playhead clock rate multipliers/dividers (div 4 .. x4; delay time scales by 1 / rate)
inline constexpr std::array<SubdivOption, kNumTapClockRates> kTapClockRateTable {{
    { "/4",   0.25f },
    { "/3",   1.0f / 3.0f },
    { "/2",   0.5f },
    { "1x",   1.0f },
    { "1.5x", 1.5f },
    { "2x",   2.0f },
    { "3x",   3.0f },
    { "4x",   4.0f }
}};

// Independent Left/Right clock multipliers/dividers (delay time scales by 1 / rate)
inline constexpr std::array<SubdivOption, kNumLrClockDivs> kLrClockDivTable {{
    { "/2",  0.5f },
    { "2/3", 2.0f / 3.0f },
    { "3/4", 0.75f },
    { "1x",  1.0f },
    { "4/3", 4.0f / 3.0f },
    { "3/2", 1.5f },
    { "2x",  2.0f }
}};

inline constexpr std::array<int, kMaxTaps> kDefaultTapSubdivIndices {
    2, 3, 5, 7, 8, 10, 11, 12, 13, 14, 2, 5, 7, 8, 10, 11
};

// C1-smooth, strictly monotonic Padé [3/2] tanh approximation (~10x faster than libm tanhf).
inline float fastTanh (float x) noexcept
{
    if (! std::isfinite (x))
        return 0.0f;
    if (x >= 3.0f)  return 1.0f;
    if (x <= -3.0f) return -1.0f;
    const float x2 = x * x;
    return x * (27.0f + x2) / (27.0f + 9.0f * x2);
}

// Division-free C1-smooth cubic soft clipper (exact unity slope at 0, saturates smoothly at +-1 for |x| >= 1.5).
// Ideal inside tight IIR filter feedback loops where float division sits on the critical dependency path.
inline float fastSoftClipNoDiv (float x) noexcept
{
    const float c = juce::jlimit (-1.5f, 1.5f, x);
    return c * (1.0f - (4.0f / 27.0f) * c * c);
}

inline int nextPowerOfTwo (int v) noexcept
{
    int p = 1;
    while (p < v && p < (1 << 28))
        p <<= 1;
    return p;
}

// Fast block-level NaN/Inf/runaway guard + peak detector (returns max(|l|, |r|) across block).
// Uses 4-wide NEON SIMD on ARM64 (~4ns for 128 samples) and falls back to elementwise sanitize only on bad values.
inline float sanitizeBlockIfNeeded (float* l, float* r, int n) noexcept
{
    float acc = 0.0f;
    float mx = 0.0f;
    int i = 0;
   #if MEGADELAY_NEON
    float32x4_t vAcc = vdupq_n_f32 (0.0f);
    float32x4_t vMax = vdupq_n_f32 (0.0f);
    for (; i + 4 <= n; i += 4)
    {
        const float32x4_t vl = vld1q_f32 (l + i);
        const float32x4_t vr = vld1q_f32 (r + i);
        vAcc = vaddq_f32 (vAcc, vaddq_f32 (vl, vr));
        vMax = vmaxq_f32 (vMax, vmaxq_f32 (vabsq_f32 (vl), vabsq_f32 (vr)));
    }
    acc = vaddvq_f32 (vAcc);
    mx  = vmaxvq_f32 (vMax);
   #elif MEGADELAY_SSE2
    __m128 vAcc = _mm_setzero_ps();
    __m128 vMax = _mm_setzero_ps();
    const __m128 vSignMask = _mm_set1_ps (-0.0f);
    for (; i + 4 <= n; i += 4)
    {
        const __m128 vl = _mm_loadu_ps (l + i);
        const __m128 vr = _mm_loadu_ps (r + i);
        vAcc = _mm_add_ps (vAcc, _mm_add_ps (vl, vr));
        const __m128 al = _mm_andnot_ps (vSignMask, vl);
        const __m128 ar = _mm_andnot_ps (vSignMask, vr);
        vMax = _mm_max_ps (vMax, _mm_max_ps (al, ar));
    }
    __m128 a2 = _mm_add_ps (vAcc, _mm_movehl_ps (vAcc, vAcc));
    a2 = _mm_add_ss (a2, _mm_shuffle_ps (a2, a2, 1));
    acc = _mm_cvtss_f32 (a2);
    __m128 m2 = _mm_max_ps (vMax, _mm_movehl_ps (vMax, vMax));
    m2 = _mm_max_ss (m2, _mm_shuffle_ps (m2, m2, 1));
    mx = _mm_cvtss_f32 (m2);
   #endif
    for (; i < n; ++i)
    {
        const float vl = l[i];
        const float vr = r[i];
        acc += vl + vr;
        const float al = std::abs (vl);
        const float ar = std::abs (vr);
        if (al > mx) mx = al;
        if (ar > mx) mx = ar;
    }
    if (! std::isfinite (acc) || mx > 16.0f)
    {
        mx = 0.0f;
        for (int k = 0; k < n; ++k)
        {
            const float cl = std::isfinite (l[k]) ? juce::jlimit (-16.0f, 16.0f, l[k]) : 0.0f;
            const float cr = std::isfinite (r[k]) ? juce::jlimit (-16.0f, 16.0f, r[k]) : 0.0f;
            l[k] = cl;
            r[k] = cr;
            mx = juce::jmax (mx, std::abs (cl), std::abs (cr));
        }
    }
    return mx;
}

// Precomputed 2e-9 accurate LUTs for ADAA1 antiderivatives (eliminates per-sample libm exp/log1p/tanh/cos
// AND static-local guard checks so ADAA1 inlines cleanly across all call sites).
namespace detail
{
struct AdaaTanhLut
{
    static constexpr int kSize = 2049;
    static constexpr double kDx = 0.005;
    static constexpr double kInvDx = 1.0 / kDx;
    static constexpr double kMaxX = (kSize - 1) * kDx; // 10.24
    static constexpr double kLn2 = 0.693147180559945309417;

    struct Entry { double f1, th; };
    std::array<Entry, kSize> entries {};

    AdaaTanhLut() noexcept
    {
        for (int i = 0; i < kSize; ++i)
        {
            const double x = static_cast<double> (i) * kDx;
            entries[static_cast<size_t> (i)] = { x + std::log1p (std::exp (-2.0 * x)) - kLn2, std::tanh (x) };
        }
    }
};

inline const AdaaTanhLut kAdaaTanhLut {};

struct AdaaSoftClipLut
{
    static constexpr int kSize = 2401;
    static constexpr double kK = 0.72;
    static constexpr double kInvK = 1.0 / kK;
    static constexpr double kInvK2 = 1.0 / (kK * kK);
    static constexpr double kDx = 0.01;
    static constexpr double kInvDx = 1.0 / kDx;
    static constexpr double kMaxX = (kSize - 1) * kDx; // 24.0

    struct Entry { double f1, f0, fp; };
    std::array<Entry, kSize> entries {};

    AdaaSoftClipLut() noexcept
    {
        for (int i = 0; i < kSize; ++i)
        {
            const double x = static_cast<double> (i) * kDx;
            const double d = 1.0 + kK * x;
            entries[static_cast<size_t> (i)] = {
                x * kInvK - std::log1p (kK * x) * kInvK2,
                x / d,
                0.5 / (d * d)
            };
        }
    }
};

inline const AdaaSoftClipLut kAdaaSoftClipLut {};

struct FastSinCosLut
{
    static constexpr int kSize = 512;
    static constexpr int kMask = kSize - 1;
    struct Entry { double s, c; };
    std::array<Entry, kSize + 1> entries {};

    FastSinCosLut() noexcept
    {
        constexpr double kTwoPi = 6.283185307179586476925286766559;
        for (int i = 0; i <= kSize; ++i)
        {
            const double a = (static_cast<double> (i) / static_cast<double> (kSize)) * kTwoPi;
            entries[static_cast<size_t> (i)] = { std::sin (a), std::cos (a) };
        }
    }
};

inline const FastSinCosLut kFastSinCosLut {};
} // namespace detail

// Exact (< 2e-9 error) overflow-free first antiderivative of tanh(x): F1(x) = ln(cosh(x)), zero libm calls
inline double tanhAntiderivative1 (double x) noexcept
{
    const double ax = std::abs (x);
    if (ax >= detail::AdaaTanhLut::kMaxX)
        return ax - detail::AdaaTanhLut::kLn2;
    const int idx = static_cast<int> (ax * detail::AdaaTanhLut::kInvDx + 0.5);
    const double h = ax - static_cast<double> (idx) * detail::AdaaTanhLut::kDx;
    const auto& e = detail::kAdaaTanhLut.entries[static_cast<size_t> (idx)];
    return e.f1 + h * (e.th + 0.5 * (1.0 - e.th * e.th) * h);
}

inline double fastTanhDouble (double x) noexcept
{
    const double ax = std::abs (x);
    if (ax >= detail::AdaaTanhLut::kMaxX)
        return (x >= 0.0) ? 1.0 : -1.0;
    const double pos = ax * detail::AdaaTanhLut::kInvDx;
    const int idx = static_cast<int> (pos);
    const double frac = pos - static_cast<double> (idx);
    const double t0 = detail::kAdaaTanhLut.entries[static_cast<size_t> (idx)].th;
    const double t1 = detail::kAdaaTanhLut.entries[static_cast<size_t> (idx + 1)].th;
    const double r = t0 + frac * (t1 - t0);
    return (x >= 0.0) ? r : -r;
}

// First-order Antiderivative Antialiasing (ADAA1) saturators (zero latency, ~12-18 dB alias suppression at 1x)
struct Adaa1Tanh
{
    void reset() noexcept { x1 = 0.0; f1Prev = 0.0; }

    inline float process (float xIn) noexcept
    {
        const double x = std::isfinite (xIn) ? juce::jlimit (-24.0, 24.0, static_cast<double> (xIn)) : 0.0;
        const double f1 = tanhAntiderivative1 (x);
        const double dx = x - x1;
        const double y = (std::abs (dx) < 1.0e-4)
                             ? fastTanhDouble (0.5 * (x + x1))
                             : ((f1 - f1Prev) / dx);
        x1 = x;
        f1Prev = f1;
        return static_cast<float> (y);
    }

    double x1 = 0.0;
    double f1Prev = 0.0;
};

struct Adaa1SoftClip
{
    // Exact ADAA1 for algebraic soft clip f(x) = x / (1 + k*|x|), k = 0.72 (2.9e-8 LUT, zero libm calls)
    static constexpr double kK = 0.72;

    void reset() noexcept { x1 = 0.0; f1Prev = 0.0; }

    inline float process (float xIn) noexcept
    {
        const double x = std::isfinite (xIn) ? juce::jlimit (-24.0, 24.0, static_cast<double> (xIn)) : 0.0;
        const double ax = std::abs (x);
        const int idx = juce::jmin (detail::AdaaSoftClipLut::kSize - 1,
                                    static_cast<int> (ax * detail::AdaaSoftClipLut::kInvDx + 0.5));
        const double h = ax - static_cast<double> (idx) * detail::AdaaSoftClipLut::kDx;
        const auto& e = detail::kAdaaSoftClipLut.entries[static_cast<size_t> (idx)];
        const double f1 = e.f1 + h * (e.f0 + e.fp * h);
        const double dx = x - x1;
        double y = 0.0;
        if (std::abs (dx) < 1.0e-4)
        {
            const double xm = 0.5 * (x + x1);
            y = xm / (1.0 + kK * std::abs (xm));
        }
        else
        {
            y = (f1 - f1Prev) / dx;
        }
        x1 = x;
        f1Prev = f1;
        return static_cast<float> (y);
    }

    double x1 = 0.0;
    double f1Prev = 0.0;
};

struct Adaa1AsymTube
{
    // Exact ADAA1 for asymmetric triode: f(x) = tanh(1.25*x) for x >= 0, 0.86*tanh(0.92*x) for x < 0
    void reset() noexcept { x1 = 0.0; f1Prev = 0.0; }

    static inline double evalF1 (double x) noexcept
    {
        if (x >= 0.0)
            return tanhAntiderivative1 (1.25 * x) * (1.0 / 1.25);
        return tanhAntiderivative1 (0.92 * x) * (0.86 / 0.92);
    }

    inline float process (float xIn) noexcept
    {
        const double x = std::isfinite (xIn) ? juce::jlimit (-24.0, 24.0, static_cast<double> (xIn)) : 0.0;
        const double f1 = evalF1 (x);
        const double dx = x - x1;
        double y = 0.0;
        if (std::abs (dx) < 1.0e-4)
        {
            const double xm = 0.5 * (x + x1);
            y = (xm >= 0.0) ? fastTanhDouble (1.25 * xm) : (0.86 * fastTanhDouble (0.92 * xm));
        }
        else
        {
            y = (f1 - f1Prev) / dx;
        }
        x1 = x;
        f1Prev = f1;
        return static_cast<float> (y);
    }

    double x1 = 0.0;
    double f1Prev = 0.0;
};

struct Adaa1SinFold
{
    // Exact ADAA1 for sine wavefolder f(x) = sin(x), F1(x) = -cos(x) (table-accelerated, zero libm calls)
    void reset() noexcept { x1 = 0.0; f1Prev = -1.0; }

    static inline double fastCos (double x) noexcept
    {
        constexpr double kInvTwoPi = 0.15915494309189533576888376337251;
        constexpr double kTwoPi = 6.283185307179586476925286766559;
        double u = x * kInvTwoPi;
        u -= std::floor (u);
        const double pos = u * static_cast<double> (detail::FastSinCosLut::kSize);
        const int idx = static_cast<int> (pos + 0.5) & detail::FastSinCosLut::kMask;
        const double a0 = (static_cast<double> (idx) / static_cast<double> (detail::FastSinCosLut::kSize)) * kTwoPi;
        double h = u * kTwoPi - a0;
        if (h > 3.141592653589793) h -= kTwoPi;
        else if (h < -3.141592653589793) h += kTwoPi;
        const auto& e = detail::kFastSinCosLut.entries[static_cast<size_t> (idx)];
        return e.c - h * (e.s + 0.5 * e.c * h);
    }

    static inline double fastSin (double x) noexcept
    {
        return fastCos (x - 1.5707963267948966);
    }

    inline float process (float xIn) noexcept
    {
        const double x = std::isfinite (xIn) ? juce::jlimit (-64.0, 64.0, static_cast<double> (xIn)) : 0.0;
        const double f1 = -fastCos (x);
        const double dx = x - x1;
        const double y = (std::abs (dx) < 1.0e-4)
                             ? fastSin (0.5 * (x + x1))
                             : ((f1 - f1Prev) / dx);
        x1 = x;
        f1Prev = f1;
        return static_cast<float> (y);
    }

    double x1 = 0.0;
    double f1Prev = -1.0;
};

// Compile-time 257-entry LUT for Hann-squared window sin^2(pi * p), p in [0, 1].
namespace detail
{
consteval std::array<float, 257> makeHannSqLut() noexcept
{
    constexpr double kPi = 3.1415926535897932384626433832795;
    std::array<float, 257> lut {};
    for (size_t i = 0; i <= 256; ++i)
    {
        double p = static_cast<double> (i) / 256.0;
        if (p > 0.5)
            p = 1.0 - p;
        const double u = kPi * p; // in [0, pi/2]
        const double u2 = u * u;
        const double s = u * (1.0 - u2 * (1.0 / 6.0
                              - u2 * (1.0 / 120.0
                              - u2 * (1.0 / 5040.0
                              - u2 * (1.0 / 362880.0
                              - u2 * (1.0 / 39916800.0))))));
        lut[i] = static_cast<float> (s * s);
    }
    lut[0] = 0.0f;
    lut[128] = 1.0f;
    lut[256] = 0.0f;
    return lut;
}

inline constexpr std::array<float, 257> kHannSqLut = makeHannSqLut();
} // namespace detail

inline float fastHannSq01 (double p01) noexcept
{
    const double scaled = p01 * 256.0;
    const int idx = static_cast<int> (scaled);
    const float frac = static_cast<float> (scaled - static_cast<double> (idx));
    const size_t i0 = static_cast<size_t> (idx & 255);
    return detail::kHannSqLut[i0] + frac * (detail::kHannSqLut[i0 + 1] - detail::kHannSqLut[i0]);
}

inline float fastHannSq (double phase01) noexcept
{
    if (! std::isfinite (phase01))
        return 0.0f;
    return fastHannSq01 (phase01 - std::floor (phase01));
}

// Ultra-lightweight inline 1-pole 20 Hz stereo DC blocker (zero heap, zero pointer indirection)
struct InlineDcBlocker
{
    void prepare (double sr, double cutoffHz = 20.0) noexcept
    {
        const double safeSr = sr > 0.0 ? sr : 44100.0;
        r = static_cast<float> (juce::jlimit (0.90, 0.9999, std::exp (-juce::MathConstants<double>::twoPi * cutoffHz / safeSr)));
        reset();
    }
    void reset() noexcept { x1 = 0.0f; y1 = 0.0f; }
    inline float processSample (float x) noexcept
    {
        const float y = x - x1 + r * y1;
        x1 = x;
        y1 = y;
        return y;
    }
    void snapToZero() noexcept
    {
        if (! std::isfinite (x1) || std::abs (x1) < 1.0e-20f || std::abs (x1) > 64.0f) x1 = 0.0f;
        if (! std::isfinite (y1) || std::abs (y1) < 1.0e-20f || std::abs (y1) > 64.0f) y1 = 0.0f;
    }
    float r = 0.9973f;
    float x1 = 0.0f;
    float y1 = 0.0f;
};

// Zero-overhead inline stereo Zavalishin TPT State-Variable Filter (matches juce::dsp::StateVariableTPTFilter<float>).
struct InlineStereoTptSvf
{
    void prepare (double sr) noexcept
    {
        sampleRate = sr > 0.0 ? sr : 44100.0;
        reset();
        setParams (1000.0f, 0.70710678f);
    }

    void reset() noexcept
    {
        s1L = s2L = s1R = s2R = 0.0f;
        hasPrevParams = false;
        coeffDirty = false;
    }

    void setParams (float cutoffHz, float q) noexcept
    {
        const double safeFc = juce::jlimit (10.0, sampleRate * 0.49,
                                            std::isfinite (cutoffHz) ? static_cast<double> (cutoffHz) : 1000.0);
        const double safeQ  = juce::jlimit (0.1, 40.0,
                                            std::isfinite (q) ? static_cast<double> (q) : 0.70710678);
        const float nextG  = static_cast<float> (std::tan (juce::MathConstants<double>::pi * safeFc / sampleRate));
        const float nextR2 = static_cast<float> (1.0 / safeQ);
        if (! hasPrevParams)
        {
            prevG = nextG;
            prevR2 = nextR2;
            hasPrevParams = true;
            coeffDirty = false;
        }
        else if (std::abs (nextG - prevG) > 1.0e-5f || std::abs (nextR2 - prevR2) > 1.0e-5f)
        {
            coeffDirty = true;
        }
        g = nextG;
        R2 = nextR2;
        gPlusR2 = g + R2;
        h  = static_cast<float> (1.0 / (1.0 + static_cast<double> (R2) * static_cast<double> (g)
                                            + static_cast<double> (g) * static_cast<double> (g)));
    }

    inline void commitSmoothedParams() noexcept
    {
        prevG = g;
        prevR2 = R2;
        coeffDirty = false;
    }

    inline void flushState() noexcept
    {
        auto clean = [] (float& v) noexcept
        {
            if (! std::isfinite (v) || std::abs (v) < 1.0e-20f)
                v = 0.0f;
        };
        clean (s1L); clean (s2L);
        clean (s1R); clean (s2R);
    }

   #if MEGADELAY_NEON
    // Full 24-bit IEEE float reciprocal via 1 Newton-Raphson step (~2 cycles, zero fdiv stall).
    static inline float32x2_t fastRecip2 (float32x2_t d) noexcept
    {
        float32x2_t est = vrecpe_f32 (d);
        est = vmul_f32 (est, vrecps_f32 (d, est));
        return vmul_f32 (est, vrecps_f32 (d, est));
    }
    static inline float fastRecip1 (float d) noexcept
    {
        return vget_lane_f32 (fastRecip2 (vdup_n_f32 (d)), 0);
    }
   #elif MEGADELAY_SSE2
    static inline float fastRecip1 (float d) noexcept
    {
        const __m128 vd = _mm_set_ss (d);
        __m128 est = _mm_rcp_ss (vd);
        est = _mm_sub_ss (_mm_add_ss (est, est), _mm_mul_ss (vd, _mm_mul_ss (est, est)));
        return _mm_cvtss_f32 (est);
    }
   #else
    static inline float fastRecip1 (float d) noexcept { return 1.0f / d; }
   #endif

    inline void processLowpass (float* l, float* r, int n, bool alreadySanitized = false) noexcept
    {
        if (! alreadySanitized)
            sanitizeBlockIfNeeded (l, r, n);
        if (coeffDirty && n > 1)
        {
            const float invN = 1.0f / static_cast<float> (n);
            const float dg = (g - prevG) * invN;
            const float dR2 = (R2 - prevR2) * invN;
            float cg = prevG, cR2 = prevR2;
           #if MEGADELAY_NEON
            float32x2_t vs1 = { s1L, s1R };
            float32x2_t vs2 = { s2L, s2R };
            for (int i = 0; i < n; ++i)
            {
                cg += dg; cR2 += dR2;
                const float cgR2 = cg + cR2;
                const float ch = fastRecip1 (1.0f + cg * cgR2);
                const float32x2_t vg = vdup_n_f32 (cg);
                const float32x2_t vgR2 = vdup_n_f32 (cgR2);
                const float32x2_t vh = vdup_n_f32 (ch);
                const float32x2_t vx = { l[i], r[i] };
                const float32x2_t vHp = vmul_f32 (vh, vsub_f32 (vfms_f32 (vx, vs1, vgR2), vs2));
                const float32x2_t vBp = vfma_f32 (vs1, vHp, vg);
                vs1 = vfma_f32 (vBp, vHp, vg);
                const float32x2_t vLp = vfma_f32 (vs2, vBp, vg);
                vs2 = vfma_f32 (vLp, vBp, vg);
                l[i] = vget_lane_f32 (vLp, 0);
                r[i] = vget_lane_f32 (vLp, 1);
            }
            s1L = vget_lane_f32 (vs1, 0); s1R = vget_lane_f32 (vs1, 1);
            s2L = vget_lane_f32 (vs2, 0); s2R = vget_lane_f32 (vs2, 1);
           #else
            float ls1L = s1L, ls2L = s2L, ls1R = s1R, ls2R = s2R;
            for (int i = 0; i < n; ++i)
            {
                cg += dg; cR2 += dR2;
                const float cgR2 = cg + cR2;
                const float ch = fastRecip1 (1.0f + cg * cgR2);
                const float yHpL = ch * (l[i] - ls1L * cgR2 - ls2L);
                const float yBpL = yHpL * cg + ls1L;
                ls1L = yHpL * cg + yBpL;
                const float yLpL = yBpL * cg + ls2L;
                ls2L = yBpL * cg + yLpL;
                l[i] = yLpL;

                const float yHpR = ch * (r[i] - ls1R * cgR2 - ls2R);
                const float yBpR = yHpR * cg + ls1R;
                ls1R = yHpR * cg + yBpR;
                const float yLpR = yBpR * cg + ls2R;
                ls2R = yBpR * cg + yLpR;
                r[i] = yLpR;
            }
            s1L = ls1L; s2L = ls2L; s1R = ls1R; s2R = ls2R;
           #endif
            commitSmoothedParams();
            flushState();
            return;
        }
        commitSmoothedParams();
       #if MEGADELAY_NEON
        const float32x2_t vg = vdup_n_f32 (g);
        const float32x2_t vgR2 = vdup_n_f32 (gPlusR2);
        const float32x2_t vh = vdup_n_f32 (h);
        float32x2_t vs1 = { s1L, s1R };
        float32x2_t vs2 = { s2L, s2R };
        for (int i = 0; i < n; ++i)
        {
            const float32x2_t vx = { l[i], r[i] };
            const float32x2_t vHp = vmul_f32 (vh, vsub_f32 (vfms_f32 (vx, vs1, vgR2), vs2));
            const float32x2_t vBp = vfma_f32 (vs1, vHp, vg);
            vs1 = vfma_f32 (vBp, vHp, vg);
            const float32x2_t vLp = vfma_f32 (vs2, vBp, vg);
            vs2 = vfma_f32 (vLp, vBp, vg);
            l[i] = vget_lane_f32 (vLp, 0);
            r[i] = vget_lane_f32 (vLp, 1);
        }
        s1L = vget_lane_f32 (vs1, 0); s1R = vget_lane_f32 (vs1, 1);
        s2L = vget_lane_f32 (vs2, 0); s2R = vget_lane_f32 (vs2, 1);
       #else
        const float lg = g, lgR2 = gPlusR2, lh = h;
        float ls1L = s1L, ls2L = s2L, ls1R = s1R, ls2R = s2R;
        for (int i = 0; i < n; ++i)
        {
            const float xL = l[i];
            const float yHpL = lh * (xL - ls1L * lgR2 - ls2L);
            const float yBpL = yHpL * lg + ls1L;
            ls1L = yHpL * lg + yBpL;
            const float yLpL = yBpL * lg + ls2L;
            ls2L = yBpL * lg + yLpL;
            l[i] = yLpL;

            const float xR = r[i];
            const float yHpR = lh * (xR - ls1R * lgR2 - ls2R);
            const float yBpR = yHpR * lg + ls1R;
            ls1R = yHpR * lg + yBpR;
            const float yLpR = yBpR * lg + ls2R;
            ls2R = yBpR * lg + yLpR;
            r[i] = yLpR;
        }
        s1L = ls1L; s2L = ls2L;
        s1R = ls1R; s2R = ls2R;
       #endif
        flushState();
    }

    inline void processHighpass (float* l, float* r, int n, bool alreadySanitized = false) noexcept
    {
        if (! alreadySanitized)
            sanitizeBlockIfNeeded (l, r, n);
        if (coeffDirty && n > 1)
        {
            const float invN = 1.0f / static_cast<float> (n);
            const float dg = (g - prevG) * invN;
            const float dR2 = (R2 - prevR2) * invN;
            float cg = prevG, cR2 = prevR2;
           #if MEGADELAY_NEON
            float32x2_t vs1 = { s1L, s1R };
            float32x2_t vs2 = { s2L, s2R };
            for (int i = 0; i < n; ++i)
            {
                cg += dg; cR2 += dR2;
                const float cgR2 = cg + cR2;
                const float ch = fastRecip1 (1.0f + cg * cgR2);
                const float32x2_t vg = vdup_n_f32 (cg);
                const float32x2_t vgR2 = vdup_n_f32 (cgR2);
                const float32x2_t vh = vdup_n_f32 (ch);
                const float32x2_t vx = { l[i], r[i] };
                const float32x2_t vHp = vmul_f32 (vh, vsub_f32 (vfms_f32 (vx, vs1, vgR2), vs2));
                const float32x2_t vBp = vfma_f32 (vs1, vHp, vg);
                vs1 = vfma_f32 (vBp, vHp, vg);
                const float32x2_t vLp = vfma_f32 (vs2, vBp, vg);
                vs2 = vfma_f32 (vLp, vBp, vg);
                l[i] = vget_lane_f32 (vHp, 0);
                r[i] = vget_lane_f32 (vHp, 1);
            }
            s1L = vget_lane_f32 (vs1, 0); s1R = vget_lane_f32 (vs1, 1);
            s2L = vget_lane_f32 (vs2, 0); s2R = vget_lane_f32 (vs2, 1);
           #else
            float ls1L = s1L, ls2L = s2L, ls1R = s1R, ls2R = s2R;
            for (int i = 0; i < n; ++i)
            {
                cg += dg; cR2 += dR2;
                const float cgR2 = cg + cR2;
                const float ch = fastRecip1 (1.0f + cg * cgR2);
                const float yHpL = ch * (l[i] - ls1L * cgR2 - ls2L);
                const float yBpL = yHpL * cg + ls1L;
                ls1L = yHpL * cg + yBpL;
                const float yLpL = yBpL * cg + ls2L;
                ls2L = yBpL * cg + yLpL;
                l[i] = yHpL;

                const float yHpR = ch * (r[i] - ls1R * cgR2 - ls2R);
                const float yBpR = yHpR * cg + ls1R;
                ls1R = yHpR * cg + yBpR;
                const float yLpR = yBpR * cg + ls2R;
                ls2R = yBpR * cg + yLpR;
                r[i] = yHpR;
            }
            s1L = ls1L; s2L = ls2L; s1R = ls1R; s2R = ls2R;
           #endif
            commitSmoothedParams();
            flushState();
            return;
        }
        commitSmoothedParams();
       #if MEGADELAY_NEON
        const float32x2_t vg = vdup_n_f32 (g);
        const float32x2_t vgR2 = vdup_n_f32 (gPlusR2);
        const float32x2_t vh = vdup_n_f32 (h);
        float32x2_t vs1 = { s1L, s1R };
        float32x2_t vs2 = { s2L, s2R };
        for (int i = 0; i < n; ++i)
        {
            const float32x2_t vx = { l[i], r[i] };
            const float32x2_t vHp = vmul_f32 (vh, vsub_f32 (vfms_f32 (vx, vs1, vgR2), vs2));
            const float32x2_t vBp = vfma_f32 (vs1, vHp, vg);
            vs1 = vfma_f32 (vBp, vHp, vg);
            const float32x2_t vLp = vfma_f32 (vs2, vBp, vg);
            vs2 = vfma_f32 (vLp, vBp, vg);
            l[i] = vget_lane_f32 (vHp, 0);
            r[i] = vget_lane_f32 (vHp, 1);
        }
        s1L = vget_lane_f32 (vs1, 0); s1R = vget_lane_f32 (vs1, 1);
        s2L = vget_lane_f32 (vs2, 0); s2R = vget_lane_f32 (vs2, 1);
       #else
        const float lg = g, lgR2 = gPlusR2, lh = h;
        float ls1L = s1L, ls2L = s2L, ls1R = s1R, ls2R = s2R;
        for (int i = 0; i < n; ++i)
        {
            const float xL = l[i];
            const float yHpL = lh * (xL - ls1L * lgR2 - ls2L);
            const float yBpL = yHpL * lg + ls1L;
            ls1L = yHpL * lg + yBpL;
            const float yLpL = yBpL * lg + ls2L;
            ls2L = yBpL * lg + yLpL;
            l[i] = yHpL;

            const float xR = r[i];
            const float yHpR = lh * (xR - ls1R * lgR2 - ls2R);
            const float yBpR = yHpR * lg + ls1R;
            ls1R = yHpR * lg + yBpR;
            const float yLpR = yBpR * lg + ls2R;
            ls2R = yBpR * lg + yLpR;
            r[i] = yHpR;
        }
        s1L = ls1L; s2L = ls2L;
        s1R = ls1R; s2R = ls2R;
       #endif
        flushState();
    }

    inline void processBandpass (float* l, float* r, int n, bool alreadySanitized = false) noexcept
    {
        if (! alreadySanitized)
            sanitizeBlockIfNeeded (l, r, n);
        if (coeffDirty && n > 1)
        {
            const float invN = 1.0f / static_cast<float> (n);
            const float dg = (g - prevG) * invN;
            const float dR2 = (R2 - prevR2) * invN;
            float cg = prevG, cR2 = prevR2;
           #if MEGADELAY_NEON
            float32x2_t vs1 = { s1L, s1R };
            float32x2_t vs2 = { s2L, s2R };
            for (int i = 0; i < n; ++i)
            {
                cg += dg; cR2 += dR2;
                const float cgR2 = cg + cR2;
                const float ch = fastRecip1 (1.0f + cg * cgR2);
                const float32x2_t vg = vdup_n_f32 (cg);
                const float32x2_t vgR2 = vdup_n_f32 (cgR2);
                const float32x2_t vh = vdup_n_f32 (ch);
                const float32x2_t vx = { l[i], r[i] };
                const float32x2_t vHp = vmul_f32 (vh, vsub_f32 (vfms_f32 (vx, vs1, vgR2), vs2));
                const float32x2_t vBp = vfma_f32 (vs1, vHp, vg);
                vs1 = vfma_f32 (vBp, vHp, vg);
                const float32x2_t vLp = vfma_f32 (vs2, vBp, vg);
                vs2 = vfma_f32 (vLp, vBp, vg);
                l[i] = vget_lane_f32 (vBp, 0);
                r[i] = vget_lane_f32 (vBp, 1);
            }
            s1L = vget_lane_f32 (vs1, 0); s1R = vget_lane_f32 (vs1, 1);
            s2L = vget_lane_f32 (vs2, 0); s2R = vget_lane_f32 (vs2, 1);
           #else
            float ls1L = s1L, ls2L = s2L, ls1R = s1R, ls2R = s2R;
            for (int i = 0; i < n; ++i)
            {
                cg += dg; cR2 += dR2;
                const float cgR2 = cg + cR2;
                const float ch = fastRecip1 (1.0f + cg * cgR2);
                const float yHpL = ch * (l[i] - ls1L * cgR2 - ls2L);
                const float yBpL = yHpL * cg + ls1L;
                ls1L = yHpL * cg + yBpL;
                const float yLpL = yBpL * cg + ls2L;
                ls2L = yBpL * cg + yLpL;
                l[i] = yBpL;

                const float yHpR = ch * (r[i] - ls1R * cgR2 - ls2R);
                const float yBpR = yHpR * cg + ls1R;
                ls1R = yHpR * cg + yBpR;
                const float yLpR = yBpR * cg + ls2R;
                ls2R = yBpR * cg + yLpR;
                r[i] = yBpR;
            }
            s1L = ls1L; s2L = ls2L; s1R = ls1R; s2R = ls2R;
           #endif
            commitSmoothedParams();
            flushState();
            return;
        }
        commitSmoothedParams();
       #if MEGADELAY_NEON
        const float32x2_t vg = vdup_n_f32 (g);
        const float32x2_t vgR2 = vdup_n_f32 (gPlusR2);
        const float32x2_t vh = vdup_n_f32 (h);
        float32x2_t vs1 = { s1L, s1R };
        float32x2_t vs2 = { s2L, s2R };
        for (int i = 0; i < n; ++i)
        {
            const float32x2_t vx = { l[i], r[i] };
            const float32x2_t vHp = vmul_f32 (vh, vsub_f32 (vfms_f32 (vx, vs1, vgR2), vs2));
            const float32x2_t vBp = vfma_f32 (vs1, vHp, vg);
            vs1 = vfma_f32 (vBp, vHp, vg);
            const float32x2_t vLp = vfma_f32 (vs2, vBp, vg);
            vs2 = vfma_f32 (vLp, vBp, vg);
            l[i] = vget_lane_f32 (vBp, 0);
            r[i] = vget_lane_f32 (vBp, 1);
        }
        s1L = vget_lane_f32 (vs1, 0); s1R = vget_lane_f32 (vs1, 1);
        s2L = vget_lane_f32 (vs2, 0); s2R = vget_lane_f32 (vs2, 1);
       #else
        const float lg = g, lgR2 = gPlusR2, lh = h;
        float ls1L = s1L, ls2L = s2L, ls1R = s1R, ls2R = s2R;
        for (int i = 0; i < n; ++i)
        {
            const float xL = l[i];
            const float yHpL = lh * (xL - ls1L * lgR2 - ls2L);
            const float yBpL = yHpL * lg + ls1L;
            ls1L = yHpL * lg + yBpL;
            const float yLpL = yBpL * lg + ls2L;
            ls2L = yBpL * lg + yLpL;
            l[i] = yBpL;

            const float xR = r[i];
            const float yHpR = lh * (xR - ls1R * lgR2 - ls2R);
            const float yBpR = yHpR * lg + ls1R;
            ls1R = yHpR * lg + yBpR;
            const float yLpR = yBpR * lg + ls2R;
            ls2R = yBpR * lg + yLpR;
            r[i] = yBpR;
        }
        s1L = ls1L; s2L = ls2L;
        s1R = ls1R; s2R = ls2R;
       #endif
        flushState();
    }

    inline void processLowpassMix (float* l, float* r, int n, float wetMix, bool alreadySanitized = false) noexcept
    {
        if (! alreadySanitized)
            sanitizeBlockIfNeeded (l, r, n);
        if (coeffDirty && n > 1)
        {
            const float invN = 1.0f / static_cast<float> (n);
            const float dg = (g - prevG) * invN;
            const float dR2 = (R2 - prevR2) * invN;
            float cg = prevG, cR2 = prevR2;
           #if MEGADELAY_NEON
            const float32x2_t vDry = vdup_n_f32 (1.0f - wetMix);
            const float32x2_t vWet = vdup_n_f32 (wetMix);
            float32x2_t vs1 = { s1L, s1R };
            float32x2_t vs2 = { s2L, s2R };
            for (int i = 0; i < n; ++i)
            {
                cg += dg; cR2 += dR2;
                const float cgR2 = cg + cR2;
                const float ch = fastRecip1 (1.0f + cg * cgR2);
                const float32x2_t vg = vdup_n_f32 (cg);
                const float32x2_t vgR2 = vdup_n_f32 (cgR2);
                const float32x2_t vh = vdup_n_f32 (ch);
                const float32x2_t vx = { l[i], r[i] };
                const float32x2_t vHp = vmul_f32 (vh, vsub_f32 (vfms_f32 (vx, vs1, vgR2), vs2));
                const float32x2_t vBp = vfma_f32 (vs1, vHp, vg);
                vs1 = vfma_f32 (vBp, vHp, vg);
                const float32x2_t vLp = vfma_f32 (vs2, vBp, vg);
                vs2 = vfma_f32 (vLp, vBp, vg);
                const float32x2_t vOut = vfma_f32 (vmul_f32 (vx, vDry), vLp, vWet);
                l[i] = vget_lane_f32 (vOut, 0);
                r[i] = vget_lane_f32 (vOut, 1);
            }
            s1L = vget_lane_f32 (vs1, 0); s1R = vget_lane_f32 (vs1, 1);
            s2L = vget_lane_f32 (vs2, 0); s2R = vget_lane_f32 (vs2, 1);
           #else
            const float dryMix = 1.0f - wetMix;
            float ls1L = s1L, ls2L = s2L, ls1R = s1R, ls2R = s2R;
            for (int i = 0; i < n; ++i)
            {
                cg += dg; cR2 += dR2;
                const float cgR2 = cg + cR2;
                const float ch = fastRecip1 (1.0f + cg * cgR2);
                const float xL = l[i];
                const float yHpL = ch * (xL - ls1L * cgR2 - ls2L);
                const float yBpL = yHpL * cg + ls1L;
                ls1L = yHpL * cg + yBpL;
                const float yLpL = yBpL * cg + ls2L;
                ls2L = yBpL * cg + yLpL;
                l[i] = xL * dryMix + yLpL * wetMix;

                const float xR = r[i];
                const float yHpR = ch * (xR - ls1R * cgR2 - ls2R);
                const float yBpR = yHpR * cg + ls1R;
                ls1R = yHpR * cg + yBpR;
                const float yLpR = yBpR * cg + ls2R;
                ls2R = yBpR * cg + yLpR;
                r[i] = xR * dryMix + yLpR * wetMix;
            }
            s1L = ls1L; s2L = ls2L; s1R = ls1R; s2R = ls2R;
           #endif
            commitSmoothedParams();
            flushState();
            return;
        }
        commitSmoothedParams();
       #if MEGADELAY_NEON
        const float32x2_t vg = vdup_n_f32 (g);
        const float32x2_t vgR2 = vdup_n_f32 (gPlusR2);
        const float32x2_t vh = vdup_n_f32 (h);
        const float32x2_t vDry = vdup_n_f32 (1.0f - wetMix);
        const float32x2_t vWet = vdup_n_f32 (wetMix);
        float32x2_t vs1 = { s1L, s1R };
        float32x2_t vs2 = { s2L, s2R };
        for (int i = 0; i < n; ++i)
        {
            const float32x2_t vx = { l[i], r[i] };
            const float32x2_t vHp = vmul_f32 (vh, vsub_f32 (vfms_f32 (vx, vs1, vgR2), vs2));
            const float32x2_t vBp = vfma_f32 (vs1, vHp, vg);
            vs1 = vfma_f32 (vBp, vHp, vg);
            const float32x2_t vLp = vfma_f32 (vs2, vBp, vg);
            vs2 = vfma_f32 (vLp, vBp, vg);
            const float32x2_t vOut = vfma_f32 (vmul_f32 (vx, vDry), vLp, vWet);
            l[i] = vget_lane_f32 (vOut, 0);
            r[i] = vget_lane_f32 (vOut, 1);
        }
        s1L = vget_lane_f32 (vs1, 0); s1R = vget_lane_f32 (vs1, 1);
        s2L = vget_lane_f32 (vs2, 0); s2R = vget_lane_f32 (vs2, 1);
       #else
        const float lg = g, lgR2 = gPlusR2, lh = h;
        const float dryMix = 1.0f - wetMix;
        float ls1L = s1L, ls2L = s2L, ls1R = s1R, ls2R = s2R;
        for (int i = 0; i < n; ++i)
        {
            const float xL = l[i];
            const float yHpL = lh * (xL - ls1L * lgR2 - ls2L);
            const float yBpL = yHpL * lg + ls1L;
            ls1L = yHpL * lg + yBpL;
            const float yLpL = yBpL * lg + ls2L;
            ls2L = yBpL * lg + yLpL;
            l[i] = xL * dryMix + yLpL * wetMix;

            const float xR = r[i];
            const float yHpR = lh * (xR - ls1R * lgR2 - ls2R);
            const float yBpR = yHpR * lg + ls1R;
            ls1R = yHpR * lg + yBpR;
            const float yLpR = yBpR * lg + ls2R;
            ls2R = yBpR * lg + yLpR;
            r[i] = xR * dryMix + yLpR * wetMix;
        }
        s1L = ls1L; s2L = ls2L;
        s1R = ls1R; s2R = ls2R;
       #endif
        flushState();
    }

    inline void processSaturatedMode (float* l, float* r, int n, int outMode, float satDrive, bool alreadySanitized = false) noexcept
    {
        // Division-free 1-clip-per-stage OTA SVF resonance saturation (Zavalishin/Cytomic topology, outMode: 0=LP, 1=HP, 2=BP)
        if (! alreadySanitized)
            sanitizeBlockIfNeeded (l, r, n);
        const float drv = juce::jlimit (0.5f, 2.2f, satDrive);
        const float lim = 1.5f / drv;
        const float kCube = (4.0f / 27.0f) * drv * drv;

        if (coeffDirty && n > 1)
        {
            const float invN = 1.0f / static_cast<float> (n);
            const float dg = (g - prevG) * invN;
            const float dR2 = (R2 - prevR2) * invN;
            float cg = prevG, cR2 = prevR2;
           #if MEGADELAY_NEON
            const float32x2_t vLimPos = vdup_n_f32 (lim);
            const float32x2_t vLimNeg = vdup_n_f32 (-lim);
            const float32x2_t vK = vdup_n_f32 (kCube);
            const float32x2_t vOne = vdup_n_f32 (1.0f);
            auto clipVec = [vLimPos, vLimNeg, vK, vOne] (float32x2_t x) noexcept -> float32x2_t
            {
                const float32x2_t c = vmin_f32 (vLimPos, vmax_f32 (vLimNeg, x));
                return vmul_f32 (c, vfms_f32 (vOne, vK, vmul_f32 (c, c)));
            };
            float32x2_t vs1 = { s1L, s1R };
            float32x2_t vs2 = { s2L, s2R };
            auto runSweep = [&] (auto selectMode) noexcept
            {
                for (int i = 0; i < n; ++i)
                {
                    cg += dg; cR2 += dR2;
                    const float cgR2 = cg + cR2;
                    const float ch = fastRecip1 (1.0f + cg * cgR2);
                    const float32x2_t vg = vdup_n_f32 (cg);
                    const float32x2_t vgR2 = vdup_n_f32 (cgR2);
                    const float32x2_t vh = vdup_n_f32 (ch);
                    const float32x2_t vx = { l[i], r[i] };
                    const float32x2_t vHp = vmul_f32 (vh, vsub_f32 (vfms_f32 (vx, vs1, vgR2), vs2));
                    const float32x2_t vBp = clipVec (vfma_f32 (vs1, vHp, vg));
                    vs1 = vfma_f32 (vBp, vHp, vg);
                    const float32x2_t vLp = vfma_f32 (vs2, vBp, vg);
                    vs2 = vfma_f32 (vLp, vBp, vg);
                    const float32x2_t vOut = selectMode (vLp, vHp, vBp);
                    l[i] = vget_lane_f32 (vOut, 0);
                    r[i] = vget_lane_f32 (vOut, 1);
                }
            };
            if (outMode == 0)      runSweep ([] (float32x2_t lp, float32x2_t, float32x2_t) noexcept { return lp; });
            else if (outMode == 1) runSweep ([] (float32x2_t, float32x2_t hp, float32x2_t) noexcept { return hp; });
            else                   runSweep ([] (float32x2_t, float32x2_t, float32x2_t bp) noexcept { return bp; });
            s1L = vget_lane_f32 (vs1, 0); s1R = vget_lane_f32 (vs1, 1);
            s2L = vget_lane_f32 (vs2, 0); s2R = vget_lane_f32 (vs2, 1);
           #elif MEGADELAY_SSE2
            const __m128 vLimPos = _mm_set1_ps (lim);
            const __m128 vLimNeg = _mm_set1_ps (-lim);
            const __m128 vK = _mm_set1_ps (kCube);
            const __m128 vOne = _mm_set1_ps (1.0f);
            auto clipVec = [vLimPos, vLimNeg, vK, vOne] (__m128 x) noexcept -> __m128
            {
                const __m128 c = _mm_min_ps (vLimPos, _mm_max_ps (vLimNeg, x));
                return _mm_mul_ps (c, _mm_sub_ps (vOne, _mm_mul_ps (vK, _mm_mul_ps (c, c))));
            };
            __m128 vs1 = _mm_setr_ps (s1L, s1R, 0.0f, 0.0f);
            __m128 vs2 = _mm_setr_ps (s2L, s2R, 0.0f, 0.0f);
            auto runSweep = [&] (auto selectMode) noexcept
            {
                for (int i = 0; i < n; ++i)
                {
                    cg += dg; cR2 += dR2;
                    const float cgR2 = cg + cR2;
                    const float ch = fastRecip1 (1.0f + cg * cgR2);
                    const __m128 vg = _mm_set1_ps (cg);
                    const __m128 vgR2 = _mm_set1_ps (cgR2);
                    const __m128 vh = _mm_set1_ps (ch);
                    const __m128 vx = _mm_setr_ps (l[i], r[i], 0.0f, 0.0f);
                    const __m128 vHp = _mm_mul_ps (vh, _mm_sub_ps (_mm_sub_ps (vx, _mm_mul_ps (vs1, vgR2)), vs2));
                    const __m128 vBp = clipVec (_mm_add_ps (vs1, _mm_mul_ps (vHp, vg)));
                    vs1 = _mm_add_ps (vBp, _mm_mul_ps (vHp, vg));
                    const __m128 vLp = _mm_add_ps (vs2, _mm_mul_ps (vBp, vg));
                    vs2 = _mm_add_ps (vLp, _mm_mul_ps (vBp, vg));
                    const __m128 vOut = selectMode (vLp, vHp, vBp);
                    l[i] = _mm_cvtss_f32 (vOut);
                    r[i] = _mm_cvtss_f32 (_mm_shuffle_ps (vOut, vOut, 1));
                }
            };
            if (outMode == 0)      runSweep ([] (__m128 lp, __m128, __m128) noexcept { return lp; });
            else if (outMode == 1) runSweep ([] (__m128, __m128 hp, __m128) noexcept { return hp; });
            else                   runSweep ([] (__m128, __m128, __m128 bp) noexcept { return bp; });
            s1L = _mm_cvtss_f32 (vs1); s1R = _mm_cvtss_f32 (_mm_shuffle_ps (vs1, vs1, 1));
            s2L = _mm_cvtss_f32 (vs2); s2R = _mm_cvtss_f32 (_mm_shuffle_ps (vs2, vs2, 1));
           #else
            auto clipSc = [lim, kCube] (float x) noexcept -> float
            {
                const float c = juce::jlimit (-lim, lim, x);
                return c * (1.0f - kCube * c * c);
            };
            float ls1L = s1L, ls2L = s2L, ls1R = s1R, ls2R = s2R;
            auto runSweep = [&] (auto selectMode) noexcept
            {
                for (int i = 0; i < n; ++i)
                {
                    cg += dg; cR2 += dR2;
                    const float cgR2 = cg + cR2;
                    const float ch = fastRecip1 (1.0f + cg * cgR2);
                    const float yHpL = ch * (l[i] - ls1L * cgR2 - ls2L);
                    const float yBpL = clipSc (yHpL * cg + ls1L);
                    ls1L = yHpL * cg + yBpL;
                    const float yLpL = yBpL * cg + ls2L;
                    ls2L = yBpL * cg + yLpL;
                    l[i] = selectMode (yLpL, yHpL, yBpL);

                    const float yHpR = ch * (r[i] - ls1R * cgR2 - ls2R);
                    const float yBpR = clipSc (yHpR * cg + ls1R);
                    ls1R = yHpR * cg + yBpR;
                    const float yLpR = yBpR * cg + ls2R;
                    ls2R = yBpR * cg + yLpR;
                    r[i] = selectMode (yLpR, yHpR, yBpR);
                }
            };
            if (outMode == 0)      runSweep ([] (float lp, float, float) noexcept { return lp; });
            else if (outMode == 1) runSweep ([] (float, float hp, float) noexcept { return hp; });
            else                   runSweep ([] (float, float, float bp) noexcept { return bp; });
            s1L = ls1L; s2L = ls2L; s1R = ls1R; s2R = ls2R;
           #endif
            commitSmoothedParams();
            flushState();
            return;
        }
        commitSmoothedParams();

       #if MEGADELAY_NEON
        const float32x2_t vg = vdup_n_f32 (g);
        const float32x2_t vgR2 = vdup_n_f32 (gPlusR2);
        const float32x2_t vh = vdup_n_f32 (h);
        const float32x2_t vLimPos = vdup_n_f32 (lim);
        const float32x2_t vLimNeg = vdup_n_f32 (-lim);
        const float32x2_t vK = vdup_n_f32 (kCube);
        const float32x2_t vOne = vdup_n_f32 (1.0f);
        auto clipVec = [vLimPos, vLimNeg, vK, vOne] (float32x2_t x) noexcept -> float32x2_t
        {
            const float32x2_t c = vmin_f32 (vLimPos, vmax_f32 (vLimNeg, x));
            return vmul_f32 (c, vfms_f32 (vOne, vK, vmul_f32 (c, c)));
        };
        float32x2_t vs1 = { s1L, s1R };
        float32x2_t vs2 = { s2L, s2R };
        auto runSteady = [&] (auto selectMode) noexcept
        {
            for (int i = 0; i < n; ++i)
            {
                const float32x2_t vx = { l[i], r[i] };
                const float32x2_t vHp = vmul_f32 (vh, vsub_f32 (vfms_f32 (vx, vs1, vgR2), vs2));
                const float32x2_t vBp = clipVec (vfma_f32 (vs1, vHp, vg));
                vs1 = vfma_f32 (vBp, vHp, vg);
                const float32x2_t vLp = vfma_f32 (vs2, vBp, vg);
                vs2 = vfma_f32 (vLp, vBp, vg);
                const float32x2_t vOut = selectMode (vLp, vHp, vBp);
                l[i] = vget_lane_f32 (vOut, 0);
                r[i] = vget_lane_f32 (vOut, 1);
            }
        };
        if (outMode == 0)      runSteady ([] (float32x2_t lp, float32x2_t, float32x2_t) noexcept { return lp; });
        else if (outMode == 1) runSteady ([] (float32x2_t, float32x2_t hp, float32x2_t) noexcept { return hp; });
        else                   runSteady ([] (float32x2_t, float32x2_t, float32x2_t bp) noexcept { return bp; });
        s1L = vget_lane_f32 (vs1, 0); s1R = vget_lane_f32 (vs1, 1);
        s2L = vget_lane_f32 (vs2, 0); s2R = vget_lane_f32 (vs2, 1);
       #elif MEGADELAY_SSE2
        const __m128 vg = _mm_set1_ps (g);
        const __m128 vgR2 = _mm_set1_ps (gPlusR2);
        const __m128 vh = _mm_set1_ps (h);
        const __m128 vLimPos = _mm_set1_ps (lim);
        const __m128 vLimNeg = _mm_set1_ps (-lim);
        const __m128 vK = _mm_set1_ps (kCube);
        const __m128 vOne = _mm_set1_ps (1.0f);
        auto clipVec = [vLimPos, vLimNeg, vK, vOne] (__m128 x) noexcept -> __m128
        {
            const __m128 c = _mm_min_ps (vLimPos, _mm_max_ps (vLimNeg, x));
            return _mm_mul_ps (c, _mm_sub_ps (vOne, _mm_mul_ps (vK, _mm_mul_ps (c, c))));
        };
        __m128 vs1 = _mm_setr_ps (s1L, s1R, 0.0f, 0.0f);
        __m128 vs2 = _mm_setr_ps (s2L, s2R, 0.0f, 0.0f);
        auto runSteady = [&] (auto selectMode) noexcept
        {
            for (int i = 0; i < n; ++i)
            {
                const __m128 vx = _mm_setr_ps (l[i], r[i], 0.0f, 0.0f);
                const __m128 vHp = _mm_mul_ps (vh, _mm_sub_ps (_mm_sub_ps (vx, _mm_mul_ps (vs1, vgR2)), vs2));
                const __m128 vBp = clipVec (_mm_add_ps (vs1, _mm_mul_ps (vHp, vg)));
                vs1 = _mm_add_ps (vBp, _mm_mul_ps (vHp, vg));
                const __m128 vLp = _mm_add_ps (vs2, _mm_mul_ps (vBp, vg));
                vs2 = _mm_add_ps (vLp, _mm_mul_ps (vBp, vg));
                const __m128 vOut = selectMode (vLp, vHp, vBp);
                l[i] = _mm_cvtss_f32 (vOut);
                r[i] = _mm_cvtss_f32 (_mm_shuffle_ps (vOut, vOut, 1));
            }
        };
        if (outMode == 0)      runSteady ([] (__m128 lp, __m128, __m128) noexcept { return lp; });
        else if (outMode == 1) runSteady ([] (__m128, __m128 hp, __m128) noexcept { return hp; });
        else                   runSteady ([] (__m128, __m128, __m128 bp) noexcept { return bp; });
        s1L = _mm_cvtss_f32 (vs1); s1R = _mm_cvtss_f32 (_mm_shuffle_ps (vs1, vs1, 1));
        s2L = _mm_cvtss_f32 (vs2); s2R = _mm_cvtss_f32 (_mm_shuffle_ps (vs2, vs2, 1));
       #else
        const float lg = g, lgR2 = gPlusR2, lh = h;
        auto clipSc = [lim, kCube] (float x) noexcept -> float
        {
            const float c = juce::jlimit (-lim, lim, x);
            return c * (1.0f - kCube * c * c);
        };
        float ls1L = s1L, ls2L = s2L, ls1R = s1R, ls2R = s2R;
        auto runSteady = [&] (auto selectMode) noexcept
        {
            for (int i = 0; i < n; ++i)
            {
                const float yHpL = lh * (l[i] - ls1L * lgR2 - ls2L);
                const float yBpL = clipSc (yHpL * lg + ls1L);
                ls1L = yHpL * lg + yBpL;
                const float yLpL = yBpL * lg + ls2L;
                ls2L = yBpL * lg + yLpL;
                l[i] = selectMode (yLpL, yHpL, yBpL);

                const float yHpR = lh * (r[i] - ls1R * lgR2 - ls2R);
                const float yBpR = clipSc (yHpR * lg + ls1R);
                ls1R = yHpR * lg + yBpR;
                const float yLpR = yBpR * lg + ls2R;
                ls2R = yBpR * lg + yLpR;
                r[i] = selectMode (yLpR, yHpR, yBpR);
            }
        };
        if (outMode == 0)      runSteady ([] (float lp, float, float) noexcept { return lp; });
        else if (outMode == 1) runSteady ([] (float, float hp, float) noexcept { return hp; });
        else                   runSteady ([] (float, float, float bp) noexcept { return bp; });
        s1L = ls1L; s2L = ls2L;
        s1R = ls1R; s2R = ls2R;
       #endif
        flushState();
    }

    // Fused 24 dB/oct 2-stage cascade (single pass over memory, NEON stereo, 1-clip-per-stage OTA topology, zipper-free sweeps)
    inline void processCascadedSaturatedMode (InlineStereoTptSvf& stage2, float* l, float* r, int n, int outMode, float satDrive, bool alreadySanitized = false) noexcept
    {
        if (! alreadySanitized)
            sanitizeBlockIfNeeded (l, r, n);

        const float drv = juce::jlimit (0.5f, 2.2f, satDrive);
        const float lim = 1.5f / drv;
        const float kCube = (4.0f / 27.0f) * drv * drv;

        if ((coeffDirty || stage2.coeffDirty) && n > 1)
        {
            const float invN = 1.0f / static_cast<float> (n);
           #if MEGADELAY_NEON
            const float32x2_t vLimPos = vdup_n_f32 (lim);
            const float32x2_t vLimNeg = vdup_n_f32 (-lim);
            const float32x2_t vK = vdup_n_f32 (kCube);
            const float32x2_t vOne = vdup_n_f32 (1.0f);
            auto clipVec = [vLimPos, vLimNeg, vK, vOne] (float32x2_t x) noexcept -> float32x2_t
            {
                const float32x2_t c = vmin_f32 (vLimPos, vmax_f32 (vLimNeg, x));
                return vmul_f32 (c, vfms_f32 (vOne, vK, vmul_f32 (c, c)));
            };
            float32x2_t vcg  = { coeffDirty ? prevG  : g,  stage2.coeffDirty ? stage2.prevG  : stage2.g  };
            float32x2_t vcR2 = { coeffDirty ? prevR2 : R2, stage2.coeffDirty ? stage2.prevR2 : stage2.R2 };
            const float32x2_t vdg  = { coeffDirty ? (g  - prevG)  * invN : 0.0f, stage2.coeffDirty ? (stage2.g  - stage2.prevG)  * invN : 0.0f };
            const float32x2_t vdR2 = { coeffDirty ? (R2 - prevR2) * invN : 0.0f, stage2.coeffDirty ? (stage2.R2 - stage2.prevR2) * invN : 0.0f };
            float32x2_t a1 = { s1L, s1R }, a2 = { s2L, s2R };
            float32x2_t b1 = { stage2.s1L, stage2.s1R }, b2 = { stage2.s2L, stage2.s2R };

            auto runFusedSweep = [&] (auto selectMode) noexcept
            {
                for (int i = 0; i < n; ++i)
                {
                    vcg  = vadd_f32 (vcg, vdg);
                    vcR2 = vadd_f32 (vcR2, vdR2);
                    const float32x2_t vcgR2 = vadd_f32 (vcg, vcR2);
                    const float32x2_t vh12  = fastRecip2 (vfma_f32 (vOne, vcg, vcgR2));
                    const float32x2_t vg1   = vdup_lane_f32 (vcg, 0);
                    const float32x2_t vgR21 = vdup_lane_f32 (vcgR2, 0);
                    const float32x2_t vh1   = vdup_lane_f32 (vh12, 0);
                    const float32x2_t vg2   = vdup_lane_f32 (vcg, 1);
                    const float32x2_t vgR22 = vdup_lane_f32 (vcgR2, 1);
                    const float32x2_t vh2   = vdup_lane_f32 (vh12, 1);

                    const float32x2_t vx = { l[i], r[i] };
                    const float32x2_t hp1 = vmul_f32 (vh1, vsub_f32 (vfms_f32 (vx, a1, vgR21), a2));
                    const float32x2_t bp1 = clipVec (vfma_f32 (a1, hp1, vg1));
                    a1 = vfma_f32 (bp1, hp1, vg1);
                    const float32x2_t lp1 = vfma_f32 (a2, bp1, vg1);
                    a2 = vfma_f32 (lp1, bp1, vg1);

                    const float32x2_t mid = selectMode (lp1, hp1, bp1);
                    const float32x2_t hp2 = vmul_f32 (vh2, vsub_f32 (vfms_f32 (mid, b1, vgR22), b2));
                    const float32x2_t bp2 = clipVec (vfma_f32 (b1, hp2, vg2));
                    b1 = vfma_f32 (bp2, hp2, vg2);
                    const float32x2_t lp2 = vfma_f32 (b2, bp2, vg2);
                    b2 = vfma_f32 (lp2, bp2, vg2);

                    const float32x2_t out = selectMode (lp2, hp2, bp2);
                    l[i] = vget_lane_f32 (out, 0);
                    r[i] = vget_lane_f32 (out, 1);
                }
            };
            if (outMode == 0)      runFusedSweep ([] (float32x2_t lp, float32x2_t, float32x2_t) noexcept { return lp; });
            else if (outMode == 1) runFusedSweep ([] (float32x2_t, float32x2_t hp, float32x2_t) noexcept { return hp; });
            else                   runFusedSweep ([] (float32x2_t, float32x2_t, float32x2_t bp) noexcept { return bp; });

            s1L = vget_lane_f32 (a1, 0); s1R = vget_lane_f32 (a1, 1);
            s2L = vget_lane_f32 (a2, 0); s2R = vget_lane_f32 (a2, 1);
            stage2.s1L = vget_lane_f32 (b1, 0); stage2.s1R = vget_lane_f32 (b1, 1);
            stage2.s2L = vget_lane_f32 (b2, 0); stage2.s2R = vget_lane_f32 (b2, 1);
            commitSmoothedParams();
            stage2.commitSmoothedParams();
            flushState();
            stage2.flushState();
           #else
            processSaturatedMode (l, r, n, outMode, satDrive, true);
            stage2.processSaturatedMode (l, r, n, outMode, satDrive, true);
           #endif
            return;
        }
        commitSmoothedParams();
        stage2.commitSmoothedParams();

       #if MEGADELAY_NEON
        const float32x2_t vg1 = vdup_n_f32 (g),       vgR2_1 = vdup_n_f32 (gPlusR2),       vh1 = vdup_n_f32 (h);
        const float32x2_t vg2 = vdup_n_f32 (stage2.g), vgR2_2 = vdup_n_f32 (stage2.gPlusR2), vh2 = vdup_n_f32 (stage2.h);
        const float32x2_t vLimPos = vdup_n_f32 (lim);
        const float32x2_t vLimNeg = vdup_n_f32 (-lim);
        const float32x2_t vK = vdup_n_f32 (kCube);
        const float32x2_t vOne = vdup_n_f32 (1.0f);
        auto clipVec = [vLimPos, vLimNeg, vK, vOne] (float32x2_t x) noexcept -> float32x2_t
        {
            const float32x2_t c = vmin_f32 (vLimPos, vmax_f32 (vLimNeg, x));
            return vmul_f32 (c, vfms_f32 (vOne, vK, vmul_f32 (c, c)));
        };
        float32x2_t a1 = { s1L, s1R }, a2 = { s2L, s2R };
        float32x2_t b1 = { stage2.s1L, stage2.s1R }, b2 = { stage2.s2L, stage2.s2R };

        if (outMode == 0)
        {
            for (int i = 0; i < n; ++i)
            {
                const float32x2_t vx = { l[i], r[i] };
                const float32x2_t hp1 = vmul_f32 (vh1, vsub_f32 (vfms_f32 (vx, a1, vgR2_1), a2));
                const float32x2_t bp1 = clipVec (vfma_f32 (a1, hp1, vg1));
                a1 = vfma_f32 (bp1, hp1, vg1);
                const float32x2_t lp1 = vfma_f32 (a2, bp1, vg1);
                a2 = vfma_f32 (lp1, bp1, vg1);

                const float32x2_t hp2 = vmul_f32 (vh2, vsub_f32 (vfms_f32 (lp1, b1, vgR2_2), b2));
                const float32x2_t bp2 = clipVec (vfma_f32 (b1, hp2, vg2));
                b1 = vfma_f32 (bp2, hp2, vg2);
                const float32x2_t lp2 = vfma_f32 (b2, bp2, vg2);
                b2 = vfma_f32 (lp2, bp2, vg2);

                l[i] = vget_lane_f32 (lp2, 0);
                r[i] = vget_lane_f32 (lp2, 1);
            }
        }
        else if (outMode == 1)
        {
            for (int i = 0; i < n; ++i)
            {
                const float32x2_t vx = { l[i], r[i] };
                const float32x2_t hp1 = vmul_f32 (vh1, vsub_f32 (vfms_f32 (vx, a1, vgR2_1), a2));
                const float32x2_t bp1 = clipVec (vfma_f32 (a1, hp1, vg1));
                a1 = vfma_f32 (bp1, hp1, vg1);
                const float32x2_t lp1 = vfma_f32 (a2, bp1, vg1);
                a2 = vfma_f32 (lp1, bp1, vg1);

                const float32x2_t hp2 = vmul_f32 (vh2, vsub_f32 (vfms_f32 (hp1, b1, vgR2_2), b2));
                const float32x2_t bp2 = clipVec (vfma_f32 (b1, hp2, vg2));
                b1 = vfma_f32 (bp2, hp2, vg2);
                const float32x2_t lp2 = vfma_f32 (b2, bp2, vg2);
                b2 = vfma_f32 (lp2, bp2, vg2);

                l[i] = vget_lane_f32 (hp2, 0);
                r[i] = vget_lane_f32 (hp2, 1);
            }
        }
        else
        {
            for (int i = 0; i < n; ++i)
            {
                const float32x2_t vx = { l[i], r[i] };
                const float32x2_t hp1 = vmul_f32 (vh1, vsub_f32 (vfms_f32 (vx, a1, vgR2_1), a2));
                const float32x2_t bp1 = clipVec (vfma_f32 (a1, hp1, vg1));
                a1 = vfma_f32 (bp1, hp1, vg1);
                const float32x2_t lp1 = vfma_f32 (a2, bp1, vg1);
                a2 = vfma_f32 (lp1, bp1, vg1);

                const float32x2_t hp2 = vmul_f32 (vh2, vsub_f32 (vfms_f32 (bp1, b1, vgR2_2), b2));
                const float32x2_t bp2 = clipVec (vfma_f32 (b1, hp2, vg2));
                b1 = vfma_f32 (bp2, hp2, vg2);
                const float32x2_t lp2 = vfma_f32 (b2, bp2, vg2);
                b2 = vfma_f32 (lp2, bp2, vg2);

                l[i] = vget_lane_f32 (bp2, 0);
                r[i] = vget_lane_f32 (bp2, 1);
            }
        }
        s1L = vget_lane_f32 (a1, 0); s1R = vget_lane_f32 (a1, 1);
        s2L = vget_lane_f32 (a2, 0); s2R = vget_lane_f32 (a2, 1);
        stage2.s1L = vget_lane_f32 (b1, 0); stage2.s1R = vget_lane_f32 (b1, 1);
        stage2.s2L = vget_lane_f32 (b2, 0); stage2.s2R = vget_lane_f32 (b2, 1);
        flushState();
        stage2.flushState();
       #else
        processSaturatedMode (l, r, n, outMode, satDrive, true);
        stage2.processSaturatedMode (l, r, n, outMode, satDrive, true);
       #endif
    }

    inline void processCascadedLinearMode (InlineStereoTptSvf& stage2, float* l, float* r, int n, int outMode, bool alreadySanitized = false) noexcept
    {
        if (! alreadySanitized)
            sanitizeBlockIfNeeded (l, r, n);
        if ((coeffDirty || stage2.coeffDirty) && n > 1)
        {
           #if MEGADELAY_NEON
            const float invN = 1.0f / static_cast<float> (n);
            const float32x2_t vOne = vdup_n_f32 (1.0f);
            float32x2_t vcg  = { coeffDirty ? prevG  : g,  stage2.coeffDirty ? stage2.prevG  : stage2.g  };
            float32x2_t vcR2 = { coeffDirty ? prevR2 : R2, stage2.coeffDirty ? stage2.prevR2 : stage2.R2 };
            const float32x2_t vdg  = { coeffDirty ? (g  - prevG)  * invN : 0.0f, stage2.coeffDirty ? (stage2.g  - stage2.prevG)  * invN : 0.0f };
            const float32x2_t vdR2 = { coeffDirty ? (R2 - prevR2) * invN : 0.0f, stage2.coeffDirty ? (stage2.R2 - stage2.prevR2) * invN : 0.0f };
            float32x2_t a1 = { s1L, s1R }, a2 = { s2L, s2R };
            float32x2_t b1 = { stage2.s1L, stage2.s1R }, b2 = { stage2.s2L, stage2.s2R };
            auto runFusedLin = [&] (auto selectMode) noexcept
            {
                for (int i = 0; i < n; ++i)
                {
                    vcg  = vadd_f32 (vcg, vdg);
                    vcR2 = vadd_f32 (vcR2, vdR2);
                    const float32x2_t vcgR2 = vadd_f32 (vcg, vcR2);
                    const float32x2_t vh12  = fastRecip2 (vfma_f32 (vOne, vcg, vcgR2));
                    const float32x2_t vg1   = vdup_lane_f32 (vcg, 0);
                    const float32x2_t vgR21 = vdup_lane_f32 (vcgR2, 0);
                    const float32x2_t vh1   = vdup_lane_f32 (vh12, 0);
                    const float32x2_t vg2   = vdup_lane_f32 (vcg, 1);
                    const float32x2_t vgR22 = vdup_lane_f32 (vcgR2, 1);
                    const float32x2_t vh2   = vdup_lane_f32 (vh12, 1);

                    const float32x2_t vx = { l[i], r[i] };
                    const float32x2_t hp1 = vmul_f32 (vh1, vsub_f32 (vfms_f32 (vx, a1, vgR21), a2));
                    const float32x2_t bp1 = vfma_f32 (a1, hp1, vg1);
                    a1 = vfma_f32 (bp1, hp1, vg1);
                    const float32x2_t lp1 = vfma_f32 (a2, bp1, vg1);
                    a2 = vfma_f32 (lp1, bp1, vg1);

                    const float32x2_t mid = selectMode (lp1, hp1, bp1);
                    const float32x2_t hp2 = vmul_f32 (vh2, vsub_f32 (vfms_f32 (mid, b1, vgR22), b2));
                    const float32x2_t bp2 = vfma_f32 (b1, hp2, vg2);
                    b1 = vfma_f32 (bp2, hp2, vg2);
                    const float32x2_t lp2 = vfma_f32 (b2, bp2, vg2);
                    b2 = vfma_f32 (lp2, bp2, vg2);

                    const float32x2_t out = selectMode (lp2, hp2, bp2);
                    l[i] = vget_lane_f32 (out, 0);
                    r[i] = vget_lane_f32 (out, 1);
                }
            };
            if (outMode == 0)      runFusedLin ([] (float32x2_t lp, float32x2_t, float32x2_t) noexcept { return lp; });
            else if (outMode == 1) runFusedLin ([] (float32x2_t, float32x2_t hp, float32x2_t) noexcept { return hp; });
            else                   runFusedLin ([] (float32x2_t, float32x2_t, float32x2_t bp) noexcept { return bp; });
            s1L = vget_lane_f32 (a1, 0); s1R = vget_lane_f32 (a1, 1);
            s2L = vget_lane_f32 (a2, 0); s2R = vget_lane_f32 (a2, 1);
            stage2.s1L = vget_lane_f32 (b1, 0); stage2.s1R = vget_lane_f32 (b1, 1);
            stage2.s2L = vget_lane_f32 (b2, 0); stage2.s2R = vget_lane_f32 (b2, 1);
            commitSmoothedParams();
            stage2.commitSmoothedParams();
            flushState();
            stage2.flushState();
           #else
            if (outMode == 2)      { processBandpass (l, r, n, true); stage2.processBandpass (l, r, n, true); }
            else if (outMode == 1) { processHighpass (l, r, n, true); stage2.processHighpass (l, r, n, true); }
            else                   { processLowpass  (l, r, n, true); stage2.processLowpass  (l, r, n, true); }
           #endif
            return;
        }
        commitSmoothedParams();
        stage2.commitSmoothedParams();
       #if MEGADELAY_NEON
        const float32x2_t vg1 = vdup_n_f32 (g),       vgR2_1 = vdup_n_f32 (gPlusR2),       vh1 = vdup_n_f32 (h);
        const float32x2_t vg2 = vdup_n_f32 (stage2.g), vgR2_2 = vdup_n_f32 (stage2.gPlusR2), vh2 = vdup_n_f32 (stage2.h);
        float32x2_t a1 = { s1L, s1R }, a2 = { s2L, s2R };
        float32x2_t b1 = { stage2.s1L, stage2.s1R }, b2 = { stage2.s2L, stage2.s2R };
        for (int i = 0; i < n; ++i)
        {
            const float32x2_t vx = { l[i], r[i] };
            const float32x2_t hp1 = vmul_f32 (vh1, vsub_f32 (vfms_f32 (vx, a1, vgR2_1), a2));
            const float32x2_t bp1 = vfma_f32 (a1, hp1, vg1);
            a1 = vfma_f32 (bp1, hp1, vg1);
            const float32x2_t lp1 = vfma_f32 (a2, bp1, vg1);
            a2 = vfma_f32 (lp1, bp1, vg1);

            const float32x2_t mid = (outMode == 0) ? lp1 : ((outMode == 1) ? hp1 : bp1);
            const float32x2_t hp2 = vmul_f32 (vh2, vsub_f32 (vfms_f32 (mid, b1, vgR2_2), b2));
            const float32x2_t bp2 = vfma_f32 (b1, hp2, vg2);
            b1 = vfma_f32 (bp2, hp2, vg2);
            const float32x2_t lp2 = vfma_f32 (b2, bp2, vg2);
            b2 = vfma_f32 (lp2, bp2, vg2);

            const float32x2_t out = (outMode == 0) ? lp2 : ((outMode == 1) ? hp2 : bp2);
            l[i] = vget_lane_f32 (out, 0);
            r[i] = vget_lane_f32 (out, 1);
        }
        s1L = vget_lane_f32 (a1, 0); s1R = vget_lane_f32 (a1, 1);
        s2L = vget_lane_f32 (a2, 0); s2R = vget_lane_f32 (a2, 1);
        stage2.s1L = vget_lane_f32 (b1, 0); stage2.s1R = vget_lane_f32 (b1, 1);
        stage2.s2L = vget_lane_f32 (b2, 0); stage2.s2R = vget_lane_f32 (b2, 1);
        flushState();
        stage2.flushState();
       #else
        if (outMode == 2)      { processBandpass (l, r, n, true); stage2.processBandpass (l, r, n, true); }
        else if (outMode == 1) { processHighpass (l, r, n, true); stage2.processHighpass (l, r, n, true); }
        else                   { processLowpass  (l, r, n, true); stage2.processLowpass  (l, r, n, true); }
       #endif
    }

    double sampleRate = 44100.0;
    float g = 0.0713f;
    float R2 = 1.41421356f;
    float gPlusR2 = 1.4855f;
    float h = 0.904f;
    float prevG = 0.0713f;
    float prevR2 = 1.41421356f;
    bool hasPrevParams = false;
    bool coeffDirty = false;
    float s1L = 0.0f, s2L = 0.0f;
    float s1R = 0.0f, s2R = 0.0f;
};

// Lightweight zero-allocation stereo DF-II transposed biquad filter for real-time audio thread use.
struct StereoBiquad
{
    void reset() noexcept
    {
        z1 = { 0.0f, 0.0f };
        z2 = { 0.0f, 0.0f };
    }

    void setBypass() noexcept
    {
        b0 = 1.0f; b1 = 0.0f; b2 = 0.0f;
        a1 = 0.0f; a2 = 0.0f;
    }

    void setPeaking (double sampleRate, float freqHz, float q, float gainDb) noexcept;
    void setLowShelf (double sampleRate, float freqHz, float q, float gainDb) noexcept;
    void setHighShelf (double sampleRate, float freqHz, float q, float gainDb) noexcept;
    void setLowpass (double sampleRate, float freqHz, float q) noexcept;
    void setHighpass (double sampleRate, float freqHz, float q) noexcept;
    void setBandpass (double sampleRate, float freqHz, float q) noexcept;

    inline float processSample (int ch, float x) noexcept
    {
        const size_t c = static_cast<size_t> (ch & 1);
        if (! std::isfinite (x))
            x = 0.0f;
        const float y = b0 * x + z1[c];
        if (! std::isfinite (y))
        {
            z1[c] = 0.0f;
            z2[c] = 0.0f;
            return 0.0f;
        }
        z1[c] = b1 * x - a1 * y + z2[c];
        z2[c] = b2 * x - a2 * y;
        return y;
    }

    inline void processBlockMix (float* l, float* r, int n, float dryMix, float wetGain) noexcept
    {
        sanitizeBlockIfNeeded (l, r, n);
       #if MEGADELAY_NEON
        const float32x2_t vb0 = vdup_n_f32 (b0), vb1 = vdup_n_f32 (b1), vb2 = vdup_n_f32 (b2);
        const float32x2_t va1 = vdup_n_f32 (a1), va2 = vdup_n_f32 (a2);
        const float32x2_t vDry = vdup_n_f32 (dryMix), vWet = vdup_n_f32 (wetGain);
        float32x2_t vz1 = { z1[0], z1[1] };
        float32x2_t vz2 = { z2[0], z2[1] };
        for (int i = 0; i < n; ++i)
        {
            const float32x2_t vx = { l[i], r[i] };
            const float32x2_t vy = vfma_f32 (vz1, vb0, vx);
            vz1 = vfms_f32 (vfma_f32 (vz2, vb1, vx), va1, vy);
            vz2 = vfms_f32 (vmul_f32 (vb2, vx), va2, vy);
            const float32x2_t vOut = vfma_f32 (vmul_f32 (vx, vDry), vy, vWet);
            l[i] = vget_lane_f32 (vOut, 0);
            r[i] = vget_lane_f32 (vOut, 1);
        }
        z1[0] = vget_lane_f32 (vz1, 0); z1[1] = vget_lane_f32 (vz1, 1);
        z2[0] = vget_lane_f32 (vz2, 0); z2[1] = vget_lane_f32 (vz2, 1);
       #else
        const float lb0 = b0, lb1 = b1, lb2 = b2, la1 = a1, la2 = a2;
        float z1L = z1[0], z2L = z2[0], z1R = z1[1], z2R = z2[1];
        for (int i = 0; i < n; ++i)
        {
            const float xL = l[i];
            const float yL = lb0 * xL + z1L;
            z1L = lb1 * xL - la1 * yL + z2L;
            z2L = lb2 * xL - la2 * yL;
            l[i] = xL * dryMix + yL * wetGain;

            const float xR = r[i];
            const float yR = lb0 * xR + z1R;
            z1R = lb1 * xR - la1 * yR + z2R;
            z2R = lb2 * xR - la2 * yR;
            r[i] = xR * dryMix + yR * wetGain;
        }
        z1[0] = z1L; z2[0] = z2L; z1[1] = z1R; z2[1] = z2R;
       #endif
        flushDenormals();
    }

    inline void flushDenormals() noexcept
    {
        for (size_t c = 0; c < 2; ++c)
        {
            if (! std::isfinite (z1[c]) || std::abs (z1[c]) < 1.0e-20f) z1[c] = 0.0f;
            if (! std::isfinite (z2[c]) || std::abs (z2[c]) < 1.0e-20f) z2[c] = 0.0f;
        }
    }

    float b0 = 1.0f, b1 = 0.0f, b2 = 0.0f;
    float a1 = 0.0f, a2 = 0.0f;
    std::array<float, 2> z1 { 0.0f, 0.0f };
    std::array<float, 2> z2 { 0.0f, 0.0f };
};

// 16th-order Olli Niemitalo half-band Hilbert SSB frequency shifter (>44 dB image rejection, 40 Hz - 22 kHz).
struct StereoHilbertShifter
{
    struct Allpass2
    {
        double x1 = 0.0, x2 = 0.0, y1 = 0.0, y2 = 0.0;
        void reset() noexcept { x1 = x2 = y1 = y2 = 0.0; }
        inline double process (double x, double c) noexcept
        {
            double y = c * (x + y2) - x2;
            if (! std::isfinite (y) || std::abs (y) < 1.0e-24)
                y = 0.0;
            x2 = x1; x1 = x;
            y2 = y1; y1 = y;
            return y;
        }
    };

    static constexpr std::array<double, 4> kCoeffI {
        0.6923878 * 0.6923878,
        0.9360654322959 * 0.9360654322959,
        0.9882295226860 * 0.9882295226860,
        0.9987488452737 * 0.9987488452737
    };
    static constexpr std::array<double, 4> kCoeffQ {
        0.4021921162426 * 0.4021921162426,
        0.8561710882420 * 0.8561710882420,
        0.9722909545651 * 0.9722909545651,
        0.9952884791278 * 0.9952884791278
    };

    void reset() noexcept
    {
        for (size_t ch = 0; ch < 2; ++ch)
        {
            for (auto& s : apI[ch]) s.reset();
            for (auto& s : apQ[ch]) s.reset();
            prevI[ch] = 0.0;
            oscRe[ch] = 1.0;
            oscIm[ch] = 0.0;
            cachedShiftHz[ch] = 0.0;
            cachedSampleRate[ch] = 0.0;
            cosInc[ch] = 1.0;
            sinInc[ch] = 0.0;
            renormCounter[ch] = 0;
        }
    }

    inline float processSample (int ch, float input, double shiftHz, double sampleRate) noexcept
    {
        const size_t c = static_cast<size_t> (ch & 1);
        double iVal = std::isfinite (input) ? static_cast<double> (input) : 0.0;
        double qVal = iVal;
        for (size_t k = 0; k < 4; ++k)
        {
            iVal = apI[c][k].process (iVal, kCoeffI[k]);
            qVal = apQ[c][k].process (qVal, kCoeffQ[k]);
        }
        const double iDelayed = prevI[c];
        prevI[c] = iVal;

        const double sr = sampleRate > 0.0 ? sampleRate : 48000.0;
        if (std::abs (shiftHz - cachedShiftHz[c]) > 1.0e-9 || std::abs (sr - cachedSampleRate[c]) > 1.0e-6)
        {
            cachedShiftHz[c] = shiftHz;
            cachedSampleRate[c] = sr;
            const double dPhi = juce::MathConstants<double>::twoPi * shiftHz / sr;
            cosInc[c] = std::cos (dPhi);
            sinInc[c] = std::sin (dPhi);
        }

        const double re = oscRe[c];
        const double im = oscIm[c];
        const double out = iDelayed * re + qVal * im;

        const double nextRe = re * cosInc[c] - im * sinInc[c];
        const double nextIm = im * cosInc[c] + re * sinInc[c];
        if ((++renormCounter[c] & 63) == 0)
        {
            const double mag2 = nextRe * nextRe + nextIm * nextIm;
            if (mag2 > 0.25 && mag2 < 4.0)
            {
                const double invNorm = 0.5 * (3.0 - mag2);
                oscRe[c] = nextRe * invNorm;
                oscIm[c] = nextIm * invNorm;
            }
            else
            {
                oscRe[c] = 1.0;
                oscIm[c] = 0.0;
            }
        }
        else
        {
            oscRe[c] = nextRe;
            oscIm[c] = nextIm;
        }

        return std::isfinite (out) ? static_cast<float> (out) : 0.0f;
    }

    // Vectorized stereo block Hilbert SSB shifter (parallel L+R 64-bit SIMD allpass + hoisted quadrature oscillator)
    inline void processStereoBlock (float* l,
                                    float* r,
                                    int n,
                                    double shiftHzL,
                                    double shiftHzR,
                                    double sampleRate,
                                    float dryKeep,
                                    float wetMix) noexcept
    {
        if (n <= 0)
            return;
        sanitizeBlockIfNeeded (l, r, n);

        const double sr = sampleRate > 0.0 ? sampleRate : 48000.0;

        const double shifts[2] = { shiftHzL, shiftHzR };
        for (size_t c = 0; c < 2; ++c)
        {
            if (std::abs (shifts[c] - cachedShiftHz[c]) > 1.0e-9 || std::abs (sr - cachedSampleRate[c]) > 1.0e-6)
            {
                cachedShiftHz[c] = shifts[c];
                cachedSampleRate[c] = sr;
                const double dPhi = juce::MathConstants<double>::twoPi * shifts[c] / sr;
                cosInc[c] = std::cos (dPhi);
                sinInc[c] = std::sin (dPhi);
            }
        }

       #if MEGADELAY_NEON
        float64x2_t ix1[4], ix2[4], iy1[4], iy2[4];
        float64x2_t qx1[4], qx2[4], qy1[4], qy2[4];
        for (size_t k = 0; k < 4; ++k)
        {
            ix1[k] = { apI[0][k].x1, apI[1][k].x1 }; ix2[k] = { apI[0][k].x2, apI[1][k].x2 };
            iy1[k] = { apI[0][k].y1, apI[1][k].y1 }; iy2[k] = { apI[0][k].y2, apI[1][k].y2 };
            qx1[k] = { apQ[0][k].x1, apQ[1][k].x1 }; qx2[k] = { apQ[0][k].x2, apQ[1][k].x2 };
            qy1[k] = { apQ[0][k].y1, apQ[1][k].y1 }; qy2[k] = { apQ[0][k].y2, apQ[1][k].y2 };
        }
        float64x2_t vPrevI = { prevI[0], prevI[1] };
        float64x2_t vRe    = { oscRe[0], oscRe[1] };
        float64x2_t vIm    = { oscIm[0], oscIm[1] };
        const float64x2_t vCosInc = { cosInc[0], cosInc[1] };
        const float64x2_t vSinInc = { sinInc[0], sinInc[1] };
        uint32_t renorm = renormCounter[0];

        for (int i = 0; i < n; ++i)
        {
            const float inL = l[i];
            const float inR = r[i];
            float64x2_t iVal = { static_cast<double> (inL), static_cast<double> (inR) };
            float64x2_t qVal = iVal;

            for (size_t k = 0; k < 4; ++k)
            {
                const float64x2_t aI = vdupq_n_f64 (kCoeffI[k]);
                const float64x2_t yi = vsubq_f64 (vmulq_f64 (aI, vaddq_f64 (iVal, iy2[k])), ix2[k]);
                ix2[k] = ix1[k]; ix1[k] = iVal;
                iy2[k] = iy1[k]; iy1[k] = yi;
                iVal = yi;

                const float64x2_t aQ = vdupq_n_f64 (kCoeffQ[k]);
                const float64x2_t yq = vsubq_f64 (vmulq_f64 (aQ, vaddq_f64 (qVal, qy2[k])), qx2[k]);
                qx2[k] = qx1[k]; qx1[k] = qVal;
                qy2[k] = qy1[k]; qy1[k] = yq;
                qVal = yq;
            }
            const float64x2_t iDel = vPrevI;
            vPrevI = iVal;

            const float64x2_t vOut = vfmaq_f64 (vmulq_f64 (iDel, vRe), qVal, vIm);
            l[i] = inL * dryKeep + static_cast<float> (vgetq_lane_f64 (vOut, 0)) * wetMix;
            r[i] = inR * dryKeep + static_cast<float> (vgetq_lane_f64 (vOut, 1)) * wetMix;

            const float64x2_t nextRe = vfmsq_f64 (vmulq_f64 (vRe, vCosInc), vIm, vSinInc);
            const float64x2_t nextIm = vfmaq_f64 (vmulq_f64 (vIm, vCosInc), vRe, vSinInc);
            if ((++renorm & 63u) == 0u)
            {
                const float64x2_t mag2 = vfmaq_f64 (vmulq_f64 (nextRe, nextRe), nextIm, nextIm);
                const float64x2_t invN = vmulq_n_f64 (vsubq_f64 (vdupq_n_f64 (3.0), mag2), 0.5);
                vRe = vmulq_f64 (nextRe, invN);
                vIm = vmulq_f64 (nextIm, invN);
            }
            else
            {
                vRe = nextRe;
                vIm = nextIm;
            }
        }
        for (size_t k = 0; k < 4; ++k)
        {
            apI[0][k].x1 = vgetq_lane_f64 (ix1[k], 0); apI[1][k].x1 = vgetq_lane_f64 (ix1[k], 1);
            apI[0][k].x2 = vgetq_lane_f64 (ix2[k], 0); apI[1][k].x2 = vgetq_lane_f64 (ix2[k], 1);
            apI[0][k].y1 = vgetq_lane_f64 (iy1[k], 0); apI[1][k].y1 = vgetq_lane_f64 (iy1[k], 1);
            apI[0][k].y2 = vgetq_lane_f64 (iy2[k], 0); apI[1][k].y2 = vgetq_lane_f64 (iy2[k], 1);
            apQ[0][k].x1 = vgetq_lane_f64 (qx1[k], 0); apQ[1][k].x1 = vgetq_lane_f64 (qx1[k], 1);
            apQ[0][k].x2 = vgetq_lane_f64 (qx2[k], 0); apQ[1][k].x2 = vgetq_lane_f64 (qx2[k], 1);
            apQ[0][k].y1 = vgetq_lane_f64 (qy1[k], 0); apQ[1][k].y1 = vgetq_lane_f64 (qy1[k], 1);
            apQ[0][k].y2 = vgetq_lane_f64 (qy2[k], 0); apQ[1][k].y2 = vgetq_lane_f64 (qy2[k], 1);
        }
        prevI[0] = vgetq_lane_f64 (vPrevI, 0); prevI[1] = vgetq_lane_f64 (vPrevI, 1);
        oscRe[0] = vgetq_lane_f64 (vRe, 0);    oscRe[1] = vgetq_lane_f64 (vRe, 1);
        oscIm[0] = vgetq_lane_f64 (vIm, 0);    oscIm[1] = vgetq_lane_f64 (vIm, 1);
        for (size_t c = 0; c < 2; ++c)
        {
            const double m2 = oscRe[c] * oscRe[c] + oscIm[c] * oscIm[c];
            if (! std::isfinite (m2) || m2 < 0.25 || m2 > 4.0)
            {
                oscRe[c] = 1.0;
                oscIm[c] = 0.0;
            }
            for (size_t k = 0; k < 4; ++k)
            {
                if (! std::isfinite (apI[c][k].y1) || std::abs (apI[c][k].y1) < 1.0e-22) apI[c][k].y1 = 0.0;
                if (! std::isfinite (apI[c][k].y2) || std::abs (apI[c][k].y2) < 1.0e-22) apI[c][k].y2 = 0.0;
                if (! std::isfinite (apQ[c][k].y1) || std::abs (apQ[c][k].y1) < 1.0e-22) apQ[c][k].y1 = 0.0;
                if (! std::isfinite (apQ[c][k].y2) || std::abs (apQ[c][k].y2) < 1.0e-22) apQ[c][k].y2 = 0.0;
            }
        }
        renormCounter[0] = renormCounter[1] = renorm;
       #elif MEGADELAY_SSE2
        __m128d ix1[4], ix2[4], iy1[4], iy2[4];
        __m128d qx1[4], qx2[4], qy1[4], qy2[4];
        for (size_t k = 0; k < 4; ++k)
        {
            ix1[k] = _mm_set_pd (apI[1][k].x1, apI[0][k].x1); ix2[k] = _mm_set_pd (apI[1][k].x2, apI[0][k].x2);
            iy1[k] = _mm_set_pd (apI[1][k].y1, apI[0][k].y1); iy2[k] = _mm_set_pd (apI[1][k].y2, apI[0][k].y2);
            qx1[k] = _mm_set_pd (apQ[1][k].x1, apQ[0][k].x1); qx2[k] = _mm_set_pd (apQ[1][k].x2, apQ[0][k].x2);
            qy1[k] = _mm_set_pd (apQ[1][k].y1, apQ[0][k].y1); qy2[k] = _mm_set_pd (apQ[1][k].y2, apQ[0][k].y2);
        }
        __m128d vPrevI = _mm_set_pd (prevI[1], prevI[0]);
        __m128d vRe    = _mm_set_pd (oscRe[1], oscRe[0]);
        __m128d vIm    = _mm_set_pd (oscIm[1], oscIm[0]);
        const __m128d vCosInc = _mm_set_pd (cosInc[1], cosInc[0]);
        const __m128d vSinInc = _mm_set_pd (sinInc[1], sinInc[0]);
        const __m128d vThree = _mm_set1_pd (3.0);
        const __m128d vHalf  = _mm_set1_pd (0.5);
        uint32_t renorm = renormCounter[0];

        for (int i = 0; i < n; ++i)
        {
            const float inL = l[i];
            const float inR = r[i];
            __m128d iVal = _mm_set_pd (static_cast<double> (inR), static_cast<double> (inL));
            __m128d qVal = iVal;

            for (size_t k = 0; k < 4; ++k)
            {
                const __m128d aI = _mm_set1_pd (kCoeffI[k]);
                const __m128d yi = _mm_sub_pd (_mm_mul_pd (aI, _mm_add_pd (iVal, iy2[k])), ix2[k]);
                ix2[k] = ix1[k]; ix1[k] = iVal;
                iy2[k] = iy1[k]; iy1[k] = yi;
                iVal = yi;

                const __m128d aQ = _mm_set1_pd (kCoeffQ[k]);
                const __m128d yq = _mm_sub_pd (_mm_mul_pd (aQ, _mm_add_pd (qVal, qy2[k])), qx2[k]);
                qx2[k] = qx1[k]; qx1[k] = qVal;
                qy2[k] = qy1[k]; qy1[k] = yq;
                qVal = yq;
            }
            const __m128d iDel = vPrevI;
            vPrevI = iVal;

            const __m128d vOut = _mm_add_pd (_mm_mul_pd (iDel, vRe), _mm_mul_pd (qVal, vIm));
            alignas (16) double outPair[2];
            _mm_store_pd (outPair, vOut);
            l[i] = inL * dryKeep + static_cast<float> (outPair[0]) * wetMix;
            r[i] = inR * dryKeep + static_cast<float> (outPair[1]) * wetMix;

            const __m128d nextRe = _mm_sub_pd (_mm_mul_pd (vRe, vCosInc), _mm_mul_pd (vIm, vSinInc));
            const __m128d nextIm = _mm_add_pd (_mm_mul_pd (vIm, vCosInc), _mm_mul_pd (vRe, vSinInc));
            if ((++renorm & 63u) == 0u)
            {
                const __m128d mag2 = _mm_add_pd (_mm_mul_pd (nextRe, nextRe), _mm_mul_pd (nextIm, nextIm));
                const __m128d invN = _mm_mul_pd (_mm_sub_pd (vThree, mag2), vHalf);
                vRe = _mm_mul_pd (nextRe, invN);
                vIm = _mm_mul_pd (nextIm, invN);
            }
            else
            {
                vRe = nextRe;
                vIm = nextIm;
            }
        }
        alignas (16) double tmp[2];
        for (size_t k = 0; k < 4; ++k)
        {
            _mm_store_pd (tmp, ix1[k]); apI[0][k].x1 = tmp[0]; apI[1][k].x1 = tmp[1];
            _mm_store_pd (tmp, ix2[k]); apI[0][k].x2 = tmp[0]; apI[1][k].x2 = tmp[1];
            _mm_store_pd (tmp, iy1[k]); apI[0][k].y1 = tmp[0]; apI[1][k].y1 = tmp[1];
            _mm_store_pd (tmp, iy2[k]); apI[0][k].y2 = tmp[0]; apI[1][k].y2 = tmp[1];
            _mm_store_pd (tmp, qx1[k]); apQ[0][k].x1 = tmp[0]; apQ[1][k].x1 = tmp[1];
            _mm_store_pd (tmp, qx2[k]); apQ[0][k].x2 = tmp[0]; apQ[1][k].x2 = tmp[1];
            _mm_store_pd (tmp, qy1[k]); apQ[0][k].y1 = tmp[0]; apQ[1][k].y1 = tmp[1];
            _mm_store_pd (tmp, qy2[k]); apQ[0][k].y2 = tmp[0]; apQ[1][k].y2 = tmp[1];
        }
        _mm_store_pd (tmp, vPrevI); prevI[0] = tmp[0]; prevI[1] = tmp[1];
        _mm_store_pd (tmp, vRe);    oscRe[0] = tmp[0]; oscRe[1] = tmp[1];
        _mm_store_pd (tmp, vIm);    oscIm[0] = tmp[0]; oscIm[1] = tmp[1];
        for (size_t c = 0; c < 2; ++c)
        {
            const double m2 = oscRe[c] * oscRe[c] + oscIm[c] * oscIm[c];
            if (! std::isfinite (m2) || m2 < 0.25 || m2 > 4.0) { oscRe[c] = 1.0; oscIm[c] = 0.0; }
        }
        renormCounter[0] = renormCounter[1] = renorm;
       #else
        for (int i = 0; i < n; ++i)
        {
            const float inL = l[i];
            const float inR = r[i];
            l[i] = inL * dryKeep + processSample (0, inL, shiftHzL, sr) * wetMix;
            r[i] = inR * dryKeep + processSample (1, inR, shiftHzR, sr) * wetMix;
        }
       #endif
        sanitizeBlockIfNeeded (l, r, n);
    }

    std::array<std::array<Allpass2, 4>, 2> apI;
    std::array<std::array<Allpass2, 4>, 2> apQ;
    std::array<double, 2> prevI { 0.0, 0.0 };
    std::array<double, 2> oscRe { 1.0, 1.0 };
    std::array<double, 2> oscIm { 0.0, 0.0 };
    std::array<double, 2> cachedShiftHz { 0.0, 0.0 };
    std::array<double, 2> cachedSampleRate { 0.0, 0.0 };
    std::array<double, 2> cosInc { 1.0, 1.0 };
    std::array<double, 2> sinInc { 0.0, 0.0 };
    std::array<uint32_t, 2> renormCounter { 0u, 0u };
};

// Zone C (#6): Extended clock modulation sources (Morph, RandWalk, Lorenz Chaos, CrossLFO, OilCan, OverMod, VCO, Self-FM)
struct ClockModConfigData
{
    int waveMode = 0;         // 0=Off, 1=Morph(Tri->Sq), 2=RandWalk, 3=Chaos(Lorenz), 4=CrossLFO, 5=OilCan
    float rateHz = 1.1f;      // 0.05..20 Hz
    float depth = 0.0f;       // 0..1
    float shape = 0.0f;       // 0..1 (Morph Tri->Sq, CrossLFO FM, OilCan viscosity/trem)
    float randRatio = 0.0f;   // 0..1 (periodic to random S&H blend)
    float glideMs = 40.0f;    // 1..400 ms edge-slew glide
    int overModIdx = 0;       // 0=1X, 1=4X, 2=8X, 3=16X, 4=32X
    float vcoFactor = 1.0f;      // 0.25..1.25 VCO clock multiplier
    float selfFmAmt = 0.0f;      // 0..1 audio-rate feedback-to-clock FM
    float stereoPhaseDeg = 0.0f; // 0..180 deg L/R modulation phase offset
};

// Zone C (#7): Envelope tape-eating warp, lo-fi degrade, burned oxide, reverse tremolo, splice clicks & FSR clock drop
struct DegradeConfigData
{
    float envWarpAmt = 0.0f;      // 0..1
    float envWarpThresh = 0.25f;  // 0.02..0.90
    bool envWarpRunaway = false;  // Calm vs Runaway overshoot
    float degradeAmt = 0.0f;      // 0..1 pre-delay downsampling static (1x..28x ZOH)
    float bitCrushBits = 24.0f;   // 4..24 bits (24 = off)
    float vhsScrape = 0.0f;       // 0..1 simultaneous HP/LP bandwidth scraping
    float burnTape = 0.0f;        // 0..1 gated oxide crackle & dropouts
    float revTremAmt = 0.0f;      // 0..1 reverse-saw gain tremolo with edge click
    float spliceClick = 0.0f;     // 0..1 periodic once-per-loop Copicat splice thump
    bool fsrClockDrop = false;    // momentary pressure clock starvation
    float loopPeriodSamples = 22050.0f;
    float tapeDropouts = 0.0f;    // #29 separate continuous tape dropout intensity (0..1)
    float tapeDust = 0.0f;        // #29 separate continuous tape dust / oxide crackle (0..1)
};

// Zone C (#5): 300ms Live Loop-Edit Window, 1V/Oct MIDI Pitch playback & click-free Buffer Jumps
struct LoopMemoryConfigData
{
    bool loopEditWindow = false;
    float loopStartTrimMs = 0.0f; // 0..300 ms
    float loopEndTrimMs = 0.0f;   // 0..300 ms
    float midiPitchRatio = 1.0f;  // 0.125..8.0 (1.0 = off)
    int bufJumpMode = 0;          // 0=Off, 1=Quantized, 2=Random, 3=ReverseJump
    float bufJumpRate = 2.0f;     // 0.25..16.0 Hz
    float bufJumpProb = 0.5f;     // 0..1
};

class Layer1Clock
{
public:
    using ClockModConfig  = ClockModConfigData;
    using DegradeConfig   = DegradeConfigData;
    using LoopMemoryConfig = LoopMemoryConfigData;

    void prepare (double sampleRate, int maxBlock);
    void clear();
    void ensureFreezeBufferOffThread() { freezeLoopBuf.ensureAllocatedOffThread(); }
    void reclaimLazyBuffersOffThread() noexcept { freezeLoopBuf.reclaimRetiredOffThread(); }
    bool isFreezeAllocRequested() const noexcept { return freezeLoopBuf.isAllocRequested(); }
    size_t getLazyAllocatedBytes() const noexcept { return freezeLoopBuf.getAllocatedBytes(); }

    void beginBlock (const float* dryL,
                     const float* dryR,
                     int numSamples,
                     float inputSendGain,
                     int preampModel = 0,
                     float preampDrive = 0.0f,
                     float inputSwell = 0.0f,
                     int dacModel = 0,
                     int clockMultIdx = 0,
                     bool freezeEnabled = false,
                     bool momentaryRubber = false,
                     bool momentaryBrake = false,
                     float freezeLoopSamples = 22050.0f,
                     int stereoMode = 0,
                     int freezeMode = 0,
                     bool loopHalfSpeed = false,
                     bool loopReverse = false,
                     int eraMode = 0,
                     float tapeAge = 0.0f,
                     float driveNoise = 0.0f,
                     bool companderOn = false,
                     float shThreshold = 0.15f,
                     float rubberSlewMs = 140.0f,
                     float mashAmount = 0.0f,
                     bool looperPostFx = false,
                     const ClockModConfig& clockMod = {},
                     const DegradeConfig& degrade = {},
                     const LoopMemoryConfig& loopMem = {},
                     bool hqOversample = false,
                     float effBaseTimeMs = 400.0f);

    void processPostFxLooper (juce::AudioBuffer<float>& wetBuffer,
                              const float* triggerDryL,
                              const float* triggerDryR,
                              int numSamples,
                              bool freezeEnabled,
                              int freezeMode,
                              bool loopHalfSpeed,
                              bool loopReverse,
                              float freezeLoopSamples,
                              float shThreshold,
                              const LoopMemoryConfig& loopMem = {}) noexcept;

    void pushFeedback (const float* fbL, const float* fbR, int numSamples, bool freezeEnabled = false);
    void readTapSample (int sampleIdxInBlock, int blockSamples, float delaySamples, float& outL, float& outR) const noexcept;
    void readTapSampleStereo (int sampleIdxInBlock,
                              int blockSamples,
                              float delaySamplesL,
                              float delaySamplesR,
                              float& outL,
                              float& outR) const noexcept;
    void readTapBlockStereo (int numSamples,
                             const float* delaySamplesL,
                             const float* delaySamplesR,
                             float* outL,
                             float* outR) const noexcept;
    void readTapBlockStereoConst (int numSamples,
                                  float delaySamplesL,
                                  float delaySamplesR,
                                  float* outL,
                                  float* outR) const noexcept;
    bool hasBlockModLag() const noexcept { return blockHasModLag || blockHasLiveJump; }

    float getMaxDelaySamples() const noexcept { return maxDelaySamples.load (std::memory_order_relaxed); }
    double getSampleRate() const noexcept { return sampleRate; }
    float getPerformanceTimeScale() const noexcept { return currentPerfTimeScale.load (std::memory_order_relaxed); }
    int getShCaptureCount() const noexcept { return shCaptureCount.load (std::memory_order_relaxed); }
    float getEnvWarpLevel() const noexcept { return envWarpLevel.load (std::memory_order_relaxed); }
    int getSpliceClickCount() const noexcept { return spliceClickCount.load (std::memory_order_relaxed); }
    int getBufferJumpCount() const noexcept { return bufJumpCount.load (std::memory_order_relaxed); }

private:
    static float readLagrange (const float* buf, int totalSize, int writeIdx, float delaySamples, int validSamples) noexcept;
    float shapePreampSample (float x, int channel, int model, float driveGain, float invSqrtDrive) noexcept;
    float processDacSample (float x, int channel, int dacModel) noexcept;
    float nextWhiteNoise() noexcept;
    void applySeamCrossfade (float* flL, float* flR, int len, const float* preL, const float* preR, int preCount) noexcept;

    // v1.13.0 ADAA1 waveshapers + 2x HQ IIR oversampling + Dynamic Tape & Time-Coupled 4-Pole BBD
    std::array<Adaa1Tanh, 2> preampAdaaTanh;
    std::array<Adaa1SoftClip, 2> preampAdaaDmm;
    std::array<Adaa1AsymTube, 2> preampAdaaTube;
    std::array<Adaa1Tanh, 2> dacAdaaTanh;
    int lastPreampModel = -1;
    int lastDacModel = -1;
    bool lastHqPreampActive = false;
    juce::dsp::Oversampling<float> preampOversampler { 2, 1, juce::dsp::Oversampling<float>::filterHalfBandPolyphaseIIR, false };
    juce::AudioBuffer<float> preampOsBuf;
    std::array<float, 2> tapeFluxEnv { 0.0f, 0.0f };
    std::array<float, 2> tapeBumpState { 0.0f, 0.0f };
    std::array<float, 2> clockLpState2 { 0.0f, 0.0f };
    std::array<float, 2> cachedTapeDynC { 0.65f, 0.65f };
    std::array<uint32_t, 2> tapeDynTick { 0u, 0u };
    float cachedTapeFluxAtt = 0.99f;
    float cachedTapeFluxRel = 0.9995f;
    float cachedTapeBumpCoeff = 0.012f;
    StereoBiquad bbdRecon1;
    StereoBiquad bbdRecon2;
    float cachedBbdCutHz = -1.0f;

    juce::AudioBuffer<float> dryBuffer;
    juce::AudioBuffer<float> fbBuffer;
    std::vector<float> sumRing; // Interleaved stereo [L, R] = dry + fb for 1-stream cache-friendly tap reads
    int totalSize = 0;
    int totalMask = 0;
    bool blockHasModLag = false;
    int writePos = 0;
    int blockStartPos = 0;
    int validHistorySamples = 0;
    int blockValidBefore = 0;
    std::atomic<float> maxDelaySamples { 441000.0f };
    double sampleRate = 44100.0;

    // Input Auto-Swell state
    float swellFastEnv = 0.0f;
    float swellSlowEnv = 0.0f;
    float swellGain = 1.0f;

    // Clock Multiply (1x/2x/4x/8x), DAC/Tape/BBD, Tape Age/Crinkle, Drive Noise & Compander state
    int decimCounter = 0;
    std::array<float, 2> heldSample { 0.0f, 0.0f };
    std::array<float, 2> aaLpState { 0.0f, 0.0f };
    std::array<float, 2> clockLpState { 0.0f, 0.0f };
    std::array<float, 2> admIntegrator { 0.0f, 0.0f };
    std::array<float, 2> admStep { 0.01f, 0.01f };
    std::array<float, 2> ageLpState { 0.0f, 0.0f };
    std::array<float, 2> ageBumpState { 0.0f, 0.0f };
    float crinkleLagState = 0.0f;
    float crinkleDropEnv = 0.0f;
    uint32_t noiseRng = 0x13579bdfu;
    std::array<float, 2> hissLp { 0.0f, 0.0f };
    std::array<float, 2> hissHp { 0.0f, 0.0f };
    float companderInEnv = 0.0f;

    double wowPhase = 0.0;
    double flutterPhase = 0.0;
    float currentWowSamples = 0.0f;
    std::vector<float> modLagPerSample;  // L wow/flutter + crinkle + brake + ext mod lag per sample
    std::vector<float> modLagPerSampleR; // R lag per sample (diverges when stereoPhaseDeg > 0)

    // Momentary Rubberneck & Tape Brake state
    std::atomic<float> currentPerfTimeScale { 1.0f };
    float brakeSpeed = 1.0f;
    float brakeFreezeLag = 0.0f;

    // Non-destructive Looper (Lock / Overdub / Replace / S&H + Half-Speed + Reverse) shared across Pre/Post FX
    LazyAudioBuffer freezeLoopBuf;
    bool wasFrozen = false;
    bool wasFrozenPost = false;
    int freezeLoopLen = 4096;
    int freezeWriteIdx = 0;
    double freezeReadPhase = 0.0;
    int postHistoryWritePos = 0;
    int postHistoryValidSamples = 0;
    int postLoopStartPos = 0;
    int postLoopValidAtCapture = 0;
    int postFreezeUnreadPrefix = 0;
    int postFreezeZeroCursor = 0;
    int preFreezeStartPos = 0;
    int preFreezeCopiedCount = 0;
    int preFreezeValidAtCapture = 0;
    int preFreezeSeamLen = 0;
    std::array<float, 24> preFreezeTailSeamL {};
    std::array<float, 24> preFreezeTailSeamR {};
    bool shCapturing = false;
    int shCapturePos = 0;
    int shCooldownSamples = 0;
    bool shWasAbove = false;
    std::atomic<int> shCaptureCount { 0 };

    std::array<float, 2> eraLpWarm { 0.0f, 0.0f };
    std::array<float, 2> eraLpSub  { 0.0f, 0.0f };
    std::array<float, 2> eraLpTilt { 0.0f, 0.0f };
    std::array<float, 2> oilCanHp  { 0.0f, 0.0f };
    std::array<float, 2> oilCanBp  { 0.0f, 0.0f };

    // Precomputed sample-rate filter & envelope coefficients (eliminates per-block std::exp)
    float dacTapeCoeff = 0.65f;
    float dacBbdCoeff = 0.39f;
    float dac10BitCoeff = 0.78f;
    float dac18BitCoeff = 0.86f;
    float dac8BitCoeff = 0.72f;
    float dacPtCoeff = 0.33f;
    float dacOilHpCoeff = 0.025f;
    float dacOilLpCoeff = 0.29f;
    float admLeakCoeff = 0.9995f;
    std::array<float, 4> cachedAaLpCoeff { 1.0f, 0.7f, 0.45f, 0.26f };
    float cachedDropDecay = 0.999f;
    float cachedDustDecay = 0.985f;
    float cachedEraWarmCoeff = 0.35f;
    float cachedEraSubCoeff = 0.036f;
    float cachedEraTiltCoeff = 0.11f;
    float cachedAgeBumpCoeff = 0.015f;
    float cachedCrinkleLpCoeff = 0.0018f;
    float cachedCrinkleDropDecay = 0.9993f;
    float cachedHissLpCoeff = 0.47f;
    float cachedHissHpCoeff = 0.025f;
    float cachedCompAtt = 0.9935f;
    float cachedCompRel = 0.9997f;
    float cachedFastAtt = 0.993f;
    float cachedFastRel = 0.9997f;
    float cachedBrakeSlew = 0.00012f;
    float cachedSwellSlowDecay = 0.9985f;
    float cachedEnvWarpAtt = 0.9948f;
    float cachedEnvWarpRel = 0.9998f;
    float cachedBurnRel = 0.9995f;
    float cachedBurnDropDec = 0.999f;
    float cachedRevTremClickDec = 0.9885f;
    float cachedSpliceDec = 0.9926f;
    float cachedFsrSlew = 0.00025f;
    float srRateScale = 1.0f;
    bool blockHasLiveJump = false;

    // Zone C (#6): Extended clock modulation state
    double extLfoPhaseA = 0.0;
    double extLfoPhaseB = 0.23;
    double lorenzX = 0.1, lorenzY = 0.0, lorenzZ = 20.0;
    float randWalkState = 0.0f;
    float randWalkStateR = 0.0f;
    float randHoldTarget = 0.0f;
    float randHoldTargetR = 0.0f;
    float modGlideState = 0.0f;
    float modGlideStateR = 0.0f;

    // Zone C (#7): Envelope warp, degrade, VHS scrape, burned oxide, reverse tremolo, splice click & FSR drop
    float envWarpDet = 0.0f;
    float envWarpLag = 0.0f;
    float envWarpVel = 0.0f;
    std::atomic<float> envWarpLevel { 0.0f };
    float degradeAccum = 0.0f;
    std::array<float, 2> degradeHeld { 0.0f, 0.0f };
    std::array<float, 2> vhsHpState { 0.0f, 0.0f };
    std::array<float, 2> vhsLpState { 0.0f, 0.0f };
    float burnEnv = 0.0f;
    float burnDropEnv = 0.0f;
    double revTremPhase = 0.0;
    float revTremClickEnv = 0.0f;
    double splicePhaseSamples = 0.0;
    float spliceEnv = 0.0f;
    std::atomic<int> spliceClickCount { 0 };
    float fsrSpeed = 1.0f;
    float fsrLag = 0.0f;
    float dustCrackleEnv = 0.0f;
    float dropoutEnv = 0.0f;

    // Zone C (#5): Click-free loop splice & buffer jump state
    double jumpClockPhase = 0.0;
    double jumpFromPhase = 0.0;
    int jumpFadePos = 0;
    int jumpFadeLen = 384;
    bool jumpReverseActive = false;
    int liveJumpFadePos = 0;
    int liveJumpFadeLen = 384;
    float liveJumpOldLag = 0.0f;
    float liveJumpNewLag = 0.0f;
    std::vector<float> liveJumpMixPerSample;
    std::vector<float> liveJumpOldLagPerSample;
    std::vector<float> liveJumpNewLagPerSample;
    std::atomic<int> bufJumpCount { 0 };
};

class Layer2Routing
{
public:
    void prepare (double sampleRate);
    void reset();

    void setTapSerialBlend (int tapIndex, float blend) noexcept;
    void setGlobalSerialMode (bool serialEnabled) noexcept;
    void setDelaySlewMs (float slewMs) noexcept;

    static float computeSpacingMultiplier (int spacingMode,
                                           int tapIndex,
                                           int activeTaps,
                                           float subdivMultiplier) noexcept;

    static float computeTaperGain (float taperAmount, int tapIndex, int activeTaps) noexcept;
    static float computeAccentGain (int accentCurve, float accentDepth, int tapIndex, int activeTaps) noexcept;

    float computeTapDelaySamples (double sampleRate,
                                  float masterTimeMs,
                                  bool syncEnabled,
                                  double bpm,
                                  float subdivMultiplier,
                                  int pluginLatencySamples,
                                  bool pluginLatencyActive,
                                  float maxDelaySamples,
                                  int spacingMode = 0,
                                  int tapIndex = 0,
                                  int activeTaps = kDefaultTaps,
                                  float dragAmount = 0.0f,
                                  bool delayOff = false,
                                  float perfTimeScale = 1.0f,
                                  float grooveSwing = 0.0f,
                                  float grooveFeel = 0.0f,
                                  float tapSpread = 1.0f,
                                  float tapSkew = 0.0f,
                                  float tapRandom = 0.0f,
                                  float tapClockRate = 1.0f,
                                  float netWarpAmt = 0.0f) const noexcept;

    void fillTapInput (int tapIndex,
                       const Layer1Clock& clock,
                       float targetDelaySamples,
                       const juce::AudioBuffer<float>& serialPrevBuf,
                       juce::AudioBuffer<float>& destTapBuf,
                       int numSamples,
                       float pdcClockOffsetSamples = 0.0f) noexcept;

    void fillTapInputStereo (int tapIndex,
                             const Layer1Clock& clock,
                             float targetDelaySamplesL,
                             float targetDelaySamplesR,
                             const juce::AudioBuffer<float>& serialPrevBuf,
                             juce::AudioBuffer<float>& destTapBuf,
                             int numSamples,
                             float pdcClockOffsetSamples = 0.0f,
                             bool crossfadeTimeMode = false) noexcept;

    float getEffectiveDelayMs (int tapIndex, double sampleRate) const noexcept;
    float getCurrentDelaySamples (int tapIndex) const noexcept;
    void advanceMutedTap (int tapIndex, float targetDelaySamplesL, float targetDelaySamplesR, int numSamples) noexcept;
    bool isTapSerialActive (int tapIndex) const noexcept
    {
        if (tapIndex < 0 || tapIndex >= kNumTaps)
            return false;
        const auto idx = static_cast<size_t> (tapIndex);
        return serialBlendTargets[idx] > 0.0001f
            || serialBlendSmoothers[idx].isSmoothing()
            || serialBlendSmoothers[idx].getCurrentValue() > 0.0001f;
    }

private:
    double currentSampleRate = 44100.0;
    float currentDelaySlewMs = 50.0f;
    std::array<juce::SmoothedValue<float>, kNumTaps> delaySmoothersL;
    std::array<juce::SmoothedValue<float>, kNumTaps> delaySmoothersR;
    std::array<juce::SmoothedValue<float>, kNumTaps> serialBlendSmoothers;
    std::array<float, kNumTaps> serialBlendTargets {};
    std::array<bool, kNumTaps> needsDelaySnap {};

    // Dual-readhead crossfade state ("Fade" time-change mode, Chronoblob2 / Sealegs style)
    std::array<bool, kNumTaps> fadeActive {};
    std::array<float, kNumTaps> fadeHeadAL {};
    std::array<float, kNumTaps> fadeHeadAR {};
    std::array<float, kNumTaps> fadeHeadBL {};
    std::array<float, kNumTaps> fadeHeadBR {};
    std::array<int, kNumTaps> fadePos {};
    std::array<int, kNumTaps> fadeLen {};
};

class Layer3TapStrip
{
public:
    Layer3TapStrip() = default;

    void setTapIndex (int idx) noexcept { tapIndex = idx; }
    void prepare (double sampleRate, int maxBlock);
    void reset();

    static int computeScaleDegreeSemitones (int scaleMode, int scaleRoot, int degree) noexcept;
    static int quantizeSemitoneToScale (int semitone, int scaleMode, int scaleRoot) noexcept;

    void processBlock (juce::AudioBuffer<float>& stereoBuffer,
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
                       bool reversePlayhead = false,
                       int pitchSemitones = 0,
                       int filterMode = 0,
                       float filterResonance = 0.0f,
                       float dispersionAmount = 0.0f,
                       float attackAmount = 0.0f,
                       int xoverBand = 0,
                       float xoverFreqHz = 350.0f,
                       int chanMode = 0,
                       float detuneCents = 0.0f,
                       bool transientReverse = false,
                       int envFollowTarget = 0,
                       float envFollowDepth = 0.0f,
                       float envPanSign = 1.0f,
                       juce::AudioBuffer<float>* outPreVstClean = nullptr,
                       int playheadPitchMode = 0,
                       int tapModTarget = 0,
                       int tapModWave = 0,
                       float tapModRateHz = 1.2f,
                       float tapModDepth = 0.0f,
                       float slotMix = 1.0f);

    HostedSlot& getSlot() noexcept { return slot; }
    const HostedSlot& getSlot() const noexcept { return slot; }

    bool isSleeping() const noexcept { return sleeping.load (std::memory_order_acquire); }
    bool isGainActiveOrSmoothing() const noexcept
    {
        return ! needsSnap && (smoothGain.isSmoothing() || smoothGain.getCurrentValue() > 1.0e-5f);
    }
    void markSilentMuted() noexcept
    {
        sleeping.store (false, std::memory_order_release);
        outputPeakLinear.store (0.0f, std::memory_order_relaxed);
    }
    float consumeOutputPeak() noexcept { return outputPeakLinear.exchange (0.0f, std::memory_order_acq_rel); }
    float getEnvelopeLevel() const noexcept { return envelopeLevel.load (std::memory_order_relaxed); }

    size_t getBufferBytes() const noexcept
    {
        return cachedBufferBytes.load (std::memory_order_acquire);
    }

private:
    static float computeRms (const juce::AudioBuffer<float>& buf, int numSamples) noexcept;
    void processPlayheadPitchAndReverse (juce::AudioBuffer<float>& buf,
                                         int numSamples,
                                         bool reverse,
                                         int pitchSemitones,
                                         float detuneCents,
                                         bool transientReverse,
                                         int playheadPitchMode,
                                         bool keepPitchEngineActive = false) noexcept;
    void processAllpassDispersion (juce::AudioBuffer<float>& buf, int numSamples, float amount) noexcept;
    void processAttackSoftener (juce::AudioBuffer<float>& buf, int numSamples, float attackAmt) noexcept;
    void processHaasOffset (juce::AudioBuffer<float>& buf, int numSamples, bool lagRightChannel) noexcept;

    HostedSlot slot;
    juce::dsp::LinkwitzRileyFilter<float> xoverFilter;
    int lastXoverBand = 0;
    float cachedXoverFreqHz = -1.0f;
    int lastChanMode = 0;
    InlineStereoTptSvf loCutFilter;
    InlineStereoTptSvf hiCutFilter;
    InlineStereoTptSvf synthFilter2;
    juce::AudioBuffer<float> drySlotBuffer;

    int haasBufLen = 8192;
    juce::AudioBuffer<float> haasBuffer;
    int haasWritePos = 0;
    int grainValidSamples = 0;
    bool grainDirty = false;
    bool grainNeedsClearOnRead = false;
    bool haasDirty = false;
    bool apDirty = false;

    // Pre-allocated stereo granular pitch / reverse / RevPitch / transient-reverse buffer (power-of-2 mask)
    int grainBufLen = 8192;
    int grainBufMask = 8191;
    int grainWindowSamples = 2048;
    juce::AudioBuffer<float> grainBuffer;
    int grainWritePos = 0;
    double grainPhaseL = 0.0;
    double grainPhaseR = 0.0;
    // Zone C (#4): Publison / AMS DMX zero-crossing autocorrelation pitch splicer state
    double xingDelayL = 512.0;
    double xingDelayR = 512.0;
    double xingOldDelayL = 512.0;
    double xingOldDelayR = 512.0;
    int xingFadePosL = 0;
    int xingFadePosR = 0;
    int xingFadeLen = 288;
    // v1.13.0 Phase-aligned 2-grain WSOLA Smooth & Pitch-Synchronous (PSOLA) state
    InlineStereoTptSvf pitchAaFilter;
    float cachedPitchAaCutHz = -1.0f;
    int lastPlayheadPitchMode = -1;
    double smoothDelayAL = 1600.0, smoothDelayBL = 1600.0;
    double smoothDelayAR = 1600.0, smoothDelayBR = 1600.0;
    double psolaPeriodL = 240.0;
    double psolaPeriodR = 240.0;
    int psolaAnalyzeCounter = 0;
    float transRevSlowEnv = 0.0f;
    float transRevGate = 0.0f;

    // Pre-allocated 4-stage all-pass dispersion buffer
    static constexpr int kNumAllpassStages = 4;
    juce::AudioBuffer<float> allpassBuffer;
    std::array<int, kNumAllpassStages> apStageOffset {};
    std::array<int, kNumAllpassStages> apStageLen {};
    std::array<int, kNumAllpassStages> apWriteIdx {};

    // Per-tap Attack envelope softener & Verbos-style envelope follower
    float tapFastEnv = 0.0f;
    float tapAttackGain = 1.0f;
    float envFollowState = 0.0f;
    double tapModPhase = 0.0;
    float tapModShVal = 0.0f;
    uint32_t tapModRng = 0x51a7c3d1u;

    // Precomputed sample-rate envelope coefficients & cached SVF parameters (avoid redundant std::exp/std::tan)
    float cachedTrSlowRel = 0.999f;
    float cachedTrGateDecay = 0.9999f;
    float cachedTapFastAtt = 0.85f;
    float cachedTapFastRel = 0.999f;
    float cachedAttackAmt = -1.0f;
    float cachedAttackRiseCoeff = 1.0f;
    int cachedEnvBlockLen = 0;
    float cachedEnvAtt = 0.75f;
    float cachedEnvRel = 0.97f;
    int cachedFltMode = -1;
    float cachedLoCutHz = -1.0f;
    float cachedHiCutHz = -1.0f;
    float cachedLoQ = -1.0f;
    float cachedHiQ = -1.0f;
    bool cachedLoActive = false;
    bool cachedHiActive = false;

    juce::SmoothedValue<float> smoothGain;
    juce::SmoothedValue<float> smoothPan;
    juce::SmoothedValue<float> slotWetMix;

    double sampleRate = 44100.0;
    int tapIndex = 0;
    int silentSamples = 0;
    bool needsSnap = true;
    std::atomic<bool> sleeping { false };
    std::atomic<float> outputPeakLinear { 0.0f };
    std::atomic<float> envelopeLevel { 0.0f };
    std::atomic<size_t> cachedBufferBytes { sizeof (Layer3TapStrip) };
};

class Layer4Safety
{
public:
    // Zone C (#8): Linear Hz frequency shifter, Ghost detuned diffusion, Barberpole phaser, Dynamic/TZ/Vertical BBD flanger & Magic
    struct SpectralFxConfig
    {
        float freqShiftHz = 0.0f;      // -2000..+2000 Hz
        int freqShiftMode = 0;         // 0=Shift-Once (wet), 1=Continuous (feedback spiral)
        float freqShiftMix = 1.0f;     // 0..1
        float ghostAmt = 0.0f;         // 0..1 opposite-sign L/R Hz detuned diffusion
        float ghostDetuneHz = 6.5f;    // 0..40 Hz
        int modMode = 0;               // 0=Off, 1=Barber, 2=DynFlng, 3=TZFlng, 4=VrtBBD
        float modRateHz = 0.35f;       // -5..+5 Hz (signed for Barberpole direction)
        float modDepth = 0.0f;         // 0..1
        float modFeedback = 0.45f;     // -0.9..+0.9
        float magicAmt = 0.0f;         // 0..1 Rainbow Machine Magic oscillating halo
    };

    void prepare (double sampleRate, int maxBlock);
    void reset();

    void processSpectralFx (juce::AudioBuffer<float>& wetBuffer,
                            int numSamples,
                            const SpectralFxConfig& cfg) noexcept;

    void processFeedbackSpectralFx (juce::AudioBuffer<float>& fbBuffer,
                                    int numSamples,
                                    const SpectralFxConfig& cfg) noexcept;

    void processWetToneAndOctaves (juce::AudioBuffer<float>& wetBuffer,
                                   int numSamples,
                                   float eqFreqHz,
                                   float eqQ,
                                   float eqGainDb,
                                   float tiltDb,
                                   float sweepRateHz,
                                   float sweepDepth,
                                   float octSubMix,
                                   float octUp1Mix,
                                   float octUp2Mix,
                                   float slurmAmount) noexcept;

    void processFeedbackTone (juce::AudioBuffer<float>& fbBuffer,
                              int numSamples,
                              float eqFreqHz,
                              float eqQ,
                              float eqGainDb,
                              float tiltDb,
                              float sweepRateHz,
                              float sweepDepth) noexcept;

    void processFeedbackReturn (juce::AudioBuffer<float>& fbBuffer,
                                int numSamples,
                                float feedbackAmount,
                                bool fbCompressorEnabled = false,
                                int stereoMode = 0,
                                float fbPolarity = 1.0f,
                                float crossFeedback = 0.0f,
                                float recursivePan = 0.0f,
                                bool hqOversample = false,
                                float bassMonoHz = 0.0f);

    void processEchoVerbDiffusion (juce::AudioBuffer<float>& wetBuffer,
                                   int numSamples,
                                   float densityAmount,
                                   float diffSize = 1.0f,
                                   float diffModRateHz = 0.51f,
                                   float diffModDepth = 0.25f);

    void processMasterOutput (juce::AudioBuffer<float>& outBuffer,
                              const juce::AudioBuffer<float>& dryBuffer,
                              const juce::AudioBuffer<float>& wetBuffer,
                              int numSamples,
                              float mixAmount,
                              bool killDry,
                              float duckAmount = 0.0f,
                              int stereoMode = 0,
                              float stereoWidth = 1.0f,
                              int wetPhaseMode = 0,
                              float autopanRateHz = 0.6f,
                              float autopanDepth = 0.0f,
                              bool companderOn = false,
                              float masterFuzz = 0.0f,
                              const juce::AudioBuffer<float>* duckKeyBuffer = nullptr,
                              bool hqOversample = false,
                              float bassMonoHz = 0.0f,
                              bool duckMidFocus = false,
                              float outGainDb = 0.0f);

    void triggerPanic() noexcept { panicFlag.store (true, std::memory_order_release); }
    bool consumePanic() noexcept { return panicFlag.exchange (false, std::memory_order_acq_rel); }

    float consumeOutputPeakLinear() noexcept { return outputPeakLinear.exchange (0.0f, std::memory_order_acq_rel); }
    std::pair<float, float> consumeOutputPeaksLinear() noexcept
    {
        return { outputPeakLinearL.exchange (0.0f, std::memory_order_acq_rel),
                 outputPeakLinearR.exchange (0.0f, std::memory_order_acq_rel) };
    }
    void recordExternalOutputPeaks (float pkL, float pkR) noexcept
    {
        auto storeMax = [] (std::atomic<float>& atom, float val) noexcept
        {
            if (! std::isfinite (val) || val <= 0.0f) return;
            float prev = atom.load (std::memory_order_relaxed);
            while (val > prev && ! atom.compare_exchange_weak (prev, val, std::memory_order_release, std::memory_order_relaxed)) {}
        };
        storeMax (outputPeakLinearL, pkL);
        storeMax (outputPeakLinearR, pkR);
        storeMax (outputPeakLinear, juce::jmax (pkL, pkR));
    }
    float consumeGainReductionDb() noexcept { return gainReductionDb.exchange (0.0f, std::memory_order_acq_rel); }
    float consumeDuckGainReductionDb() noexcept { return duckGainReductionDb.exchange (0.0f, std::memory_order_acq_rel); }

    static inline float sanitizeSample (float x) noexcept
    {
        return std::isfinite (x) ? juce::jlimit (-16.0f, 16.0f, x) : 0.0f;
    }

private:
    int dimBufLen = 2048;
    int slurmBufLen = 2048;
    static constexpr int kNumDiffStages = 2;

    std::array<InlineDcBlocker, 2> dcBlockFb;
    std::array<InlineDcBlocker, 2> dcBlockOut;
    float limEnv = 0.0f;
    float limRelCoeff = 0.9995f;

    // Surgical high-Q parametric EQ, Tilt EQ & resonant Sweep filter (wet + optional separate feedback instance)
    StereoBiquad wetPeakEq, wetTiltLo, wetTiltHi;
    StereoBiquad fbPeakEq, fbTiltLo, fbTiltHi;
    InlineStereoTptSvf wetSweepFilter;
    InlineStereoTptSvf fbSweepFilter;
    double wetSweepPhase = 0.0;
    double fbSweepPhase = 0.0;
    juce::SmoothedValue<float> smoothEqFreq;
    juce::SmoothedValue<float> smoothEqQ;
    juce::SmoothedValue<float> smoothEqGain;
    juce::SmoothedValue<float> smoothTiltDb;
    juce::SmoothedValue<float> smoothFbEqFreq;
    juce::SmoothedValue<float> smoothFbEqQ;
    juce::SmoothedValue<float> smoothFbEqGain;
    juce::SmoothedValue<float> smoothFbTiltDb;
    bool needsToneSnap = true;
    bool needsFbToneSnap = true;
    float cachedWetEqFreq = -1.0f, cachedWetEqQ = -1.0f, cachedWetEqGain = 0.0f, cachedWetTilt = 0.0f;
    float cachedFbEqFreq = -1.0f, cachedFbEqQ = -1.0f, cachedFbEqGain = 0.0f, cachedFbTilt = 0.0f;

    // Precomputed sample-rate envelope/filter coefficients for Layer4Safety
    float cachedFbCompAtt = 0.985f;
    float cachedFbCompRel = 0.9994f;
    float cachedHpCrossCoeff = 0.036f;
    float cachedDuckAtt = 0.975f;
    float cachedDuckRel = 0.999f;
    float cachedExpAtt = 0.9948f;
    float cachedExpRel = 0.9997f;
    float cachedDynFlangeAtt = 0.9965f;
    float cachedDynFlangeRel = 0.99985f;

    // Multi-octave voice blender (-1, +1, +2 oct shimmer / anti-shimmer — bandlimited 2-grain WSOLA cubic, power-of-2 mask)
    int octWindowSamples = 1600;
    int octBufLen = 16384;
    int octBufMask = 16383;
    bool octWasActive = false;
    int octGrainValid = 0;
    int octUp1Valid = 0;
    int octUp2Valid = 0;
    juce::AudioBuffer<float> octGrainBuf;
    juce::AudioBuffer<float> octUp1Buf;
    juce::AudioBuffer<float> octUp2Buf;
    InlineStereoTptSvf octAaUp1;
    InlineStereoTptSvf octAaUp2;
    int octWritePos = 0;
    double octPhaseSub = 0.0;
    double octPhaseUp1 = 0.31;
    double octPhaseUp2 = 0.67;
    double octSubDA = 860.0, octSubDB = 860.0;
    double octUp1DA = 2460.0, octUp1DB = 2460.0;
    double octUp2DA = 5660.0, octUp2DB = 5660.0;
    bool octWsolaInit = false;

    // Eventide Slurm / Keeley Halo multi-tap chorus smear buffer
    juce::AudioBuffer<float> slurmBuffer;
    int slurmWritePos = 0;
    double slurmPhaseA = 0.0;
    double slurmPhaseB = 0.37;

    juce::AudioBuffer<float> dimBuffer;
    int dimWritePos = 0;
    double dimPhaseA = 0.0;
    double dimPhaseB = 0.25;
    std::array<float, 2> dimCrossLp { 0.0f, 0.0f };

    // v1.13.0 8-Line Modulated Hadamard FDN EchoVerb + 2-Stage Stereo Input Diffuser (pre-allocated at 2.15x)
    static constexpr int kNumFdnLines = 8;
    juce::AudioBuffer<float> echoDiffBuffer; // 2-stage stereo input all-pass diffuser
    std::array<std::array<int, kNumDiffStages>, 2> echoDiffOffset {};
    std::array<std::array<int, kNumDiffStages>, 2> echoDiffBaseLen {};
    std::array<std::array<int, kNumDiffStages>, 2> echoDiffAllocLen {};
    std::array<std::array<int, kNumDiffStages>, 2> echoDiffAllocMask {};
    std::array<std::array<int, kNumDiffStages>, 2> echoDiffWriteIdx {};
    juce::AudioBuffer<float> fdnBuffer; // 8 channels x maxLineAlloc (power-of-2 masked)
    std::array<int, kNumFdnLines> fdnBaseLen {};
    std::array<int, kNumFdnLines> fdnAllocLen {};
    std::array<int, kNumFdnLines> fdnAllocMask {};
    std::array<int, kNumFdnLines> fdnWriteIdx {};
    std::array<float, kNumFdnLines> fdnLpState {};
    std::array<float, kNumFdnLines> fdnHpState {};
    float cachedFdnDampLp = 0.45f;
    float cachedFdnDampHp = 0.012f;
    double echoDiffModPhase = 0.0;
    juce::SmoothedValue<float> smoothDiffSize;

    // v1.13.0 ADAA1 + 2x HQ oversampling + Bass Mono-Maker + Mid-Focus Ducking
    std::array<Adaa1Tanh, 2> fbAdaa;
    std::array<Adaa1Tanh, 2> fuzzAdaaMain;
    std::array<Adaa1Tanh, 2> fuzzAdaaHarm;
    juce::dsp::Oversampling<float> fbOversampler { 2, 1, juce::dsp::Oversampling<float>::filterHalfBandPolyphaseIIR, false };
    juce::dsp::Oversampling<float> fuzzOversampler { 2, 1, juce::dsp::Oversampling<float>::filterHalfBandPolyphaseIIR, false };
    static constexpr int kFuzzAlignRingSize = 16;
    static constexpr int kFuzzAlignRingMask = kFuzzAlignRingSize - 1;
    std::array<float, kFuzzAlignRingSize> fuzzDryAlignL {};
    std::array<float, kFuzzAlignRingSize> fuzzDryAlignR {};
    int fuzzDryAlignWp = 0;
    bool lastHqFbActive = false;
    bool lastHqFuzzActive = false;
    StereoBiquad fbSideHp;
    StereoBiquad wetSideHp;
    float cachedFbBassMonoHz = -1.0f;
    float cachedWetBassMonoHz = -1.0f;
    StereoBiquad duckMidBp;
    bool lastDuckMidFocus = false;

    double currentSampleRate = 44100.0;

    juce::SmoothedValue<float> smoothFeedback;
    juce::SmoothedValue<float> smoothFbPolarity;
    juce::SmoothedValue<float> smoothCrossFb;
    juce::SmoothedValue<float> smoothMix;
    juce::SmoothedValue<float> smoothDryGain;
    juce::SmoothedValue<float> smoothStereoWidth;
    juce::SmoothedValue<float> smoothOutTrimGain;

    double autopanPhase = 0.0;
    float companderOutEnv = 0.0f;
    float fbCompEnv = 0.0f;
    float duckEnv = 0.0f;

    // Zone C (#8) pre-allocated spectral FX state
    StereoHilbertShifter wetHilbert;
    StereoHilbertShifter fbHilbert;
    StereoHilbertShifter ghostHilbert;
    static constexpr int kNumBarberStages = 6;
    std::array<float, 257> barberApLut {};
    std::array<std::array<std::array<float, kNumBarberStages>, 2>, 2> barberX1 {};
    std::array<std::array<std::array<float, kNumBarberStages>, 2>, 2> barberY1 {};
    std::array<float, 2> barberFbPrev { 0.0f, 0.0f };
    double spectralModPhase = 0.0;
    float dynFlangeEnv = 0.0f;
    int flangeBufLen = 2048;
    juce::AudioBuffer<float> flangeBuffer;
    int flangeWritePos = 0;
    std::array<float, 2> flangeFbPrev { 0.0f, 0.0f };
    int magicBufLen = 4096;
    juce::AudioBuffer<float> magicBuffer;
    int magicWritePos = 0;
    double magicPhaseA = 0.0;
    double magicPhaseB = 0.5;
    std::array<float, 2> magicFbPrev { 0.0f, 0.0f };

    float brickwallCeiling = 0.96605088f; // -0.3 dBFS
    bool needsFeedbackSnap = true;
    bool needsOutputSnap = true;
    std::atomic<bool> panicFlag { false };
    std::atomic<float> outputPeakLinear { 0.0f };
    std::atomic<float> outputPeakLinearL { 0.0f };
    std::atomic<float> outputPeakLinearR { 0.0f };
    std::atomic<float> gainReductionDb { 0.0f };
    std::atomic<float> duckGainReductionDb { 0.0f };
};
