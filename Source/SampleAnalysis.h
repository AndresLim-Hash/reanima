#pragma once

#include <juce_audio_formats/juce_audio_formats.h>
#include <array>
#include <atomic>
#include <functional>
#include <memory>
#include <vector>

// Amplitude envelope shape shared by the detected model and the user's ADSR.
// Times in seconds. Held level:  attack (t/a)^curve, then
//   s * 10^(-fade*t'/20) + (1 - s) * e^(-5 t'/d)
struct AdsrShape
{
    float attack = 0.005f, curve = 1.0f, decay = 0.3f, sustain = 0.5f, fadeDbPerSec = 0.0f, release = 0.3f;

    float heldLevel (double t) const noexcept;
};

// An analysed sample. Immutable once built; shared between UI and audio thread.
struct SampleData
{
    juce::AudioBuffer<float> audio;     // 2 channels, padded with zeros at the end
    int length = 0;                     // valid samples
    float peakLevel = 1.0f;             // largest absolute sample
    double sampleRate = 44100.0;
    juce::String name;

    // Auto Gain (22-12-2026): how loud it is (K-weighted energy added up, and the peak, every loudHop samples), and the
    // gain in dB that brings a part of it to the common level. autoGain: that of all of it.
    int loudHop = 48;
    std::vector<double> loudSum;
    std::vector<float> loudPeak;
    float autoGain = 0.0f;
    static constexpr float autoGainTarget = -16.0f, autoGainMost = 18.0f;       // LUFS (its loudest 400 ms), dB
    void measureLoudness();
    float autoGainFor (int from, int to) const noexcept;
    // Reverse moved by the host's automation (27-12-2026): writing the envelope and Inicio detected for the other direction
    // made Live switch off the automation of those controls. They stay as they are, and while they hold the values detected
    // before (`from`: the envelope, Transitorio and Inicio) the engine plays the ones detected now in their place.
    struct Following { bool on = false; std::array<float, 8> from {}; };
    Following following;
    bool reversed = false;
    bool forAllEngines = false;         // has the models of engines B, C and D too
    // Those models as the new engines make them (23-12-2026, see Modern.h). Projects and presets saved before keep the
    // ones they had, and sound the same.
    bool modern = false;
    // Its note is looked for before its loudest moment too, when nothing is left after it (TONO-01, 27-12-2026). Not in a sample
    // that a project saved before: with Snap a C it would be another height.
    bool growing = true;

    // Envelope (RMS, normalised so the peak is 1) at envHop resolution.
    std::vector<float> env;
    int envHop = 64;
    float peakRms = 1.0f;
    std::vector<float> steady;          // the same over at least two cycles of the note (modern; see Modern::steadyLevel)

    // Landmarks, in samples.
    double onset = 0, peak = 0, knee = 0, sustainPos = 0, usableEnd = 0;
    // How fast the sound falls as it ends inside the file (dB/s, from 50 ms before it is 60 dB under its loudest
    // to then); 0 when the file is cut while it still sounds. Engines B, C and D, held past a sound that has
    // ended, fall at this rate (they went on for a second where the file and engine A are silent).
    float endFallDbPerSec = 0.0f;
    double soundEnd = 0;        // where that is: the first moment 60 dB under the loudest, when endFallDbPerSec > 0
    // The level of the part that sounds (power mean, from the onset to the usable end), against its loudest: the
    // level engine F holds a note at with the envelope as detected (a drone at the loudest moment's level was 5 dB
    // over a kick's peak).
    float meanLevel = 1.0f;

    AdsrShape detected;
    // What versions up to 0.9.5 detected, when it was different: they ended the attack of a note that keeps
    // swelling at its loudest moment, seconds later, and their decay fit could let the sustain fall faster
    // than the decay (Sustain then worked backwards). A project saved then with the envelope as detected
    // gets the new detection, which plays the file just the same.
    AdsrShape earlierDetected;
    bool hasEarlierDetected = false;
    float transientMs = 20.0f;

    // How the sound is set going, for Mecanismo to know which instrument gestures suit it and to
    // join them to it (see Mechanism).
    struct Excitation
    {
        // Bands of colour: everything under 177 Hz, the octaves around 250 Hz to 4 kHz, and
        // everything over 5.7 kHz.
        static constexpr int numBands = 7;
        static constexpr float bandEdges[numBands + 1] { 20.0f, 177.0f, 355.0f, 710.0f, 1420.0f, 2840.0f, 5680.0f, 20000.0f };

