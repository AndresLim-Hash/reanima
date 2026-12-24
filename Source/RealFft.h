#pragma once

#include <memory>
#include "submodules/pffft/pffft.h"

// The real inverse FFT of the noise of engine C (23-12-2026): pffft (Julien Pommier, BSD-like, the copy Bungee brings),
// four floats at a time on Intel and on Apple's chips. JUCE's own, without a library behind it, goes one by one.
// What it gives differs from JUCE's by rounding only (in a note, 76 dB under its own noise).
class RealFft
{
public:
    explicit RealFft (int size) : setup (pffft_new_setup (size, PFFFT_REAL)) { jassert (setup != nullptr); }
    ~RealFft() { if (setup != nullptr) pffft_destroy_setup (setup); }
    RealFft (const RealFft&) = delete;
    RealFft& operator= (const RealFft&) = delete;

    // bins: [0] DC, [1] Nyquist, then real and imaginary of each bin; out: size values, not scaled (size times the
    // signal). All three aligned to 16 bytes, of `size` floats. May run in several threads at once.
    void inverse (const float* bins, float* out, float* work) const noexcept
    {
        pffft_transform_ordered (setup, bins, out, work, PFFFT_BACKWARD);
    }

private:
    PFFFT_Setup* setup;
};
