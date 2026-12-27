#pragma once

#include "SampleAnalysis.h"
#include <juce_dsp/juce_dsp.h>
#include <array>
#include <atomic>
#include <thread>
#include <memory>
#include <vector>

// Engine F, the drone maker. The sample is read through very long FFT frames whose phases are
// drawn at random, so its rhythm and its attack disappear and only its colour is left; the
// reading can move a thousand times slower than the sample or stop (the idea of Paul Nasca's
// PaulStretch). Between analysis and synthesis the spectrum can keep only the harmonics of the
// note, lean towards its tone or its noise, be smeared, copied to other octaves, shifted in
// frequency and shaped by a drawn curve.
namespace Drone
{
constexpr int minOrder = 10, maxOrder = 16;
constexpr int numSizes = 6;                 // the "Tamaño" choice
constexpr int curvePoints = 16;             // drawn filter: gains in dB from 20 Hz to 20 kHz
constexpr float curveMinDb = -48.0f, curveMaxDb = 12.0f;
constexpr int numIntervals = 5;             // -2 oct, -1 oct, fifth, +1 oct, +2 oct
constexpr float intervalRatios[numIntervals] = { 0.25f, 0.5f, 1.5f, 2.0f, 4.0f };
constexpr int maxCopies = 1 + numIntervals + 16;

// The partials of a note at their true frequency (approved for A/B 23-11): on by default; off for A/B renders.
void setTrueFrequency (bool on) noexcept;
void setFollowTable (bool on) noexcept;      // false: Seguir as before 29-11-2026 (an exponential per bin), for A/B

// FFT order for a "Tamaño" choice: the same length in seconds at any sample rate, up to 2^16.
int orderFor (int sizeChoice, double hostRate) noexcept;

// Frequency of point i of the drawn curve, and the curve's gain at any frequency.
float curveFrequency (int point) noexcept;
float curveGainDb (const float* curve, float hz) noexcept;

struct Settings
{
    int order = 14;
    double hostRate = 48000.0;
    double rateRatio = 1.0;                 // source samples per output sample at the original pitch
    double advance = 0.0;                   // source samples the reading moves per output sample
    double regionStart = 0.0, regionEnd = 1.0;
    float fundamentalHz = 0.0f;             // of the sample; 0 when it has no clear note
    float harmonics = 0.0f, harmonicWidthCents = 25.0f;
    float tonal = 0.0f, spread = 0.0f;
    float shiftHz = 0.0f, width = 1.0f;
    int numCopies = 1;
    std::array<float, maxCopies> copyRatio {}, copyLevel {};
    const float* curve = nullptr;           // curvePoints values in dB, or none
    const float* colour = nullptr;          // Seguir: curvePoints values in dB that change the colour, never the level
    bool keepFormants = false;              // Warp Tonos: the copies move their partials, not the envelope
    // The new engine F (23-12-2026): what is not a note in the sample (its breath and its strikes, which stretched are noise
    // too) apart from the rest, as fresh noise of the colour it has where the frame is, and its level (Ruido). Read through
    // the long frames with the notes, a moment of noise held for seconds is one uneven spectrum held: it whistles. (The idea of noise morphing, Moliner et al., arXiv 2312.14586.)
    bool air = false;
    float airGain = 1.0f;
};

using Complex = juce::dsp::Complex<float>;

// The transforms, windows and scratch space every stream shares. Built off the audio thread;
// the streams use them one after another on the audio thread.
class Shared
{
public:
    Shared();
    const juce::dsp::FFT& fft (int order) const noexcept { return *ffts[(size_t) (order - minOrder)]; }
    const float* window (int order) const noexcept { return windows[(size_t) (order - minOrder)].data(); }

    std::vector<Complex> transform;         // 2^maxOrder
    std::vector<Complex> twiddle;           // e^(-2 pi i k / 2^maxOrder), k < 2^(maxOrder-1): the FFT done pass by pass
    std::vector<float> spectrum, gains;     // 2^(maxOrder-1) + 1
    std::vector<double> sums;

    // Per-bin weights that depend only on the note, a setting and the size, not on the frame: worked out
    // when one of those changes and kept (with harmonics on, the logarithm and exponential of every bin
    // were most of a long frame's time, and the heaviest stage of all).
    std::vector<float> harmonicKeep, curveGain, colourGain;
    float keepF0 = -1.0f, keepWidth = -1.0f, keepBinHz = -1.0f, curveBinHz = -1.0f;
    int keepBins = 0, curveBins = 0;
    std::array<float, curvePoints> curveKey {};