        float attackMs = 5.0f;          // the detected attack
        float transientDb = 0.0f;       // first 15 ms against 60 to 250 ms after the onset
        float sustain = 0.0f;           // 0 dies away, 1 holds: the level 400 ms after the peak
        float lowShare = 0.0f;          // the share of its energy under 120 Hz (a kick 0.9 and more, a clap under 0.01)
        float noisiness = 0.0f;         // spectral flatness of the body, 0 a pure tone, 1 noise
        float tonal = 0.0f;             // share of the body's energy on the harmonics of its note
        float centroidHz = 1000.0f;     // brightness of the attack
        float lowEdgeHz = 40.0f;        // the lowest the sound reaches (3 % of its energy below)
        float transientAt = 0.0f;       // seconds from the onset to the first peak of the attack
        float riseAt = 0.0f;            // seconds from the onset to where the attack reaches a tenth of that peak
        float transientSign = 1.0f;     // its polarity
        std::array<float, numBands> attackColour {};    // dB per band, mean removed
    };

    Excitation excitation;

    bool pitched = false;
    bool opposed = false;               // its two sides cancel each other: one is the other inverted (ANA-04)
    float rootMidi = 60.0f;             // fractional MIDI note (C3 = 60)

    // Loop or one shot (SampleAnalysis, detectLoop), and what LOOP needs to play it in time.
    struct LoopInfo
    {
        bool likely = false;            // a loop, clear enough to switch to LOOP by itself
        float confidence = 0.0f;        // 0..1
        int beats = 0;                  // its musical length (0: none found)
        int length = 0;                 // the samples those beats take: the whole file, or less when a tail follows
        double bpm = 0.0;               // its tempo: those beats over that length
        double nameBpm = 0.0;           // the tempo its name gives, if any
        bool fromName = false;          // the beats came from the name's tempo
        bool tailAlive = false;         // it still sounds at its last sample
        bool rhythmic = false;          // hits (warped as Beats) rather than a texture (Tonal)
        float percussive = 0.0f;        // share of its energy in hits (median filtering of its spectrum), 0..1
        std::vector<int> slices;        // where Beats cuts it, from 0
        std::vector<std::pair<int, float>> hits;    // every onset found and how strong (SLICE's sensitivity)
    };
    LoopInfo loopInfo;
    // The file as it is, without the micro-fades at its ends that every other reading gets: a loop goes on
    // from its last sample into its first. Empty for files over 70 s (LOOP then reads the audio above).
    juce::AudioBuffer<float> loopAudio;

    // Sines + noise model for engine C (and the additive freeze).
    struct PartialModel
    {
        static constexpr int numBands = 24;

        int hop = 256;                  // samples between frames; frame f is centred at f * hop
        int numFrames = 0, numPartials = 0;
        int lastFrame = 0;              // last frame with audible energy
        int holdFrame = 0;              // the last frame whose window lies wholly inside the file (<= lastFrame): a
                                        // note held past the end goes on from it (the window of the very last frames
                                        // hangs over the end: their partials read low and their residual high)
        float refFreq = 100.0f;         // lowest strong partial, reference for brightness
        std::vector<float> amp, freq, phase;    // [frame * numPartials + k]; phase in cycles
        std::vector<float> pan;                 // per partial, -1 (L) .. 1 (R)
        std::vector<float> decayDbPerSec;       // per partial, natural decay of its tail
        std::array<float, numBands + 1> bandEdges {};
        std::vector<float> noise;               // [frame * numBands + b], per-bin RMS magnitude
        int wholeFrame = 0;                     // tracked: the last frame measured whole (the later ones follow from it)
        // tracked: the places of what is not a tone (the peaks of a hit, a breath, a consonant). They play while the sample
        // does; in a note held on, or past the end, frozen they would ring: what they had goes to the noise (noiseHeld).
        // 2: half a tone (a chorus beating); it goes to the noise too, but what Ruido takes away of it is held as a tone.
        std::vector<char> loose;
        std::vector<float> noiseHeld;
        // tracked: what a held note rests on, at the sustain point [0] and past the end [1]: each partial's own mean around
        // there, not the instant it is stopped at (a partial in a dip of its beating, a vibrato at the top of its swing).
        struct Rest
        {
            std::vector<float> amp, freq;
            std::array<float, numBands> noise {};
        };
        std::array<Rest, 2> rest;
        bool tracked = false;                   // followed through the whole sound (Modern::trackPartials): in order of
                                                // weight, not of frequency

