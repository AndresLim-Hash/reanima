#include "PatternPresets.h"
#include <memory>
#include <cmath>

namespace PatternPresets
{
namespace
{
//==============================================================================
// STEP FX: a lane is its effect, its Ritmo, its steps (as many as given: that is its Longitud), and its Profundidad
// and Deslizar.
enum { R1, R2, R4, R8, R8T, R16, R16T, R32 };       // the lane's Ritmo, in StepFx::rateName's order

struct LaneSpec
{
    int target, rate;
    std::vector<float> v;
    float glide = 0.0f, depth = 1.0f;
};

// 17-12-2026: built on the heap. makeStepFx holds 250 of these at once (one per add); by value each kept ~1.9 KB of the
// stack (and its copy as add's argument another): close to 1 MB in all, the whole stack of the thread that opens the
// editor. A pointer keeps 8 bytes per preset; the patterns are the same.
std::unique_ptr<StepFx::Pattern> fx (std::initializer_list<LaneSpec> lanes)
{
    auto owned = std::make_unique<StepFx::Pattern>();
    auto& p = *owned;
    int k = 0;
    for (const auto& s : lanes)
    {
        auto& l = p.lane[(size_t) k++];
        l.target = s.target;
        l.rate = s.rate;
        l.length = juce::jlimit (1, StepFx::maxSteps, (int) s.v.size());
        // as saved with the project (3 decimals): the preset is found again in what was saved
        const auto saved = [] (float x) { return juce::String (juce::jlimit (0.0f, 1.0f, x), 3).getFloatValue(); };
        l.depth = saved (s.depth);
        l.glide = saved (s.glide);
        for (int i = 0; i < StepFx::maxSteps; ++i)
            l.value[(size_t) i] = saved (s.v[(size_t) (i % l.length)]);
    }
    for (; k < StepFx::numLanes; ++k)
    {
        auto& l = p.lane[(size_t) k];
        l = StepFx::Lane();
        l.target = StepFx::Off;
        p.neutralise (k);
    }
    return owned;
}

// x: open, .: closed, o: a third, -: two thirds (Volumen); for the sends, x: full, o: a third, -: two thirds.
std::vector<float> gate (const char* s)
{
    std::vector<float> v;
    for (; *s != 0; ++s)
        if (*s != ' ')
            v.push_back (*s == 'x' ? 1.0f : *s == 'o' ? 0.35f : *s == '-' ? 0.65f : 0.0f);
    return v;
}

float cut (float hz) { return std::log (hz / 20.0f) / std::log (1000.0f); }         // a filter step at hz
float st (int semitones) { return 0.5f + (float) semitones / 24.0f; }               // a Tono step
float pan (float p) { return 0.5f + 0.5f * p; }                                      // -1 left .. 1 right

std::vector<float> cuts (std::initializer_list<float> hz)
{
    std::vector<float> v;
    for (const float f : hz)
        v.push_back (cut (f));
    return v;
}
std::vector<float> semis (std::initializer_list<int> s)
{
    std::vector<float> v;
    for (const int x : s)
        v.push_back (st (x));
    return v;
}
std::vector<float> pans (std::initializer_list<float> s)
{
    std::vector<float> v;
    for (const float x : s)
        v.push_back (pan (x));
    return v;
}
std::vector<float> ramp (int n, float from, float to)
{
    std::vector<float> v;
    for (int i = 0; i < n; ++i)
        v.push_back (from + (to - from) * (float) i / (float) juce::jmax (1, n - 1));
    return v;
}
std::vector<float> wave (int n, float centre, float amount, float turns = 1.0f)
{
    std::vector<float> v;
    for (int i = 0; i < n; ++i)
        v.push_back (centre + amount * std::sin (2.0f * 3.14159265f * turns * (float) i / (float) n));
    return v;
}

// 07-12-2026, the new effects: a Peine step at a note (Hz), an Anillo step at its sine's Hz, a Bitcrusher step at its
// bits, a Downsampler step dividing the rate by f
std::vector<float> combs (std::initializer_list<float> hz)
{
    std::vector<float> v;
    for (const float f : hz)
        v.push_back (f <= 0.0f ? 0.0f : std::log (f / 40.0f) / std::log (100.0f));
    return v;
}
std::vector<float> rings (std::initializer_list<float> hz)
{
    std::vector<float> v;
    for (const float f : hz)
        v.push_back (f <= 0.0f ? 0.0f : std::log (f / 30.0f) / std::log (100.0f));
    return v;
}
std::vector<float> bits (std::initializer_list<float> b)
{
    std::vector<float> v;
    for (const float x : b)
        v.push_back (x <= 0.0f ? 0.0f : (16.0f - x) / 14.0f);
    return v;
}
std::vector<float> downs (std::initializer_list<float> f)
{
    std::vector<float> v;
    for (const float x : f)
        v.push_back (x <= 1.0f ? 0.0f : std::log (x) / std::log (60.0f));
    return v;
}
// a filter lane that is open (neutral) where the step is 0 Hz: Paso banda, Muesca and Pico rest at the top
std::vector<float> bands (std::initializer_list<float> hz)
{
    std::vector<float> v;
    for (const float f : hz)
        v.push_back (f <= 0.0f ? 1.0f : cut (f));
    return v;
}
// x: on (amount 1), -: two thirds, o: a third, .: off, for Chorus, Flanger, Excitador and the like
std::vector<float> amount (const char* s) { return gate (s); }

using namespace StepFx;

std::vector<FxPreset> makeStepFx()
{
    std::vector<FxPreset> list;
    list.reserve (260);
    const auto add = [&list] (const char* cat, const char* name, const char* why, std::unique_ptr<StepFx::Pattern> p)
    {
        list.push_back ({ juce::String::fromUTF8 (name), juce::String::fromUTF8 (cat), *p, juce::String::fromUTF8 (why) });
    };

   #include "PatternPresetsFx.inc"
   #include "PatternPresetsFx2.inc"
    return list;
}

//==============================================================================
// ARP · SEQ: each lane is as long as its values (16 at most); lanes not given stay at their default.
struct ArpBuilder
{
    ArpPreset p;