    // Seguir (29-11-2026): its curve changes every block, so its gains cannot be kept. Where each bin falls on the
    // curve (a logarithm per bin) depends only on the size: kept here. The curve's gain is then read from a fine table
    // of its own (colourSteps points per segment, one exponential each) instead of an exponential per bin: up to
    // 65,536 logarithms and exponentials less per frame (both channels), in a single stage of a single block.
    static constexpr int colourSteps = 64;
    std::vector<float> colourAt;            // per bin: its place in colourTable (0 .. (curvePoints-1) * colourSteps)
    std::array<float, (curvePoints - 1) * colourSteps + 2> colourTable {};
    float colourBinHz = -1.0f;
    int colourBins = 0;

    // The breath: each bin's place along the sample's bands (in table steps), the table of a frame, and complex noise of
    // power one to draw from.
    static constexpr int airSteps = 8, airTableSize = (SampleData::Parts::airBands - 1) * airSteps + 2, airDraws = 1 << 13;
    std::vector<float> airAt;
    std::array<float, airTableSize> airTable {}, airPlain {};
    std::vector<Complex> airNoise;
    float airBinHz = -1.0f;
    int airBins = 0;

private:
    std::array<std::unique_ptr<juce::dsp::FFT>, maxOrder - minOrder + 1> ffts;
    std::array<std::vector<float>, maxOrder - minOrder + 1> windows;
};

// One note of drone. Each frame is prepared ahead of time in small stages, which the engine hands
// out over the blocks before the frame is due: the most urgent stream first. The long FFTs are done
// in place a pass at a time (one pass of a 2^16 transform is a fraction of a millisecond), so that no
// block has to do a whole one: at 64-sample buffers a whole one took longer than the block itself.
// Both channels share one complex transform.
class Stream
{
public:
    Stream();

    // The first frame is due `delay` samples later.
    // (air: the note's sample has its breath apart, and its frames two stages more)
    void start (double sourcePos, int order, int delay, juce::int64 seed, bool air = false) noexcept;

    // Blocks to spare before the frame being prepared is late; a large number when it is ready.
    int slack (int blockSize) const noexcept;
    // With the worker (MOT2-02, 27-12-2026): the stages the audio thread has to run in this block. None while the worker has
    // the first half of a frame's time to itself; then those that leave the frame on an even way to being ready. Measured
    // in time: in blocks, one stage each, a buffer of 512 made every frame late as it was asked for, and the audio thread
    // did the whole of it at once.
    int behind (int blockSize) const noexcept;
    int sizeOrder() const noexcept { return order; }
    // When the frame being prepared is due (samples), and how far along it is; none prepared: no deadline.
    int deadline() const noexcept { return stage == 0 ? std::numeric_limits<int>::max() : untilFrame; }
    int progress() const noexcept { return stage; }
    // Stages a block this stream needs from now on to have its frame ready in time, spread evenly.
    double demand (int blockSize) const noexcept
    {
        return stage == 0 ? 0.0 : (double) (numStages() - stage + 1) / (double) std::max (1, untilFrame / std::max (1, blockSize));
    }

    // Runs the next stage of the frame being prepared.
    void step (const SampleData& s, const Settings& d, Shared& shared) noexcept;

    // Adds num samples, each scaled by gain[i].
    void render (const SampleData& s, const Settings& d, Shared& shared, const float* gain, float* outL, float* outR, int num) noexcept;

    double position() const noexcept { return pos; }

    std::atomic<bool> inUse { false };
    // Let go by its note while the worker was in one of its stages (AUD-05, 27-12-2026): whoever finds it free first (the
    // worker, or the audio thread looking for a stream) ends it. Before, the audio thread waited for that stage, up to a
    // whole block of 64. Until then the worker may still be reading the sample: SynthEngine::dronesLeaving.
    std::atomic<bool> leaving { false };
    void leave() noexcept
    {
        leaving.store (true);
        endIfLeaving();
    }
    void endIfLeaving() noexcept
    {
        if (! leaving.load() || ! tryLock())
            return;
        if (leaving.load())
        {
            unpublish();
            inUse.store (false);
            leaving.store (false);
        }
        unlock();
    }

