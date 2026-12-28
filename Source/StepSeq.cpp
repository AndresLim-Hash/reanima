#include "StepSeq.h"
#include <algorithm>

namespace StepSeq
{
LaneRange laneRange (int lane) noexcept
{
    switch (lane)
    {
        case On:       return { 0.0f, 1.0f, 1.0f, true };
        case Note:     return { -7.0f, 14.0f, 0.0f, true };        // degrees of the key
        case Octave:   return { -2.0f, 2.0f, 0.0f, true };
        case Velocity: return { 1.0f, 127.0f, 100.0f, true };
        case Gate:     return { 0.05f, 2.0f, 0.5f, false };        // of the step (or of a repeat)
        case Chance:   return { 0.0f, 1.0f, 1.0f, false };
        case Ratchet:  return { 1.0f, 4.0f, 1.0f, true };
        default:       return { 0.0f, 1.0f, 0.0f, false };
    }
}

const char* laneName (int lane) noexcept
{
    static const char* names[] = { "PASO", "NOTA", "OCTAVA", "VELOCIDAD", "GATE", "PROBABILIDAD", "REPETIR" };
    return lane >= 0 && lane < numLanes ? names[lane] : "";
}

void Pattern::clear() noexcept
{
    for (int l = 0; l < numLanes; ++l)
    {
        value[(size_t) l].fill (laneRange (l).def);
        length[(size_t) l] = maxSteps;
    }
}

juce::String Pattern::toString() const
{
    juce::String s ("v1");
    for (int l = 0; l < numLanes; ++l)
    {
        s << ";" << length[(size_t) l] << ":";
        for (int k = 0; k < maxSteps; ++k)
            s << (k > 0 ? "," : "") << juce::String (value[(size_t) l][(size_t) k], laneRange (l).whole ? 0 : 3);
    }
    return s;
}

// Whether a text is one of toString's, whole (a file chosen by the user may be anything).
bool Pattern::isPattern (const juce::String& text)
{
    const auto parts = juce::StringArray::fromTokens (text, ";", "");
    bool whole = parts.size() == numLanes + 1 && parts[0] == "v1";
    for (int l = 0; l < numLanes && whole; ++l)
        whole = juce::StringArray::fromTokens (parts[l + 1].fromFirstOccurrenceOf (":", false, false), ",", "").size() == maxSteps;
    return whole;
}

Pattern Pattern::fromString (const juce::String& text)
{
    Pattern p;
    const auto parts = juce::StringArray::fromTokens (text, ";", "");
    if (parts.size() != numLanes + 1 || parts[0] != "v1")
        return p;
    for (int l = 0; l < numLanes; ++l)
    {
        const auto& part = parts[l + 1];
        const auto values = juce::StringArray::fromTokens (part.fromFirstOccurrenceOf (":", false, false), ",", "");
        if (values.size() != maxSteps)
            return Pattern();
        const auto r = laneRange (l);
        p.length[(size_t) l] = juce::jlimit (1, maxSteps, part.upToFirstOccurrenceOf (":", false, false).getIntValue());
        for (int k = 0; k < maxSteps; ++k)
        {
            float v = juce::jlimit (r.lo, r.hi, values[k].getFloatValue());
            p.value[(size_t) l][(size_t) k] = r.whole ? std::round (v) : v;
        }
    }
    return p;
}

bool stepSounds (const Pattern& p, int step, float density) noexcept
{
    const auto drawn = [&p] (int k) { return p.at (On, k) > 0.5f; };
    if (std::abs (density) < 0.005f)
        return drawn (step);
    // from the strongest of the bar to the weakest: the beats, the halves of the beats, the rest
    static constexpr int strength[maxSteps] = { 0, 8, 4, 12, 2, 10, 6, 14, 1, 9, 5, 13, 3, 11, 7, 15 };
    const int len = juce::jlimit (1, maxSteps, p.length[(size_t) On]);
    int active = 0;
    for (int k = 0; k < len; ++k)
        active += drawn (k) ? 1 : 0;
    const bool adding = density > 0.0f;
    if (drawn (step) == adding)
        return adding;          // drawn and adding: it stays; not drawn and taking away: it does not come
    const float amount = juce::jlimit (-1.0f, 1.0f, density);
    const int chosen = adding ? juce::roundToInt ((float) (len - active) * amount)
                              : std::max (1, juce::roundToInt ((float) active * (1.0f + amount)));
    int before = 0;             // those like it (not drawn, or drawn) that are stronger
    for (const int k : strength)
    {
        if (k == step)
            break;
        before += k < len && drawn (k) != adding ? 1 : 0;
    }
    return before < chosen;
}

// 29-11-2026: each lane draws a style of its own first, then its values in that style; Generar now and then gives a
// lane another length (lanes that drift against each other). The notes stay degrees of the key, as always.
void generate (Pattern& p, int lane, float density, juce::Random& rng)
{
    const auto pick = [&rng] (std::initializer_list<std::pair<float, float>> choices)     // (value, weight)
    {
        float total = 0.0f;
        for (const auto& c : choices)
            total += c.second;
        float x = rng.nextFloat() * total;
        for (const auto& c : choices)
            if ((x -= c.second) <= 0.0f)
                return c.first;
        return choices.begin()->first;
    };
    const float d = juce::jlimit (0.0f, 1.0f, density);
    for (int l = 0; l < numLanes; ++l)
    {
        if (lane >= 0 && l != lane)
            continue;
        auto& v = p.value[(size_t) l];
        // now and then (Generar only) a lane of its own length: polyrhythm
        if (lane < 0)
            p.length[(size_t) l] = l != On && rng.nextFloat() < 0.18f ? (int) pick ({ { 12.0f, 1 }, { 6.0f, 1 }, { 7.0f, 0.7f }, { 5.0f, 0.5f }, { 3.0f, 0.4f } })
                                                                         : maxSteps;
        switch (l)
        {
            case On:
            {
                const int style = (int) pick ({ { 0, 3 }, { 1, 2 }, { 2, 1.5f }, { 3, 1.5f }, { 4, 1 }, { 5, 1 } });
                if (style == 1)
                {
                    // Euclidean: n hits spread as evenly as can be over the 16 steps
                    const int hits = juce::jlimit (3, 13, (int) std::round (d * 16.0f * (0.7f + 0.5f * rng.nextFloat())));
                    const int shift = rng.nextInt (4);
                    for (int k = 0; k < maxSteps; ++k)
                        v[(size_t) ((k + shift) % maxSteps)] = (k * hits) % maxSteps < hits ? 1.0f : 0.0f;
                    v[0] = 1.0f;
                }
                else if (style == 2)
                {
                    // four on the floor, filled between by density
                    for (int k = 0; k < maxSteps; ++k)
                        v[(size_t) k] = k % 4 == 0 || rng.nextFloat() < d * 0.5f ? 1.0f : 0.0f;
                }
                else if (style == 3)
                {
                    // off-beats and syncopations, a few anticipations
                    for (int k = 0; k < maxSteps; ++k)
                        v[(size_t) k] = k == 0 || k % 4 == 2 || (k % 4 == 3 && rng.nextFloat() < d * 0.6f) || rng.nextFloat() < d * 0.25f ? 1.0f : 0.0f;
                }
                else if (style == 4)
                {
                    // a phrase of two halves: the first, and its answer a little different
                    for (int k = 0; k < 8; ++k)
                        v[(size_t) k] = k == 0 || rng.nextFloat() < d * (k % 2 == 0 ? 1.2f : 0.8f) ? 1.0f : 0.0f;
                    for (int k = 8; k < maxSteps; ++k)
                        v[(size_t) k] = rng.nextFloat() < 0.8f ? v[(size_t) (k - 8)] : 1.0f - v[(size_t) (k - 8)];
                }
                else if (style == 5)
                {
                    // dotted: every third step
                    for (int k = 0; k < maxSteps; ++k)
                        v[(size_t) k] = k % 3 == 0 || rng.nextFloat() < d * 0.2f ? 1.0f : 0.0f;
                }
                else
                {
                    // the beats more often than the steps between them; the first always
                    for (int k = 0; k < maxSteps; ++k)
                        v[(size_t) k] = k == 0 || rng.nextFloat() < juce::jlimit (0.0f, 1.0f, d * (k % 4 == 0 ? 1.4f : 0.9f)) ? 1.0f : 0.0f;
                }
                break;
            }
            case Note:
            {
                const int style = (int) pick ({ { 0, 3 }, { 1, 1.5f }, { 2, 1.5f }, { 3, 1.2f }, { 4, 1 }, { 5, 1 }, { 6, 1 } });
                int degree = 0;
                const int motif[4] = { 0, rng.nextInt (5), rng.nextInt (5) - 1, rng.nextInt (8) };
                const int stride = (int) pick ({ { 1, 2 }, { 2, 2 }, { 3, 1 } });
                for (int k = 0; k < maxSteps; ++k)
                {
                    switch (style)
                    {
                        case 1: degree = (k * stride) % 8; break;                                                      // runs up the scale
                        case 2: degree = 7 - (k % 8); break;                                                           // and down
                        case 3: { const int m = k % 8; degree = m < 4 ? m * 2 : (8 - m) * 2; break; }                  // a pendulum over the chord
                        case 4: degree = k % 2 == 0 ? 0 : (int) pick ({ { 2, 1 }, { 4, 1 }, { 7, 1 }, { 5, 0.5f } }); break;   // a pedal note
                        case 5: degree = motif[k % 4] + (k >= 8 ? (int) pick ({ { 0, 2 }, { 2, 1 }, { -1, 1 } }) : 0); break;  // a motif and its answer
                        case 6: degree = juce::jlimit (-5, 12, degree + (int) pick ({ { -2, 1 }, { -1, 2 }, { 1, 2 }, { 2, 1 }, { 0, 1 } })); break; // a random walk
                        default:
                            // a walk over the chord's degrees (0, 2, 4, 7), now and then a step between
                            degree = k == 0 ? 0 : (int) pick ({ { 0.0f, 3.0f }, { 2.0f, 2.5f }, { 4.0f, 2.5f }, { 7.0f, 1.5f }, { (float) degree + 1.0f, 1.0f },
                                                               { (float) degree - 1.0f, 1.0f }, { 5.0f, 0.7f }, { -3.0f, 0.7f } });
                            break;
                    }
                    v[(size_t) k] = (float) juce::jlimit (-7, 14, degree);
                }
                break;
            }
            case Octave:
            {
                const int style = (int) pick ({ { 0, 4 }, { 1, 1 }, { 2, 1 }, { 3, 1 } });
                for (int k = 0; k < maxSteps; ++k)
                    v[(size_t) k] = style == 1 ? (k % 2 == 1 ? 1.0f : 0.0f)                          // up on the off-steps
                                  : style == 2 ? (k >= 8 ? 1.0f : 0.0f)                              // the answer an octave up
                                  : style == 3 ? (k % 4 == 0 ? -1.0f : 0.0f)                         // a low note on each beat
                                               : pick ({ { 0.0f, 8.0f }, { 1.0f, 1.2f }, { -1.0f, 0.8f } });
                break;
            }
            case Velocity:
            {
                const int style = (int) pick ({ { 0, 3 }, { 1, 1 }, { 2, 1 }, { 3, 1 }, { 4, 1 } });
                for (int k = 0; k < maxSteps; ++k)
                {
                    int vel;
                    switch (style)
                    {
                        case 1:  vel = (k % 4 == 2 ? 115 : 70) + rng.nextInt (16); break;               // off-beat accents
                        case 2:  vel = 55 + k * 4 + rng.nextInt (10); break;                            // a crescendo
                        case 3:  vel = 60 + rng.nextInt (60); break;                                    // human, loose
                        case 4:  vel = (k % 3 == 0 ? 112 : 68) + rng.nextInt (14); break;               // accents in threes
                        default: vel = (k % 4 == 0 ? 105 : 70) + rng.nextInt (26); break;               // the beats louder
                    }
                    v[(size_t) k] = (float) juce::jlimit (1, 127, vel);
                }
                break;
            }
            case Gate:
            {
                const int style = (int) pick ({ { 0, 3 }, { 1, 1 }, { 2, 1 }, { 3, 1 } });
                for (int k = 0; k < maxSteps; ++k)
                    v[(size_t) k] = style == 1 ? pick ({ { 0.15f, 2 }, { 0.25f, 2 }, { 0.35f, 1 } })         // staccato
                                  : style == 2 ? pick ({ { 1.0f, 2 }, { 1.4f, 1 }, { 1.8f, 1 } })             // legato, tied
                                  : style == 3 ? (k % 2 == 0 ? 0.8f : 0.25f)                                  // long-short
                                               : pick ({ { 0.25f, 2.0f }, { 0.5f, 3.0f }, { 0.8f, 2.0f }, { 1.0f, 1.0f } });
                break;
            }
            case Chance:
            {
                const bool sure = rng.nextFloat() < 0.4f;
                for (int k = 0; k < maxSteps; ++k)
                    v[(size_t) k] = sure || k % 4 == 0 ? 1.0f : pick ({ { 1.0f, 7.0f }, { 0.75f, 1.5f }, { 0.5f, 1.0f }, { 0.25f, 0.5f } });
                break;
            }
            case Ratchet:
            {
                const int style = (int) pick ({ { 0, 3 }, { 1, 1 }, { 2, 1 } });
                for (int k = 0; k < maxSteps; ++k)
                    v[(size_t) k] = style == 1 ? (k >= 14 ? pick ({ { 2, 1 }, { 3, 1 }, { 4, 1 } }) : 1.0f)    // a roll at the end of the bar
                                  : style == 2 ? (k % 8 == 7 ? 2.0f : 1.0f)                                   // a flam before each half
                                               : pick ({ { 1.0f, 10.0f }, { 2.0f, 1.2f }, { 3.0f, 0.5f } });
                break;
            }
            default: break;
        }
    }
}

void SharedPattern::write (const Pattern& p) noexcept
{
    version.fetch_add (1, std::memory_order_acq_rel);       // odd: being written
    std::atomic_thread_fence (std::memory_order_release);
    data = p;
    std::atomic_thread_fence (std::memory_order_release);
    version.fetch_add (1, std::memory_order_acq_rel);
}

bool SharedPattern::read (Pattern& out) const noexcept
{
    for (int tries = 0; tries < 4; ++tries)
    {
        const unsigned before = version.load (std::memory_order_acquire);
        if (before & 1u)
            continue;
        Pattern copy = data;
        std::atomic_thread_fence (std::memory_order_acquire);
        if (version.load (std::memory_order_acquire) == before)
        {
            out = copy;
            return true;
        }
    }
    return false;
}

double rateBeats (int choice) noexcept
{
    static constexpr double beats[] = { 4.0, 2.0, 1.5, 1.0, 2.0 / 3.0, 0.75, 0.5, 1.0 / 3.0, 0.375, 0.25, 1.0 / 6.0, 0.125 };
    return beats[juce::jlimit (0, (int) std::size (beats) - 1, choice)];
}

namespace
{
std::atomic<int> liveMask { 0xAB5 };        // major until Live says
struct MaskScales
{
    std::array<Scale, 4096> byMask {};
    MaskScales()
    {
        for (int m = 0; m < 4096; ++m)
        {
            auto& s = byMask[(size_t) m];
            s.count = 0;
            for (int n = 0; n < 12; ++n)
                if (((m | 1) >> n) & 1)
                    s.steps[s.count++] = n;
        }
    }
};
const MaskScales& maskScales() { static const MaskScales m; return m; }
}

void setLiveScaleMask (int mask) noexcept { liveMask.store ((mask & 0xFFF) | 1, std::memory_order_relaxed); }
int liveScaleMask() noexcept { return liveMask.load (std::memory_order_relaxed); }

int maskOf (int scale) noexcept
{
    const auto& s = scaleOf (scale);
    int m = 0;
    for (int i = 0; i < s.count; ++i)
        m |= 1 << s.steps[i];
    return m;
}

int scaleForMask (int mask) noexcept
{
    mask = (mask & 0xFFF) | 1;
    for (int i = 0; i < numScales; ++i)
        if (maskOf (i) == mask)
            return i;
    setLiveScaleMask (mask);
    return ScaleLive;
}

int pinned (int scale) noexcept { return scale == ScaleLive ? ScaleOfMask + liveScaleMask() : scale; }

const Scale& scaleOf (int scale) noexcept
{
    if (scale >= ScaleOfMask)
        return maskScales().byMask[(size_t) ((scale - ScaleOfMask) & 0xFFF)];
    if (scale == ScaleLive)
        return maskScales().byMask[(size_t) liveScaleMask()];
    {
    static const Scale scales[numScales] = {
        { { 0, 2, 4, 5, 7, 9, 11 }, 7 },     // mayor (jónica)
        { { 0, 2, 3, 5, 7, 8, 10 }, 7 },     // menor natural (eólica)
        { { 0, 2, 3, 5, 7, 9, 10 }, 7 },     // dórica
        { { 0, 1, 3, 5, 7, 8, 10 }, 7 },     // frigia
        { { 0, 2, 4, 6, 7, 9, 11 }, 7 },     // lidia
        { { 0, 2, 4, 5, 7, 9, 10 }, 7 },     // mixolidia
        { { 0, 1, 3, 5, 6, 8, 10 }, 7 },     // locria
        { { 0, 2, 3, 5, 7, 8, 11 }, 7 },     // menor armónica
        { { 0, 2, 3, 5, 7, 9, 11 }, 7 },     // menor melódica (ascendente)
        { { 0, 2, 4, 7, 9 }, 5 },            // pentatónica mayor
        { { 0, 3, 5, 7, 10 }, 5 },           // pentatónica menor
        { { 0, 3, 5, 6, 7, 10 }, 6 },
        { { 0, 2, 3, 4, 7, 9 }, 6 },
        { { 0, 2, 4, 5, 7, 8, 11 }, 7 },
        { { 0, 1, 4, 5, 7, 8, 10 }, 7 },
        { { 0, 2, 4, 6, 7, 9, 10 }, 7 },
        { { 0, 1, 3, 4, 6, 8, 10 }, 7 },
        { { 0, 2, 4, 6, 8, 9, 11 }, 7 },
        { { 0, 2, 3, 6, 7, 9, 10 }, 7 },
        { { 0, 2, 3, 5, 6, 8, 10 }, 7 },
        { { 0, 2, 4, 5, 7, 8, 10 }, 7 },
        { { 0, 1, 4, 5, 7, 8, 11 }, 7 },
        { { 0, 2, 3, 6, 7, 8, 11 }, 7 },
        { { 0, 3, 4, 6, 7, 9, 10 }, 7 },
        { { 0, 1, 3, 5, 7, 8, 11 }, 7 },
        { { 0, 1, 3, 5, 7, 9, 11 }, 7 },
        { { 0, 1, 4, 6, 8, 10, 11 }, 7 },
        { { 0, 1, 4, 5, 6, 8, 11 }, 7 },
        { { 0, 2, 4, 5, 6, 8, 10 }, 7 },
        { { 0, 2, 4, 6, 8, 10 }, 6 },
        { { 0, 2, 3, 5, 6, 8, 9, 11 }, 8 },
        { { 0, 1, 3, 4, 6, 7, 9, 10 }, 8 },
        { { 0, 3, 4, 7, 8, 11 }, 6 },
        { { 0, 2, 4, 5, 7, 9, 10, 11 }, 8 },
        { { 0, 2, 4, 5, 7, 8, 9, 11 }, 8 },
        { { 0, 2, 3, 7, 8 }, 5 },
        { { 0, 1, 5, 7, 10 }, 5 },
        { { 0, 1, 5, 6, 10 }, 5 },
        { { 0, 2, 3, 7, 9 }, 5 },
        { { 0, 1, 3, 7, 8 }, 5 },
        { { 0, 2, 5, 7, 10 }, 5 },
        { { 0, 2, 4, 6, 9, 10 }, 6 },
        { { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11 }, 12 },
    };
    return scales[juce::jlimit (0, (int) numScales - 1, scale)];
    }
}

const char* scaleName (int scale) noexcept
{
    static const char* names[numScales] = { "mayor", "menor", "d\xc3\xb3rica", "frigia", "lidia", "mixolidia", "locria",
                                            "menor arm\xc3\xb3nica", "menor mel\xc3\xb3" "dica", "pentat\xc3\xb3nica mayor",
                                            "pentat\xc3\xb3nica menor",
                                            "blues menor",
                                            "blues mayor",
                                            "mayor arm\xc3\xb3nica",
                                            "frigia dominante",
                                            "lidia dominante",
                                            "alterada",
                                            "lidia aumentada",
                                            "d\xc3\xb3rica #4",
                                            "locria natural 2",
                                            "mixolidia b6",
                                            "doble arm\xc3\xb3nica",
                                            "h\xc3\xbangara menor",
                                            "h\xc3\xbangara mayor",
                                            "napolitana menor",
                                            "napolitana mayor",
                                            "enigm\xc3\xa1tica",
                                            "persa",
                                            "\xc3\xa1rabe",
                                            "tonos enteros",
                                            "disminuida tono-semitono",
                                            "disminuida semitono-tono",
                                            "aumentada",
                                            "bebop dominante",
                                            "bebop mayor",
                                            "hirajoshi",
                                            "in-sen",
                                            "iwato",
                                            "kumoi",
                                            "pelog",
                                            "egipcia",
                                            "prometeo",
                                            "crom\xc3\xa1tica" };
    if (scale >= ScaleLive)
        return "de Live";
    return names[juce::jlimit (0, (int) numScales - 1, scale)];
}

namespace
{
int rel12 (int x) noexcept { return ((x % 12) + 12) % 12; }

bool relInScale (int rel, const Scale& sc) noexcept
{
    for (int i = 0; i < sc.count; ++i)
        if (sc.steps[i] == rel)
            return true;
    return false;
}

// The tonic chord of the scale: its root, its third (minor or major, whichever it has) and its fifth (perfect, or
// diminished where it has no perfect one: locrian).
bool tonicChord (int rel, const Scale& sc) noexcept
{
    if (rel == 0)
        return true;
    if ((rel == 3 || rel == 4) && relInScale (rel, sc))
        return true;
    if (rel == 7 && relInScale (7, sc))
        return true;
    return rel == 6 && relInScale (6, sc) && ! relInScale (7, sc);
}
}

bool inScale (int note, int keyRoot, int scale) noexcept
{
    return relInScale (rel12 (note - keyRoot), scaleOf (scale));
}

int snapToChord (int note, int mask, int root) noexcept
{
    if ((mask & 0xFFF) == 0)
        return note;
    const auto in = [mask] (int n) { return ((mask >> rel12 (n)) & 1) != 0; };
    for (int d = 0; d <= 6; ++d)
    {
        const bool below = in (note - d), above = in (note + d);
        if (below && above)
            return rel12 (note + d) == root ? note + d : note - d;        // as near both ways: the root, else the one below
        if (below || above)
            return below ? note - d : note + d;
    }
    return note;
}

int snapToKey (int note, int keyRoot, int scale) noexcept
{
    const auto& sc = scaleOf (scale);
    if (relInScale (rel12 (note - keyRoot), sc))
        return note;
    int below = note - 1, above = note + 1;
    while (! relInScale (rel12 (below - keyRoot), sc))
        --below;
    while (! relInScale (rel12 (above - keyRoot), sc))
        ++above;
    if (note - below != above - note)
        return note - below < above - note ? below : above;
    const bool chordBelow = tonicChord (rel12 (below - keyRoot), sc), chordAbove = tonicChord (rel12 (above - keyRoot), sc);
    return chordAbove && ! chordBelow ? above : below;
}

int moveInKey (int note, int degrees, int keyRoot, int scale) noexcept
{
    const auto& sc = scaleOf (scale);
    const int snapped = snapToKey (note, keyRoot, scale);
    if (degrees == 0)
        return snapped;
    const int rel = rel12 (snapped - keyRoot);
    int index = 0;
    for (int i = 0; i < sc.count; ++i)
        if (sc.steps[i] == rel)
            index = i;
    const int base = snapped - rel;                 // the key's root at or below the note
    const int d = index + degrees;
    const int octave = d >= 0 ? d / sc.count : -((-d + sc.count - 1) / sc.count);
    return base + 12 * octave + sc.steps[d - sc.count * octave];
}

//==============================================================================
void Player::prepare (double sampleRate)
{
    rate = sampleRate > 0.0 ? sampleRate : 48000.0;
    reset();
}

void Player::reset() noexcept
{
    heldCount = 0;
    downOn.fill (0);
    pressedAt.fill (std::numeric_limits<juce::int64>::min());
    struckAt = std::numeric_limits<juce::int64>::min();
    pendingCount = 0;
    sounding.fill (0);
    running = false;
    wasOn = false;
    wasHost = false;
    freeBeat = 0.0;
    lastPpqEnd = -1.0;
    ppqKnown = false;
    arpIndex = 0;
    lastFired = lastStepAt = std::numeric_limits<juce::int64>::min();
    for (auto& s : shownStep)
        s.store (-1, std::memory_order_relaxed);
    heldShown.store (0, std::memory_order_relaxed);
}

Player::Chord Player::lastChord() const noexcept
{
    Chord c;
    for (int tries = 0; tries < 8; ++tries)
    {
        const unsigned before = chordVersion.load (std::memory_order_acquire);
        if (before & 1u)
            continue;
        c = chordCopy;
        std::atomic_thread_fence (std::memory_order_acquire);
        if (chordVersion.load (std::memory_order_acquire) == before)
            return c;
    }
    return {};
}

void Player::keepChord() noexcept
{
    if (heldCount <= 0)
        return;
    chordVersion.fetch_add (1, std::memory_order_acq_rel);
    std::atomic_thread_fence (std::memory_order_release);
    chordCopy.count = heldCount;
    for (int i = 0; i < heldCount; ++i)
    {
        chordCopy.note[(size_t) i] = held[(size_t) i].note;
        chordCopy.velocity[(size_t) i] = held[(size_t) i].velocity;
    }
    std::atomic_thread_fence (std::memory_order_release);
    chordVersion.fetch_add (1, std::memory_order_acq_rel);
}

// A note of a step: its start and its end, or neither if there is no room (SEQ-06: a start without its end hung).
void Player::addNote (juce::int64 on, juce::int64 off, int note, int velocity) noexcept
{
    if (pendingCount + 2 > (int) pending.size())
        return;
    if (++startCount == 0)
        ++startCount;
    pending[(size_t) pendingCount++] = { on, note, true, velocity, startCount };
    pending[(size_t) pendingCount++] = { off, note, false, 0, startCount };
}

// With Latch, the notes no longer held by a key leave the chord.
void Player::dropLetGo() noexcept
{
    for (int i = 0; i < heldCount;)
        if (downOn[(size_t) held[(size_t) i].note] == 0)
            held[(size_t) i] = held[(size_t) --heldCount];
        else
            ++i;
}

bool Player::olderDown (juce::int64 than) const noexcept
{
    for (size_t n = 0; n < downOn.size(); ++n)
        if (downOn[n] != 0 && pressedAt[n] < than)
            return true;
    return false;
}

void Player::soundingEnds (juce::MidiBuffer& into) const
{
    for (int n = 0; n < 128; ++n)
        if (sounding[(size_t) n] != 0)
            into.addEvent (juce::MidiMessage::noteOff (1, n), 0);
}

void Player::allOff (juce::MidiBuffer& out, int at) noexcept
{
    for (int n = 0; n < 128; ++n)
        if (sounding[(size_t) n] != 0)
            out.addEvent (juce::MidiMessage::noteOff (1, n), at);
    sounding.fill (0);
    pendingCount = 0;
}

int Player::arpNote (const Settings& s) noexcept
{
    // the chord, by pitch (or in the order played), over the octaves asked. Its notes in the key (29-11-2026): two keys
    // that land on the same note of the key are one note of the chord, not the same note twice in a row.
    std::array<Held, 16> chord {};
    int n = 0;
    for (int i = 0; i < heldCount; ++i)
    {
        Held h = held[(size_t) i];
        if (! s.chord)              // CHD's chord as it is, also what it borrows or forces out of the key (SEQ-21, 27-12-2026)
            h.note = snapToKey (h.note, s.keyRoot, s.keyScale);
        bool known = false;
        for (int j = 0; j < n; ++j)
            if (chord[(size_t) j].note == h.note)
            {
                known = true;
                chord[(size_t) j].order = std::min (chord[(size_t) j].order, h.order);
            }
        if (! known)
            chord[(size_t) n++] = h;
    }
    if (n <= 0)
        return 0;
    if (s.style == 4)
        std::sort (chord.begin(), chord.begin() + n, [] (const Held& a, const Held& b) { return a.order < b.order; });
    else
        std::sort (chord.begin(), chord.begin() + n, [] (const Held& a, const Held& b) { return a.note < b.note; });
    const int octaves = juce::jlimit (1, 4, s.octaves);
    const int total = n * octaves;
    const auto noteAt = [&] (int i) { return chord[(size_t) (i % n)].note + 12 * (i / n); };
    const juce::int64 i = arpIndex++;
    switch (s.style)
    {
        case 1:  return noteAt (total - 1 - (int) (i % total));                     // down
        case 2:                                                                      // up and down
        case 3:                                                                      // down and up
        {
            if (total == 1)
                return noteAt (0);
            const int period = 2 * total - 2;
            int m = (int) (i % period);
            m = m < total ? m : period - m;
            return noteAt (s.style == 2 ? m : total - 1 - m);
        }
        case 5:  return noteAt (rng.nextInt (total));                                // random
        default: return noteAt ((int) (i % total));                                  // up, as played
    }
}

void Player::playStep (juce::int64 step, juce::int64 atSample, double stepSamples, const Settings& s, const Pattern& p)
{
    const auto indexOf = [&] (int lane)
    {
        const int len = juce::jlimit (1, maxSteps, p.length[(size_t) lane]);
        const auto wrapped = [step] (int n) { const int m = (int) (step % n); return m < 0 ? m + n : m; };      // before bar 1 too (SEQ-08)
        int idx = wrapped (len);
        const int dir = s.seq ? s.direction : 0;
        if (dir == 1)
            idx = len - 1 - idx;
        else if (dir == 2 && len > 1)
        {
            const int period = 2 * len - 2;
            const int m = wrapped (period);
            idx = m < len ? m : period - m;
        }
        else if (dir == 3)
            idx = rng.nextInt (len);
        shownStep[(size_t) lane].store (idx, std::memory_order_relaxed);
        return idx;
    };
    int at[numLanes];
    for (int l = 0; l < numLanes; ++l)
        at[l] = indexOf (l);
    if (! stepSounds (p, at[On], s.density) || heldCount <= 0)
        return;
    if (rng.nextFloat() >= p.at (Chance, at[Chance]))
        return;
    int bases[16];
    int count = 0;
    if (! s.seq && s.style == 6)                    // the chord at once
        for (int i = 0; i < heldCount; ++i)
            bases[count++] = held[(size_t) i].note;
    else if (! s.seq)
        bases[count++] = arpNote (s);
    else if (s.chord)
    {
        // Seq with CHD on (09-12-2026): CHD's chord stays whole, and each step moves all of it by its degrees and
        // octave (the phrase drawn, in chords), with the step's velocity, gate and repeats
        for (int i = 0; i < heldCount && count < 16; ++i)
            bases[count++] = held[(size_t) i].note;
    }
    else
    {
        // the key pressed last transposes the phrase
        const Held* last = &held[0];
        for (int i = 1; i < heldCount; ++i)
            if (held[(size_t) i].order > last->order)
                last = &held[(size_t) i];
        bases[count++] = last->note;
    }
    const int degrees = (int) p.at (Note, at[Note]);
    const int octave = (int) p.at (Octave, at[Octave]);
    const int velocity = juce::jlimit (1, 127, (int) p.at (Velocity, at[Velocity]));
    const int repeats = juce::jlimit (1, 4, (int) p.at (Ratchet, at[Ratchet]));
    const double sub = stepSamples / repeats;
    const double length = std::max (0.005 * rate, (double) p.at (Gate, at[Gate]) * s.gate * sub);
    // The notes of the step, in the key whatever the keys pressed (29-11-2026), each once.
    int notes[16];
    int numNotes = 0;
    for (int b = 0; b < count; ++b)
    {
        // CHD's chord keeps its notes out of the key: they move with the nearest one of it (SEQ-21, 27-12-2026)
        const int off = s.chord ? bases[b] - snapToKey (bases[b], s.keyRoot, s.keyScale) : 0;
        const int note = moveInKey (bases[b], degrees, s.keyRoot, s.keyScale) + off + 12 * octave;
        if (note < 0 || note > 127 || std::find (notes, notes + numNotes, note) != notes + numNotes)
            continue;
        notes[numNotes++] = note;
    }
    for (int r = 0; r < repeats; ++r)
    {
        const auto on = atSample + (juce::int64) std::llround (r * sub);
        const auto off = on + std::max ((juce::int64) 1, (juce::int64) std::llround (length));
        for (int b = 0; b < numNotes; ++b)
            addNote (on, off, notes[b], velocity);
    }
}

// What falls before that sample, in time order (at the same sample, the ends before the starts).
void Player::playPending (juce::int64 before, int numSamples, juce::MidiBuffer& out) noexcept
{
    std::sort (pending.begin(), pending.begin() + pendingCount,
               [] (const Pending& a, const Pending& b) { return a.at != b.at ? a.at < b.at : (! a.on && b.on); });
    int used = 0;
    for (; used < pendingCount && pending[(size_t) used].at < before; ++used)
    {
        const auto& e = pending[(size_t) used];
        const int at = (int) juce::jlimit ((juce::int64) 0, (juce::int64) numSamples - 1, e.at - now);
        auto& from = sounding[(size_t) e.note];
        if (e.on)
        {
            if (from != 0)              // the same note still playing: it ends here, and its own end, later, finds another start
                out.addEvent (juce::MidiMessage::noteOff (1, e.note), at);
            out.addEvent (juce::MidiMessage::noteOn (1, e.note, (juce::uint8) e.velocity), at);
            from = e.id;
        }
        else if (from == e.id)          // the end of the start it sounds from (SEQ-05, 27-12-2026: before, the first end found)
        {
            out.addEvent (juce::MidiMessage::noteOff (1, e.note), at);
            from = 0;
        }
    }
    std::move (pending.begin() + used, pending.begin() + pendingCount, pending.begin());
    pendingCount -= used;
}

void Player::process (const juce::MidiBuffer& in, juce::MidiBuffer& out, int numSamples, const Settings& s, const Pattern& pattern,
                      bool hostPlaying, double ppq, double hostBpm)
{
    out.clear();
    if (! s.on)
    {
        if (wasOn)
        {
            allOff (out, 0);
            reset();
        }
        for (const auto meta : in)
            out.addEvent (meta.getMessage(), meta.samplePosition);
        now += numSamples;
        return;
    }
    wasOn = true;
    const bool host = s.sync && hostPlaying && ppq >= -1.0e9 && hostBpm > 0.0;
    const double bpm = s.sync && hostBpm > 0.0 ? hostBpm : s.freeBpm;
    const double beatsPerSample = bpm / 60.0 / rate;
    const double sb = std::max (1.0 / 64.0, s.stepBeats);
    const double stepSamples = sb / beatsPerSample;
    const double swingBeats = juce::jlimit (0.0f, 1.0f, s.swing) * sb / 3.0;

    if (host != wasHost)
    {
        // into the DAW's bars, or out of them: the clock starts again where it is
        lastFired = std::numeric_limits<juce::int64>::min();
        freeBeat = 0.0;
        running = false;
        wasHost = host;
    }
    if (host && ppqKnown && std::abs (ppq - lastPpqEnd) > 0.5 * sb)
    {
        // the DAW jumped (a loop, a click on the timeline): the notes out, and the steps from here
        for (int i = 0; i < pendingCount;)
            if (pending[(size_t) i].on)
                pending[(size_t) i] = pending[(size_t) --pendingCount];
            else
                ++i;
        lastFired = std::numeric_limits<juce::int64>::min();
    }
    if (! s.latch)
        dropLetGo();                // Latch let go: only the keys down stay
    const auto ms = (juce::int64) (0.001 * rate);

    // the clock over [from, to) of the block; toNote: a key goes down or up at `to`
    const auto runClock = [&] (int from, int to, bool toNote)
    {
        if (to <= from)
            return;
        // With Latch and CHD in front (SEQ-20, 27-12-2026): CHD ends only the notes that leave its chord, so the ones kept
        // never let the chord start anew, and the old notes stayed in the arpeggio. While any note of it is down, what is
        // not down is not of the chord.
        if (s.latch && s.chord && olderDown (std::numeric_limits<juce::int64>::max()))
            dropLetGo();
        if (heldCount <= 0)
        {
            running = false;
            return;
        }
        double b0;
        if (host)
            b0 = ppq + from * beatsPerSample;
        else
        {
            if (! running)
            {
                freeBeat = 0.0;
                lastFired = -1;          // step 0 at once
                arpIndex = 0;
                anchorBeat = 0.0;
                anchorSample = now + from;
                anchorBps = beatsPerSample;
            }
            if (exactClock && beatsPerSample != anchorBps)
            {
                anchorBeat += (double) (now + from - anchorSample) * anchorBps;
                anchorSample = now + from;
                anchorBps = beatsPerSample;
            }
            b0 = exactClock ? anchorBeat + (double) (now + from - anchorSample) * beatsPerSample : freeBeat;
        }
        if (! running && host)
            arpIndex = 0;
        running = true;
        const double b1 = b0 + (to - from) * beatsPerSample;
        // 09-12-2026: lastFired counts steps of the rate it was played at. Ritmo changed while the keys are held (a
        // dice roll, a turn of the knob): counted again at the new rate, the next step of the new grid plays on time.
        // Before, a slower rate waited for the new count to reach the old one (1/32 to 1/4: eight times as long, the
        // arpeggio silent for bars).
        if (firedStepBeats != sb && lastFired != std::numeric_limits<juce::int64>::min() && (lastFired >= 0 || host))
            lastFired = (juce::int64) std::ceil (b0 / sb - 1.0e-9) - 1;
        firedStepBeats = sb;
        const auto first = (juce::int64) std::floor (b0 / sb) - 1;
        const auto last = (juce::int64) std::floor (b1 / sb);
        for (juce::int64 k = std::max (first, lastFired + 1); k <= last; ++k)
        {
            const double start = k * sb + ((k & 1) != 0 ? swingBeats : 0.0);
            if (start >= b1)
                break;
            // a step that began a moment ago (up to 30 ms: a chord pressed just after the beat) plays at once
            if (start < b0 - std::min (0.5 * sb, 0.03 * rate * beatsPerSample))
            {
                lastFired = k;          // long gone (a jump): not played late
                continue;
            }
            const int due = from + (int) std::llround ((start - b0) / beatsPerSample);
            if (exactClock && host)
            {
                // 23-12-2026, the user: a clip in a loop played, now and then, a note that is not in it. A step on the very
                // sample where the chord changes is the new chord's: it was played one sample early, with the chord before
                // (and at the end of a clip, a note more). It waits for the notes of that sample.
                if (due >= to)
                    break;
                // The host works out the notes' samples on its own, and with a tempo that moves the two disagree by some
                // samples: a step within 1 ms before a key goes down or up waits for it, and one on the block's last two
                // samples, for the next block, which may start with it (SEQ-04, 27-12-2026).
                if (due >= to - (toNote ? (int) ms : 2) && (toNote || to == numSamples))
                    break;
                // The DAW's loop started again inside the block before: this step already sounded there.
                if (start < b0 && lastStepAt != std::numeric_limits<juce::int64>::min()
                    && std::abs (now + due - lastStepAt) <= (juce::int64) (0.001 * rate))
                {
                    lastFired = k;
                    continue;
                }
            }
            int offset = juce::jlimit (from, to - 1, due);
            if (exactClock && host && ! s.chord && struckAt != std::numeric_limits<juce::int64>::min())
            {
                // A chord that starts at the end of a block with the one before still down: its ends may come in the next
                // block, up to 1 ms late (within a block, tidyNotes puts them in order). The step waits for them, 1 ms at most:
                // before, it was played with the notes of both (SEQ-03, 27-12-2026). CHD's chords come in order.
                const juce::int64 limit = struckAt + ms;
                if (now + offset < limit && (struckAt < now || limit >= now + numSamples) && olderDown (struckAt - ms))
                {
                    if (limit >= now + to)
                        break;
                    offset = (int) (limit - now);
                }
            }
            if (exactClock && ! host)
            {
                // the step's sample from the clock's start: the same whatever the blocks
                const juce::int64 at = anchorSample + std::llround ((start - anchorBeat) / anchorBps);
                if (at >= now + to)
                    break;
                offset = (int) juce::jlimit ((juce::int64) from, (juce::int64) to - 1, at - now);
            }
            if (pendingCount > (int) pending.size() - 128)      // a block of tens of thousands of samples: room for it (SEQ-06)
                playPending (now + offset, numSamples, out);
            playStep (k, now + offset, stepSamples, s, pattern);
            lastFired = k;
            lastStepAt = now + offset;
        }
        if (! host)
            freeBeat = b1;
    };

    int position = 0;
    for (const auto meta : in)
    {
        const auto msg = meta.getMessage();
        const int at = juce::jlimit (0, numSamples, meta.samplePosition);
        if (! msg.isNoteOnOrOff() && ! msg.isAllNotesOff() && ! msg.isAllSoundOff())
        {
            out.addEvent (msg, at);         // pitch bend, controllers, sustain: as they come
            continue;
        }
        runClock (position, at, msg.isNoteOnOrOff());
        position = std::max (position, at);
        const auto letGo = [&]
        {
            // the repeats not yet played are dropped; the notes playing end as they would. With exactClock
            // (A/B 08-12-2026) only those after this moment: before, a step due earlier in the same block, not yet
            // sent, was dropped too, and the block size decided whether it sounded.
            for (int i = 0; i < pendingCount;)
                if (pending[(size_t) i].on && (! exactClock || pending[(size_t) i].at >= now + at))
                    pending[(size_t) i] = pending[(size_t) --pendingCount];
                else
                    ++i;
        };
        if (msg.isAllNotesOff() || msg.isAllSoundOff())
        {
            heldCount = 0;
            downOn.fill (0);
            letGo();
            out.addEvent (msg, at);         // to the engine too: what sounds, and what a pedal holds, ends (SEQ-11, 27-12-2026)
            continue;
        }
        const int note = msg.getNoteNumber();
        const auto channelBit = (std::uint16_t) (1u << (juce::jlimit (1, 16, msg.getChannel()) - 1));
        if (msg.isNoteOn())
        {
            const bool anyDown = olderDown (std::numeric_limits<juce::int64>::max());
            if (s.latch && ! anyDown)
                heldCount = 0;              // a new chord after all keys were let go
            // 23-12-2026: a new chord starts the arpeggio from its first note, also when it follows the one before with no
            // gap, as in a clip. Before, it went on from where it was, and each pass of the same clip played other notes.
            if (heldCount == 0 && exactClock)
                arpIndex = 0;
            downOn[(size_t) note] = (std::uint16_t) (downOn[(size_t) note] | channelBit);
            pressedAt[(size_t) note] = struckAt = now + at;
            bool known = false;
            for (int i = 0; i < heldCount; ++i)
                if (held[(size_t) i].note == note)
                {
                    held[(size_t) i].order = ++pressCounter;
                    known = true;
                }
            if (! known && heldCount < (int) held.size())
                held[(size_t) heldCount++] = { note, msg.getVelocity(), ++pressCounter };
            keepChord();
        }
        else
        {
            // held on another channel too (MPE): still down. An end on a channel it was not pressed on ends it.
            auto& down = downOn[(size_t) note];
            down = (std::uint16_t) ((down & channelBit) != 0 ? down & ~channelBit : 0);
            if (! s.latch && down == 0)
                for (int i = 0; i < heldCount; ++i)
                    if (held[(size_t) i].note == note)
                    {
                        held[(size_t) i] = held[(size_t) --heldCount];
                        break;
                    }
            // Latch (AUD-10, 27-12-2026): the last end of the old chord, up to 1 ms after the new one started, in another
            // block: the new one starts anew, as when the ends come first.
            if (s.latch && down == 0 && struckAt != std::numeric_limits<juce::int64>::min() && now + at - struckAt <= ms
                && pressedAt[(size_t) note] < struckAt - ms && ! olderDown (struckAt - ms))
                dropLetGo();
        }
        if (heldCount == 0)
            letGo();
    }
    runClock (position, numSamples, false);
    if (heldCount == 0)
        for (auto& st : shownStep)
            st.store (-1, std::memory_order_relaxed);
    heldShown.store (heldCount, std::memory_order_relaxed);

    playPending (now + numSamples, numSamples, out);
    now += numSamples;
    lastPpqEnd = ppq + numSamples * beatsPerSample;
    ppqKnown = host;
}
}