        // A sound whose two sides differ (two detuned voices, a wide pad, a stereo recording): the partials of each
        // side measured apart and played on it alone (pan -1 left, +1 right), the noise their mean. One model for
        // both sides put two voices a little apart on one partial, which beat (noise 48 dB under the harmonics
        // where the sample has it 77 dB under) and played them in the middle (the width lost).
        bool split = false;
        void gains (int k, float& left, float& right) const noexcept
        {
            if (split)
            {
                left = pan[(size_t) k] < 0.0f ? 1.0f : 0.0f;
                right = 1.0f - left;
                return;
            }
            const float angle = (pan[(size_t) k] + 1.0f) * 0.7853982f;      // the equal-power law of Dsp::panGains
            left = std::cos (angle) * 1.4142136f;
            right = std::sin (angle) * 1.4142136f;
        }

        bool valid() const noexcept { return numPartials > 0 && numFrames > 1; }
    };

    PartialModel partials;

    // Engine F's Seguir: the sample's colour in the 16 bands of the drawn filter, frame by frame of the partial
    // model (dB against each band's mean over the part that sounds; [frame * 16 + band]). Empty without partials.
    std::vector<float> colourBands;
    std::array<float, 16> colourShare {};      // each band's mean share of the power (they add up to 1)

    // What keeps a note alive in engines B and D: a spectrally equalised seamless loop
    // (Loop and Granular) and a breathing additive/spectral freeze, both built from a
    // region of the sample. "early" sits at the sustain point (Sostenido), "late" near
    // the end of the sample (Natural).
    struct SustainSource
    {
        juce::AudioBuffer<float> loop, freeze;
        double start = 0, end = 0;
        float model = 1.0f, env = 1.0f;     // detected model and measured envelope over the region
        float level = 1.0f;                 // RMS of the loop, against the loudest part of the sample
        double period = 0;                  // the exact one the loop repeats with (modern; 0: no note)
        // The new engines, where the grains read the loop: around its middle. Its first moments are a blend of its two ends, up
        // to 1.5 s apart in the sound: the grains took from both, and the voices of a held chord, apart by then, met as noise.
        // -1: as before (the engines of then, and a sound that comes and goes).
        double middle = -1.0;
    };

    SustainSource early, late;

    // The new engines D and F (Parts.h): the sample in three, which add up to it. Empty: not taken apart (the engines of
    // before, or a file of more than Parts::longest seconds).
    struct Parts
    {
        juce::AudioBuffer<float> tone, hit, air;
        bool valid() const noexcept { return tone.getNumSamples() > 0; }

        // Where one strike ends and the next begins (samples; the first 0, the last past the end): engine D plays each whole,
        // at its own speed, however the note is stretched.
        // rises: where in each it is loudest: the moment that has to fall in its place.
        std::vector<double> cuts, rises;
        bool struck = false;            // there is something to hear in them (their peak less than 22 dB under the sample's)

        // What a held note goes on with in engine D (0: Sostenido, 1: the end of the sample): the notes alone, looped or
        // frozen as SustainSource's, and the breath as a steady noise of its colour, which never comes round.
        struct Held
        {
            juce::AudioBuffer<float> loop, freeze, air;     // air empty: none to speak of
            double period = 0, middle = -1.0;
            bool strikes = false;       // there are strikes in what is held: they go on too
        };
        std::array<Held, 2> held;

        // The colour of what is not a note (breath and strikes) along the sample, for engine F: the power per sample of each
        // band and channel, summed from the start (the mean of any stretch is a subtraction).
        static constexpr int airBands = 48, airPerOctave = 5;
        static constexpr float airLowest = 30.0f;           // band b centred on airLowest * 2^(b / airPerOctave)
        int airHop = 512, airFrames = 0;
        std::vector<double> airSum;                         // [(frame * airBands + b) * 2 + channel], airFrames + 1 rows
        float airPower (int b, int ch, double from, double to) const noexcept
        {
            const int f0 = std::clamp ((int) std::floor (from / airHop + 0.5), 0, std::max (0, airFrames - 1));
            const int f1 = std::clamp ((int) std::floor (to / airHop + 0.5), f0 + 1, std::max (f0 + 1, airFrames));
            const auto at = [&] (int f) { return airSum[((size_t) f * airBands + (size_t) b) * 2 + (size_t) ch]; };
            return (float) std::max (0.0, (at (f1) - at (f0)) / (f1 - f0));
        }
    };
    Parts parts;