    // Background preparation (30-11-2026): a worker thread runs the stages of the frame being prepared while the audio
    // thread only plays what is ready, so a chord of notes starting together no longer piles their frames into a few
    // blocks of the audio thread. The same stages, in the same order, with the same numbers: the result is the same to
    // the bit whichever thread ran them. A stage runs only with the stream locked (by either thread); the audio thread
    // waits for the lock only when a frame is due and the worker is in the middle of one of its stages (a fraction of a
    // millisecond), and then finishes the frame itself, as before.
    bool tryLock() noexcept { int free = 0; return busy.compare_exchange_strong (free, 1, std::memory_order_acquire); }
    void lock() noexcept
    {
        for (int spins = 0; ! tryLock(); ++spins)
            if (spins > 64)
                std::this_thread::yield();
    }
    void unlock() noexcept { busy.store (0, std::memory_order_release); }

    // Locked: what the worker needs to run this note's stages (its sample and settings, curves copied).
    void publish (const SampleData* sample, const Settings& d) noexcept;
    void unpublish() noexcept { publishedSample = nullptr; }
    // Audio thread, unlocked (it alone writes these): whether publish has anything to do. Only in a note's first block
    // (no sample published, or the first frame waiting for its settings): the worker cannot be in a stage of this stream
    // then, so the lock is free. Every block, it was a wait for a stage of the worker's (a 1.4 s FFT: up to 1.3 ms).
    bool needsPublish (const SampleData* sample) const noexcept
    {
        return publishedSample != sample || (! frameReady && stage.load (std::memory_order_relaxed) != 0);
    }
    // Locked, from the worker: the next stage of the frame being prepared, with its settings; false when there
    // is nothing to do.
    bool workStage (Shared& shared) noexcept;
    // For the worker to take the most urgent first: samples until the frame being prepared is due (large: none).
    int dueIn() const noexcept { return stage.load (std::memory_order_relaxed) == 0 ? std::numeric_limits<int>::max()
                                                                                      : due.load (std::memory_order_relaxed); }

private:
    static constexpr int ringSize = 2 << maxOrder;
    int numStages() const noexcept { return 2 * order + 10 + airStages; }
    int airStages = 0;

    void read (const SampleData& s, const Settings& d, Shared& shared) noexcept;
    void fftPass (int pass, bool inverse, const Shared& shared) noexcept;      // 0: reorder; 1..order: butterflies
    void magnitudes() noexcept;
    void shape (int ch, const Settings& d, Shared& shared) noexcept;
    void build (const Settings& d, int half) noexcept;      // in two halves: the heaviest stage
    juce::Random buildPhases, buildApart;                   // carried from one half to the other
    void addAir (const Settings& d, const Shared& shared, int half) noexcept;    // the breath into the spectrum to play
    void synthesise (Shared& shared) noexcept;
    void scheduleNext (const Settings& d) noexcept;

    std::array<std::vector<float>, 2> acc, mag, airMag;
    std::array<std::array<float, SampleData::Parts::airBands>, 2> airNow {};     // the breath's power per band in this frame
    juce::Random airRandom;

    // The tonal peaks of the frame being built (fractional bin, phase in cycles at the frame's middle, the right
    // channel's offset), and of the one before, to carry each partial's phase on at its own frequency.
    struct Track { float pos; double theta; float apart, sweep, rate; };
    std::vector<Track> tracks, lastTracks;
    std::vector<int> peakOf;                // per bin: the track whose peak it belongs to, or -1
    int lastSize = 0;
    bool seededForPeaks = false;
    void findPeaks (const Settings& d, juce::Random& apartRng) noexcept;
    std::vector<Complex> frame;             // the windowed input, then the spectrum to play
    int order = 14, size = 1 << 14, hop = 1 << 12;
    int readIdx = 0, nextAt = 0, untilFrame = 0;
    std::atomic<int> stage { 0 }, due { 0 }, busy { 0 };
    const SampleData* publishedSample = nullptr;
    // The settings of the frame being prepared (01-12-2026): taken by the audio thread when the frame is scheduled (or,
    // for a note's first frame, in its first block), and used by every stage of it, whichever thread runs it. Before,
    // each stage took the settings of the block it ran in, and with the worker that depended on when the worker got
    // to it: two renders of a note with a moving pitch or colour were not the same.
    Settings frameSettings;
    std::array<float, curvePoints> frameCurve {}, frameColour {};
    bool frameReady = false;
    void capture (const Settings& d) noexcept;
    double pos = 0.0;
    float level = 1.0f;                     // brings the part being read to the level of the loudest
    juce::Random rng;
    juce::int64 frameSeed = 1;
};
} // namespace Drone
