#include "Reconstruct.h"
#include <juce_dsp/juce_dsp.h>
#include <complex>

namespace
{
// A track's straight line taken away (least squares over its index): what is left is its wobble. Shared by the two
// vibrato measures below (integral audit 01-12-2026: it was written out twice, the same operations in the same order).
void removeLine (std::vector<double>& c)
{
    const int m = (int) c.size();
    double mt = 0.0, mc = 0.0;
    for (int i = 0; i < m; ++i) { mt += i; mc += c[(size_t) i]; }
    mt /= m; mc /= m;
    double sxy = 0.0, sxx = 0.0;
    for (int i = 0; i < m; ++i) { sxy += (i - mt) * (c[(size_t) i] - mc); sxx += (i - mt) * (i - mt); }
    const double slope = sxx > 0.0 ? sxy / sxx : 0.0;
    for (int i = 0; i < m; ++i)
        c[(size_t) i] -= mc + slope * (i - mt);
}
}

namespace Reconstruct
{
namespace
{
constexpr float twoPi = juce::MathConstants<float>::twoPi;

inline float wrapPhase (float x) noexcept
{
    return x - twoPi * std::round (x / twoPi);
}

float gaussian (juce::Random& rng) noexcept
{
    return (rng.nextFloat() + rng.nextFloat() + rng.nextFloat() + rng.nextFloat() - 2.0f) * 1.732f;
}

// One analysed frame of the region.
struct Frame
{
    std::vector<float> magL, magR, angL, angR, angM, freq;  // freq: cycles per sample
    std::vector<int> owner;                                 // tonal peak that owns each bin, or -1
    std::vector<int> peaks;
};

// Short enough for the frames to follow how the sound moves, long enough to resolve its
// harmonics (about eight periods when the pitch is known).
int fftOrderFor (int regionLength, double sr, double period)
{
    const double wanted = period > 0.0 ? 8.0 * period : 0.05 * sr;
    int order = 11;
    while ((1 << order) < wanted && order < 15)
        ++order;
    while (order > 10 && (1 << order) > regionLength / 2)
        --order;
    return order;
}

void findPeaks (Frame& f, int bins, float tonalDb, int N)
{
    std::vector<float> logP ((size_t) bins);
    for (int k = 0; k < bins; ++k)
    {
        const float p = f.magL[(size_t) k] * f.magL[(size_t) k] + f.magR[(size_t) k] * f.magR[(size_t) k];
        logP[(size_t) k] = 10.0f * std::log10 (p + 1.0e-14f);
    }

    // Local floor: mean of the log spectrum around each bin.
    const int W = std::max (12, N / 256);
    std::vector<double> prefix ((size_t) bins + 1, 0.0);
    for (int k = 0; k < bins; ++k)
        prefix[(size_t) k + 1] = prefix[(size_t) k] + logP[(size_t) k];

    const float top = *std::max_element (logP.begin(), logP.end());
    f.owner.assign ((size_t) bins, -1);
    f.peaks.clear();

    for (int k = 2; k < bins - 2; ++k)
    {
        const float v = logP[(size_t) k];
        if (v < logP[(size_t) k - 1] || v < logP[(size_t) k + 1] || v < logP[(size_t) k - 2] || v < logP[(size_t) k + 2] || v < top - 80.0f)
            continue;
        const int a = std::max (0, k - W), b = std::min (bins, k + W + 1);
        const float floorDb = (float) ((prefix[(size_t) b] - prefix[(size_t) a]) / (b - a));
        if (v - floorDb < tonalDb)
            continue;
        f.peaks.push_back (k);
    }

    // A peak owns the bins of its main lobe, up to the valley shared with its neighbours.
    for (const int k : f.peaks)
    {
        int lo = k, hi = k;
        while (lo > 1 && k - lo < 5 && logP[(size_t) lo - 1] < logP[(size_t) lo])
            --lo;
        while (hi < bins - 2 && hi - k < 5 && logP[(size_t) hi + 1] < logP[(size_t) hi])
            ++hi;
        for (int b = lo; b <= hi; ++b)
            if (f.owner[(size_t) b] < 0 || std::abs (b - k) < std::abs (b - f.owner[(size_t) b]))
                f.owner[(size_t) b] = k;
    }
}


// Look-ahead limiter over a loop: done here, with time to look ahead, it costs no latency when
// playing. The gain is the minimum of the needs around each sample, then smoothed.
void limitLoop (juce::AudioBuffer<float>& loop, double sr, float ceiling)
{
    const int n = loop.getNumSamples();
    const int reach = std::max (8, (int) (0.002 * sr));
    if (n <= 4 * reach)
        return;

    std::vector<float> need ((size_t) n);
    const float* l = loop.getReadPointer (0);
    const float* r = loop.getReadPointer (1);
    bool anyOver = false;
    for (int i = 0; i < n; ++i)
    {
        const float peak = std::max (std::abs (l[i]), std::abs (r[i]));
        need[(size_t) i] = peak > ceiling ? ceiling / peak : 1.0f;
        anyOver = anyOver || peak > ceiling;
    }
    if (! anyOver)
        return;

    // Sliding minimum over 2 * reach + 1 samples, wrapping around the loop.
    const int window = 2 * reach + 1;
    std::vector<float> lowest ((size_t) n);
    std::vector<int> queue ((size_t) (n + 2 * window));
    int head = 0, tail = 0;
    for (int i = -window + 1; i < n; ++i)
    {
        const int enter = i + reach;
        const float v = need[(size_t) ((enter + 2 * n) % n)];
        while (tail > head && need[(size_t) ((queue[(size_t) tail - 1] + 2 * n) % n)] >= v)
            --tail;
        queue[(size_t) tail++] = enter;
        while (queue[(size_t) head] < i - reach)
            ++head;
        if (i >= 0)
            lowest[(size_t) i] = need[(size_t) ((queue[(size_t) head] + 2 * n) % n)];
    }

    // Mean over the same span: never above what any sample in reach needs.
    double sum = 0.0;
    for (int i = -reach; i <= reach; ++i)
        sum += lowest[(size_t) ((i + n) % n)];

    float* wl = loop.getWritePointer (0);
    float* wr = loop.getWritePointer (1);
    for (int i = 0; i < n; ++i)
    {
        const float g = (float) (sum / window);
        wl[i] *= g;
        wr[i] *= g;
        sum += lowest[(size_t) ((i + reach + 1) % n)] - lowest[(size_t) ((i - reach + n) % n)];
    }
}
}

juce::AudioBuffer<float> flattenedRegion (const juce::AudioBuffer<float>& audio, double sr, Region r)
{
    const int len = std::max (0, r.end - r.start);
    juce::AudioBuffer<float> out (2, len);
    const int ch1 = audio.getNumChannels() > 1 ? 1 : 0;
    const float* L = audio.getReadPointer (0) + r.start;
    const float* R = audio.getReadPointer (ch1) + r.start;

    std::vector<double> prefix ((size_t) len + 1, 0.0);
    for (int i = 0; i < len; ++i)
        prefix[(size_t) i + 1] = prefix[(size_t) i] + 0.5 * ((double) L[i] * L[i] + (double) R[i] * R[i]);

    const int half = std::max (32, (int) (0.025 * sr));
    double loudest = 0.0;
    std::vector<float> level ((size_t) len);
    for (int i = 0; i < len; ++i)
    {
        const int a = std::max (0, i - half), b = std::min (len, i + half);
        level[(size_t) i] = (float) std::sqrt ((prefix[(size_t) b] - prefix[(size_t) a]) / std::max (1, b - a));
        loudest = std::max (loudest, (double) level[(size_t) i]);
    }

    const float floorLevel = (float) (loudest * 0.01) + 1.0e-9f;
    for (int i = 0; i < len; ++i)
    {
        const float g = 1.0f / std::max (floorLevel, level[(size_t) i]);
        out.setSample (0, i, L[i] * g);
        out.setSample (1, i, R[i] * g);
    }
    return out;
}

namespace
{
// Same balance between centre and sides as the region has when it is heard. Measured before
// flattening: flattening lifts the quiet end, and a room tail would make the whole bed too wide.
void matchWidth (juce::AudioBuffer<float>& bed, const juce::AudioBuffer<float>& audio, Region region)
{
    const int T = bed.getNumSamples();
    {
        double srcMid = 0.0, srcSide = 0.0, bedMid = 0.0, bedSide = 0.0;
        const float* srcL = audio.getReadPointer (0);
        const float* srcR = audio.getReadPointer (audio.getNumChannels() > 1 ? 1 : 0);
        for (int i = region.start; i < region.end; ++i)
        {
            srcMid += ((double) srcL[i] + srcR[i]) * ((double) srcL[i] + srcR[i]);
            srcSide += ((double) srcL[i] - srcR[i]) * ((double) srcL[i] - srcR[i]);
        }
        for (int i = 0; i < T; ++i)
        {
            const double x = bed.getSample (0, i), y = bed.getSample (1, i);
            bedMid += (x + y) * (x + y);
            bedSide += (x - y) * (x - y);
        }

        if (srcMid > 1.0e-9 && srcSide > 1.0e-6 * srcMid && bedMid > 1.0e-9 && bedSide > 1.0e-9)
        {
            const double excessDb = juce::jlimit (-24.0, 24.0, 10.0 * std::log10 ((bedSide / bedMid) / (srcSide / srcMid)));
            const float gMid = (float) std::pow (10.0, excessDb / 40.0), gSide = 1.0f / gMid;   // their ratio moves twice, in power
            float* wl = bed.getWritePointer (0);
            float* wr = bed.getWritePointer (1);
            for (int i = 0; i < T; ++i)
            {
                const float m = 0.5f * (wl[i] + wr[i]) * gMid, sd = 0.5f * (wl[i] - wr[i]) * gSide;
                wl[i] = m + sd;
                wr[i] = m - sd;
            }
        }
    }
}

}

namespace
{
// Additive bed (28-11-2026): the stable partials the region really has, each a sinusoid of constant frequency,
// level, phase and stereo image measured over the whole region, plus the region's own noise, steady, with the
// stereo coherence it has. Nothing moves at random, so every voice reading it is as steady as the region, and two
// voices whose partials coincide (an octave, a fifth) add up the same way all the time. The length is a power of
// two and each partial a whole number of cycles in it, so the loop has no seam. A regular vibrato in the region is
// kept (same rate and depth, a whole number of cycles in the loop); `evolve` adds the slow level motion each
// partial has in the region, played forwards and backwards.
struct Partial
{
    double freq = 0.0;              // cycles per sample
    float ampL = 0.0f, ampR = 0.0f;
    float phaseL = 0.0f, phaseR = 0.0f;   // at the centre of the region
    int bin = 0;                    // in the long padded spectrum
};

int nextPow2Order (double n)
{
    int order = 1;
    while ((double) (1 << order) < n && order < 24)
        ++order;
    return order;
}

juce::AudioBuffer<float> makeAdditiveBed (const juce::AudioBuffer<float>& audio, double sr, Region region, const BedOptions& o, bool evolve)
{
    // Lab diagnosis (methods 11 and 12): the partials alone or the noise alone, at their own level.
    const bool partialsOnly = o.method == 11, noiseOnly = o.method == 12;
    // Round 2 (29-11-2026), see docs/motor_a_reconstruccion_2026-11-28.md:
    //   4 B smooth: noise of the settled sound, and the upper partials drifting very slowly against each other
    //   5 B alive: 4 plus a slow, non-repeating level motion of every partial, as deep as the region's
    //   6 C without the loop: the region's real motion, cut in pieces and laid in an order that does not repeat
    //   7 hybrid: the body (lowest partials) steady as in B, the region's real motion above it, settled noise
    //     and the slow drift
    //   8 B with the upper partials' phases spread (no drift), settled noise
    // Round 3 (29-11-2026): the sample's own character on top of 7 (hybrid) or 5 (B alive), in two doses:
    //   13 / 14 hybrid with all of it / half;  15 / 16 B alive with all of it / half
    //   17 hybrid + pitch only, 18 hybrid + body noise only, 19 hybrid + flicker only (lab diagnosis)
    // Character: the pitch moves as the sample's did (all partials together, the region's real track in pieces
    // that do not repeat), the level flickers as the sample's did (the same pieces), and the noise is the body's
    // (see buildBeds).
    const int om = o.method;
    const bool character = om >= 13 && om <= 19;
    const int m = character ? (om == 15 || om == 16 ? 5 : 7) : om;
    const double pitchShare = (om == 13 || om == 15 || om == 17) ? 1.0 : (om == 14 || om == 16) ? 0.5 : 0.0;
    const double flickShare = (om == 13 || om == 15 || om == 19) ? 1.0 : (om == 14 || om == 16) ? 0.5 : 0.0;
    const bool settledNoise = m == 4 || m == 5 || m == 7 || m == 8;
    const bool phaseDrift = m == 4 || m == 5 || m == 7;
    const bool spreadPhases = m == 8;
    const bool palindrome = evolve;                     // method 2, as it was
    const bool smoothMotion = m == 5;
    const bool shuffledMotion = m == 6 || m == 7;
    const bool steadyBody = m == 7;
    const bool lockHarmonics = m == 5 || m == 6 || m == 7;   // partials on whole multiples of the fundamental's cycles
    const auto flat = flattenedRegion (audio, sr, region);
    const int len = flat.getNumSamples();
    const float* fl = flat.getReadPointer (0);
    const float* fr = flat.getReadPointer (1);
    juce::Random rng (o.seed);

    // 1. Long spectrum of the whole region (Hann, padded four times): frequency, level, phase and stereo of
    // every partial, averaged over the region.
    const int padOrder = std::min (20, nextPow2Order ((double) len) + 2);
    const int M = 1 << padOrder, mBins = M / 2 + 1;
    juce::dsp::FFT longFft (padOrder);
    std::vector<float> win ((size_t) len);
    double winSum2 = 0.0;
    for (int i = 0; i < len; ++i)
    {
        win[(size_t) i] = 0.5f - 0.5f * std::cos (twoPi * ((float) i + 0.5f) / (float) len);
        winSum2 += (double) win[(size_t) i] * win[(size_t) i];
    }
    std::vector<float> XL ((size_t) M * 2, 0.0f), XR ((size_t) M * 2, 0.0f);
    for (int i = 0; i < len; ++i)
    {
        XL[(size_t) i] = fl[i] * win[(size_t) i];
        XR[(size_t) i] = fr[i] * win[(size_t) i];
    }
    longFft.performRealOnlyForwardTransform (XL.data(), true);
    longFft.performRealOnlyForwardTransform (XR.data(), true);
    auto cL = [&] (int k) { return std::complex<double> (XL[(size_t) k * 2], XL[(size_t) k * 2 + 1]); };
    auto cR = [&] (int k) { return std::complex<double> (XR[(size_t) k * 2], XR[(size_t) k * 2 + 1]); };

    std::vector<double> pw ((size_t) mBins), logP ((size_t) mBins);
    for (int k = 0; k < mBins; ++k)
    {
        pw[(size_t) k] = std::norm (cL (k)) + std::norm (cR (k));
        logP[(size_t) k] = 10.0 * std::log10 (pw[(size_t) k] + 1.0e-20);
    }
    const double binHz = sr / M;
    const int lobe = std::max (2, (int) std::ceil (2.0 * M / (double) len));      // half width of the Hann main lobe, in bins
    const double f0Hz = o.period > 0.0 ? sr / o.period : 0.0;

    // Local floor: mean of the log spectrum over half the spacing of the harmonics (or 40 Hz) each side.
    const int W = std::max (3 * lobe, (int) ((f0Hz > 0.0 ? 0.5 * f0Hz : 40.0) / binHz));
    std::vector<double> prefix ((size_t) mBins + 1, 0.0);
    for (int k = 0; k < mBins; ++k)
        prefix[(size_t) k + 1] = prefix[(size_t) k] + logP[(size_t) k];
    const double top = *std::max_element (logP.begin() + 1, logP.end());
    const int kLow = std::max (lobe + 1, (int) (20.0 / binHz)), kHigh = std::min (mBins - lobe - 2, (int) (std::min (18000.0, 0.45 * sr) / binHz));

    // 2. Short frames (about eight cycles, at least 2048 samples) to judge which peaks hold through the region,
    // the slow level motion of each partial, and the vibrato.
    const int sOrder = juce::jlimit (10, 14, nextPow2Order (std::max (2048.0, o.period > 0.0 ? 8.0 * o.period : 2048.0)));
    int N = 1 << sOrder;
    while (N > len / 2 && N > 512)
        N >>= 1;
    const int sOrd = nextPow2Order ((double) N);
    const int hop = N / 4;
    const int frames = std::max (1, (len - N) / hop + 1);
    juce::dsp::FFT shortFft (sOrd);
    std::vector<float> sw ((size_t) N);
    for (int i = 0; i < N; ++i)
        sw[(size_t) i] = 0.5f - 0.5f * std::cos (twoPi * ((float) i + 0.5f) / (float) N);
    const int sBins = N / 2 + 1;
    std::vector<float> shortPow ((size_t) frames * sBins);     // dB, mono power
    {
        std::vector<float> b ((size_t) N * 2);
        for (int q = 0; q < frames; ++q)
        {
            std::fill (b.begin(), b.end(), 0.0f);
            for (int i = 0; i < N && q * hop + i < len; ++i)
                b[(size_t) i] = 0.5f * (fl[q * hop + i] + fr[q * hop + i]) * sw[(size_t) i];
            shortFft.performRealOnlyForwardTransform (b.data(), true);
            for (int k = 0; k < sBins; ++k)
                shortPow[(size_t) q * sBins + k] = 10.0f * std::log10 (b[(size_t) k * 2] * b[(size_t) k * 2] + b[(size_t) k * 2 + 1] * b[(size_t) k * 2 + 1] + 1.0e-20f);
        }
    }
    // A short frame's local floor at a bin: median-free mean of its log power around it.
    auto shortFloor = [&] (int q, int k)
    {
        const int w = std::max (4, (int) ((f0Hz > 0.0 ? 0.5 * f0Hz : 40.0) * N / sr));
        double s = 0.0;
        int c = 0;
        for (int j = std::max (1, k - w); j <= std::min (sBins - 1, k + w); ++j, ++c)
            s += shortPow[(size_t) q * sBins + j];
        return (float) (s / std::max (1, c));
    };

    std::vector<Partial> partials;
    std::vector<char> taken ((size_t) mBins, 0);
    for (int k = kLow; k <= kHigh; ++k)
    {
        const double v = logP[(size_t) k];
        if (v < top - 75.0)
            continue;
        bool isMax = true;
        for (int j = k - lobe; j <= k + lobe && isMax; ++j)
            if (j != k && logP[(size_t) j] > v)
                isMax = false;
        if (! isMax)
            continue;
        const int a = std::max (0, k - W), b = std::min (mBins, k + W + 1);
        const double floorDb = (prefix[(size_t) b] - prefix[(size_t) a]) / (b - a);
        if (v - floorDb < o.tonalDb)
            continue;

        // Held through the region: present in most short frames, 6 dB over their floor.
        const int sk = juce::jlimit (1, sBins - 2, (int) std::lround ((double) k * N / M));
        int present = 0;
        for (int q = 0; q < frames; ++q)
        {
            float best = shortPow[(size_t) q * sBins + sk];
            best = std::max ({ best, shortPow[(size_t) q * sBins + sk - 1], shortPow[(size_t) q * sBins + sk + 1] });
            if (best - shortFloor (q, sk) >= 6.0f)
                ++present;
        }
        if (present < (int) std::ceil (0.6 * frames))
            continue;

        // Frequency by parabolic interpolation of the log magnitude; level from the energy of the lobe
        // (Parseval), so that a partial smeared by a vibrato is not underrated.
        const double y0 = logP[(size_t) k - 1], y1 = v, y2 = logP[(size_t) k + 1];
        const double den = y0 - 2.0 * y1 + y2;
        const double delta = std::abs (den) > 1.0e-12 ? juce::jlimit (-0.5, 0.5, 0.5 * (y0 - y2) / den) : 0.0;
        double eL = 0.0, eR = 0.0;
        for (int j = k - lobe; j <= k + lobe; ++j)
        {
            eL += std::norm (cL (j));
            eR += std::norm (cR (j));
        }
        Partial p;
        p.bin = k;
        p.freq = ((double) k + delta) / M;
        p.ampL = (float) std::sqrt (4.0 * eL / (M * winSum2));
        p.ampR = (float) std::sqrt (4.0 * eR / (M * winSum2));
        // JUCE's forward transform: X_k = sum x_n e^{-i w n}... phases at the start of the region, carried to its centre.
        // A bin beside the true frequency adds the window's linear phase: (bin - freq) times half the window.
        const double centre = 0.5 * len;
        const double slope = 2.0 * juce::MathConstants<double>::pi * ((double) k / M - p.freq) * 0.5 * (len - 1);
        p.phaseL = wrapPhase ((float) (std::arg (cL (k)) + slope + 2.0 * juce::MathConstants<double>::pi * p.freq * centre));
        p.phaseR = wrapPhase ((float) (std::arg (cR (k)) + slope + 2.0 * juce::MathConstants<double>::pi * p.freq * centre));
        partials.push_back (p);
        for (int j = k - lobe; j <= k + lobe; ++j)
            taken[(size_t) j] = 1;
    }

    // Stereo of every partial as it is on average through the region: channels a little detuned from each other
    // turn their phase difference all the time, and the long spectrum would freeze one moment of that turn (wider
    // or narrower than the sample). The difference is set so that the partial keeps its mean correlation.
    if (frames >= 2 && ! partials.empty())
    {
        std::vector<std::complex<double>> cross (partials.size());
        std::vector<double> powL (partials.size(), 0.0), powR (partials.size(), 0.0);
        std::vector<float> bl ((size_t) N * 2), br ((size_t) N * 2);
        for (int q = 0; q < frames; ++q)
        {
            std::fill (bl.begin(), bl.end(), 0.0f);
            std::fill (br.begin(), br.end(), 0.0f);
            for (int i = 0; i < N && q * hop + i < len; ++i)
            {
                bl[(size_t) i] = fl[q * hop + i] * sw[(size_t) i];
                br[(size_t) i] = fr[q * hop + i] * sw[(size_t) i];
            }
            shortFft.performRealOnlyForwardTransform (bl.data(), true);
            shortFft.performRealOnlyForwardTransform (br.data(), true);
            for (size_t i = 0; i < partials.size(); ++i)
            {
                const int sk = juce::jlimit (1, sBins - 2, (int) std::lround (partials[i].freq * N));
                for (int j = sk - 1; j <= sk + 1; ++j)
                {
                    const std::complex<double> l (bl[(size_t) j * 2], bl[(size_t) j * 2 + 1]), r (br[(size_t) j * 2], br[(size_t) j * 2 + 1]);
                    cross[i] += l * std::conj (r);
                    powL[i] += std::norm (l);
                    powR[i] += std::norm (r);
                }
            }
        }
        for (size_t i = 0; i < partials.size(); ++i)
        {
            const double d = std::sqrt (powL[i] * powR[i]);
            if (d <= 1.0e-30)
                continue;
            const double c = juce::jlimit (-1.0, 1.0, cross[i].real() / d);
            const double gap = std::acos (c) * (cross[i].imag() >= 0.0 ? 1.0 : -1.0);     // L ahead of R by gap
            partials[i].phaseR = wrapPhase ((float) (partials[i].phaseL - gap));
        }
    }

    // 3. Vibrato: the frequency of the strongest of the first partials, frame by frame. Kept only if it is
    // regular: one rate between 3.5 and 8 Hz carries most of its motion, deeper than 8 cents, at least
    // two cycles inside the region.
    double vibRate = 0.0, vibDepth = 0.0;      // Hz, relative frequency deviation
    double wobble = 0.0;                        // how far the pitch moves in the region, regular or not (relative)
    bool together = false;                      // and whether all the partials move together (one source)
    double togetherCorr = 0.0;
    std::vector<double> pitchTrack;             // round 3: the pitch of the held sound, cents, frame by frame
    // Round 3: the character is taken from the body of the sample (its whole held part), not from the region: right
    // after the attack a voice still swings far more than it does while it holds.
    juce::AudioBuffer<float> body;
    const float* bl = fl;
    const float* br = fr;
    int bodyLen = len;
    if (character && o.bodyRegion.end - o.bodyRegion.start >= 4 * N)
    {
        body = flattenedRegion (audio, sr, o.bodyRegion);
        bl = body.getReadPointer (0);
        br = body.getReadPointer (1);
        bodyLen = body.getNumSamples();
    }
    const int bodyFrames = std::max (1, (bodyLen - N) / hop + 1);
    if (! partials.empty() && frames >= 8 && f0Hz > 0.0)
    {
        int ref = 0;
        float refAmp = 0.0f;
        for (int i = 0; i < (int) partials.size(); ++i)
            if (partials[(size_t) i].freq * sr < 4.5 * f0Hz && partials[(size_t) i].ampL + partials[(size_t) i].ampR > refAmp)
            {
                refAmp = partials[(size_t) i].ampL + partials[(size_t) i].ampR;
                ref = i;
            }
        const double fRef = partials[(size_t) ref].freq;
        std::vector<float> b ((size_t) N * 8);
        const int pOrd = sOrd + 2, P4 = N * 4;
        juce::dsp::FFT padFft (pOrd);
        // The frequency of one partial frame by frame, in cents, with its linear trend taken out.
        auto track = [&] (double f, double width = 0.03)
        {
            std::vector<double> c;
            for (int q = 0; q < frames; ++q)
            {
                std::fill (b.begin(), b.end(), 0.0f);
                for (int i = 0; i < N && q * hop + i < len; ++i)
                    b[(size_t) i] = 0.5f * (fl[q * hop + i] + fr[q * hop + i]) * sw[(size_t) i];
                padFft.performRealOnlyForwardTransform (b.data(), true);
                const int c0 = (int) std::lround (f * P4);
                const int span = std::max (3, (int) std::ceil (width * f * P4));
                int best = c0;
                float bv = -1.0f;
                for (int j = std::max (1, c0 - span); j <= std::min (P4 / 2 - 2, c0 + span); ++j)
                {
                    const float m = b[(size_t) j * 2] * b[(size_t) j * 2] + b[(size_t) j * 2 + 1] * b[(size_t) j * 2 + 1];
                    if (m > bv) { bv = m; best = j; }
                }
                auto lg = [&] (int j) { return std::log (b[(size_t) j * 2] * b[(size_t) j * 2] + b[(size_t) j * 2 + 1] * b[(size_t) j * 2 + 1] + 1.0e-20f); };
                const double d0 = lg (best - 1), d1 = lg (best), d2 = lg (best + 1);
                const double dd = d0 - 2.0 * d1 + d2;
                const double off = std::abs (dd) > 1.0e-12 ? juce::jlimit (-0.5, 0.5, 0.5 * (d0 - d2) / dd) : 0.0;
                c.push_back (1200.0 * std::log2 (((double) best + off) / P4 / f));
            }
            removeLine (c);
            return c;
        };
        auto cents = track (fRef);
        const int n = (int) cents.size();
        double var = 0.0;
        for (int i = 0; i < n; ++i)
            var += cents[(size_t) i] * cents[(size_t) i];
        var /= n;

        // One sound whose pitch moves (a voice, a glide) moves all its partials together; an ensemble or voices
        // detuned against each other make each partial wander on its own. Told apart by the correlation of the
        // tracks of the two strongest low partials.
        // The partial at twice or three times the strongest one (in one source it moves exactly as that one does).
        int ref2 = -1;
        float ref2Amp = 0.0f;
        for (int i = 0; i < (int) partials.size(); ++i)
        {
            const auto& q = partials[(size_t) i];
            const double ratio = q.freq / fRef;
            if (i != ref && (std::abs (ratio - 2.0) < 0.06 || std::abs (ratio - 3.0) < 0.09 || std::abs (ratio - 0.5) < 0.015)
                && q.ampL + q.ampR > ref2Amp)
            {
                ref2Amp = q.ampL + q.ampR;
                ref2 = i;
            }
        }
        if (ref2 >= 0 && var > 9.0)
        {
            const auto other = track (partials[(size_t) ref2].freq);
            double sab = 0.0, saa = 0.0, sbb = 0.0;
            for (int i = 0; i < n; ++i)
            {
                sab += cents[(size_t) i] * other[(size_t) i];
                saa += cents[(size_t) i] * cents[(size_t) i];
                sbb += other[(size_t) i] * other[(size_t) i];
            }
            togetherCorr = sab / std::sqrt (saa * sbb + 1.0e-30);
            together = togetherCorr > 0.4;
        }
        const double frameRate = sr / hop;
        double bestPow = 0.0, bestRate = 0.0;
        for (double rate = 3.5; rate <= 8.0; rate += 0.05)
        {
            std::complex<double> acc (0.0, 0.0);
            for (int i = 0; i < n; ++i)
                acc += cents[(size_t) i] * std::polar (1.0, -2.0 * juce::MathConstants<double>::pi * rate * i / frameRate);
            const double pwr = 2.0 * std::norm (acc) / ((double) n * n);       // variance carried by this rate
            if (pwr > bestPow) { bestPow = pwr; bestRate = rate; }
        }
        const double seconds = n / frameRate;
        if (std::sqrt (var) > 3.0)
            wobble = std::exp2 (2.0 * std::sqrt (var) / 1200.0) - 1.0;
        if (std::sqrt (var) > 8.0 / std::sqrt (2.0) && bestPow > 0.5 * var && bestRate * seconds >= 2.0)
        {
            vibRate = bestRate;
            vibDepth = std::exp2 (std::sqrt (2.0 * bestPow) / 1200.0) - 1.0;
        }

        // Round 3: the pitch of the whole sound frame by frame, from all its strong harmonics at once (their
        // frequencies over their numbers, weighted by power), each frame searched near the last one: steadier than one
        // partial's track. One source: the track of the odd harmonics and that of the even ones move together, or
        // the pitch hardly moves at all. Its track is kept (less the vibrato, which is made apart).
        if (character)
        {
            const double f0n = f0Hz / sr;
            const int K = std::max (1, std::min (12, (int) (std::min (0.45, 8000.0 / sr) / f0n)));
            auto harmonicTrack = [&] (int parity)
            {
                std::vector<double> c;
                double est = f0n;
                std::vector<double> fk ((size_t) K + 1), pk ((size_t) K + 1);
                for (int q = 0; q < bodyFrames; ++q)
                {
                    std::fill (b.begin(), b.end(), 0.0f);
                    for (int i = 0; i < N && q * hop + i < bodyLen; ++i)
                        b[(size_t) i] = 0.5f * (bl[q * hop + i] + br[q * hop + i]) * sw[(size_t) i];
                    padFft.performRealOnlyForwardTransform (b.data(), true);
                    auto mag = [&] (int j) { return (double) b[(size_t) j * 2] * b[(size_t) j * 2] + (double) b[(size_t) j * 2 + 1] * b[(size_t) j * 2 + 1]; };
                    double top = 0.0;
                    for (int k = 1; k <= K; ++k)
                    {
                        pk[(size_t) k] = 0.0;
                        if (parity == 1 && k % 2 == 0) continue;
                        if (parity == 2 && k % 2 == 1) continue;
                        const double centre = k * (q == 0 ? f0n : est) * P4;
                        const int span = std::max (2, (int) std::ceil ((q == 0 ? 0.06 : 0.02) * centre));
                        int best = -1;
                        double bv = -1.0;
                        for (int j = std::max (1, (int) centre - span); j <= std::min (P4 / 2 - 2, (int) centre + span); ++j)
                            if (mag (j) > bv) { bv = mag (j); best = j; }
                        if (best < 0) continue;
                        const double d0 = std::log (mag (best - 1) + 1.0e-30), d1 = std::log (bv + 1.0e-30), d2 = std::log (mag (best + 1) + 1.0e-30);
                        const double dd = d0 - 2.0 * d1 + d2;
                        const double off = std::abs (dd) > 1.0e-12 ? juce::jlimit (-0.5, 0.5, 0.5 * (d0 - d2) / dd) : 0.0;
                        fk[(size_t) k] = ((double) best + off) / P4 / k;
                        pk[(size_t) k] = bv;
                        top = std::max (top, bv);
                    }
                    double sw2 = 0.0, sf = 0.0;
                    for (int k = 1; k <= K; ++k)
                        if (pk[(size_t) k] >= 1.0e-3 * top && pk[(size_t) k] > 0.0)
                        {
                            sw2 += pk[(size_t) k];
                            sf += pk[(size_t) k] * fk[(size_t) k];
                        }
                    if (sw2 > 0.0)
                        est = sf / sw2;
                    c.push_back (1200.0 * std::log2 (est / f0n));
                }
                removeLine (c);
                return c;
            };
            const auto whole = harmonicTrack (0);
            double wv = 0.0;
            for (const double c : whole) wv += c * c;
            wv /= std::max (1, (int) whole.size());
            bool one = std::sqrt (wv) < 3.0;
            if (! one && K >= 2)
            {
                // Compared smoothed over about 50 ms: the error of a weak harmonic's frequency changes every frame, a
                // pitch does not.
                auto smooth = [] (const std::vector<double>& v)
                {
                    std::vector<double> o2 (v.size());
                    for (int i = 0; i < (int) v.size(); ++i)
                    {
                        double acc = 0.0;
                        int c = 0;
                        for (int j = std::max (0, i - 2); j <= std::min ((int) v.size() - 1, i + 2); ++j, ++c)
                            acc += v[(size_t) j];
                        o2[(size_t) i] = acc / c;
                    }
                    return o2;
                };
                const auto odd = smooth (harmonicTrack (1)), even = smooth (harmonicTrack (2));
                double sab = 0.0, saa = 0.0, sbb = 0.0;
                for (size_t i = 0; i < odd.size(); ++i)
                {
                    sab += odd[i] * even[i];
                    saa += odd[i] * odd[i];
                    sbb += even[i] * even[i];
                }
                togetherCorr = sab / std::sqrt (saa * sbb + 1.0e-30);
                one = togetherCorr > 0.4;
            }
            if (labReportOn)
            {
                const juce::ScopedLock lock (labReportLock);
                labReport << "fuente: region_inicio_s=" << region.start / sr << " cuerpo_s=" << bodyLen / sr << " K=" << K << " cents_total=" << std::sqrt (wv)
                          << " corr_impar_par=" << togetherCorr << " una=" << (int) one << "\n";
            }
            if (one)
            {
                pitchTrack = whole;
                if (vibRate > 0.0)
                {
                    // the vibrato's own sinusoid taken out (least squares at its rate)
                    std::complex<double> acc (0.0, 0.0);
                    const double wr = 2.0 * juce::MathConstants<double>::pi * vibRate / frameRate;
                    for (int i = 0; i < (int) whole.size(); ++i)
                        acc += whole[(size_t) i] * std::polar (1.0, -wr * i);
                    acc *= 2.0 / (double) whole.size();
                    for (int i = 0; i < (int) whole.size(); ++i)
                        pitchTrack[(size_t) i] -= (acc * std::polar (1.0, wr * i)).real();
                }
                else if (std::sqrt (wv) > 3.0)
                {
                    together = true;
                    wobble = std::max (wobble, std::exp2 (2.0 * std::sqrt (wv) / 1200.0) - 1.0);
                }
            }
        }
    }

    // With a vibrato the long spectrum shows every partial as a cluster of side peaks a few hertz apart: as separate
    // partials they would beat against each other (a tremolo the sample does not have). Each cluster becomes one
    // partial with the energy of all, at their mean frequency, with the phase of the strongest.
    // A pitch that moves without a regular vibrato (all partials together) is merged the same way, and then held at
    // its mean: the sample's own motion is not imitated when it cannot be followed reliably. Peaks that wander
    // each on its own are not a moving pitch but separate components close together (an ensemble, detuned
    // strings or voices): they stay separate steady partials, and beat as they really do.
    // Round 3: every peak as found, so that the noise leaves out all of them even when some are merged below.
    const std::vector<Partial> foundPeaks = character ? partials : std::vector<Partial>();
    if ((vibRate > 0.0 || (wobble > 0.0 && together)) && partials.size() > 1)
    {
        const double spread = std::max (vibDepth, wobble), rateHz = vibRate > 0.0 ? vibRate : 6.0;
        std::sort (partials.begin(), partials.end(), [] (const Partial& a, const Partial& b) { return a.freq < b.freq; });
        std::vector<Partial> merged;
        size_t i = 0;
        while (i < partials.size())
        {
            const double reach = (2.5 * rateHz / sr) + 2.0 * spread * partials[i].freq;
            size_t j = i + 1;
            while (j < partials.size() && partials[j].freq - partials[j - 1].freq < reach)
                ++j;
            Partial joined = partials[i];
            double eL = 0.0, eR = 0.0, wf = 0.0, w = 0.0;
            float strongest = -1.0f;
            for (size_t k = i; k < j; ++k)
            {
                const auto& q = partials[k];
                const double e = (double) q.ampL * q.ampL + (double) q.ampR * q.ampR;
                eL += (double) q.ampL * q.ampL;
                eR += (double) q.ampR * q.ampR;
                wf += e * q.freq;
                w += e;
                if (q.ampL + q.ampR > strongest)
                {
                    strongest = q.ampL + q.ampR;
                    joined.phaseL = q.phaseL;
                    joined.phaseR = q.phaseR;
                    joined.bin = q.bin;
                }
            }
            joined.ampL = (float) std::sqrt (eL);
            joined.ampR = (float) std::sqrt (eR);
            joined.freq = w > 0.0 ? wf / w : joined.freq;
            merged.push_back (joined);
            i = j;
        }
        partials = std::move (merged);
    }

    if (labReportOn)
    {
        const juce::ScopedLock lock (labReportLock);
        labReport << "parciales=" << (int) partials.size() << " juntos=" << (int) together << " corr=" << togetherCorr << " vibrato_hz=" << vibRate
                  << " vibrato_cents=" << 1200.0 * std::log2 (1.0 + vibDepth) << " oscila_cents=" << 1200.0 * std::log2 (1.0 + wobble) << "\n";
    }

    // 4. The length of the loop: a power of two, at least `seconds`; every partial a whole number of cycles in it.
    const int tOrder = nextPow2Order (o.seconds * sr);
    const int T = 1 << tOrder;
    juce::AudioBuffer<float> bed (2, T);
    bed.clear();

    // Slow motion of every partial's level, as a gain around 1 per partial on a grid of 64 samples.
    const int gHop = 64;
    const int gPoints = T / gHop;
    std::vector<float> gains;
    // The region's own level track of every partial, smoothed over about 0.15 s (the motion, not single cycles).
    auto realTrack = [&] (size_t i)
    {
        const int sk = juce::jlimit (1, sBins - 2, (int) std::lround (partials[i].freq * N));
        std::vector<double> lv ((size_t) frames);
        double mean = 0.0;
        for (int q = 0; q < frames; ++q)
        {
            lv[(size_t) q] = std::pow (10.0, shortPow[(size_t) q * sBins + sk] / 20.0);
            mean += lv[(size_t) q];
        }
        mean /= frames;
        const int sm = std::max (1, (int) (0.075 * sr / hop));
        std::vector<double> tr ((size_t) frames);
        for (int q = 0; q < frames; ++q)
        {
            double acc = 0.0;
            int c = 0;
            for (int j = std::max (0, q - sm); j <= std::min (frames - 1, q + sm); ++j, ++c)
                acc += lv[(size_t) j];
            tr[(size_t) q] = acc / c / std::max (1.0e-12, mean);
        }
        return tr;
    };
    // How much of the motion a partial gets: all of it, or (steady body) none for the lowest partials.
    auto motionShare = [&] (size_t i)
    {
        if (! steadyBody || f0Hz <= 0.0)
            return 1.0;
        const double h = partials[i].freq * sr / f0Hz;
        return juce::jlimit (0.0, 1.0, (h - 3.5) / 4.0);      // h <= 3: steady; h >= 8: all of the motion
    };
    // Round 2b: partials closer than half a critical band beat against each other; moved apart, their beat would
    // change (rougher). They share one motion, the mean of theirs. Partials more than 40 dB under the strongest are
    // too weak to measure their motion: they stay still. The motion is kept within 3 dB.
    std::vector<int> group (partials.size());
    std::vector<char> stillPartial (partials.size(), 0);
    {
        std::vector<size_t> order (partials.size());
        for (size_t i = 0; i < order.size(); ++i) order[i] = i;
        std::sort (order.begin(), order.end(), [&] (size_t x, size_t y) { return partials[x].freq < partials[y].freq; });
        int g = -1;
        double last = -1.0;
        for (const size_t i : order)
        {
            const double hz = partials[i].freq * sr;
            if (last < 0.0 || hz - last > 0.5 * std::max (100.0, 0.2 * hz))
                ++g;
            group[i] = g;
            last = hz;
        }
        float strongest = 0.0f;
        for (const auto& q : partials)
            strongest = std::max (strongest, q.ampL + q.ampR);
        for (size_t i = 0; i < partials.size(); ++i)
            stillPartial[i] = (partials[i].ampL + partials[i].ampR) < 0.01f * strongest ? 1 : 0;
    }
    const bool groupedMotion = m >= 5 && m <= 7;
    auto settleGains = [&]
    {
        if (! groupedMotion || gains.empty())
            return;
        int groups = 0;
        for (const int g : group) groups = std::max (groups, g + 1);
        std::vector<double> sum ((size_t) groups * gPoints, 0.0), weight ((size_t) groups, 0.0);
        for (size_t i = 0; i < partials.size(); ++i)
        {
            if (stillPartial[i])
                continue;
            const double w = (double) partials[i].ampL * partials[i].ampL + (double) partials[i].ampR * partials[i].ampR;
            weight[(size_t) group[i]] += w;
            for (int t = 0; t < gPoints; ++t)
                sum[(size_t) group[i] * gPoints + (size_t) t] += w * std::log (std::max (1.0e-6f, gains[i * (size_t) gPoints + (size_t) t]));
        }
        for (size_t i = 0; i < partials.size(); ++i)
            for (int t = 0; t < gPoints; ++t)
            {
                float v = 1.0f;
                if (! stillPartial[i] && weight[(size_t) group[i]] > 0.0)
                    v = (float) juce::jlimit (0.708, 1.413, std::exp (sum[(size_t) group[i] * gPoints + (size_t) t] / weight[(size_t) group[i]]));
                gains[i * (size_t) gPoints + (size_t) t] = v;
            }
    };
    if (palindrome && frames >= 4)
    {
        const double regionSec = (double) len / sr;
        const int bounces = std::max (1, (int) std::lround ((double) T / sr / (2.0 * regionSec)));
        gains.resize (partials.size() * (size_t) gPoints, 1.0f);
        for (size_t i = 0; i < partials.size(); ++i)
        {
            const auto tr = realTrack (i);
            for (int g = 0; g < gPoints; ++g)
            {
                const double u = (double) g / gPoints * bounces;           // bounces forwards-and-backwards in the loop
                const double tri = 1.0 - std::abs (2.0 * (u - std::floor (u)) - 1.0);    // 0..1..0
                const double fq = tri * (frames - 1);
                const int a = (int) fq, b2 = std::min (frames - 1, a + 1);
                gains[i * (size_t) gPoints + (size_t) g] = (float) juce::jlimit (0.25, 4.0, tr[(size_t) a] + (fq - a) * (tr[(size_t) b2] - tr[(size_t) a]));
            }
        }
    }
    else if (shuffledMotion && frames >= 4)
    {
        // Pieces of the real track (half the region long, forwards or backwards, from anywhere in it), laid one
        // after another with raised-cosine crossfades of half a piece, round the loop. One schedule for all the
        // partials, so that they move together as they did in the sample. A fixed seed: the same every time.
        juce::Random pick (o.seed * 7919 + 17);
        const double pieceSec = std::max (0.15, 0.5 * (double) len / sr);
        const int piecePts = std::max (8, (int) (pieceSec * sr / gHop));
        const int stepPts = std::max (1, piecePts / 2);
        const int pieces = std::max (2, gPoints / stepPts);
        struct Piece { double from = 0.0; bool backwards = false; };
        std::vector<Piece> plan ((size_t) pieces);
        const double span = (double) (frames - 1);
        const double pieceFrames = std::min (span, pieceSec * sr / hop);
        for (auto& pc : plan)
        {
            pc.from = pick.nextDouble() * std::max (0.0, span - pieceFrames);
            pc.backwards = pick.nextBool();
        }
        gains.resize (partials.size() * (size_t) gPoints, 1.0f);
        std::vector<double> acc ((size_t) gPoints), wsum ((size_t) gPoints);
        for (size_t i = 0; i < partials.size(); ++i)
        {
            const auto tr = realTrack (i);
            std::fill (acc.begin(), acc.end(), 0.0);
            std::fill (wsum.begin(), wsum.end(), 0.0);
            for (int k = 0; k < pieces; ++k)
            {
                const auto& pc = plan[(size_t) k];
                for (int j = 0; j < piecePts; ++j)
                {
                    const double u = (double) j / std::max (1, piecePts - 1);
                    const double w = 0.5 - 0.5 * std::cos (2.0 * juce::MathConstants<double>::pi * (j + 0.5) / piecePts);
                    const double fq = pc.from + (pc.backwards ? 1.0 - u : u) * pieceFrames;
                    const int a = juce::jlimit (0, frames - 1, (int) fq), b2 = std::min (frames - 1, a + 1);
                    const double v = tr[(size_t) a] + (fq - a) * (tr[(size_t) b2] - tr[(size_t) a]);
                    const int at = (k * stepPts + j) % gPoints;
                    acc[(size_t) at] += w * v;
                    wsum[(size_t) at] += w;
                }
            }
            const double share = motionShare (i);
            for (int g = 0; g < gPoints; ++g)
            {
                const double v = wsum[(size_t) g] > 1.0e-9 ? acc[(size_t) g] / wsum[(size_t) g] : 1.0;
                gains[i * (size_t) gPoints + (size_t) g] = (float) juce::jlimit (0.25, 4.0, std::pow (std::max (1.0e-6, v), share));
            }
        }
    }
    else if (smoothMotion && frames >= 4)
    {
        // A slow motion that never repeats inside the loop: per partial, the sum of a few slow sines (0.05 to 0.5 Hz,
        // whole numbers of cycles in the loop, fixed seed), half of it shared by all the partials (the sound moving
        // as one), scaled to the depth the partial really moves in the region (at most 1.5 dB).
        juce::Random pick (o.seed * 104729 + 3);
        const double loopSec = (double) T / sr;
        auto slowSine = [&] (std::vector<double>& out)
        {
            for (int c = 0; c < 4; ++c)
            {
                const double hz = 0.05 + 0.45 * pick.nextDouble();
                const double cyc = std::max (1.0, std::round (hz * loopSec));
                const double ph = pick.nextDouble() * juce::MathConstants<double>::twoPi;
                for (int g = 0; g < gPoints; ++g)
                    out[(size_t) g] += std::sin (juce::MathConstants<double>::twoPi * cyc * g / gPoints + ph);
            }
        };
        std::vector<double> common ((size_t) gPoints, 0.0);
        slowSine (common);
        gains.resize (partials.size() * (size_t) gPoints, 1.0f);
        std::vector<double> own ((size_t) gPoints);
        for (size_t i = 0; i < partials.size(); ++i)
        {
            const auto tr = realTrack (i);
            const int n = (int) tr.size();
            double mt = 0.0, mc = 0.0;
            std::vector<double> db ((size_t) n);
            for (int q = 0; q < n; ++q) { db[(size_t) q] = 20.0 * std::log10 (std::max (1.0e-6, tr[(size_t) q])); mt += q; mc += db[(size_t) q]; }
            mt /= n; mc /= n;
            double sxy = 0.0, sxx = 0.0;
            for (int q = 0; q < n; ++q) { sxy += (q - mt) * (db[(size_t) q] - mc); sxx += (q - mt) * (q - mt); }
            const double slope = sxx > 0.0 ? sxy / sxx : 0.0;
            double var = 0.0;
            for (int q = 0; q < n; ++q) { const double d = db[(size_t) q] - mc - slope * (q - mt); var += d * d; }
            const double depthDb = std::min (1.5, std::sqrt (var / n));
            std::fill (own.begin(), own.end(), 0.0);
            slowSine (own);
            double ss = 0.0;
            for (int g = 0; g < gPoints; ++g)
            {
                own[(size_t) g] = 0.7071 * own[(size_t) g] + 0.7071 * common[(size_t) g];
                ss += own[(size_t) g] * own[(size_t) g];
            }
            const double norm = 1.0 / std::sqrt (ss / gPoints + 1.0e-12);
            for (int g = 0; g < gPoints; ++g)
                gains[i * (size_t) gPoints + (size_t) g] = (float) std::pow (10.0, depthDb * own[(size_t) g] * norm / 20.0);
        }
    }

    settleGains();

    // Round 3: the sample's character. A track of the region (frame by frame, around zero) laid round the loop in
    // pieces as the hybrid's motion is (same plan, same seed: pitch, flicker and motion move together as they did in
    // the sample). The crossfades between pieces are normalised by their power, so that the depth stays the same.
    auto shuffledFluctuation = [&] (const std::vector<double>& tr, int trHop)
    {
        const int len = (int) tr.size() * trHop;     // the duration the track covers
        std::vector<double> out ((size_t) gPoints, 0.0);
        if ((int) tr.size() < 4)
            return out;
        const int nTr = (int) tr.size();
        juce::Random pick (o.seed * 7919 + 17);
        const double pieceSec = std::max (0.15, 0.5 * (double) len / sr);
        const int piecePts = std::max (8, (int) (pieceSec * sr / gHop));
        const int stepPts = std::max (1, piecePts / 2);
        const int pieces = std::max (2, gPoints / stepPts);
        const double span = (double) (nTr - 1);
        const double pieceFrames = std::min (span, pieceSec * sr / trHop);
        std::vector<double> w2 ((size_t) gPoints, 0.0);
        for (int k = 0; k < pieces; ++k)
        {
            const double from = pick.nextDouble() * std::max (0.0, span - pieceFrames);
            const bool backwards = pick.nextBool();
            for (int j = 0; j < piecePts; ++j)
            {
                const double u = (double) j / std::max (1, piecePts - 1);
                const double w = 0.5 - 0.5 * std::cos (2.0 * juce::MathConstants<double>::pi * (j + 0.5) / piecePts);
                const double fq = from + (backwards ? 1.0 - u : u) * pieceFrames;
                const int a = juce::jlimit (0, nTr - 1, (int) fq), b2 = std::min (nTr - 1, a + 1);
                const int at = (k * stepPts + j) % gPoints;
                out[(size_t) at] += w * (tr[(size_t) a] + (fq - a) * (tr[(size_t) b2] - tr[(size_t) a]));
                w2[(size_t) at] += w * w;
            }
        }
        double mean = 0.0;
        for (int g = 0; g < gPoints; ++g)
        {
            out[(size_t) g] = w2[(size_t) g] > 1.0e-12 ? out[(size_t) g] / std::sqrt (w2[(size_t) g]) : 0.0;
            mean += out[(size_t) g];
        }
        mean /= gPoints;
        for (auto& v : out)
            v -= mean;
        return out;
    };
    // Flicker: the level of the whole sound in short frames (whole cycles, at least 256 samples, so that the cycle
    // itself does not ripple), less its motion over 0.3 s, in dB (within 3 dB).
    std::vector<float> flick;
    if (flickShare > 0.0 && bodyLen >= 4096)
    {
        const int flickLen = bodyLen;
        const float* flickL = bl;
        const float* flickR = br;
        const int fLen = o.period > 1.0 ? (int) std::lround (std::ceil (std::max (2.0, 256.0 / o.period)) * o.period) : 256;
        const int fHop = fLen / 2;
        const int fFrames = (flickLen - fLen) / fHop + 1;
        std::vector<double> db ((size_t) fFrames);
        for (int q = 0; q < fFrames; ++q)
        {
            double e = 1.0e-20;
            for (int i = 0; i < fLen; ++i)
            {
                const double v = 0.5 * (flickL[q * fHop + i] + flickR[q * fHop + i]);
                e += v * v;
            }
            db[(size_t) q] = 10.0 * std::log10 (e / fLen);
        }
        const int sm = std::max (1, (int) (0.15 * sr / fHop));
        std::vector<double> fast ((size_t) fFrames);
        for (int q = 0; q < fFrames; ++q)
        {
            double acc = 0.0;
            int c = 0;
            for (int j = std::max (0, q - sm); j <= std::min (fFrames - 1, q + sm); ++j, ++c)
                acc += db[(size_t) j];
            fast[(size_t) q] = db[(size_t) q] - acc / c;
        }
        const auto sh = shuffledFluctuation (fast, fHop);
        flick.resize ((size_t) gPoints);
        for (int g = 0; g < gPoints; ++g)
            flick[(size_t) g] = (float) std::pow (10.0, juce::jlimit (-3.0, 3.0, flickShare * sh[(size_t) g]) / 20.0);
    }
    // Pitch: one source whose pitch moved without a regular vibrato (the partials were merged at their mean, see 3)
    // moves again as it did: every partial's phase runs on a warped time t + warp(t), so the harmonics stay
    // harmonic. The warp comes back to where it started at the end of the loop.
    std::vector<double> warp;
    if (pitchShare > 0.0 && (int) pitchTrack.size() >= 8)
    {
        // Only the tremor (quicker than about 2 Hz): the slow part of a region is mostly how the note came in (a
        // scoop), not how it holds; the mean pitch stays steady.
        const int nTr = (int) pitchTrack.size(), hw = std::max (1, (int) (0.25 * sr / hop));
        std::vector<double> tremor ((size_t) nTr);
        for (int q = 0; q < nTr; ++q)
        {
            double acc = 0.0;
            int c = 0;
            for (int j = std::max (0, q - hw); j <= std::min (nTr - 1, q + hw); ++j, ++c)
                acc += pitchTrack[(size_t) j];
            tremor[(size_t) q] = pitchTrack[(size_t) q] - acc / c;
        }
        pitchTrack = tremor;
        const auto sh = shuffledFluctuation (pitchTrack, hop);
        std::vector<double> rel ((size_t) gPoints);
        double mean = 0.0;
        for (int g = 0; g < gPoints; ++g)
        {
            rel[(size_t) g] = std::exp2 (pitchShare * juce::jlimit (-60.0, 60.0, sh[(size_t) g]) / 1200.0) - 1.0;
            mean += rel[(size_t) g];
        }
        mean /= gPoints;
        std::vector<double> at ((size_t) gPoints + 1, 0.0);
        for (int g = 0; g < gPoints; ++g)
            at[(size_t) g + 1] = at[(size_t) g] + gHop * (rel[(size_t) g] - mean);
        warp.resize ((size_t) T);
        for (int t = 0; t < T; ++t)
        {
            const int a = t / gHop;
            const double f = (double) (t - a * gHop) / gHop;
            warp[(size_t) t] = at[(size_t) a] + f * (at[(size_t) a + 1] - at[(size_t) a]);
        }
    }
    auto flickAt = [&] (int t) noexcept
    {
        const int a = t / gHop, b2 = (a + 1) % gPoints;
        const float f = (float) (t - a * gHop) / gHop;
        return flick[(size_t) a] + f * (flick[(size_t) b2] - flick[(size_t) a]);
    };
    if (labReportOn && character)
    {
        double sp = 0.0;
        for (size_t i = 1; i < pitchTrack.size(); ++i) sp += pitchTrack[i] * pitchTrack[i];
        const juce::ScopedLock lock (labReportLock);
        labReport << "caracter: region_inicio_s=" << region.start / sr << " afinacion=" << (warp.empty() ? 0 : 1) << " cents_rms=" << std::sqrt (sp / std::max<size_t> (1, pitchTrack.size()))
                  << " titileo=" << (flick.empty() ? 0 : 1) << "\n";
    }

    std::vector<double> finalCycles, finalWeight;      // as synthesised: for the voices' starting points below
    // Vibrato rate: a whole number of cycles in the loop.
    if (vibRate > 0.0)
        vibRate = std::max (1.0, std::round (vibRate * T / sr)) * sr / T;

    {
        float* dl = bed.getWritePointer (0);
        float* dr = bed.getWritePointer (1);
        const double vibW = 2.0 * juce::MathConstants<double>::pi * vibRate / sr;
        std::vector<double> vibTerm;
        if (vibRate > 0.0)
        {
            vibTerm.resize ((size_t) T);
            for (int t = 0; t < T; ++t)
                vibTerm[(size_t) t] = std::cos (vibW * t);
        }
        struct Sounding
        {
            double w = 0.0, beta = 0.0;
            float ampL = 0.0f, ampR = 0.0f, phaseL = 0.0f, phaseR = 0.0f;
            std::complex<double> zL, zR, step;
            const float* gains = nullptr;
        };
        std::vector<Sounding> sounding;
        for (size_t i = 0; i < partials.size() && ! noiseOnly; ++i)
        {
            auto p = partials[i];
            double cycles = std::max (1.0, std::round (p.freq * T));
            const double hNum = f0Hz > 0.0 ? p.freq * sr / f0Hz : 0.0;
            const double h = std::round (hNum);
            // Whole multiples of the fundamental's cycles, so that a voice can start whole periods further into the
            // bed and still meet the sample in phase (only partials within 2 cents of the harmonic).
            if (lockHarmonics && h >= 1.0 && std::abs (hNum / h - 1.0) < 0.0012)
                cycles = h * std::max (1.0, std::round (f0Hz / sr * T));
            // Partials that share a critical band with others (above the 5th harmonic, or all over the 2nd in a bass)
            // make a buzz that, frozen, never changes: they drift against each other by 0.05 to 0.25 Hz.
            const bool unresolved = f0Hz > 0.0 && h > 2.0 && (hNum > 5.0 || f0Hz < 100.0);
            if ((phaseDrift || spreadPhases) && unresolved)
            {
                juce::Random own (o.seed * 1000003 + (juce::int64) i * 7907);
                if (phaseDrift)
                {
                    const double hz = (0.05 + 0.2 * own.nextDouble()) * (own.nextBool() ? 1.0 : -1.0);
                    const double d = std::round (hz * T / sr);
                    cycles = std::max (1.0, cycles + (d == 0.0 ? (hz > 0.0 ? 1.0 : -1.0) : d));
                }
                else
                {
                    const float gapLR = p.phaseL - p.phaseR;
                    p.phaseL = own.nextFloat() * twoPi;
                    p.phaseR = p.phaseL - gapLR;
                }
            }
            const double w = 2.0 * juce::MathConstants<double>::pi * cycles / T;
            finalCycles.push_back (cycles);
            finalWeight.push_back ((double) p.ampL * p.ampL + (double) p.ampR * p.ampR);
            Sounding s;
            s.w = w;
            s.ampL = p.ampL;
            s.ampR = p.ampR;
            s.phaseL = p.phaseL;
            s.phaseR = p.phaseR;
            s.beta = vibRate > 0.0 ? w * vibDepth / vibW : 0.0;
            s.zL = std::polar (1.0, (double) p.phaseL);
            s.zR = std::polar (1.0, (double) p.phaseR);
            s.step = std::polar (1.0, w);
            s.gains = gains.empty() ? nullptr : gains.data() + i * (size_t) gPoints;
            sounding.push_back (s);
        }

        // 27-12-2026 (CARGA-01): a stretch of the loop at a time, all the partials in it, in their order: the same sums, sample by
        // sample, as one partial after another through the whole loop (millions of samples each, out of the processor's memory,
        // and up to thousands of partials in a voice with vibrato). What they share in a stretch is worked out once.
        constexpr int stretch = 1024;           // (the rotating phasors are renormalised every 1024 samples, as before)
        const bool still = vibRate <= 0.0 && warp.empty();
        // Cosines from a table (16384 points, linear: error under -100 dB), five times quicker than std::cos here.
        static const std::vector<float> table = []
        {
            std::vector<float> c (16385);
            for (int i = 0; i <= 16384; ++i)
                c[(size_t) i] = (float) std::cos (2.0 * juce::MathConstants<double>::pi * i / 16384.0);
            return c;
        }();
        const float* cosines = table.data();
        const auto fastCos = [cosines] (double x) noexcept
        {
            double u = x * (1.0 / (2.0 * juce::MathConstants<double>::pi));
            // floor, without leaving the processor's registers (u is far within an int64)
            const double whole = (double) (juce::int64) u;
            u -= whole > u ? whole - 1.0 : whole;
            const double f = u * 16384.0;
            const int a = (int) f;
            const float fr = (float) (f - a);
            return cosines[a] + fr * (cosines[a + 1] - cosines[a]);
        };
        std::array<int, stretch> cellA {}, cellB {};
        std::array<float, stretch> cellF {}, flicks {}, level {};
        std::array<double, stretch> clock {};
        for (int from = 0; from < T; from += stretch)
        {
            if (SampleAnalysis::askedToStop())
                return bed;                     // (thrown away by who asked: analyse gives nothing)
            const int count = std::min (stretch, T - from);
            for (int k = 0; k < count; ++k)
            {
                const int t = from + k, a = t / gHop;
                cellA[(size_t) k] = a;
                cellB[(size_t) k] = (a + 1) % gPoints;
                cellF[(size_t) k] = (float) (t - a * gHop) / gHop;
                flicks[(size_t) k] = flick.empty() ? 1.0f : flickAt (t);
                clock[(size_t) k] = warp.empty() ? (double) t : (double) t + warp[(size_t) t];
            }
            const double* vib = vibTerm.empty() ? nullptr : vibTerm.data() + from;
            float* outL = dl + from;
            float* outR = dr + from;
            for (auto& s : sounding)
            {
                if (s.gains != nullptr)
                    for (int k = 0; k < count; ++k)
                    {
                        const float ga = s.gains[cellA[(size_t) k]];
                        level[(size_t) k] = ga + cellF[(size_t) k] * (s.gains[cellB[(size_t) k]] - ga);
                    }
                else
                    std::fill (level.begin(), level.begin() + count, 1.0f);
                if (! flick.empty())
                    for (int k = 0; k < count; ++k)
                        level[(size_t) k] *= flicks[(size_t) k];
                if (still)
                {
                    // Rotating phasor, renormalised now and then.
                    auto zL = s.zL, zR = s.zR;
                    for (int k = 0; k < count; ++k)
                    {
                        outL[k] += s.ampL * level[(size_t) k] * (float) zL.real();
                        outR[k] += s.ampR * level[(size_t) k] * (float) zR.real();
                        zL *= s.step;
                        zR *= s.step;
                    }
                    if (count == stretch)
                    {
                        zL /= std::abs (zL);
                        zR /= std::abs (zR);
                    }
                    s.zL = zL;
                    s.zR = zR;
                }
                else
                {
                    // Phase of a frequency w (1 + depth sin): w t - (w depth / vibW) cos.
                    for (int k = 0; k < count; ++k)
                    {
                        const double ph = s.w * clock[(size_t) k] - (vib == nullptr ? 0.0 : s.beta * vib[k]);
                        outL[k] += s.ampL * level[(size_t) k] * fastCos (ph + s.phaseL);
                        outR[k] += s.ampR * level[(size_t) k] * fastCos (ph + s.phaseR);
                    }
                }
            }
        }
    }

    // 5. The noise: the region's spectrum with the partials taken out (their lobes bridged in the log domain),
    // per channel, with the coherence and the phase difference between channels it has, band by band.
    // Made in one transform of the whole loop with random phases: steady, and seamless.
    {
        const int wOrd = 11, Nw = 1 << wOrd, wBins = Nw / 2 + 1, wHop = Nw / 4;
        juce::dsp::FFT wf (wOrd);
        std::vector<float> ww ((size_t) Nw);
        double ww2 = 0.0;
        for (int i = 0; i < Nw; ++i)
        {
            ww[(size_t) i] = 0.5f - 0.5f * std::cos (twoPi * ((float) i + 0.5f) / (float) Nw);
            ww2 += (double) ww[(size_t) i] * ww[(size_t) i];
        }
        std::vector<double> sLL ((size_t) wBins, 0.0), sRR ((size_t) wBins, 0.0);
        std::vector<std::complex<double>> sLR ((size_t) wBins);
        std::vector<float> a ((size_t) Nw * 2), b ((size_t) Nw * 2);
        int count = 0;
        // The noise of the settled sound (round 2): from the later region when one is given, flattened the same way.
        juce::AudioBuffer<float> settled;
        const float* nfl = fl;
        const float* nfr = fr;
        int nlen = len;
        if (settledNoise && o.noiseRegion.end - o.noiseRegion.start >= Nw)
        {
            settled = flattenedRegion (audio, sr, o.noiseRegion);
            nfl = settled.getReadPointer (0);
            nfr = settled.getReadPointer (1);
            nlen = settled.getNumSamples();
        }
        // Welch spectra (power of each channel and their cross spectrum), summed over frames.
        auto welch = [&] (const float* wl, const float* wr, int n, std::vector<double>& LL, std::vector<double>& RR,
                          std::vector<std::complex<double>>& LR)
        {
            int frames2 = 0;
            for (int start = 0; start == 0 || start + Nw <= n; start += wHop)
            {
                std::fill (a.begin(), a.end(), 0.0f);
                std::fill (b.begin(), b.end(), 0.0f);
                for (int i = 0; i < Nw && start + i < n; ++i)
                {
                    a[(size_t) i] = wl[start + i] * ww[(size_t) i];
                    b[(size_t) i] = wr[start + i] * ww[(size_t) i];
                }
                wf.performRealOnlyForwardTransform (a.data(), true);
                wf.performRealOnlyForwardTransform (b.data(), true);
                for (int k = 0; k < wBins; ++k)
                {
                    const std::complex<double> l (a[(size_t) k * 2], a[(size_t) k * 2 + 1]), r (b[(size_t) k * 2], b[(size_t) k * 2 + 1]);
                    LL[(size_t) k] += std::norm (l);
                    RR[(size_t) k] += std::norm (r);
                    LR[(size_t) k] += l * std::conj (r);
                }
                ++frames2;
                if (start + Nw >= n)
                    break;
            }
            return frames2;
        };
        count = welch (nfl, nfr, nlen, sLL, sRR, sLR);
        // The settled sound may carry more noise for its tone than the region (a tone that dies before its noise):
        // only what the attack leaves is taken out, never added. The lower of the two, frequency by frequency.
        std::vector<double> eLL, eRR;
        int eCount = 0;
        if (nfl != fl)
        {
            eLL.assign ((size_t) wBins, 0.0);
            eRR.assign ((size_t) wBins, 0.0);
            std::vector<std::complex<double>> eLR ((size_t) wBins);
            eCount = welch (fl, fr, len, eLL, eRR, eLR);
        }
        // Bins under a partial (its lobe at this resolution, wider by a vibrato) are bridged.
        std::vector<char> under ((size_t) wBins, 0);
        for (const auto& p : character ? foundPeaks : partials)
        {
            const double c = p.freq * Nw;
            const double spread = 2.5 + c * vibDepth * 1.5;
            for (int k = std::max (0, (int) std::floor (c - spread)); k <= std::min (wBins - 1, (int) std::ceil (c + spread)); ++k)
                under[(size_t) k] = 1;
        }
        auto bridge = [&] (std::vector<double>& v, bool logDomain)
        {
            int k = 0;
            while (k < wBins)
            {
                if (! under[(size_t) k]) { ++k; continue; }
                int e = k;
                while (e < wBins && under[(size_t) e]) ++e;
                const int lo = k - 1, hi = e;
                for (int j = k; j < e; ++j)
                {
                    if (lo < 0 && hi >= wBins) { v[(size_t) j] = logDomain ? 1.0e-20 : 0.0; continue; }
                    const double va = lo >= 0 ? v[(size_t) lo] : v[(size_t) hi], vb = hi < wBins ? v[(size_t) hi] : v[(size_t) lo];
                    const double f = (double) (j - lo) / (double) (hi - lo);
                    v[(size_t) j] = logDomain ? std::exp (std::log (va + 1.0e-30) + f * (std::log (vb + 1.0e-30) - std::log (va + 1.0e-30)))
                                              : va + f * (vb - va);
                }
                k = e;
            }
        };
        std::vector<double> coh ((size_t) wBins), dphi ((size_t) wBins);
        for (int k = 0; k < wBins; ++k)
        {
            const double d = std::sqrt (sLL[(size_t) k] * sRR[(size_t) k]);
            coh[(size_t) k] = d > 1.0e-30 ? juce::jlimit (0.0, 1.0, std::abs (sLR[(size_t) k]) / d) : 1.0;
            dphi[(size_t) k] = std::arg (sLR[(size_t) k]);
        }
        bridge (sLL, true);
        bridge (sRR, true);
        bridge (coh, false);
        if (eCount > 0)
        {
            bridge (eLL, true);
            bridge (eRR, true);
            for (int k = 0; k < wBins; ++k)
            {
                sLL[(size_t) k] = std::min (sLL[(size_t) k], eLL[(size_t) k] * count / eCount);
                sRR[(size_t) k] = std::min (sRR[(size_t) k], eRR[(size_t) k] * count / eCount);
            }
        }
        // The phase difference is bridged through its unit vector.
        {
            std::vector<double> c ((size_t) wBins), s ((size_t) wBins);
            for (int k = 0; k < wBins; ++k) { c[(size_t) k] = std::cos (dphi[(size_t) k]); s[(size_t) k] = std::sin (dphi[(size_t) k]); }
            bridge (c, false);
            bridge (s, false);
            for (int k = 0; k < wBins; ++k) dphi[(size_t) k] = std::atan2 (s[(size_t) k], c[(size_t) k]);
        }

        // Welch power per bin -> amplitude per bin of a T-long transform: E|X_T|^2 = T * psd, psd = S / (count * ww2).
        juce::dsp::FFT big (tOrder);
        std::vector<float> nl ((size_t) T * 2, 0.0f), nr ((size_t) T * 2, 0.0f);
        const int tBins = T / 2;
        for (int k = 1; k < tBins; ++k)
        {
            const double pos = (double) k * Nw / T;
            const int i0 = std::min (wBins - 2, (int) pos);
            const double f = pos - i0;
            auto lerp = [&] (const std::vector<double>& v) { return v[(size_t) i0] + f * (v[(size_t) i0 + 1] - v[(size_t) i0]); };
            const double psdL = lerp (sLL) / (count * ww2), psdR = lerp (sRR) / (count * ww2);
            const double c = juce::jlimit (0.0, 1.0, lerp (coh));
            const double dp = dphi[(size_t) (f < 0.5 ? i0 : i0 + 1)];
            const double mL = std::sqrt (psdL * T), mR = std::sqrt (psdR * T);
            const double th1 = rng.nextDouble() * juce::MathConstants<double>::twoPi, th2 = rng.nextDouble() * juce::MathConstants<double>::twoPi;
            const std::complex<double> l = std::polar (mL, th1);
            // R: the coherent part follows L with the measured phase lag, the rest is independent.
            const std::complex<double> r = mR * (c * std::polar (1.0, th1 - dp) + std::sqrt (1.0 - c * c) * std::polar (1.0, th2));
            nl[(size_t) k * 2] = (float) l.real();
            nl[(size_t) k * 2 + 1] = (float) l.imag();
            nr[(size_t) k * 2] = (float) r.real();
            nr[(size_t) k * 2 + 1] = (float) r.imag();
        }
        big.performRealOnlyInverseTransform (nl.data());
        big.performRealOnlyInverseTransform (nr.data());
        // JUCE's inverse divides by T and adds the mirrored half: the variance is then the Welch density itself.
        if (labReportOn)
        {
            double pn = 0.0, pt = 0.0;
            for (int t = 0; t < T; ++t)
                pn += 0.25 * ((double) nl[(size_t) t] + nr[(size_t) t]) * ((double) nl[(size_t) t] + nr[(size_t) t]);
            for (const auto& q : partials)
                pt += 0.125 * ((double) q.ampL * q.ampL + (double) q.ampR * q.ampR + 2.0 * q.ampL * q.ampR * std::cos ((double) (q.phaseL - q.phaseR)));
            const juce::ScopedLock lock (labReportLock);
            labReport << "ruido_db=" << 10.0 * std::log10 (pn / T + 1.0e-20) << " tono_db=" << 10.0 * std::log10 (pt + 1.0e-20)
                      << " ruido_sobre_tono_db=" << 10.0 * std::log10 ((pn / T + 1.0e-20) / (pt + 1.0e-20)) << " region_s=" << (double) len / sr << "\n";
        }
        float* dl = bed.getWritePointer (0);
        float* dr = bed.getWritePointer (1);
        for (int t = 0; t < T && ! partialsOnly; ++t)
        {
            const float fk = flick.empty() ? 1.0f : flickAt (t);
            dl[t] += fk * nl[(size_t) t];
            dr[t] += fk * nr[(size_t) t];
        }
    }

    // Starting points for the voices (round 2b): shifts of whole cycles of the fundamental at which the partials,
    // as they were synthesised, are back in phase with the start of the bed (95 % of their energy in phase), the best
    // one in each of 64 stretches of the bed, so that the notes of a chord start far apart.
    if (o.goodOffsets != nullptr && f0Hz > 0.0 && ! finalCycles.empty())
    {
        o.goodOffsets->clear();
        const double c1 = std::max (1.0, std::round (f0Hz / sr * T));
        const double cyc = (double) T / c1;
        const int steps = (int) std::floor ((double) T / cyc);
        double total = 0.0;
        for (const double w : finalWeight) total += w;
        const int stretches = 64;
        for (int k = 0; k < stretches; ++k)
        {
            const int m0 = std::max (1, k * steps / stretches), m1 = std::max (m0 + 1, (k + 1) * steps / stretches);
            double best = -2.0, bestShift = 0.0;
            for (int mm = m0; mm < m1; ++mm)
            {
                const double shift = mm * cyc;
                double score = 0.0;
                for (size_t q = 0; q < finalCycles.size(); ++q)
                    score += finalWeight[q] * std::cos (2.0 * juce::MathConstants<double>::pi * finalCycles[q] * shift / T);
                score /= std::max (1.0e-30, total);
                if (score > best) { best = score; bestShift = shift; }
            }
            if (best >= 0.95)
                o.goodOffsets->push_back (bestShift);
        }
    }

    matchWidth (bed, audio, region);
    double sum = 0.0;
    const float* l = bed.getReadPointer (0);
    const float* r = bed.getReadPointer (1);
    for (int i = 0; i < T; ++i)
    {
        const double mid = 0.5 * ((double) l[i] + r[i]);
        sum += mid * mid;
    }
    bed.applyGain (o.targetRms / (float) std::sqrt (sum / T + 1.0e-18));
    return bed;
}
}

juce::AudioBuffer<float> makeBed (const juce::AudioBuffer<float>& audio, double sr, Region region, const BedOptions& o)
{
    if (o.method == 1 || o.method == 2 || (o.method >= 4 && o.method <= 8) || (o.method >= 11 && o.method <= 19))
        return makeAdditiveBed (audio, sr, region, o, o.method == 2);

    const auto flat = flattenedRegion (audio, sr, region);
    const int len = flat.getNumSamples();
    const int order = fftOrderFor (len, sr, o.period);
    const int N = 1 << order, bins = N / 2 + 1, H = N / 8;
    juce::dsp::FFT fft (order);
    juce::Random rng (o.seed);

    std::vector<float> window ((size_t) N);
    for (int i = 0; i < N; ++i)
        window[(size_t) i] = 0.5f - 0.5f * std::cos (twoPi * (float) i / (float) N);

    // Analysis: spectra along the region, with the instantaneous frequency of every bin.
    const int span = std::max (0, len - N);
    const int numFrames = span == 0 ? 1 : juce::jlimit (2, 40, span / (N / 16) + 2);
    const int lag = N / 32;
    std::vector<Frame> frames ((size_t) numFrames);
    std::vector<float> bufL ((size_t) N * 2), bufR ((size_t) N * 2), bufM ((size_t) N * 2), bufLag ((size_t) N * 2);

    auto load = [&] (std::vector<float>& dst, int start, int mode)
    {
        std::fill (dst.begin(), dst.end(), 0.0f);
        for (int i = 0; i < N; ++i)
        {
            const int p = start + i;
            if (p < 0 || p >= len)
                continue;
            const float l = flat.getSample (0, p), r = flat.getSample (1, p);
            dst[(size_t) i] = window[(size_t) i] * (mode == 0 ? l : (mode == 1 ? r : l + r));
        }
        fft.performRealOnlyForwardTransform (dst.data(), true);
    };

    for (int q = 0; q < numFrames; ++q)
    {
        auto& f = frames[(size_t) q];
        const int start = numFrames > 1 ? (int) ((double) q / (numFrames - 1) * span) : 0;
        const int other = start + lag <= span ? start + lag : start - lag;
        const float sign = other > start ? 1.0f : -1.0f;

        load (bufL, start, 0);
        load (bufR, start, 1);
        load (bufM, start, 2);
        load (bufLag, other, 2);

        f.magL.resize ((size_t) bins);
        f.magR.resize ((size_t) bins);
        f.angL.resize ((size_t) bins);
        f.angR.resize ((size_t) bins);
        f.angM.resize ((size_t) bins);
        f.freq.resize ((size_t) bins);

        for (int k = 0; k < bins; ++k)
        {
            const std::complex<float> l (bufL[(size_t) k * 2], bufL[(size_t) k * 2 + 1]);
            const std::complex<float> r (bufR[(size_t) k * 2], bufR[(size_t) k * 2 + 1]);
            const std::complex<float> m (bufM[(size_t) k * 2], bufM[(size_t) k * 2 + 1]);
            const std::complex<float> d (bufLag[(size_t) k * 2], bufLag[(size_t) k * 2 + 1]);
            f.magL[(size_t) k] = std::abs (l);
            f.magR[(size_t) k] = std::abs (r);
            f.angL[(size_t) k] = std::arg (l);
            f.angR[(size_t) k] = std::arg (r);
            f.angM[(size_t) k] = std::abs (m) > 1.0e-3f * (std::abs (l) + std::abs (r)) ? std::arg (m) : std::arg (l);

            const float expected = twoPi * (float) k / (float) N * (float) lag;
            const float dev = wrapPhase ((std::arg (d) - std::arg (m)) * sign - expected);
            f.freq[(size_t) k] = ((float) k / (float) N) + dev / (twoPi * (float) lag);
        }

        findPeaks (f, bins, o.tonalDb, N);
    }

    // Channels detuned from each other: the phase between them keeps turning, and freezing it
    // would leave the sound stuck at one moment of that cycle, even out of phase. Measured over
    // the whole region, and trusted only where it turns steadily (cycles per sample, 0 if not).
    std::vector<float> freqGap ((size_t) bins, 0.0f);
    if (numFrames > 2)
    {
        const float frameStep = (float) span / (float) (numFrames - 1);
        for (int k = 1; k < bins - 1; ++k)
        {
            std::complex<float> turn (0.0f, 0.0f);
            float weight = 0.0f;
            for (int q = 0; q + 1 < numFrames; ++q)
            {
                const auto& a = frames[(size_t) q];
                const auto& b = frames[(size_t) q + 1];
                const float w = std::min ({ a.magL[(size_t) k], a.magR[(size_t) k], b.magL[(size_t) k], b.magR[(size_t) k] });
                const float step = (b.angR[(size_t) k] - b.angL[(size_t) k]) - (a.angR[(size_t) k] - a.angL[(size_t) k]);
                turn += std::polar (w, step);
                weight += w;
            }
            if (weight > 0.0f && std::abs (turn) > 0.8f * weight)
            {
                const float perSample = std::arg (turn) / (twoPi * frameStep);
                if (std::abs (perSample) * (float) span >= 0.5f)     // at least half a turn inside the region
                    freqGap[(size_t) k] = perSample;
            }
        }
    }

    // The noisy part of the spectrum stays steady: a burst inside the region must not come
    // back as a pulse every time the bed passes over it. Tonal peaks keep their own motion.
    if (numFrames > 1)
    {
        for (int k = 0; k < bins; ++k)
        {
            double sumL = 0.0, sumR = 0.0;
            int count = 0;
            for (const auto& f : frames)
                if (f.owner[(size_t) k] < 0)
                {
                    sumL += (double) f.magL[(size_t) k] * f.magL[(size_t) k];
                    sumR += (double) f.magR[(size_t) k] * f.magR[(size_t) k];
                    ++count;
                }
            if (count == 0)
                continue;
            const float meanL = (float) (sumL / count), meanR = (float) (sumR / count);
            for (auto& f : frames)
                if (f.owner[(size_t) k] < 0)
                {
                    f.magL[(size_t) k] = std::sqrt (0.8f * meanL + 0.2f * f.magL[(size_t) k] * f.magL[(size_t) k]);
                    f.magR[(size_t) k] = std::sqrt (0.8f * meanR + 0.2f * f.magR[(size_t) k] * f.magR[(size_t) k]);
                }
        }
    }

    // Resynthesis into a circular buffer, so that the result loops without any seam.
    const int J = std::max (16, (int) std::ceil (o.seconds * sr / H));
    const int T = J * H;
    juce::AudioBuffer<float> bed (2, T);
    bed.clear();

    constexpr float tonalScale = 1.0f / 3.0f;                       // sum of Hann^2 at 8x overlap
    const float noiseScale = tonalScale * std::sqrt (8.0f);         // uncorrelated frames add in power
    const float phaseA = rng.nextFloat(), phaseB = rng.nextFloat();
    const int closing = std::min (J / 3, std::max (8, (int) (1.5 * sr / H)));

    std::vector<float> phi ((size_t) bins, 0.0f), phiPrev ((size_t) bins, 0.0f), phiFirst ((size_t) bins, 0.0f);
    std::vector<float> gap ((size_t) bins, 0.0f), gapPrev ((size_t) bins, 0.0f), gapFirst ((size_t) bins, 0.0f);
    std::vector<int> ownerPrev ((size_t) bins, -1), ownerFirst ((size_t) bins, -1);
    std::vector<float> outL ((size_t) N * 2), outR ((size_t) N * 2);

    auto put = [] (std::vector<float>& dst, int k, float mag, float ang)
    {
        dst[(size_t) k * 2] = mag * std::cos (ang);
        dst[(size_t) k * 2 + 1] = mag * std::sin (ang);
    };

    for (int j = 0; j < J; ++j)
    {
        // Slow periodic wander through the region, so that the bed evolves like the source does.
        const float u = (float) j / (float) J;
        const float wander = o.method == 3 ? 0.5f : 0.5f + 0.5f * (0.6f * std::sin (twoPi * (2.0f * u + phaseA)) + 0.4f * std::sin (twoPi * (5.0f * u + phaseB)));
        const float qf = wander * (float) (numFrames - 1);
        const int qa = juce::jlimit (0, numFrames - 1, (int) qf);
        const int qb = std::min (numFrames - 1, qa + 1);
        const float frac = qf - (float) qa;
        const auto& fa = frames[(size_t) qa];
        const auto& fb = frames[(size_t) qb];
        const auto& f = frac < 0.5f ? fa : fb;

        std::fill (outL.begin(), outL.end(), 0.0f);
        std::fill (outR.begin(), outR.end(), 0.0f);

        // Phase of each tonal peak: continues the peak of the previous frame.
        const int remaining = J - j;
        for (const int k : f.peaks)
        {
            const float advance = twoPi * f.freq[(size_t) k] * (float) H;
            const int before = ownerPrev[(size_t) k];
            const float gapAdvance = twoPi * freqGap[(size_t) k] * (float) H;
            const bool turning = gapAdvance != 0.0f;
            float g = turning && before >= 0 ? gapPrev[(size_t) before] + gapAdvance : f.angR[(size_t) k] - f.angL[(size_t) k];
            float p;
            if (before >= 0)
            {
                p = phiPrev[(size_t) before] + advance;
                const float fade = std::min (1.0f, (float) remaining / (float) closing);
                p += gaussian (rng) * advance * ((o.method == 3 ? 0.0f : o.jitterCents) / 1731.0f) * fade;
            }
            else
                p = rng.nextFloat() * twoPi;

            // Bring the peak to the phase it had at the start of the loop.
            const int first = ownerFirst[(size_t) k];
            if (j > 0 && remaining <= closing && first >= 0)
            {
                const float atEnd = p + advance * (float) (remaining - 1);
                p += wrapPhase (phiFirst[(size_t) first] - atEnd - advance) / (float) remaining;
                if (turning)
                    g += wrapPhase (gapFirst[(size_t) first] - g - gapAdvance * (float) remaining) / (float) remaining;
            }
            phi[(size_t) k] = wrapPhase (p);
            gap[(size_t) k] = wrapPhase (g);
        }

        for (int k = 1; k < bins - 1; ++k)
        {
            const float ml = fa.magL[(size_t) k] + frac * (fb.magL[(size_t) k] - fa.magL[(size_t) k]);
            const float mr = fa.magR[(size_t) k] + frac * (fb.magR[(size_t) k] - fa.magR[(size_t) k]);
            const int own = f.owner[(size_t) k];
            float rotation, scale, turn = 0.0f;

            if (own >= 0)
            {
                rotation = phi[(size_t) own] - f.angL[(size_t) own];
                turn = gap[(size_t) own] - (f.angR[(size_t) own] - f.angL[(size_t) own]);
                scale = tonalScale;
            }
            else
            {
                rotation = rng.nextFloat() * twoPi;
                scale = noiseScale;
            }

            put (outL, k, ml * scale, f.angL[(size_t) k] + rotation);
            put (outR, k, mr * scale, f.angR[(size_t) k] + rotation + turn);
        }

        fft.performRealOnlyInverseTransform (outL.data());
        fft.performRealOnlyInverseTransform (outR.data());

        float* dl = bed.getWritePointer (0);
        float* dr = bed.getWritePointer (1);
        const int base = j * H;
        for (int i = 0; i < N; ++i)
        {
            const int at = (base + i) % T;
            dl[at] += outL[(size_t) i] * window[(size_t) i];
            dr[at] += outR[(size_t) i] * window[(size_t) i];
        }

        for (const int k : f.peaks)
        {
            phiPrev[(size_t) k] = phi[(size_t) k];
            gapPrev[(size_t) k] = gap[(size_t) k];
        }
        ownerPrev = f.owner;
        if (j == 0)
        {
            phiFirst = phi;
            gapFirst = gap;
            ownerFirst = f.owner;
        }
    }

    matchWidth (bed, audio, region);

    double sum = 0.0;
    const float* l = bed.getReadPointer (0);
    const float* r = bed.getReadPointer (1);
    for (int i = 0; i < T; ++i)
    {
        const double m = 0.5 * ((double) l[i] + r[i]);
        sum += m * m;
    }
    bed.applyGain (o.targetRms / (float) std::sqrt (sum / T + 1.0e-18));
    return bed;
}

namespace
{
// The bright bed with the colour of the dark one: its average spectrum turned into the dark
// one's by a zero-phase filter, applied around the loop so that it still has no seam. Both beds
// then have the same waves, and fading from one to the other changes the colour, never the level:
// two beds made apart carry the same tones with phases that drift, and while both sound (a
// sustain held in between, a long decay) they cancel each other for a moment every second or so.
static juce::AudioBuffer<float> recolour (const juce::AudioBuffer<float>& bright, const juce::AudioBuffer<float>& dark, float targetRms)
{
    constexpr int order = 12, size = 1 << order, half = size / 2, bins = half + 1;
    const juce::dsp::FFT fft (order);
    std::vector<float> window ((size_t) size);
    for (int i = 0; i < size; ++i)
        window[(size_t) i] = 0.5f - 0.5f * std::cos (twoPi * (float) i / (float) size);

    // Average power spectrum of a loop, both channels, frames taken around it.
    auto spectrum = [&] (const juce::AudioBuffer<float>& loop)
    {
        std::vector<double> power ((size_t) bins, 0.0);
        std::vector<float> buf ((size_t) size * 2);
        const int T = loop.getNumSamples();
        const int frames = std::max (4, T / half);
        for (int ch = 0; ch < 2; ++ch)
        {
            const float* x = loop.getReadPointer (ch);
            for (int f = 0; f < frames; ++f)
            {
                std::fill (buf.begin(), buf.end(), 0.0f);
                for (int i = 0; i < size; ++i)
                    buf[(size_t) i] = x[(f * half + i) % T] * window[(size_t) i];
                fft.performRealOnlyForwardTransform (buf.data());
                for (int k = 0; k < bins; ++k)
                    power[(size_t) k] += (double) buf[2 * (size_t) k] * buf[2 * (size_t) k] + (double) buf[2 * (size_t) k + 1] * buf[2 * (size_t) k + 1];
            }
        }
        // Smoothed over a sixth of an octave (at least two bins each way): the colour, not the notes.
        std::vector<double> sum ((size_t) bins + 1, 0.0);
        for (int k = 0; k < bins; ++k)
            sum[(size_t) k + 1] = sum[(size_t) k] + power[(size_t) k];
        std::vector<double> smooth ((size_t) bins);
        for (int k = 0; k < bins; ++k)
        {
            const int a = std::max (0, std::min (k - 2, (int) (k * 0.891))), b = std::min (bins - 1, std::max (k + 2, (int) (k * 1.122) + 1));
            smooth[(size_t) k] = (sum[(size_t) b + 1] - sum[(size_t) a]) / (b - a + 1);
        }
        return smooth;
    };

    const auto pb = spectrum (bright), pd = spectrum (dark);
    double totalB = 1.0e-30, totalD = 1.0e-30;
    for (int k = 0; k < bins; ++k)
    {
        totalB += pb[(size_t) k];
        totalD += pd[(size_t) k];
    }

    // The filter: amplitude ratio per bin (as shares of each spectrum, -48 to +12 dB), zero phase,
    // windowed to the FFT length.
    std::vector<float> h ((size_t) size * 2, 0.0f);
    for (int k = 0; k < bins; ++k)
    {
        const double ratio = (pd[(size_t) k] / totalD) / std::max (1.0e-30, pb[(size_t) k] / totalB);
        h[2 * (size_t) k] = (float) juce::jlimit (0.004, 4.0, std::sqrt (ratio));
    }
    fft.performRealOnlyInverseTransform (h.data());
    std::vector<float> kernel ((size_t) size * 2, 0.0f);       // taps -half..half-1, around zero
    for (int i = -half; i < half; ++i)
    {
        const float w = 0.5f + 0.5f * std::cos (twoPi * (float) i / (float) size);
        kernel[(size_t) ((i + size) % size)] = h[(size_t) ((i + size) % size)] * w;
    }
    // Twice the length, so that a block of half the FFT convolved with it never wraps.
    const juce::dsp::FFT big (order + 1);
    std::vector<float> spectrumH ((size_t) size * 4, 0.0f);
    for (int i = 0; i < half; ++i)
        spectrumH[(size_t) i] = kernel[(size_t) i];
    for (int i = 1; i <= half; ++i)
        spectrumH[(size_t) (2 * size - i)] = kernel[(size_t) (size - i)];
    big.performRealOnlyForwardTransform (spectrumH.data());

    // Overlap-add around the loop.
    const int T = bright.getNumSamples();
    juce::AudioBuffer<float> out (2, T);
    out.clear();
    std::vector<float> buf ((size_t) size * 4);
    for (int ch = 0; ch < 2; ++ch)
    {
        const float* x = bright.getReadPointer (ch);
        float* y = out.getWritePointer (ch);
        for (int start = 0; start < T; start += size)
        {
            std::fill (buf.begin(), buf.end(), 0.0f);
            const int count = std::min (size, T - start);
            for (int i = 0; i < count; ++i)
                buf[(size_t) i] = x[start + i];
            big.performRealOnlyForwardTransform (buf.data());
            for (int k = 0; k <= size; ++k)
            {
                const std::complex<float> a (buf[2 * (size_t) k], buf[2 * (size_t) k + 1]), b (spectrumH[2 * (size_t) k], spectrumH[2 * (size_t) k + 1]);
                const auto c = a * b;
                buf[2 * (size_t) k] = c.real();
                buf[2 * (size_t) k + 1] = c.imag();
            }
            big.performRealOnlyInverseTransform (buf.data());
            for (int i = 0; i < 2 * size; ++i)
            {
                const int at = ((start + (i < size + half ? i : i - 2 * size)) % T + T) % T;
                y[at] += buf[(size_t) i];
            }
        }
    }

    double sum = 0.0;
    for (int i = 0; i < T; ++i)
    {
        const double m = 0.5 * ((double) out.getSample (0, i) + out.getSample (1, i));
        sum += m * m;
    }
    out.applyGain (targetRms / (float) std::sqrt (sum / T + 1.0e-18));
    return out;
}

// A bed is meant to hold steady, but where the tones it is made of glide (the pitch drop of a
// kick, a vibrato) their phases can meet opposed for a moment and the loop has a hole, heard
// every time round as the note dropping and coming back. What lies more than 3 dB under the
// typical level of the loop is lifted back to it, by 20 dB at most; nothing is lowered.
static void fillDips (juce::AudioBuffer<float>& loop, double sr)
{
    const int T = loop.getNumSamples();
    const int hop = std::max (64, (int) (0.008 * sr));
    const int points = T / hop;
    if (points < 8)
        return;

    std::vector<float> level ((size_t) points);
    const float* l = loop.getReadPointer (0);
    const float* r = loop.getReadPointer (1);
    for (int p = 0; p < points; ++p)
    {
        double sum = 0.0;
        for (int i = -hop; i < hop; ++i)            // 16 ms around each point, round the loop
        {
            const int at = ((p * hop + i) % T + T) % T;
            const double m = 0.5 * ((double) l[at] + r[at]);
            sum += m * m;
        }
        level[(size_t) p] = (float) std::sqrt (sum / (2 * hop)) + 1.0e-9f;
    }
    auto sorted = level;
    std::nth_element (sorted.begin(), sorted.begin() + points / 2, sorted.end());
    const float floor = 0.708f * sorted[(size_t) points / 2];

    std::vector<float> gain ((size_t) points);
    for (int p = 0; p < points; ++p)
        gain[(size_t) p] = juce::jlimit (1.0f, 10.0f, floor / level[(size_t) p]);
    // Wide enough not to follow single waves, round the loop.
    std::vector<float> smooth ((size_t) points);
    for (int p = 0; p < points; ++p)
    {
        float s = 0.0f;
        for (int q = -2; q <= 2; ++q)
            s += gain[(size_t) ((p + q + points) % points)];
        smooth[(size_t) p] = s / 5.0f;
    }

    for (int ch = 0; ch < 2; ++ch)
    {
        float* x = loop.getWritePointer (ch);
        for (int i = 0; i < T; ++i)
        {
            const float f = (float) i / (float) hop;
            const int a = (int) f % points, b = (a + 1) % points;
            const float w = f - std::floor (f);
            x[i] *= smooth[(size_t) a] + w * (smooth[(size_t) b] - smooth[(size_t) a]);
        }
    }
}

// Slides a region inside the usable part of the sample, keeping a minimum length.
Region fit (const SampleData& s, double start, double end, double minLen)
{
    const double limit = std::max (s.usableEnd, s.onset + 1.0);
    const double shortest = 0.12 * s.sampleRate;    // short samples settle for what they have
    end = std::min (end, limit);
    if (end - start < minLen)
    {
        end = std::min (limit, start + minLen);
        if (end - start < shortest)
            start = std::max (s.onset, end - shortest);
    }
    return { (int) start, std::max ((int) start + 1, (int) end) };
}

double firstBelow (const SampleData& s, double from, float level)
{
    const double step = 0.002 * s.sampleRate;
    for (double p = from; p < s.usableEnd; p += step)
        if (s.envAt (p) < level)
            return p;
    return s.usableEnd;
}
}

Region earlyRegion (const SampleData& s)
{
    const double sr = s.sampleRate;
    const double start = s.peak + std::max (0.012 * sr, (double) s.transientMs * 0.001 * sr);
    const double end = std::min (firstBelow (s, start, 0.125f), start + 1.2 * sr);
    return fit (s, start, end, 0.3 * sr);
}

Region lateRegion (const SampleData& s)
{
    const double sr = s.sampleRate;
    const auto early = earlyRegion (s);
    const double start = std::max ((double) early.start + 0.5 * (early.end - early.start), firstBelow (s, s.peak, 0.2f));
    const double end = std::min (firstBelow (s, start, 0.03f), start + 1.2 * sr);
    return fit (s, start, end, 0.3 * sr);
}

// Tones of the bed and the sample that meet out of phase cancel each other during the
// crossfade, and by a different amount in each note. The bed is read at the point where its
// waves coincide with those of the sample: both advance at the same speed, so they stay together.
static void lineUp (SampleData::Bed& bed, const SampleData& s, Region region)
{
    constexpr int order = 17, size = 1 << order, maxWindow = 8192;
    const int window = std::min ({ maxWindow, region.end - region.start, bed.length });
    if (window < 64)
        return;

    const int start = region.start + (region.end - region.start - window) / 2;
    const float* sampleL = s.audio.getReadPointer (0) + start;
    const float* sampleR = s.audio.getReadPointer (1) + start;
    const float* bedL = bed.audio.getReadPointer (0) + SampleData::Bed::pad;
    const float* bedR = bed.audio.getReadPointer (1) + SampleData::Bed::pad;

    std::vector<float> a ((size_t) size * 2), b ((size_t) size * 2);
    for (int i = 0; i < window; ++i)
        a[(size_t) i] = (sampleL[i] + sampleR[i]) * 0.5f;
    for (int i = 0; i < size; ++i)
    {
        const int at = i % bed.length;
        b[(size_t) i] = (bedL[at] + bedR[at]) * 0.5f;
    }

    // Correlation through the frequency domain: the bed times the conjugate of the sample.
    const juce::dsp::FFT fft (order);
    fft.performRealOnlyForwardTransform (a.data());
    fft.performRealOnlyForwardTransform (b.data());
    for (size_t k = 0; k <= (size_t) size / 2; ++k)
    {
        const std::complex<float> x (a[2 * k], a[2 * k + 1]), y (b[2 * k], b[2 * k + 1]);
        const auto product = y * std::conj (x);
        b[2 * k] = product.real();
        b[2 * k + 1] = product.imag();
    }
    fft.performRealOnlyInverseTransform (b.data());

    const int candidates = std::min (bed.length, size - window);
    const int best = (int) (std::max_element (b.begin(), b.begin() + candidates) - b.begin());

    double sampleEnergy = 1.0e-12, bedEnergy = 1.0e-12, product = 0.0;
    for (int i = 0; i < window; ++i)
    {
        const double x = (sampleL[i] + sampleR[i]) * 0.5, y = (bedL[(best + i) % bed.length] + bedR[(best + i) % bed.length]) * 0.5;
        sampleEnergy += x * x;
        bedEnergy += y * y;
        product += x * y;
    }

    bed.coherence = juce::jlimit (0.0f, 1.0f, (float) (product / std::sqrt (sampleEnergy * bedEnergy)));
    bed.origin = ((best - start) % bed.length + bed.length) % bed.length;
}

// Round 3: where the voices may start when the bed's pitch moves (the partials are no longer in phase every whole
// cycle). In each of 64 stretches of the bed, near a few whole cycles from the origin, the shift (to a sample) at
// which the bed looks most like itself at the origin, over 4096 samples; kept when that likeness is high.
static void correlatedOffsets (SampleData& s)
{
    s.bedOffsets.clear();
    const auto& bed = s.bedBright;
    if (! s.pitched || s.period <= 1.0 || bed.length <= 0)
        return;
    constexpr int pad = SampleData::Bed::pad, window = 4096;
    const int n = bed.length;
    const float* l = bed.audio.getReadPointer (0) + pad;
    const float* r = bed.audio.getReadPointer (1) + pad;
    std::vector<float> mono ((size_t) n);
    for (int i = 0; i < n; ++i)
        mono[(size_t) i] = 0.5f * (l[i] + r[i]);
    auto at = [&] (double p) { return mono[(size_t) (((juce::int64) p % n + n) % n)]; };
    std::vector<float> ref ((size_t) window);
    double refE = 1.0e-20;
    for (int i = 0; i < window; ++i)
    {
        ref[(size_t) i] = at ((double) bed.origin + i);
        refE += (double) ref[(size_t) i] * ref[(size_t) i];
    }
    const int stretches = 64, tries = 6, reach = (int) std::ceil (s.period);
    const double cycles = std::floor ((double) n / s.period);
    auto likeness = [&] (double shift)
    {
        double xy = 0.0, yy = 1.0e-20;
        for (int i = 0; i < window; i += 2)
        {
            const double y = at ((double) bed.origin + shift + i);
            xy += ref[(size_t) i] * y;
            yy += y * y;
        }
        return xy / std::sqrt (0.5 * refE * yy);
    };
    // Coarse steps of at most a 24th of a cycle, then every sample around the best.
    const int coarse = std::max (1, reach / 24);
    for (int k = 0; k < stretches; ++k)
    {
        double best = -1.0, bestShift = 0.0;
        for (int j = 0; j < tries; ++j)
        {
            const double c = std::max (1.0, std::floor (cycles * (k + (j + 0.5) / tries) / stretches));
            const double centre = std::round (c * s.period);
            double cBest = -1.0, cShift = centre;
            for (int d = -reach; d <= reach; d += coarse)
            {
                const double shift = centre + d;
                if (shift <= 0.0 || shift >= n)
                    continue;
                const double score = likeness (shift);
                if (score > cBest) { cBest = score; cShift = shift; }
            }
            for (int d = -coarse + 1; d < coarse; ++d)
            {
                const double shift = cShift + d;
                if (shift <= 0.0 || shift >= n)
                    continue;
                const double score = d == 0 ? cBest : likeness (shift);
                if (score > best) { best = score; bestShift = shift; }
            }
        }
        if (best >= 0.8)
            s.bedOffsets.push_back (bestShift);
    }
}

void silentBeds (SampleData& s)
{
    const auto early = earlyRegion (s);
    s.bedStart = early.start;
    s.bedEnd = early.end;
    constexpr int length = 4096, pad = SampleData::Bed::pad;
    for (auto* bed : { &s.bedBright, &s.bedDark })
    {
        bed->audio.setSize (2, length + 2 * pad);
        bed->audio.clear();
        bed->length = length;
        bed->origin = 0;
        bed->coherence = 0.0f;
    }
    s.bedOffsets.clear();
    s.bedQuad.assign ((size_t) length * 4, 0.0f);
}

void buildBeds (SampleData& s)
{
    // Round 2: the noise of the settled sound comes from the later region; the beds that move are long enough
    // (about 45 s) for their motion not to be heard repeating. The later bed only lends its colour: short.
    const bool character = bedMethod >= 13 && bedMethod <= 19;
    const bool moving = (bedMethod >= 4 && bedMethod <= 8) || character;
    Region bodyRegion;
    auto make = [&s, moving, &bodyRegion] (Region region, juce::int64 seed, Region noise, bool colourOnly)
    {
        BedOptions o;
        o.bodyRegion = bodyRegion;
        o.targetRms = s.peakRms;
        o.period = s.pitched ? s.period : 0.0;
        o.jitterCents = 5.0f;
        o.seed = seed;
        o.method = bedMethod;
        o.noiseRegion = noise;
        if (moving && ! colourOnly)
            o.seconds = 40.0;
        if (! colourOnly && (bedMethod == 5 || bedMethod == 6 || bedMethod == 7))
            o.goodOffsets = &s.bedOffsets;
        return makeBed (s.audio, s.sampleRate, region, o);
    };

    auto finish = [&s] (SampleData::Bed& bed, juce::AudioBuffer<float> raw)
    {
        // A steady noise needs higher peaks than a short hit to sound as loud. Its level may
        // cost at most 6 dB of limiting, and its peaks never go above those of the sample.
        const float samplePeak = s.audio.getMagnitude (0, s.length);
        const float bedPeak = raw.getMagnitude (0, raw.getNumSamples());
        if (bedPeak > 2.0f * samplePeak)
            raw.applyGain (2.0f * samplePeak / bedPeak);
        limitLoop (raw, s.sampleRate, samplePeak);

        // Margins with the wrapped signal, so that the reader never has to check the ends.
        constexpr int pad = SampleData::Bed::pad;
        const int T = raw.getNumSamples();
        bed.length = T;
        bed.audio.setSize (2, T + 2 * pad);
        for (int ch = 0; ch < 2; ++ch)
        {
            bed.audio.copyFrom (ch, pad, raw, ch, 0, T);
            bed.audio.copyFrom (ch, 0, raw, ch, T - pad, pad);
            bed.audio.copyFrom (ch, pad + T, raw, ch, 0, pad);
        }
    };

    const auto early = earlyRegion (s), late = lateRegion (s);
    s.bedStart = early.start;
    s.bedEnd = early.end;
    // Round 3: the body, the whole held part of the sample past the first 0.3 s of the region. The character (pitch,
    // flicker) is measured there, and so is the noise (never more than the region's own, frequency by frequency:
    // see makeAdditiveBed).
    Region noise = late;
    if (character)
    {
        const double sr = s.sampleRate;
        const double from = std::min ((double) early.start + 0.3 * sr, (double) early.start + 0.4 * (s.usableEnd - early.start));
        bodyRegion = fit (s, from, s.usableEnd - 0.1 * sr, 0.3 * sr);
        if (bedMethod != 17 && bedMethod != 19)
            noise = bodyRegion;
    }

    // The two analyses do not depend on each other, and they are most of the time a load takes.
    // The dark bed is then the bright one with the late colour (see recolour).
    // The second one runs on a thread of its own, at low priority like the loader that calls this.
    // It is always waited for, and if it fails (no memory left) this one fails with it (27-12-2026: it was let go on its own, and
    // then the load never ended; or, if it was this one that failed, it went on writing where there was nothing any more).
    struct Second final : juce::Thread
    {
        explicit Second (std::function<void()> f) : juce::Thread ("Reanima bed"), work (std::move (f)) {}
        ~Second() override { stopThread (-1); }
        void run() override
        {
            try { work(); }
            catch (...) { failure = std::current_exception(); }
        }
        std::function<void()> work;
        std::exception_ptr failure;
    };
    juce::AudioBuffer<float> lateColour;
    Second second ([&, stop = SampleAnalysis::cancelFlag]
    {
        const juce::ScopedValueSetter<const std::atomic<bool>*> flag (SampleAnalysis::cancelFlag, stop);       // (its own on every thread)
        lateColour = make (late, 23, late, true);
    });
    if (! second.startThread (juce::Thread::Priority::low))
        second.run();
    auto brightRaw = make (early, 11, noise, false);
    second.waitForThreadToExit (-1);
    if (second.failure != nullptr)
        std::rethrow_exception (second.failure);
    // (no longer wanted: what is half made is thrown away by analyse)
    const auto cancelled = [] { return SampleAnalysis::cancelFlag != nullptr && SampleAnalysis::cancelFlag->load (std::memory_order_relaxed); };
    if (cancelled())
        return;
    fillDips (brightRaw, s.sampleRate);
    auto darkRaw = recolour (brightRaw, lateColour, s.peakRms);
    if (cancelled())
        return;

    finish (s.bedBright, std::move (brightRaw));
    lineUp (s.bedBright, s, early);
    finish (s.bedDark, std::move (darkRaw));
    s.bedDark.origin = s.bedBright.origin;
    s.bedDark.coherence = s.bedBright.coherence;
    if (character)
        correlatedOffsets (s);

    s.bedQuad.clear();
    if (s.bedBright.length > 0 && s.bedDark.length == s.bedBright.length)
    {
        const int n = s.bedBright.length, pad = SampleData::Bed::pad;
        const float* in[] { s.bedBright.audio.getReadPointer (0) + pad, s.bedBright.audio.getReadPointer (1) + pad,
                            s.bedDark.audio.getReadPointer (0) + pad, s.bedDark.audio.getReadPointer (1) + pad };
        s.bedQuad.resize ((size_t) n * 4);
        for (int i = 0; i < n; ++i)
            for (int c = 0; c < 4; ++c)
                s.bedQuad[(size_t) i * 4 + (size_t) c] = in[c][i];
    }
}
}
