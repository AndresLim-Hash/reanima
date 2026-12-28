#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <cstring>
#include <type_traits>

// A value written by the message thread and read by the audio thread without waiting (a seqlock: the reader retries a copy caught
// half-written, and keeps its last one if it keeps failing). The value goes through atomic words, so that not even the copy thrown
// away is a data race (FX-26, 28-12-2026: with a plain copy between fences it still was one for C++ and for ThreadSanitizer).
template <typename T>
class SeqLocked
{
    static_assert (std::is_trivially_copyable_v<T>);

public:
    SeqLocked() noexcept { store (T()); }
    void write (const T& value) noexcept
    {
        version.fetch_add (1, std::memory_order_relaxed);       // odd: being written
        std::atomic_thread_fence (std::memory_order_release);
        store (value);
        version.fetch_add (1, std::memory_order_release);
    }
    bool read (T& out) const noexcept
    {
        for (int attempt = 0; attempt < 4; ++attempt)
        {
            const unsigned before = version.load (std::memory_order_acquire);
            if (before & 1u)
                continue;
            std::array<Word, words> copy;
            for (std::size_t i = 0; i < words; ++i)
                copy[i] = data[i].load (std::memory_order_relaxed);
            std::atomic_thread_fence (std::memory_order_acquire);
            if (version.load (std::memory_order_relaxed) == before)
            {
                std::memcpy (&out, copy.data(), sizeof (T));
                return true;
            }
        }
        return false;
    }

private:
    using Word = std::uint64_t;
    static_assert (std::atomic<Word>::is_always_lock_free);
    static constexpr std::size_t words = (sizeof (T) + sizeof (Word) - 1) / sizeof (Word);
    void store (const T& value) noexcept
    {
        std::array<Word, words> copy {};
        std::memcpy (copy.data(), &value, sizeof (T));
        for (std::size_t i = 0; i < words; ++i)
            data[i].store (copy[i], std::memory_order_relaxed);
    }
    std::atomic<unsigned> version { 0 };
    std::array<std::atomic<Word>, words> data {};
};
