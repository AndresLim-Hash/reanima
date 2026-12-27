#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <vector>

// The lowest and highest of a sample (its two channels together) between two places, for its drawing: with the extremes of each 256
// samples kept, a view of a long file does not go through all of it at each step of the wheel (UI-18, 27-12-2026). The same numbers.
class WavePeaks
{
public:
    void clear() { blocks.clear(); }

    std::pair<float, float> between (const juce::AudioBuffer<float>& audio, int length, int from, int to)
    {
        const float* l = audio.getReadPointer (0);
        const float* r = audio.getReadPointer (std::min (1, audio.getNumChannels() - 1));
        const auto scan = [l, r] (int a, int b)
        {
            std::pair<float, float> p { 0.0f, 0.0f };
            for (int i = a; i < b; ++i)
            {
                const float v = 0.5f * (l[i] + r[i]);
                p.first = std::min (p.first, v);
                p.second = std::max (p.second, v);
            }
            return p;
        };
        if (to - from < 2 * size)
            return scan (from, to);
        if (blocks.empty())
            for (int at = 0; at < length; at += size)
                blocks.push_back (scan (at, std::min (length, at + size)));
        const int first = (from + size - 1) / size, last = to / size;       // the whole ones inside
        auto p = scan (from, first * size);
        const auto join = [&p] (std::pair<float, float> q) { p = { std::min (p.first, q.first), std::max (p.second, q.second) }; };
        for (int k = first; k < last; ++k)
            join (blocks[(size_t) k]);
        join (scan (last * size, to));
        return p;
    }

private:
    static constexpr int size = 256;
    std::vector<std::pair<float, float>> blocks;
};