    // The colour of the sound as it goes, for Movimiento in engines B and D: its power in octave bands, frame by
    // frame, and the colour of each sustain source (all in dB). A sustain source is one moment of the sound held;
    // the difference between the two tells how the held note should change colour to follow the sample.
    struct Colour
    {
        static constexpr int numBands = 10;
        static constexpr float lowestHz = 31.25f;   // band b centred on lowestHz * 2^b: 31 Hz to 16 kHz
        int hop = 1024;                 // frame f is centred at f * hop
        int numFrames = 0;
        int lastGood = 0;               // the last frame within 50 dB of the loudest: later ones hold its colour
        std::vector<float> db;          // [frame * numBands + b]
        std::array<float, numBands> early {}, late {};
        bool valid() const noexcept { return numFrames > 0; }
    };
    Colour colour;

    // Engine A: long seamless reconstructions of the sound (see Reconstruct.h).
    struct Bed
    {
        static constexpr int pad = 48;      // wrapped samples before and after the signal
        juce::AudioBuffer<float> audio;
        int length = 0;
        int origin = 0;             // bed position that lines up with the start of the file
        float coherence = 0.0f;     // correlation with the sample once lined up, 0 to 1
    };

    Bed bedBright, bedDark;                 // from the body right after the attack / later in the decay
    // The two beds side by side, frame by frame (bright L, bright R, dark L, dark R), for Warp: its grains
    // read all four at one position, and this way every read touches one place in memory instead of four.
    std::vector<float> bedQuad;
    // Beds that move (round 2 of 28-11-2026): shifts into the bed (whole cycles of the fundamental) at which its
    // partials are back in phase. Each note starts at one of them, picked by key and note, so that the notes of
    // a chord do not move together and still meet the sample in phase. Empty: every note starts at the same point.
    std::vector<double> bedOffsets;
    double bedStart = 0, bedEnd = 0;
    double period = 0.0;                    // samples per cycle when pitched, else 0

    // Vida, engine A (23-12-2026, see Life.h): how the held part of the sample moves, and how the bed does.
    struct Life
    {
        static constexpr int bands = 4;         // under 300 Hz, to 1.2 kHz, to 4 kHz, over it
        int hop = 480, frames = 0, bedFrames = 0;
        std::vector<float> db, cents;           // the sample: [frame * bands + b] dB, [frame] cents (empty without a note)
        std::vector<float> bedDb, bedCents;     // the bed, round its loop: frame f starts at f * hop
        // At full Vida: what the sample's movement is multiplied by in each band, so that it is heard in a sample that
        // hardly moves and does not tear one that moves a lot; what is added by chance (dB, cents) where it does not move
        // at all; and what keeps each band's level the same at 0, 25, 50, 75 and 100 %.
        std::array<float, bands> scale {}, madeUp {};
        std::array<std::array<float, bands>, 5> even {};
        float centsScale = 0.0f, centsMadeUp = 0.0f;
        float swing = 0.0f, sway = 0.0f;        // how much the sample moves (RMS: dB, cents)
        float agree = 0.0f;                     // how alike its two strongest harmonics move (1: one note)
    };
    Life life;

    // The start of every cycle of a pitched sample (empty if it has no note), following the
    // period as it drifts (vibrato, the pitch drop of an 808): what Warp's Tonos lays its grains on.
    std::vector<double> marks;
    double cycle = 0.0;                     // how often the wave repeats: the period, or a half, third or quarter of it

    // Whether Tonos moves this sample to the note asked for, tried on loading (SynthEngine::checkTones).
    // A chord, voices detuned against each other or cycles that do not repeat alike cannot be laid out
    // cycle by cycle: such a sample plays Tonos as Textura. tonesGrid is the share of what Tonos played
    // that fell on the harmonics it should have, the worse of 7 and 12 semitones up (1: not tried).
    // Mecanismo "Del sample" adds the sample's own attack, high-passed, in step with the note: the same
    // signal twice, so a filter that shifted its phase would hollow the sum under its cutoff (about
    // -2.6 dB around 500 Hz with a 1 kHz high-pass). The first seconds are filtered here forwards and
    // backwards, with no shift at all (4th order, 1 kHz).
    juce::AudioBuffer<float> attackHigh;

