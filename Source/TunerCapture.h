#pragma once

#include <array>
#include <atomic>
#include <algorithm>
#include <cmath>

// The tuner of SALIDA (21-12-2026, the user): what leaves the plugin (after MASTER), mono and taken down to about
// 12 kHz, kept in a ring the editor reads to find the pitch. The audio thread only adds and writes (a few operations
// a sample); the pitch is found on the message thread. While no tuner is on screen it writes nothing.
class TunerCapture
{
public:
    static constexpr int size = 8192;               // ~0.7 s at 12 kHz: the longest window read is 2048

    void prepare (double sampleRate) noexcept
    {
        step = std::max (1, (int) std::lround (sampleRate / 12000.0));
        rate.store (sampleRate / step, std::memory_order_relaxed);
        sum = 0.0f;
        count = 0;
    }

    void setWanted (bool on) noexcept { wanted.store (on, std::memory_order_relaxed); }

    // Audio thread.
    void push (const float* left, const float* right, int n) noexcept
    {
        if (! wanted.load (std::memory_order_relaxed))
            return;
        int w = writeIndex.load (std::memory_order_relaxed);
        for (int i = 0; i < n; ++i)
        {
            sum += right != nullptr ? 0.5f * (left[i] + right[i]) : left[i];
            if (++count < step)
                continue;
            ring[(size_t) (w & (size - 1))].store (sum / (float) step, std::memory_order_relaxed);
            ++w;
            sum = 0.0f;
            count = 0;
        }
        writeIndex.store (w, std::memory_order_release);
    }

    // Message thread: the last `n` samples (n <= size), oldest first. The rate they are at.
    double read (float* dest, int n) const noexcept
    {
        const int w = writeIndex.load (std::memory_order_acquire);
        for (int i = 0; i < n; ++i)
            dest[i] = ring[(size_t) ((w - n + i) & (size - 1))].load (std::memory_order_relaxed);
        return rate.load (std::memory_order_relaxed);
    }

private:
    std::array<std::atomic<float>, size> ring {};
    std::atomic<int> writeIndex { 0 };
    std::atomic<double> rate { 12000.0 };
    std::atomic<bool> wanted { false };
    int step = 4, count = 0;
    float sum = 0.0f;
};
