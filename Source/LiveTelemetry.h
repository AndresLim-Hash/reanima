#pragma once

#include <atomic>
#include <array>
#include <cstdint>
#include <cstring>
#include <type_traits>
#include "Params.h"

// What the modulation of the newest note is doing now, for the live drawings (LFOs, envelopes, MIDI expression,
// the matrix): the audio thread writes it once per block, the message thread reads it every frame.
// A sequence lock over relaxed atomic words: no lock, no allocation, nothing drawn on the audio thread. The reader
// never waits; when it meets a write under way it tries again, and after a few tries keeps what it had.
struct LiveTelemetry
{
    struct Frame
    {
        double stampMs = 0.0;           // Time::getMillisecondCounterHiRes() when written (the UI goes on from there)
        std::int32_t voice = 0;         // 1: a note sounds and these are its values; 0: none sounds
        std::uint32_t noteOrder = 0;    // which note (a new one starts the trails again)
        std::int32_t released = 0;      // its key is up
        float noteSeconds = 0.0f;       // since the note started
        float releaseSeconds = 0.0f;    // since its key went up

        // The LFOs: phase 0-1, output -1..1 (after Suavidad) and cycles per second now (with its rate modulation).
        // With no note: the free phase new notes take when Retrig is off, and its rate.
        std::array<float, P::numLfos> lfoPhase {}, lfoValue {}, lfoRate {};

        std::int32_t e2Stage = 0;       // 0 attack, 1 decay and sustain, 3 release
        float e2Level = 0.0f;
        float ampLevel = 0.0f;          // the amplitude envelope (ADSR) 0-1
        float pitchEnv = 0.0f;          // semitones the pitch envelope adds now

        // MIDI expression: bend (semitones it moves the note), mod wheel 0-1, pressing 0-1 (aftertouch, breath, MPE
        // pressure through Aftertouch), vibrato now and its depth (semitones), its phase 0-1.
        float bend = 0.0f, modWheel = 0.0f, pressing = 0.0f, vibrato = 0.0f, vibratoDepth = 0.0f, vibratoPhase = 0.0f;

        // Each matrix row: its source times its amount now (what it adds to its destination, -1..1 of full range).
        std::array<float, P::numSlots> slot {};

        // Every note sounding (up to maxNotes, the newest first) for the drawings of the envelopes, one dot each
        // (01-12-2026): before, only the newest one's, and in a chord the dot jumped from note to note.
        struct Note
        {
            std::int32_t key = 60;
            std::uint32_t order = 0;
            std::int32_t released = 0;
            float noteSeconds = 0.0f, releaseSeconds = 0.0f;
            float releasedAt = 0.0f;        // the note's time when its key went up
            std::int32_t e2Stage = 0;
            float e2Level = 0.0f, e2From = 0.0f;    // ENV 2 now, and where its release started
            float ampLevel = 0.0f, ampFrom = 0.0f;  // the amplitude envelope now, and where its release started
            // The note it sounds (13-12-2026, the waveform's SONIDO and GRADO): the sample's own note moved as the voice
            // moves it (key, Snap a C, Transponer, Fino; not bend, vibrato or modulation), in MIDI. `sure` 0: the sample
            // has no note found (drums, noise, a chord), the value is then the key moved by Transponer.
            float sounding = 60.0f;
            std::int32_t sure = 0;
        };
        static constexpr int maxNotes = 8;
        std::int32_t notes = 0;
        std::array<Note, maxNotes> note {};
    };

    static_assert (std::is_trivially_copyable_v<Frame>);
    static constexpr int words = (int) ((sizeof (Frame) + 3) / 4);

    // Audio thread only (one writer).
    void write (const Frame& f) noexcept
    {
        std::array<std::uint32_t, (size_t) words> raw {};
        std::memcpy (raw.data(), &f, sizeof (Frame));
        const auto s = seq.load (std::memory_order_relaxed);
        seq.store (s + 1, std::memory_order_relaxed);           // odd: a write under way
        std::atomic_thread_fence (std::memory_order_release);
        for (int i = 0; i < words; ++i)
            data[(size_t) i].store (raw[(size_t) i], std::memory_order_relaxed);
        seq.store (s + 2, std::memory_order_release);
    }

    // Any thread. False (and `f` untouched) when no whole frame could be read.
    bool read (Frame& f) const noexcept
    {
        for (int attempt = 0; attempt < 8; ++attempt)
        {
            const auto before = seq.load (std::memory_order_acquire);
            if ((before & 1u) != 0)
                continue;
            std::array<std::uint32_t, (size_t) words> raw {};
            for (int i = 0; i < words; ++i)
                raw[(size_t) i] = data[(size_t) i].load (std::memory_order_relaxed);
            std::atomic_thread_fence (std::memory_order_acquire);
            if (seq.load (std::memory_order_relaxed) != before)
                continue;
            if (before == 0)
                return false;       // nothing written yet
            std::memcpy (&f, raw.data(), sizeof (Frame));
            return true;
        }
        return false;
    }

    // How many frames were written (for the tests).
    std::uint32_t written() const noexcept { return seq.load (std::memory_order_acquire) / 2; }

private:
    std::atomic<std::uint32_t> seq { 0 };
    std::array<std::atomic<std::uint32_t>, (size_t) words> data {};
};