    ArpBuilder (const char* category, const char* name)
    {
        p.name = juce::String::fromUTF8 (name);
        p.category = juce::String::fromUTF8 (category);
    }
    ArpBuilder& lane (int l, const std::vector<float>& v)
    {
        const int n = juce::jlimit (1, StepSeq::maxSteps, (int) v.size());
        const auto r = StepSeq::laneRange (l);
        p.pattern.length[(size_t) l] = n;
        for (int k = 0; k < StepSeq::maxSteps; ++k)
            p.pattern.value[(size_t) l][(size_t) k] = juce::jlimit (r.lo, r.hi, v[(size_t) (k % n)]);
        return *this;
    }
    // x: a step that plays, .: a rest
    ArpBuilder& on (const char* s)
    {
        std::vector<float> v;
        for (; *s != 0; ++s)
            if (*s != ' ')
                v.push_back (*s == 'x' ? 1.0f : 0.0f);
        return lane (StepSeq::On, v);
    }
    static std::vector<float> f (std::initializer_list<int> x) { std::vector<float> v; for (const int i : x) v.push_back ((float) i); return v; }
    ArpBuilder& notes (std::initializer_list<int> x)   { return lane (StepSeq::Note, f (x)); }
    ArpBuilder& oct (std::initializer_list<int> x)     { return lane (StepSeq::Octave, f (x)); }
    ArpBuilder& vel (std::initializer_list<int> x)     { return lane (StepSeq::Velocity, f (x)); }
    ArpBuilder& rat (std::initializer_list<int> x)     { return lane (StepSeq::Ratchet, f (x)); }
    ArpBuilder& gates (std::vector<float> x)           { return lane (StepSeq::Gate, x); }
    ArpBuilder& chance (std::vector<float> x)          { return lane (StepSeq::Chance, x); }
    // Arp with its Estilo, Ritmo and Octavas; Seq with its Dirección and Ritmo
    ArpBuilder& arp (int style, int rate, int octaves) { p.mode = 0; p.style = style; p.rate = rate; p.octaves = octaves; return *this; }
    ArpBuilder& seq (int direction, int rate)          { p.mode = 1; p.direction = direction; p.rate = rate; return *this; }
    ArpBuilder& swing (float s)                        { p.swing = s; return *this; }
    ArpBuilder& gate (float g)                         { p.gate = g; return *this; }
    ArpBuilder& why (const char* text)                 { p.why = juce::String::fromUTF8 (text); return *this; }
    ArpBuilder& group (const char* g)                  { p.group = juce::String::fromUTF8 (g); return *this; }
};

// Estilo, Dirección and Ritmo in the order of their parameters' choices
enum { Up, Down, UpDown, DownUp, AsPlayed, RandomOrder, Chord };
enum { Forward, Backward, Pendulum, RandomDir };
enum { A1, A2, A4d, A4, A4T, A8d, A8, A8T, A16d, A16, A16T, A32 };

std::vector<ArpPreset> makeArp()
{
    std::vector<ArpPreset> list;
    const auto add = [&list] (ArpBuilder& b) { list.push_back (b.p); };

   #include "PatternPresetsArp.inc"
   #include "PatternPresetsGeneros.inc"     // 17-12-2026: 144 by genre, after the 200 (their places stay)
    return list;
}
}

const std::vector<FxPreset>& stepFx()
{
    static const auto list = makeStepFx();
    return list;
}

const std::vector<ArpPreset>& arp()
{
    static const auto list = makeArp();
    return list;
}

int findStepFx (const juce::String& name)
{
    const auto& list = stepFx();
    for (size_t i = 0; i < list.size(); ++i)
        if (list[i].name == name)
            return (int) i;
    return -1;
}

int findArp (const juce::String& name)
{
    const auto& list = arp();
    for (size_t i = 0; i < list.size(); ++i)
        if (list[i].name == name)
            return (int) i;
    return -1;
}
}