    // What the file name says the sample is, for Mecanismo to suggest (Mechanism::nameHint): a
    // Mechanism::Type, or -1; and the word that said it.
    int mechanismHint = -1;
    juce::String mechanismHintWord;

    bool tonesHold = true;
    float tonesGrid = 1.0f;

    // Detected model sampled every modelHop samples (floored at -60 dB) for fast lookup.
    static constexpr int modelHop = 16;
    std::vector<float> modelTable;

    float envAt (double pos) const noexcept;
    float steadyAt (double pos) const noexcept;
    // the measured level engines B, C and D hold their gain with
    float levelAt (double pos) const noexcept { return modern ? steadyAt (pos) : envAt (pos); }
    float modelAt (double pos) const noexcept { return detected.heldLevel ((pos - onset) / sampleRate); }

    float modelFast (double pos) const noexcept
    {
        const double f = pos > 0.0 ? pos / modelHop : 0.0;
        const auto i = (size_t) f;
        if (i + 1 >= modelTable.size())
            return std::max (1.0e-3f, modelAt (pos));
        const float frac = (float) (f - (double) i);
        return modelTable[i] + frac * (modelTable[i + 1] - modelTable[i]);
    }

    // Where a note starts for a value of "Inicio" (fraction of the file): always on a whole
    // sample, and exactly on the detected onset when it is that close to it.
    double startPosition (double fraction) const noexcept
    {
        const double pos = std::round (juce::jlimit (0.0, 0.99, fraction) * length);
        return std::abs (pos - onset) <= 1.0 ? onset : pos;
    }

    // Root key used when "Snap a C" moves the sample to the nearest C.
    int nearestC() const noexcept;
    int rootKey() const noexcept { return pitched ? juce::roundToInt (rootMidi) : 60; }

    // A sample with no note found: the note its file name gives ("Kick_F", "Piano_C4": its pitch class, 0 = C), or -1.
    // Only a hint, used by Snap a C for samples loaded from 0.9.6 on (CP9, approved 23-11).
    int nameRoot = -1;

    // Posición of engines E and F: a fraction of the part that sounds, from the onset to the
    // usable end, so that the silence a file is padded with is never where they read.
    double soundingPosition (double fraction) const noexcept
    {
        const double end = std::max (onset + 1.0, usableEnd);
        return onset + juce::jlimit (0.0, 1.0, fraction) * (end - onset);
    }

    // Where engines E and F read for a Posicion: that point, or, when it is silent (40 dB under the loudest: a
    // gap in a loop or a stem), the next point that sounds (the one before, when nothing after it does). At
    // 30 % a kick loop read its pause, and engine E was silent on 600 of the library's samples.
    double readingPosition (double fraction) const noexcept
    {
        const double pos = soundingPosition (fraction);
        if (env.empty() || envHop <= 0 || envAt (pos) >= 0.01f)
            return pos;
        const size_t at = std::min (env.size() - 1, (size_t) std::max (0.0, pos / envHop));
        for (size_t i = at; i < env.size(); ++i)
            if (env[i] >= 0.01f)
                return std::min ((double) i * envHop, std::max (onset, usableEnd));
        for (size_t i = at; i-- > 0;)
            if (env[i] >= 0.01f)
                return std::max (onset, (double) i * envHop);
        return pos;
    }
};

