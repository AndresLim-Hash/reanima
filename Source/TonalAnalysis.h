#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <array>
#include <vector>

// What can be told of the pitch of a sound (01-12-2026), for the sample browser: kept apart, because they are
// different things and a sound has only some of them:
//  - its note (the fundamental of a sound that plays one pitch: a one-shot, a bass hit, a held note);
//  - its chord (several notes at once that stay: a chord stab, a held pad);
//  - its key (the tonal centre of material that moves through several notes: a phrase, a progression, a loop);
//  - or none of these: percussion, noise, an effect, or too little to tell.
// Each comes with how sure it is, in three levels measured against the files whose name says it.
//
// How (off the audio thread):
//  1. A short-time spectrum of the first 20 s (8192 points, hop 1/4), split into its harmonic and percussive parts by median filters
//     along time and along frequency (Fitzgerald 2010): drums, clicks and noise no longer fill the chroma.
//  2. The peaks of the harmonic part, tuned (the whole file's deviation from 440 Hz measured first), on a semitone
//     spectrum.
//  3. In each frame the notes sounding, one at a time: the one whose harmonics add up to most (harmonic summation,
//     Klapuri 2006), then its harmonics taken away, and again. So a note's fifth and octave partials do not count as
//     notes of their own, and a chord's notes do.
//  4. Over the file: how much of it is pitched, how many notes sound at once, whether they change (a progression or
//     a melody) or stay (a note, a chord), and the weight of each pitch class.
//  5. The key from those notes (not from the raw spectrum), against three sets of key profiles (Temperley 1999,
//     Krumhansl-Kessler 1982, and Faraldo's EDMA 2016, from electronic dance music), their correlations averaged.
namespace Tonal
{
enum class What { Unknown, NotTonal, Note, Chord, Key, Ambiguous };
enum class Level { None, Low, Medium, High };

struct Features
{
    float seconds = 0.0f;               // analysed
    float soundSeconds = 0.0f;          // sounding (over -60 dB of its loudest)
    float percussiveShare = 0.0f;       // energy in the percussive part, 0..1
    float pitchedShare = 0.0f;          // of the harmonic part's energy, how much the notes found explain, 0..1
    float voicedFrames = 0.0f;          // share of the sounding frames with a clear note, 0..1
    float meanPolyphony = 0.0f;         // notes at once, in the voiced frames
    float chordFrames = 0.0f;           // share of the voiced frames with 3 or more notes
    float tuningCents = 0.0f;
    std::array<float, 12> pcs {};       // weight of each pitch class (notes, by length and loudness), sum 1
    std::array<float, 12> bass {};      // the lowest note of each frame, sum 1
    std::array<float, 88> notes {};     // by MIDI note 21..108, sum 1
    int segments = 0;                   // parts of the time with notes (up to 8)
    std::array<std::array<float, 12>, 8> segmentPcs {};
    float change = 0.0f;                // how much the notes move from part to part, 0..1
    float topPcShare = 0.0f;            // the strongest pitch class's weight
    float topNoteShare = 0.0f;          // the strongest note's (with its octave) weight
    float yinMidi = -1.0f, yinSure = 0.0f;      // the note by its period (SampleAnalysis::quickNote)
};

struct Result
{
    What what = What::Unknown;
    Level level = Level::None;
    float score = 0.0f;                 // the measure the level comes from (0..1)
    float noteMidi = -1.0f;             // What::Note (with octave)
    int chordRoot = -1, chordKind = 0;  // What::Chord (KeyDetect::chordKinds)
    int keyRoot = -1; bool keyMinor = false;    // What::Key (What::Ambiguous: the strongest pitch class, -1 none)
    int keyRoot2 = -1; bool keyMinor2 = false;  // the runner-up key
    float keyFit = 0.0f, keyMargin = 0.0f;
    const char* why = "";               // in a few words (Unknown, NotTonal, Ambiguous), for the browser and the tests
    // The predominant note (the pitch class with most presence, 40 % of the notes' weight or more) of material that
    // is not one note: not its key (in the library it is the key's tonic only half the time, but a note of the key
    // 93 % of the time). -1: none stands out.
    int predominant = -1;
    // 13-12-2026: the notes that sound (pitch classes with 8 % or more of the notes' weight; bit 0 = Do), and the one
    // most often lowest: for whatever has notes (a note, a chord, a key, ambiguous). 0 / -1: none.
    int notesMask = 0, bassPc = -1;
};

Features analyse (const juce::AudioBuffer<float>& audio, int numSamples, double rate);
// heardKey/heardMinor: KeyDetect::fromAudio's estimate of the same sound (-1: none), a second opinion on the key.
Result decide (const Features& f, int heardKey, bool heardMinor);
// "Lam7": noteNames are the 12 names to use ("Do", "Do#"...).
juce::String chordName (int root, int kind, const char* const* noteNames);
const char* chordQuality (int kind);    // "mayor", "menor", "séptima de dominante"... ("" unknown)

// The 24 keys' fit to a pitch-class profile (the mean of the three profile sets' correlations), for the tests.
std::array<float, 24> keyFits (const std::array<float, 12>& pcs);
}
