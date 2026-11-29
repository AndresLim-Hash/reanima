#pragma once

#include <juce_core/juce_core.h>
#include <array>
#include <atomic>
#include <cmath>

// The calibration of the MIDI keyboard (29-11-2026): how the keyboard's own velocities and pressure become the ones
// Reanima plays. A keyboard sends what its keys and sensors give: some never reach 127, some give 127 too easily, some
// press hard to get any aftertouch. As in the calibrators of piano instruments (Arturia's Piano V asks for the softest
// and the hardest notes; Omnisphere's velocity curve has a slope, an offset and a control point): the range the
// keyboard really sends (found by playing it), a curve, and the range that comes out; for the pressure, the point where
// it starts, where it is full, and a curve. It belongs to the keyboard, not to a song: kept on this computer, the same
// for every project and instance, with named profiles for several keyboards.
namespace KeyboardCalibration
{
struct Settings
{
    bool on = true;
    int inMin = 1, inMax = 127;          // what the keyboard sends from its softest to its hardest
    float curve = 0.0f;                  // -1 soft (light playing louder) .. 0 straight .. +1 hard (more effort to get loud)
    int outMin = 1, outMax = 127;        // what Reanima plays from the softest to the hardest
    int atStart = 0, atFull = 127;       // pressure: where it starts to count, where it is full
    float atCurve = 0.0f;

    bool isNeutral() const noexcept
    {
        return ! on || (inMin <= 1 && inMax >= 127 && std::abs (curve) < 1.0e-3f && outMin <= 1 && outMax >= 127
                        && atStart <= 0 && atFull >= 127 && std::abs (atCurve) < 1.0e-3f);
    }

    juce::String toString() const
    {
        return juce::String (on ? 1 : 0) + "," + juce::String (inMin) + "," + juce::String (inMax) + "," + juce::String (curve, 3) + ","
             + juce::String (outMin) + "," + juce::String (outMax) + "," + juce::String (atStart) + "," + juce::String (atFull) + ","
             + juce::String (atCurve, 3);
    }

    static Settings fromString (const juce::String& text)
    {
        Settings s;
        const auto v = juce::StringArray::fromTokens (text, ",", "");
        if (v.size() < 9)
            return s;
        s.on = v[0].getIntValue() != 0;
        s.inMin = juce::jlimit (1, 126, v[1].getIntValue());
        s.inMax = juce::jlimit (s.inMin + 1, 127, v[2].getIntValue());
        s.curve = juce::jlimit (-1.0f, 1.0f, v[3].getFloatValue());
        s.outMin = juce::jlimit (1, 127, v[4].getIntValue());
        s.outMax = juce::jlimit (s.outMin, 127, v[5].getIntValue());
        s.atStart = juce::jlimit (0, 126, v[6].getIntValue());
        s.atFull = juce::jlimit (s.atStart + 1, 127, v[7].getIntValue());
        s.atCurve = juce::jlimit (-1.0f, 1.0f, v[8].getFloatValue());
        return s;
    }

    // The curve as an exponent: 0 -> 1 (straight), +1 -> 2.8 (hard), -1 -> 1/2.8 (soft).
    static float exponent (float c) noexcept { return std::pow (2.8f, juce::jlimit (-1.0f, 1.0f, c)); }

    int velocity (int v) const noexcept
    {
        if (! on)
            return v;
        const float t = juce::jlimit (0.0f, 1.0f, (float) (v - inMin) / (float) std::max (1, inMax - inMin));
        const float y = std::pow (t, exponent (curve));
        return juce::jlimit (1, 127, (int) std::lround ((float) outMin + (float) (outMax - outMin) * y));
    }

    int pressure (int a) const noexcept
    {
        if (! on)
            return a;
        if (a <= atStart)
            return 0;
        const float t = juce::jlimit (0.0f, 1.0f, (float) (a - atStart) / (float) std::max (1, atFull - atStart));
        return juce::jlimit (0, 127, (int) std::lround (127.0f * std::pow (t, exponent (atCurve))));
    }
};

// The two tables the audio thread reads (a value per MIDI value: nothing worked out while playing).
struct Maps
{
    std::array<std::atomic<std::uint8_t>, 128> velocity {}, pressure {};
    std::atomic<bool> neutral { true };

    Maps() { set (Settings()); }
    void set (const Settings& s) noexcept
    {
        for (int i = 0; i < 128; ++i)
        {
            velocity[(size_t) i].store ((std::uint8_t) (i == 0 ? 0 : s.velocity (i)), std::memory_order_relaxed);
            pressure[(size_t) i].store ((std::uint8_t) s.pressure (i), std::memory_order_relaxed);
        }
        neutral.store (s.isNeutral(), std::memory_order_release);
    }
};
} // namespace KeyboardCalibration