namespace SampleAnalysis
{
// The pitch class a file name gives as a note (the last word that is one: C, F#, Bb, Gs, with an octave or m/maj
// after it or not), or -1.
int noteClassFromName (const juce::String& name);

// A loop's Release from how its own hits die away (on by default since 23-11); off for A/B renders.
void setLoopReleaseFromHits (bool on) noexcept;
// The sustain sources of B and D narrowed where they are more side than middle (on since 23-11); off for A/B.
void setSustainNoAntiphase (bool on) noexcept;

// Reads an audio file (max 2 channels, max 2 minutes). Returns false on failure.
// Samples that are not numbers (NaN, infinite), as silence.
void onlyNumbers (juce::AudioBuffer<float>& audio) noexcept;
// A sample rate the plug-in can work with. A damaged file can say anything (27-12-2026: at 100 Hz the analysis closed the host,
// at 1 Hz it hung): out of here it is not opened.
inline bool isUsableRate (double rate) noexcept { return rate >= 1000.0 && rate <= 1.0e6; }
// cut (may be null): whether the file is longer than what is loaded (2 minutes).
bool loadFile (const juce::File& file, juce::AudioBuffer<float>& out, double& sampleRate, bool* cut = nullptr,
               double fromSeconds = 0.0, double toSeconds = 0.0);      // only that part of the file, if to > from
// A reader for a file, by its name and, if that fails, by its content: a FLAC saved as .wav (14-12-2026, Kick_04.wav
// of the library) did not load, because the format was chosen only by the extension.
std::unique_ptr<juce::AudioFormatReader> openReader (juce::AudioFormatManager& formats, const juce::File& file);

// Only the loop detection of analyse (the same, with a plain envelope): for measuring it over a library.
SampleData::LoopInfo analyseLoop (const juce::AudioBuffer<float>& source, double sr, const juce::String& name);

// The files loadFile can read on this computer, from the formats it has (WAV, AIFF, FLAC, Ogg and MP3
// everywhere; M4A, CAF and the rest of Core Audio's on macOS): "*.wav;*.aif;..." and one file.
juce::String audioWildcard();
bool isAudioFile (const juce::File& file);
// A file named by a drag that arrives as text: a path, or a file:// URL (one per line; the first audio file).
juce::File audioFileFromText (const juce::String& text);

// 14-12-2026: a flag that stops the analysis running on this thread between its stages (nullptr: never). analyse
// then returns nullptr. For the background analysis for all engines, so that a plugin removed meanwhile does not
// wait for it to finish; unset, the analysis is the same as ever.
inline thread_local const std::atomic<bool>* cancelFlag = nullptr;
// 27-12-2026 (ANA-05): asked inside the long stages too. What they leave half made is thrown away: analyse asks again after them.
inline bool askedToStop() noexcept { return cancelFlag != nullptr && cancelFlag->load (std::memory_order_relaxed); }

// A turn to analyse, shared by every instance in the process (14-12-2026). Live opening a set with 16 instances ran 16
// analyses at once on 16 cores, and Live's own audio threads were held back: Reanima's log counted 328 blocks late in
// 5 s while the set opened (the instances' own work stayed under 0.4 ms of the 1.33 a block has: ReanimaAudit
// cargavarias). Loading a sample (urgent) takes one of `limit` turns (half the machine's threads, 2 to 8); the analysis for all engines in the background
// leaves one turn free for loads and waits while any load waits. `giveUp` is asked every 20 ms while waiting: an
// instance removed, or a sample no longer wanted, leaves the queue at once (granted() is then false).
class Turn
{
public:
    Turn (bool urgent, const std::function<bool()>& giveUp);
    ~Turn();
    bool granted() const noexcept { return held; }
    static int limit() noexcept;
    static int running() noexcept;      // for tests: how many analyses hold a turn now
    static void setLimitForTest (int n) noexcept;   // for tests: 0 = as many as the machine's threads
private:
    bool held = false;
    Turn (const Turn&) = delete;
    Turn& operator= (const Turn&) = delete;
};

// Engine A only needs the landmarks and the beds, a fraction of the work. The models of the
// other engines are left out when `forAllEngines` is false.
std::shared_ptr<SampleData> analyse (const juce::AudioBuffer<float>& source, double sampleRate,
                                     const juce::String& name, bool reverse, bool forAllEngines = true, bool beds = true,
                                     bool modern = true, bool growing = true);

juce::String midiNoteName (float midi);   // Ableton naming: 60 = C3

// The note of a sound (MIDI, fractional) as analyse finds it (YIN along the note, the pitch that sounds longest and
// loudest), on a mono signal, without the rest of the analysis: for the sample browser's catalogue. -1 when no pitch
// holds (a sweep, a noise, a drum); `sure`: the share of the readings that agree (0..1).
float quickNote (const float* mono, int numSamples, double sampleRate, float& sure);

// One YIN reading of a window (the tuner of SALIDA, 21-12-2026): {frequency, aperiodicity}. Aperiodicity near 0 is
// a clear pitch; above ~0.2 there is none to trust (noise, a chord, silence).
std::pair<float, float> pitchOf (const float* x, int window, double sampleRate);
}
