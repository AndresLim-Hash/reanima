#include "Dice.h"
#include "FxRack.h"
#include "Randomizer.h"
#include <algorithm>
#include <mutex>
#include <numeric>

namespace Dice
{
namespace
{
struct Gen
{
    juce::Random& rng;

    float uni (float lo, float hi) { return lo + (hi - lo) * rng.nextFloat(); }
    float logu (float lo, float hi) { return lo * std::pow (hi / lo, rng.nextFloat()); }
    bool chance (float p) { return rng.nextFloat() < p; }
    int below (int n) { return n <= 1 ? 0 : rng.nextInt (n); }
    int pick (std::initializer_list<int> list) { return *(list.begin() + rng.nextInt ((int) list.size())); }
    float pickf (std::initializer_list<float> list) { return *(list.begin() + rng.nextInt ((int) list.size())); }
    int weighted (const std::vector<std::pair<int, float>>& list)
    {
        float total = 0.0f;
        for (const auto& [v, w] : list)
            total += w;
        float x = rng.nextFloat() * total;
        for (const auto& [v, w] : list)
            if ((x -= w) <= 0.0f)
                return v;
        return list.front().first;
    }
    float sign() { return chance (0.5f) ? 1.0f : -1.0f; }
};

// A field of a signature from values (FNV-1a over them, rounded to hundredths).
int hashOf (const float* v, int n, int salt = 0)
{
    juce::uint32 h = 2166136261u ^ (juce::uint32) salt;
    for (int i = 0; i < n; ++i)
    {
        h ^= (juce::uint32) juce::roundToInt (v[i] * 100.0f);
        h *= 16777619u;
    }
    return (int) (h & 0x7fffffff);
}

//==============================================================================
// The effects of the rack, each with ranges that keep it musical: the reverbs with their lows cut (no mud), the
// delays' feedback under 0.55, the modulation's feedback under 0.65 (a comb now and then is the flanger's character,
// not a mistake), the width under 1.3 with the lows mono below 90-160 Hz, distortion with its highs tamed.
using FxP = std::vector<std::pair<int, float>>;

enum ReverbStyle { Room, Plate, Hall, Huge };
FxP reverb (Gen& g, int style)
{
    int type;
    float size, decay;
    switch (style)
    {
        case Room:  type = g.pick ({ 0, 2 }); size = g.uni (0.2f, 0.45f); decay = g.logu (0.4f, 1.2f); break;
        case Plate: type = 0; size = g.uni (0.35f, 0.6f); decay = g.logu (0.8f, 2.2f); break;
        case Hall:  type = g.pick ({ 1, 4 }); size = g.uni (0.55f, 0.85f); decay = g.logu (1.6f, 4.0f); break;
        default:    type = g.pick ({ 1, 3, 4 }); size = g.uni (0.8f, 1.0f); decay = g.logu (4.0f, 9.0f); break;
    }
    return { { 0, (float) type }, { 1, size }, { 2, decay }, { 3, g.uni (0, style == Room ? 20.0f : 60.0f) }, { 4, g.uni (0.25f, 0.7f) },
             { 5, g.logu (90, 350) }, { 6, g.logu (4500, 14000) }, { 7, g.uni (0.7f, 1.0f) } };
}

enum DelayStyle { Straight, PingPong, Poly, Slap, Tap };
FxP delay (Gen& g, int style)
{
    switch (style)
    {
        case Slap:
        {
            const float t = g.logu (70, 140);
            return { { 0, 0 }, { 1, t }, { 2, t * g.uni (1.0f, 1.25f) }, { 5, 0 }, { 6, g.uni (0.05f, 0.2f) }, { 7, 0 }, { 8, g.logu (2000, 7000) },
                     { 9, g.uni (2, 6) } };
        }
        case Poly:
            return { { 0, 1 }, { 3, (float) g.pick ({ 2, 4 }) }, { 4, (float) g.pick ({ 3, 5, 6 }) }, { 5, 0 }, { 6, g.uni (0.2f, 0.45f) }, { 7, 0 },
                     { 8, g.logu (1200, 6000) }, { 9, g.uni (1.5f, 5) } };
        default:
        {
            // divisions: 2 1/16, 3 1/8T, 4 1/8, 5 1/4T, 6 1/4
            const int div = style == Tap ? g.pick ({ 4, 6 }) : style == PingPong ? g.pick ({ 2, 3, 4, 6 }) : g.pick ({ 2, 4, 5, 6 });
            return { { 0, 1 }, { 3, (float) div }, { 4, (float) div }, { 5, 1 }, { 6, g.uni (0.2f, style == PingPong ? 0.55f : 0.5f) },
                     { 7, (float) (style == PingPong ? 1 : style == Tap ? 2 : 0) }, { 8, g.logu (1000, 6500) }, { 9, g.uni (1, 6) } };
        }
    }
}

enum DistStyle { Warm, Harsh, Crushed };
FxP distortion (Gen& g, int style, int& mode)
{
    // Warm: Tube, Soft Clip, Asym, Stomp Box, Overdrive; Harsh: Hard Clip, the diodes, the folds, X-Shaper, Sine
    // Shaper; Crushed: Zero-Square, Downsample, X-Shaper Asym
    mode = style == Warm ? g.pick ({ 0, 1, 9, 14, 15 }) : style == Harsh ? g.pick ({ 2, 3, 4, 5, 6, 11, 13 }) : g.pick ({ 7, 8, 12 });
    FxP p { { 0, (float) mode }, { 1, style == Warm ? g.uni (0.15f, 0.5f) : style == Harsh ? g.uni (0.1f, 0.4f) : g.uni (0.2f, 0.55f) } };
    if (style != Warm || g.chance (0.3f))       // the highs it makes, tamed after it
        p.insert (p.end(), { { 3, 2 }, { 4, 0 }, { 5, g.logu (style == Warm ? 3500.0f : 2500.0f, 9000.0f) }, { 6, g.uni (0.5f, 0.9f) } });
    return p;
}

FxP compressor (Gen& g, bool punchy)
{
    return { { 0, g.uni (-26, -14) }, { 1, punchy ? g.uni (3, 6) : g.uni (1.8f, 3.5f) }, { 2, punchy ? g.logu (12, 40) : g.logu (3, 20) },
             { 3, g.logu (60, 250) }, { 4, g.uni (1, 4) } };
}

enum EqStyle { EqWarm, EqBright, EqScoop, EqPhone, EqClean };
FxP eq (Gen& g, int style)
{
    switch (style)
    {
        case EqWarm:   return { { 0, 0 }, { 1, g.logu (90, 220) }, { 2, g.uni (1.5f, 4) }, { 4, 0 }, { 5, g.logu (5000, 10000) }, { 6, g.uni (-6, -2) } };
        case EqBright: return { { 0, 2 }, { 1, g.logu (50, 140) }, { 4, 0 }, { 5, g.logu (3500, 9000) }, { 6, g.uni (2, 5) } };
        case EqScoop:  return { { 0, 1 }, { 1, g.logu (300, 900) }, { 2, g.uni (-6, -3) }, { 3, g.uni (0.7f, 1.4f) }, { 4, 0 }, { 5, g.logu (6000, 11000) },
                                { 6, g.uni (1, 3) } };
        case EqPhone:  return { { 0, 2 }, { 1, g.logu (300, 700) }, { 4, 2 }, { 5, g.logu (2500, 4200) } };
        default:       return { { 0, 2 }, { 1, g.logu (30, 90) }, { 4, 0 }, { 5, g.logu (6000, 12000) }, { 6, g.uni (-2, 2) } };
    }
}

enum FilterStyle { FTone, FBand, FMorph, FComb };
FxP filterFx (Gen& g, int style, int& type)
{
    switch (style)
    {
        case FTone: type = g.pick ({ 0, 0, 1 }); break;
        case FBand: type = 2; break;
        case FMorph: type = g.pick ({ 4, 5, 7 }); break;
        default: type = 6; break;
    }
    const float freq = style == FComb ? g.logu (110, 1200) : style == FBand ? g.logu (500, 3000) : type == 1 ? g.logu (100, 500)
                     : style == FMorph ? g.logu (500, 5000) : g.logu (1500, 8000);
    FxP p { { 0, (float) type }, { 1, style == FComb || style == FTone ? 1.0f : (float) g.below (2) }, { 2, style == FComb ? 0.0f : (float) g.below (5) },
            { 3, freq }, { 4, style == FTone ? g.uni (0.05f, 0.35f) : g.uni (0.15f, 0.5f) } };
    if (style == FMorph)
        p.push_back ({ 6, g.uni (0, 1) });
    if (style != FComb && g.chance (0.3f))
        p.push_back ({ 5, g.uni (0, 6) });
    return p;
}

FxP chorus (Gen& g)    { return { { 0, g.logu (0.2f, 1.5f) }, { 1, g.uni (5, 12) }, { 2, g.uni (9, 20) }, { 3, g.uni (0.2f, 0.6f) }, { 4, g.uni (0, 0.25f) }, { 5, g.logu (4000, 12000) } }; }
FxP phaser (Gen& g)    { return { { 0, g.logu (0.05f, 1.2f) }, { 1, g.uni (0.4f, 0.85f) }, { 2, g.logu (300, 2500) }, { 3, g.uni (-0.6f, 0.6f) }, { 4, g.uni (45, 180) }, { 5, (float) g.pick ({ 1, 2, 3 }) } }; }
FxP flanger (Gen& g)   { return { { 0, g.logu (0.05f, 0.8f) }, { 1, g.uni (0.3f, 0.8f) }, { 2, g.uni (-0.65f, 0.65f) }, { 3, g.uni (60, 180) } }; }
FxP hyperDim (Gen& g)  { return { { 0, g.logu (0.2f, 2) }, { 1, g.uni (0.15f, 0.45f) }, { 2, (float) g.pick ({ 2, 3, 4, 5, 6 }) }, { 3, g.uni (0.3f, 0.7f) }, { 4, g.uni (0.3f, 0.8f) }, { 5, g.uni (0.3f, 0.7f) } }; }
FxP bode (Gen& g, bool metallic)
{
    return metallic ? FxP { { 0, g.sign() * g.logu (30, 300) }, { 1, g.uni (0, 0.5f) }, { 2, g.uni (0, 0.35f) } }
                    : FxP { { 0, g.sign() * g.logu (0.3f, 8) }, { 1, g.uni (0.2f, 0.6f) }, { 2, g.uni (0, 0.2f) } };
}
FxP utility (Gen& g)   { return { { 0, 0 }, { 2, g.uni (1.05f, 1.3f) }, { 3, g.logu (90, 160) } }; }
FxP phaseDist (Gen& g, int mode)
{
    return { { 0, (float) mode }, { 1, g.uni (0.2f, 0.55f) }, { 2, g.logu (2500, 9000) }, { 3, 1 }, { 4, g.uni (-0.3f, 0.3f) }, { 5, g.logu (150, 800) },
             { 6, g.uni (0.7f, 3) }, { 7, g.logu (0.3f, 3) }, { 8, g.uni (0, 0.4f) } };
}

// What an effect does, coarsely, in six fields: its type, its mix in thirds and up to four main settings, each in
// thirds of its range (or its choice): a setting counts as different only when it differs that much.
std::array<int, 6> character (int type, float mix, const FxP& params)
{
    std::vector<int> main;
    switch (type)
    {
        case Fx::Reverb:     main = { 1, 2, 3 }; break;
        case Fx::Delay:      main = { 1, 3, 6, 7 }; break;
        case Fx::Distortion: main = { 0, 1 }; break;
        case Fx::Chorus:     main = { 0, 3 }; break;
        case Fx::Phaser:     main = { 0, 2, 5 }; break;
        case Fx::Flanger:    main = { 0, 2 }; break;
        case Fx::HyperDim:   main = { 0, 2 }; break;
        case Fx::Compressor: main = { 1, 2 }; break;
        case Fx::EQ:         main = { 0, 1, 4, 5 }; break;
        case Fx::Filter:     main = { 0, 3, 4 }; break;
        case Fx::Bode:       main = { 0 }; break;
        case Fx::Utility:    main = { 2 }; break;
        case Fx::PhaseDist:  main = { 0, 1 }; break;
        default: break;
    }
    std::array<int, 6> f { type, juce::jlimit (0, 2, (int) (mix * 3.0f)), -1, -1, -1, -1 };
    const auto& spec = Fx::spec (type);
    for (const auto& [k, v] : params)
    {
        const auto at = std::find (main.begin(), main.end(), k);
        if (at != main.end() && k < (int) spec.params.size())
        {
            const auto& ps = spec.params[(size_t) k];
            f[(size_t) (2 + (at - main.begin()))] = ps.kind == Fx::ParamSpec::Knob ? juce::jlimit (0, 2, (int) (Fx::toNorm (ps, v) * 3.0f)) : juce::roundToInt (v);
        }
    }
    return f;
}

struct FxBuild
{
    Gen& g;
    int maxMain;
    FxRoll out;
    std::array<int, 3> count {};
    Signature types = Signature (14 * 6, 0);    // Main's 6 slots, then Bus 1's 4 and Bus 2's 4: six fields each
    Signature variants;

    void add (int chain, int type, float mix, FxP params)
    {
        const int limit = chain == 0 ? std::min (maxMain, P::fxMainSlots) : P::fxBusSlots;
        if (count[(size_t) chain] >= limit)
            return;
        const int first = chain == 0 ? Factory::main1 : chain == 1 ? Factory::bus1 : Factory::bus2;
        const auto f = character (type, mix, params);
        std::copy (f.begin(), f.end(), types.begin() + 6 * ((chain == 0 ? 0 : chain == 1 ? 6 : 10) + count[(size_t) chain]));
        out.fx.push_back ({ first + count[(size_t) chain]++, type, mix, std::move (params) });
    }
    void set (int param, float v) { out.values.push_back ({ param, v }); }
    void variant (int v) { variants.push_back (v); }

    void addReverb (int chain, int style)
    {
        add (chain, Fx::Reverb, chain > 0 ? 1.0f : style == Huge ? g.uni (0.2f, 0.38f) : g.uni (0.12f, 0.3f), reverb (g, style));
        variant (100 + style);
    }
    void addDelay (int chain, int style)
    {
        add (chain, Fx::Delay, chain > 0 ? 1.0f : g.uni (0.12f, 0.3f), delay (g, style));
        variant (200 + style);
    }
    void addDist (int chain, int style)
    {
        int mode = 0;
        auto p = distortion (g, style, mode);
        add (chain, Fx::Distortion, chain > 0 ? 1.0f : style == Warm ? g.uni (0.3f, 0.7f) : style == Harsh ? g.uni (0.2f, 0.45f) : g.uni (0.35f, 0.7f), std::move (p));
        variant (300 + mode);
    }
    void addEq (int chain, int style) { add (chain, Fx::EQ, 1.0f, eq (g, style)); variant (400 + style); }
    void addFilter (int chain, int style)
    {
        int type = 0;
        auto p = filterFx (g, style, type);
        add (chain, Fx::Filter, style == FTone ? 1.0f : style == FComb ? g.uni (0.3f, 0.6f) : g.uni (0.6f, 0.95f), std::move (p));
        variant (500 + type);
    }
    void addComp (int chain, bool punchy) { add (chain, Fx::Compressor, 1.0f, compressor (g, punchy)); variant (600 + (punchy ? 1 : 0)); }
    void addMod (int chain, int type)
    {
        const bool bus = chain > 0;
        switch (type)
        {
            case Fx::Chorus:   add (chain, type, bus ? g.uni (0.5f, 1.0f) : g.uni (0.25f, 0.5f), chorus (g)); break;
            case Fx::Phaser:   add (chain, type, g.uni (0.3f, 0.6f), phaser (g)); break;
            case Fx::Flanger:  add (chain, type, g.uni (0.25f, 0.5f), flanger (g)); break;
            default:           add (chain, Fx::HyperDim, g.uni (0.4f, 0.8f), hyperDim (g)); break;
        }
    }
    int anyMod() { return g.pick ({ Fx::Chorus, Fx::Phaser, Fx::Flanger, Fx::HyperDim }); }
    void addBode (int chain, bool metallic) { add (chain, Fx::Bode, metallic ? g.uni (0.15f, 0.35f) : g.uni (0.3f, 0.6f), bode (g, metallic)); variant (700 + (metallic ? 1 : 0)); }
    void addUtility (int chain) { add (chain, Fx::Utility, 1.0f, utility (g)); }
    void addPhaseDist (int chain) { const int m = g.below (2); add (chain, Fx::PhaseDist, g.uni (0.3f, 0.6f), phaseDist (g, m)); variant (800 + m); }
    void send (int bus, float lo, float hi) { set (bus == 1 ? P::FxBus1Send : P::FxBus2Send, g.uni (lo, hi)); }
    void order (int v) { variant (900 + v); }
};

enum FxRecipe { Polish, Hall_, Echo, Modulation, Warmth, Aggressive, LoFi, Experimental, Parallel, MovingFilter, Wide, Ambience,
                Radio, Dub, Shine, SubtleMotion, TwoBuses, Crystal, Free, numFxRecipes };

// Libre (08-12-2026): a chain built from roles, not a fixed recipe. Main gets 0 to 6 effects in the order a
// mixing engineer would use (tone, dynamics, drive, filter, movement, echo, space, final tone), now and then
// turned around on purpose (a room into a distortion, an echo before the modulation); each bus gets a character
// of its own (space, echo, parallel crush, shimmer, modulation wash, resonator, lo-fi, pump) with 1 to 4 effects.
// Limits keep it sound: one reverb per chain and two in all, one comb, one Bode and one PhaseDist per chain, at
// most two drives in a row; the roll is then measured by rollFx (loudness, peaks, mono) like any other.
void buildFree (Gen& g, FxBuild& b, int maxMain)
{
    enum Role { RTone, RDyn, RDrive, RFilter, RMove, RTime, RSpace, RPost };
    int reverbs = 0, combs = 0;
    const auto emit = [&] (int chain, int role, std::array<int, 8>& used)
    {
        ++used[(size_t) role];
        switch (role)
        {
            case RTone:   if (g.chance (0.7f)) b.addEq (chain, g.pick ({ EqClean, EqWarm, EqBright, EqScoop, EqPhone })); else b.addFilter (chain, FTone); break;
            case RDyn:    b.addComp (chain, g.chance (0.45f)); break;
            case RDrive:
            {
                const int k = g.weighted ({ { 0, 3.0f }, { 1, 2.0f }, { 2, 2.0f }, { 3, used[(size_t) RDrive] > 1 ? 0.0f : 1.2f }, { 4, 1.0f } });
                if (k == 0) b.addDist (chain, Warm);
                else if (k == 1) b.addDist (chain, Harsh);
                else if (k == 2) b.addDist (chain, Crushed);
                else if (k == 3) b.addPhaseDist (chain);
                else b.addBode (chain, true);
                break;
            }
            case RFilter:
            {
                const bool comb = combs == 0 && g.chance (0.3f);
                combs += comb ? 1 : 0;
                b.addFilter (chain, comb ? FComb : g.pick ({ FBand, FMorph, FMorph, FTone }));
                break;
            }
            case RMove:   b.addMod (chain, g.pick ({ Fx::Chorus, Fx::Phaser, Fx::Flanger, Fx::HyperDim })); break;
            case RTime:   b.addDelay (chain, g.pick ({ Straight, PingPong, Poly, Slap, Tap })); break;
            case RSpace:  ++reverbs; b.addReverb (chain, g.pick ({ Room, Plate, Hall, Huge })); break;
            default:      if (g.chance (0.6f)) b.addEq (chain, g.pick ({ EqClean, EqBright, EqWarm })); else b.addUtility (chain); break;
        }
    };

    // Main
    const int length = g.chance (0.08f) ? 0 : std::min (maxMain, g.weighted ({ { 1, 0.06f }, { 2, 0.16f }, { 3, 0.24f }, { 4, 0.26f }, { 5, 0.17f }, { 6, 0.11f } }));
    std::vector<int> roles;
    {
        std::array<int, 8> count {};
        for (int tries = 0; (int) roles.size() < length && tries < 60; ++tries)
        {
            const int r = g.weighted ({ { RTone, 1.0f }, { RDyn, 0.9f }, { RDrive, 1.5f }, { RFilter, 1.2f }, { RMove, 1.5f }, { RTime, 1.4f },
                                        { RSpace, 1.2f }, { RPost, 0.5f } });
            const int limit = r == RSpace || r == RDyn || r == RPost || r == RTone ? 1 : 2;
            if (count[(size_t) r] >= limit)
                continue;
            ++count[(size_t) r];
            roles.push_back (r);
        }
        std::sort (roles.begin(), roles.end());
        // on purpose out of the usual order, now and then: space or echo before the drive or the movement
        if (roles.size() >= 3 && g.chance (0.28f))
        {
            const auto late = std::find_if (roles.begin(), roles.end(), [] (int r) { return r == RSpace || r == RTime; });
            const auto early = std::find_if (roles.begin(), roles.end(), [] (int r) { return r == RDrive || r == RMove || r == RFilter; });
            if (late != roles.end() && early != roles.end() && early < late)
            {
                std::rotate (early, late, late + 1);
                b.order (2);
            }
        }
        else if (roles.size() >= 2 && g.chance (0.2f))
        {
            const int k = g.below ((int) roles.size() - 1);
            std::swap (roles[(size_t) k], roles[(size_t) k + 1]);
            b.order (3 + k);
        }
        std::array<int, 8> used {};
        for (const int r : roles)
            emit (0, r, used);
    }

    // The buses: characters, never the same twice
    enum Character { CSpace, CEcho, CCrush, CShimmer, CWash, CResonator, CLofi, CPump, numCharacters };
    const bool bus1 = length == 0 || g.chance (0.88f);
    const bool bus2 = length == 0 || g.chance (bus1 ? 0.78f : 0.6f);
    int first = -1;
    for (const int bus : { 1, 2 })
    {
        if ((bus == 1 && ! bus1) || (bus == 2 && ! bus2))
            continue;
        int c = 0;
        do
            c = g.weighted ({ { CSpace, reverbs >= 2 ? 0.0f : 2.0f }, { CEcho, 2.0f }, { CCrush, 1.6f }, { CShimmer, reverbs >= 2 ? 0.0f : 1.0f },
                              { CWash, 1.2f }, { CResonator, combs > 0 || reverbs >= 2 ? 0.0f : 0.8f }, { CLofi, 1.0f }, { CPump, 0.8f } });
        while (c == first);
        first = c;
        b.variant (1000 + bus * 10 + c);
        std::array<int, 8> used {};
        switch (c)
        {
            case CSpace:
                if (g.chance (0.4f)) b.addEq (bus, g.pick ({ EqClean, EqWarm, EqBright }));
                if (g.chance (0.35f)) b.addMod (bus, g.pick ({ Fx::Chorus, Fx::HyperDim }));
                ++reverbs; b.addReverb (bus, g.pick ({ Plate, Hall, Huge }));
                if (g.chance (0.3f)) b.addFilter (bus, FTone);
                b.send (bus, 0.12f, 0.38f);
                break;
            case CEcho:
                if (g.chance (0.35f)) b.addFilter (bus, g.pick ({ FBand, FTone }));
                b.addDelay (bus, g.pick ({ Straight, PingPong, Poly, Tap }));
                if (g.chance (0.3f)) b.addDist (bus, Warm);
                if (reverbs < 2 && g.chance (0.35f)) { ++reverbs; b.addReverb (bus, g.pick ({ Plate, Hall })); }
                b.send (bus, 0.12f, 0.35f);
                break;
            case CCrush:
                b.addDist (bus, g.pick ({ Harsh, Crushed, Warm }));
                b.addEq (bus, g.pick ({ EqScoop, EqPhone, EqWarm }));
                if (g.chance (0.5f)) b.addComp (bus, true);
                if (g.chance (0.25f)) emit (bus, RMove, used);
                b.send (bus, 0.18f, 0.45f);
                break;
            case CShimmer:
                b.addBode (bus, false);
                ++reverbs; b.addReverb (bus, Huge);
                if (g.chance (0.5f)) b.addMod (bus, Fx::Chorus);
                b.send (bus, 0.1f, 0.3f);
                break;
            case CWash:
                b.addMod (bus, g.pick ({ Fx::Flanger, Fx::Phaser, Fx::HyperDim }));
                b.addDelay (bus, g.pick ({ PingPong, Straight, Slap }));
                if (g.chance (0.35f)) b.addMod (bus, Fx::Chorus);
                b.send (bus, 0.12f, 0.35f);
                break;
            case CResonator:
                ++combs; b.addFilter (bus, FComb);
                if (g.chance (0.5f)) b.addFilter (bus, FTone);
                ++reverbs; b.addReverb (bus, g.pick ({ Plate, Hall }));
                b.send (bus, 0.1f, 0.28f);
                break;
            case CLofi:
                b.addDist (bus, Crushed);
                b.addFilter (bus, g.pick ({ FBand, FTone }));
                if (g.chance (0.5f)) b.addMod (bus, Fx::Chorus);
                if (g.chance (0.3f)) b.addDelay (bus, Tap);
                b.send (bus, 0.15f, 0.4f);
                break;
            default:    // CPump: a squashed copy under the dry one (parallel compression)
                b.addComp (bus, true);
                if (g.chance (0.5f)) b.addDist (bus, Warm);
                b.addEq (bus, g.pick ({ EqWarm, EqScoop, EqClean }));
                b.send (bus, 0.2f, 0.45f);
                break;
        }
        // now and then the bus goes on through Main instead of straight out (its echo or crush then coloured too)
        if (length > 0 && g.chance (0.15f))
        {
            b.set (bus == 1 ? P::FxBus1ToMain : P::FxBus2ToMain, 1.0f);
            b.variant (1100 + bus);
        }
    }
}

std::vector<std::pair<int, float>> fxWeights (int flavour)
{
    std::vector<std::pair<int, float>> w;
    for (int r = 0; r < numFxRecipes; ++r)
        w.push_back ({ r, r == Experimental ? 0.8f : r == Free ? 22.0f : 1.0f });     // Libre: about half the rolls
    const auto lean = [&w] (std::initializer_list<std::pair<int, float>> list)
    {
        for (auto& [r, x] : w)
            x = r == Free ? 4.0f : 0.15f;          // Libre: a fifth of the rolls of a kind of sound
        for (const auto& [r, x] : list)
            w[(size_t) r].second = x;
    };
    switch (flavour)
    {
        case Soft:       lean ({ { Polish, 3 }, { Hall_, 3 }, { Modulation, 2 }, { Wide, 2 }, { Ambience, 1.5f }, { Shine, 2 }, { SubtleMotion, 2 }, { TwoBuses, 1.5f }, { Echo, 1.5f } }); break;
        case Rhythmic:   lean ({ { Echo, 3 }, { Dub, 2 }, { Polish, 2 }, { Aggressive, 1.5f }, { MovingFilter, 2 }, { Parallel, 1.5f }, { LoFi, 1 }, { Warmth, 1.5f } }); break;
        case Bass:       lean ({ { Warmth, 3 }, { Parallel, 3 }, { Aggressive, 2 }, { Polish, 2 }, { MovingFilter, 1.5f }, { Radio, 0.5f } }); break;
        case Lead:       lean ({ { Echo, 3 }, { Modulation, 2 }, { Warmth, 2 }, { Aggressive, 1.5f }, { TwoBuses, 2 }, { Hall_, 1.5f }, { Shine, 1.5f } }); break;
        case Ambient:    lean ({ { Ambience, 3 }, { Hall_, 2 }, { Experimental, 1.5f }, { Crystal, 2 }, { Modulation, 2 }, { TwoBuses, 2 }, { SubtleMotion, 1 } }); break;
        case Lofi:       lean ({ { LoFi, 4 }, { Radio, 2 }, { Warmth, 2 }, { Dub, 1.5f } }); break;
        case Percussive: lean ({ { Polish, 2 }, { Parallel, 2 }, { Aggressive, 2 }, { Echo, 2 }, { LoFi, 1.5f }, { Experimental, 1 }, { Hall_, 1.5f } }); break;
        default: break;
    }
    return w;
}

//==============================================================================
// Rhythms of 16 steps.
enum Rhythm { RAll, REighths, ROffbeat, RFloor, REu3, REu5, REu7, REu9, REu11, REu13, RTresillo, RClave, RRumba, RGallop, RDotted,
              RSkip, RHouse, RTwoStep, RTrance1, RTrance2, numRhythms };

std::array<bool, 16> rhythm (int id, int rotation = 0)
{
    std::array<bool, 16> r {};
    const auto eu = [&r] (int k) { for (int i = 0; i < 16; ++i) r[(size_t) i] = (i * k) % 16 < k; };
    const auto at = [&r] (std::initializer_list<int> steps) { for (int s : steps) r[(size_t) s] = true; };
    switch (id)
    {
        case RAll:      r.fill (true); break;
        case REighths:  for (int i = 0; i < 16; ++i) r[(size_t) i] = i % 2 == 0; break;
        case ROffbeat:  for (int i = 0; i < 16; ++i) r[(size_t) i] = i % 4 == 2; break;
        case RFloor:    for (int i = 0; i < 16; ++i) r[(size_t) i] = i % 4 == 0; break;
        case REu3:      eu (3); break;
        case REu5:      eu (5); break;
        case REu7:      eu (7); break;
        case REu9:      eu (9); break;
        case REu11:     eu (11); break;
        case REu13:     eu (13); break;
        case RTresillo: at ({ 0, 3, 6, 8, 11, 14 }); break;
        case RClave:    at ({ 0, 3, 6, 10, 12 }); break;
        case RRumba:    at ({ 0, 3, 7, 10, 12 }); break;
        case RGallop:   for (int i = 0; i < 16; ++i) r[(size_t) i] = i % 4 != 1; break;
        case RDotted:   for (int i = 0; i < 16; ++i) r[(size_t) i] = i % 3 == 0; break;
        case RSkip:     for (int i = 0; i < 16; ++i) r[(size_t) i] = i % 4 != 3; break;
        case RHouse:    at ({ 0, 2, 3, 6, 8, 10, 11, 14 }); break;
        case RTwoStep:  at ({ 0, 3, 7, 10, 12, 14 }); break;
        case RTrance1:  at ({ 0, 1, 3, 4, 6, 8, 9, 11, 12, 14 }); break;
        default:        at ({ 0, 2, 3, 5, 6, 8, 10, 11, 13, 14 }); break;
    }
    const int k = ((rotation % 16) + 16) % 16;
    std::rotate (r.begin(), r.begin() + (16 - k) % 16, r.end());
    return r;
}

//==============================================================================
// ARP · SEQ
using Lane16 = std::array<float, StepSeq::maxSteps>;

enum VelShape { VBeats, VOff, VCresc, VDecresc, VWave, VHuman, VThrees, VFlat, VAlt, numVel };
void velocity (Gen& g, Lane16& v, int shape, int len)
{
    const int n = std::max (2, len);
    for (int k = 0; k < StepSeq::maxSteps; ++k)
    {
        float x;
        switch (shape)
        {
            case VBeats:   x = k % 4 == 0 ? g.uni (110, 125) : g.uni (70, 90); break;
            case VOff:     x = k % 4 == 2 ? g.uni (110, 122) : g.uni (65, 85); break;
            case VCresc:   x = 50.0f + 72.0f * (float) (k % n) / (float) (n - 1); break;
            case VDecresc: x = 122.0f - 65.0f * (float) (k % n) / (float) (n - 1); break;
            case VWave:    x = 88.0f + 30.0f * std::sin (juce::MathConstants<float>::twoPi * (float) k / (float) n); break;
            case VHuman:   x = g.uni (75, 112); break;
            case VThrees:  x = k % 3 == 0 ? g.uni (112, 125) : g.uni (65, 85); break;
            case VAlt:     x = k % 2 == 0 ? g.uni (105, 120) : g.uni (70, 85); break;
            default:       x = g.uni (95, 105); break;
        }
        v[(size_t) k] = (float) juce::jlimit (1, 127, juce::roundToInt (x));
    }
}

enum ArpRecipe { AClassic, ABroken, AChords, ATrance, ATriplet, ARatchet, AGenerative, APoly, ASlow, AOctaves, AGroove,
                 SBass, SMelody, SRepeat, SAcid, SBerlin, SRiff, SRuns, SPedal, SGenerative, SPoly, SChordTones, numArpRecipes };

std::vector<std::pair<int, float>> arpWeights (int flavour)
{
    std::vector<std::pair<int, float>> w;
    for (int r = 0; r < numArpRecipes; ++r)
        w.push_back ({ r, 1.0f });
    const auto lean = [&w] (std::initializer_list<std::pair<int, float>> list)
    {
        for (auto& [r, x] : w)
            x = 0.1f;
        for (const auto& [r, x] : list)
            w[(size_t) r].second = x;
    };
    switch (flavour)
    {
        case Soft:       lean ({ { AClassic, 2 }, { ABroken, 2 }, { ASlow, 3 }, { AChords, 1 }, { SMelody, 2 }, { SChordTones, 2 }, { SRuns, 1 }, { APoly, 1 }, { AGenerative, 1 } }); break;
        case Rhythmic:   lean ({ { AChords, 3 }, { AGroove, 3 }, { ARatchet, 2 }, { ATrance, 2 }, { SRepeat, 2 }, { SRiff, 2 }, { ATriplet, 1.5f }, { APoly, 1.5f } }); break;
        case Bass:       lean ({ { SBass, 5 }, { SAcid, 3 }, { SBerlin, 2 }, { SRepeat, 1.5f }, { SRiff, 1.5f } }); break;
        case Lead:       lean ({ { SMelody, 3 }, { SAcid, 2 }, { SRiff, 2 }, { ATrance, 2 }, { AOctaves, 2 }, { SRuns, 1.5f }, { SPedal, 1.5f } }); break;
        case Ambient:    lean ({ { ASlow, 4 }, { AGenerative, 3 }, { SGenerative, 2 }, { SChordTones, 2 }, { APoly, 2 } }); break;
        case Lofi:       lean ({ { AChords, 3 }, { ABroken, 2 }, { SMelody, 2 }, { AGroove, 2 }, { ASlow, 1.5f } }); break;
        case Percussive: lean ({ { SRepeat, 3 }, { ARatchet, 2 }, { AGroove, 2 }, { AChords, 2 }, { SPoly, 2 } }); break;
        default: break;
    }
    return w;
}

// A phrase that moves by step from the chord's notes and lands on them (0, 2, 4: root, third, fifth) on the beats.
void melody (Gen& g, Lane16& v, int len)
{
    int d = g.pick ({ 0, 2, 4 });
    for (int k = 0; k < len; ++k)
    {
        if (k % 4 == 0)
            d = g.weighted ({ { 0, 3 }, { 2, 2 }, { 4, 2.5f }, { 7, 1 }, { -3, 0.7f } });
        else
            d = juce::jlimit (-5, 11, d + g.weighted ({ { 1, 3 }, { -1, 3 }, { 2, 1.2f }, { -2, 1.2f }, { 0, 1 } }));
        v[(size_t) k] = (float) d;
    }
}

ArpRoll makeArpRecipe (Gen& g, int recipe, int& velShapeOut)
{
    using namespace StepSeq;
    ArpRoll out;
    auto& p = out.pattern;
    auto& on = p.value[On];
    auto& note = p.value[Note];
    auto& oct = p.value[Octave];
    auto& vel = p.value[Velocity];
    auto& gate = p.value[Gate];
    auto& chance = p.value[Chance];
    auto& ratchet = p.value[Ratchet];
    int mode = recipe >= SBass ? 1 : 0, style = 0, dir = 0, rate = 9, octaves = 1, velShape = VBeats, rhythmId = RAll;
    float swing = 0.0f, gateParam = 100.0f;
    const auto setOn = [&] (int id, int rot = 0)
    {
        rhythmId = id;
        const auto r = rhythm (id, rot);
        for (int k = 0; k < maxSteps; ++k)
            on[(size_t) k] = r[(size_t) k] ? 1.0f : 0.0f;
    };
    const auto gates = [&] (float lo, float hi) { for (auto& x : gate) x = g.uni (lo, hi); };
    const auto vels = [&] (std::initializer_list<int> shapes) { velShape = g.pick (shapes); };

    switch (recipe)
    {
        case AClassic:
            style = g.pick ({ 0, 1, 2, 3 }); rate = g.weighted ({ { 9, 4 }, { 6, 2 }, { 10, 1 } }); octaves = g.pick ({ 1, 2, 2, 3 });
            vels ({ VBeats, VAlt, VWave }); gates (0.4f, 0.7f); gateParam = g.uni (70, 110);
            if (g.chance (0.3f)) swing = g.uni (10, 25);
            break;
        case ABroken:
        {
            style = g.pick ({ 2, 3, 4 }); rate = 9; octaves = g.pick ({ 1, 2 });
            setOn (g.pick ({ REu11, REu13, RSkip, RGallop }), g.below (4));
            const int len = g.pick ({ 4, 8 });
            p.length[Note] = len;
            for (int k = 0; k < len; ++k)
                note[(size_t) k] = (float) g.weighted ({ { 0, 4 }, { 2, 1.5f }, { -1, 1 }, { 4, 1 }, { -2, 0.7f }, { 1, 0.7f } });
            vels ({ VBeats, VHuman }); gates (0.3f, 0.6f);
            break;
        }
        case AChords:
            style = 6; rate = g.weighted ({ { 6, 3 }, { 9, 2 }, { 5, 1 } }); octaves = 1;
            setOn (g.pick ({ RClave, RTresillo, ROffbeat, RRumba, RHouse, RTwoStep, REu5 }));
            gates (0.2f, 0.45f); vels ({ VBeats, VOff }); gateParam = g.uni (60, 100);
            if (g.chance (0.4f)) swing = g.uni (10, 40);
            break;
        case ATrance:
            style = g.pick ({ 0, 2 }); rate = 9; octaves = g.pick ({ 2, 3 }); vels ({ VOff, VBeats });
            if (g.chance (0.4f)) setOn (RSkip);
            if (g.chance (0.5f))
            {
                p.length[Octave] = g.pick ({ 2, 4 });
                for (int k = 0; k < p.length[Octave]; ++k)
                    oct[(size_t) k] = k % 2 == 1 ? 1.0f : 0.0f;
            }
            gates (0.35f, 0.55f);
            break;
        case ATriplet:
        {
            rate = g.pick ({ 7, 10, 4 }); style = g.pick ({ 0, 1, 2, 3 }); octaves = g.pick ({ 1, 2, 3 });
            const int len = g.pick ({ 6, 12 });
            for (int l = 0; l < numLanes; ++l)
                p.length[(size_t) l] = len;
            velShape = VThrees; gates (0.35f, 0.7f);
            break;
        }
        case ARatchet:
        {
            style = g.pick ({ 0, 2, 5 }); rate = g.pick ({ 6, 9 }); octaves = g.pick ({ 1, 2 });
            setOn (g.pick ({ REu9, REu11, RAll }));
            const int hits = 2 + g.below (3);
            for (int h = 0; h < hits; ++h)
                ratchet[(size_t) g.below (16)] = (float) g.pick ({ 2, 2, 3, 4 });
            vels ({ VCresc, VBeats }); gates (0.3f, 0.5f);
            break;
        }
        case AGenerative:
            style = 5; rate = g.pick ({ 9, 6 }); octaves = g.pick ({ 2, 3 });
            for (int k = 1; k < maxSteps; ++k)
                chance[(size_t) k] = g.chance (0.35f) ? g.uni (0.45f, 0.8f) : 1.0f;
            for (int k = 0; k < maxSteps; ++k)
                if (g.chance (0.2f)) note[(size_t) k] = (float) g.pick ({ 2, 4, -1 });
            velShape = VHuman; gates (0.3f, 0.9f);
            if (g.chance (0.5f)) swing = g.uni (5, 30);
            break;
        case APoly:
        {
            style = g.pick ({ 0, 1, 2 }); rate = 9; octaves = g.pick ({ 1, 2, 3 });
            setOn (g.pick ({ REu9, REu11, REu13 }), g.below (3));
            p.length[On] = g.pick ({ 12, 14, 15, 16 });
            p.length[Octave] = g.pick ({ 3, 5, 7 });
            for (int k = 0; k < p.length[Octave]; ++k)
                oct[(size_t) k] = (float) g.weighted ({ { 0, 3 }, { 1, 2 }, { -1, 1 } });
            p.length[Velocity] = g.pick ({ 5, 6, 7 });
            velShape = VWave;
            p.length[Gate] = g.pick ({ 3, 4, 6 });
            gates (0.25f, 0.8f);
            break;
        }
        case ASlow:
            style = g.pick ({ 0, 1, 2, 3, 4 }); rate = g.pick ({ 3, 2, 6, 5 }); octaves = g.pick ({ 2, 3, 4 });
            gates (0.8f, 1.6f); gateParam = g.uni (100, 180); vels ({ VWave, VCresc });
            break;
        case AOctaves:
        {
            style = g.pick ({ 0, 1 }); rate = g.pick ({ 9, 6 }); octaves = 1;
            static const float jumps[][4] = { { 0, 1, 0, -1 }, { 0, 0, 1, 2 }, { -1, 0, 1, 0 }, { 0, 1, 1, 0 }, { 0, -1, 0, 1 } };
            const auto& j = jumps[g.below (5)];
            p.length[Octave] = g.pick ({ 4, 8 });
            for (int k = 0; k < p.length[Octave]; ++k)
                oct[(size_t) k] = j[k % 4] + (k >= 4 && g.chance (0.3f) ? 1.0f : 0.0f);
            velShape = VAlt; gates (0.3f, 0.6f);
            break;
        }
        case AGroove:
            style = g.pick ({ 0, 2, 4 }); rate = 9; swing = g.uni (25, 55); octaves = g.pick ({ 1, 2 });
            setOn (g.pick ({ RHouse, RTwoStep, RGallop, RSkip, REu11 }));
            vels ({ VOff, VHuman }); gates (0.3f, 0.6f);
            break;

        case SBass:
            rate = g.weighted ({ { 9, 3 }, { 6, 1 } });
            setOn (g.pick ({ RHouse, RGallop, REu5, REu7, RTresillo, RSkip, ROffbeat }));
            for (int k = 0; k < maxSteps; ++k)
            {
                note[(size_t) k] = (float) g.weighted ({ { 0, 6 }, { 4, 1.5f }, { 7, 1 }, { -3, 0.8f }, { -1, 0.6f }, { 2, 0.5f } });
                oct[(size_t) k] = g.chance (0.15f) ? (g.chance (0.6f) ? 1.0f : -1.0f) : 0.0f;
            }
            note[0] = 0.0f;
            vels ({ VBeats, VOff }); gates (0.3f, 0.7f);
            break;
        case SMelody:
        {
            rate = g.weighted ({ { 6, 2 }, { 9, 2 }, { 3, 1 } });
            const int len = g.pick ({ 8, 16 });
            melody (g, note, 8);
            for (int k = 8; k < 16; ++k)
                note[(size_t) k] = k < 14 ? note[(size_t) (k - 8)] + (g.chance (0.3f) ? (float) g.pick ({ 1, -1, 2 }) : 0.0f)
                                          : (float) g.pick ({ 0, 4, 2 });
            p.length[Note] = len;
            setOn (g.pick ({ REu11, RSkip, RAll, RGallop }));
            vels ({ VWave, VHuman }); gates (0.5f, 0.9f);
            break;
        }
        case SRepeat:
        {
            rate = g.weighted ({ { 9, 3 }, { 10, 1 }, { 11, 1 } });
            const int kind = g.below (3);
            const int other = g.pick ({ 7, 4, 2 });
            for (int k = 0; k < maxSteps; ++k)
                note[(size_t) k] = kind == 0 ? 0.0f : kind == 1 ? (k % 2 == 0 ? 0.0f : (float) other) : (k % 4 == 3 ? (float) other : 0.0f);
            vels ({ VBeats, VThrees, VCresc });
            if (g.chance (0.25f))
                for (int h = 0; h < 2; ++h)
                    ratchet[(size_t) g.below (16)] = (float) g.pick ({ 2, 3 });
            if (rate == 11)
                for (int k = 1; k < maxSteps; ++k)
                    chance[(size_t) k] = g.chance (0.4f) ? 0.6f : 1.0f;
            gates (0.2f, 0.5f);
            break;
        }
        case SAcid:
            rate = 9;
            setOn (g.pick ({ REu11, RAll, RSkip, RGallop }), g.below (2));
            for (int k = 0; k < maxSteps; ++k)
            {
                note[(size_t) k] = (float) g.weighted ({ { 0, 5 }, { 2, 1 }, { 3, 1 }, { 5, 0.8f }, { 7, 1 }, { -2, 0.8f } });
                oct[(size_t) k] = g.chance (0.25f) ? 1.0f : g.chance (0.1f) ? -1.0f : 0.0f;
                gate[(size_t) k] = g.chance (0.3f) ? g.uni (1.2f, 2.0f) : g.uni (0.3f, 0.5f);
                vel[(size_t) k] = g.chance (0.3f) ? (float) (120 + g.below (8)) : (float) (70 + g.below (20));
            }
            velShape = -1;
            break;
        case SBerlin:
        {
            rate = g.pick ({ 9, 10 });
            static const float ost[][8] = { { 0, 7, 4, 7, 0, 7, 5, 7 }, { 0, 4, 7, 4, 0, 4, 7, 9 }, { 0, 0, 7, 0, 4, 0, 7, 5 }, { 0, 2, 4, 7, 4, 2, 0, -3 } };
            const auto& o = ost[g.below (4)];
            const int len = g.pick ({ 8, 16 });
            for (int k = 0; k < len; ++k)
                note[(size_t) k] = o[k % 8] + (k >= 8 && g.chance (0.25f) ? 1.0f : 0.0f);
            p.length[Note] = len;
            if (g.chance (0.5f)) oct[0] = -1.0f;
            vels ({ VBeats, VAlt }); gates (0.5f, 0.8f);
            break;
        }
        case SRiff:
        {
            rate = g.pick ({ 9, 6 });
            int motif[4];
            for (auto& m : motif)
                m = g.pick ({ 0, 2, 4, 5, 7, -1, -3 });
            motif[0] = 0;
            for (int k = 0; k < maxSteps; ++k)
                note[(size_t) k] = (float) (k >= 12 ? g.pick ({ 0, 4, motif[k % 4] }) : motif[k % 4]);
            setOn (g.pick ({ RTresillo, RClave, RRumba, RHouse, REu7, REu9 }));
            if (g.chance (0.5f)) swing = g.uni (10, 35);
            vels ({ VBeats, VOff }); gates (0.3f, 0.7f);
            break;
        }
        case SRuns:
        {
            rate = g.pick ({ 9, 10 }); dir = g.pick ({ 0, 1, 2 });
            const int stride = g.pick ({ 1, 1, 2 });
            const int len = g.pick ({ 8, 12, 16 });
            for (int k = 0; k < maxSteps; ++k)
                note[(size_t) k] = (float) ((k * stride) % (len == 12 ? 12 : 8));
            for (int l = 0; l < numLanes; ++l)
                if (l == Note || l == Velocity)
                    p.length[(size_t) l] = len;
            vels ({ VCresc, VDecresc }); gates (0.4f, 0.6f);
            break;
        }
        case SPedal:
            rate = 9;
            {
                int d = g.pick ({ 2, 4 });
                for (int k = 0; k < maxSteps; ++k)
                {
                    if (k % 2 == 0)
                    {
                        note[(size_t) k] = 0.0f;
                        oct[(size_t) k] = k % 8 == 0 && g.chance (0.5f) ? -1.0f : 0.0f;
                    }
                    else
                    {
                        note[(size_t) k] = (float) d;
                        d = juce::jlimit (1, 11, d + g.pick ({ 1, -1, 2, -2, 1 }));
                    }
                }
            }
            velShape = VAlt; gates (0.4f, 0.7f);
            break;
        case SGenerative:
        {
            rate = g.pick ({ 9, 6 }); dir = g.pick ({ 0, 3 });
            int d = 0;
            for (int k = 0; k < maxSteps; ++k)
            {
                note[(size_t) k] = (float) d;
                d = juce::jlimit (-3, 9, d + g.pick ({ -2, -1, 1, 2, 0 }));
                chance[(size_t) k] = k == 0 ? 1.0f : g.uni (0.4f, 1.0f);
            }
            velShape = VHuman; gates (0.2f, 0.9f);
            break;
        }
        case SPoly:
        {
            rate = 9;
            setOn (g.pick ({ RAll, RSkip, REu11 }));
            p.length[Note] = g.pick ({ 5, 7, 6, 3 });
            for (int k = 0; k < p.length[Note]; ++k)
                note[(size_t) k] = (float) g.pick ({ 0, 2, 4, 7, 9 });
            p.length[Velocity] = g.pick ({ 3, 4, 6 });
            velShape = g.pick ({ VBeats, VAlt, VThrees });
            p.length[Gate] = g.pick ({ 5, 7 });
            gates (0.25f, 0.8f);
            break;
        }
        default:    // SChordTones
        {
            rate = g.pick ({ 7, 10, 9 });
            static const float shapes[][8] = { { 0, 2, 4, 7, 4, 2, 0, 2 }, { 0, 4, 7, 9, 7, 4, 0, 4 }, { 0, 2, 4, 2, 0, 2, 4, 7 }, { 0, 4, 2, 7, 4, 9, 7, 11 } };
            const auto& s = shapes[g.below (4)];
            const int len = g.pick ({ 4, 6, 8 });
            for (int k = 0; k < len; ++k)
                note[(size_t) k] = s[k];
            p.length[Note] = len;
            if (g.chance (0.5f))
                for (int k = 8; k < 16; ++k)
                    oct[(size_t) k] = 1.0f;
            velShape = VWave; gates (0.4f, 0.8f);
            break;
        }
    }
    if (velShape >= 0)
        velocity (g, vel, velShape, p.length[Velocity]);
    velShapeOut = velShape;

    out.values = { { P::ArpOn, 1.0f }, { P::ArpMode, (float) mode }, { P::ArpStyle, (float) style }, { P::SeqDir, (float) dir },
                   { P::ArpRate, (float) rate }, { P::ArpOctaves, (float) octaves }, { P::ArpSwing, swing }, { P::ArpGate, gateParam } };
    return out;
}

// The choices of an ARP · SEQ roll: how it plays, its lengths, its gates and chances coarsely (short, middle, long), and
// its rhythm, melody and octaves each in quarters (a phrase that differs all through counts four times, one that
// differs in a beat once).
Signature arpSignature (int recipe, int velShape, const ArpRoll& r)
{
    using namespace StepSeq;
    const auto& p = r.pattern;
    const auto value = [&r] (int param) { for (const auto& [k, v] : r.values) if (k == param) return v; return 0.0f; };
    // a lane in quarters of its sixteen steps (as it plays them: a shorter lane repeats), each a field
    const auto quarter = [&p] (int l, int q)
    {
        const int len = std::max (1, p.length[(size_t) l]);
        float v[4];
        for (int k = 0; k < 4; ++k)
            v[k] = p.value[(size_t) l][(size_t) ((q * 4 + k) % len)];
        return hashOf (v, 4, l);
    };
    const auto coarse = [&p] (int l, float a, float b)
    {
        float bins[maxSteps];
        for (int k = 0; k < maxSteps; ++k)
        {
            const float v = p.value[(size_t) l][(size_t) k];
            bins[k] = v < a ? 0.0f : v < b ? 1.0f : 2.0f;
        }
        return hashOf (bins, p.length[(size_t) l], l);
    };
    float lengths[numLanes];
    for (int l = 0; l < numLanes; ++l)
        lengths[l] = (float) p.length[(size_t) l];
    Signature s { recipe, (int) value (P::ArpMode), (int) value (P::ArpStyle), (int) value (P::SeqDir), (int) value (P::ArpRate),
                  (int) value (P::ArpOctaves), hashOf (lengths, numLanes), hashOf (p.value[Ratchet].data(), maxSteps), (int) (value (P::ArpSwing) / 20.0f),
                  (int) (value (P::ArpGate) / 50.0f), velShape, coarse (Gate, 0.4f, 0.85f), coarse (Chance, 0.6f, 0.95f) };
    for (int l : { (int) On, (int) Note, (int) Octave })
        for (int q = 0; q < 4; ++q)
            s.push_back (quarter (l, q));
    return s;
}

//==============================================================================
// STEP FX
using namespace StepFx;

// The value of a step giving `a` of its effect (0: none, 1: the most a roll asks of it), within what sounds musical.
float amount (int target, float a)
{
    a = juce::jlimit (0.0f, 1.0f, a);
    switch (target)
    {
        case LowPass:  return 1.0f - 0.58f * a;             // 20 kHz down to about 350 Hz
        case HighPass: return 0.62f * a;                    // 20 Hz up to about 1.4 kHz
        case BandPass: case Peak: case Notch: return 1.0f - 0.7f * a;
        case Volume:   return 1.0f - a;
        case Pan:      return 0.5f + 0.5f * a;              // to the right (left: 1 - this)
        case Width:    return 0.5f + 0.22f * a;             // wider, never more than about 1.6 times
        case EchoFeedback: return 0.7f * a;
        case Comb:     return 0.25f + 0.4f * a;
        default:       return a;
    }
}

void laneSetup (Lane& l, int target, int rate, int length, float depth, float glide = 0.0f)
{
    l = Lane();
    l.target = target;
    l.rate = rate;
    l.length = juce::jlimit (1, maxSteps, length);
    l.depth = depth;
    l.glide = glide;
    l.value.fill (neutralValue (target));
}

// Templates of a lane's values (their number is the lane's field in the signature).
enum Tpl { TRhythm = 0, TContour = 100, THits = 200, TStepped = 300 };
enum Contour { CUp, CDown, CTriangle, CSine, CSine2, CStairs, CAlternate, CHold, numContours };

float contourAt (int shape, int k, int n, float a0, float a1, const std::array<float, maxSteps>& held)
{
    const float x = n > 1 ? (float) k / (float) (n - 1) : 0.0f;
    float t;
    switch (shape)
    {
        case CUp:        t = x; break;
        case CDown:      t = 1.0f - x; break;
        case CTriangle:  t = 1.0f - std::abs (2.0f * x - 1.0f); break;
        case CSine:      t = 0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi * (float) k / (float) n); break;
        case CSine2:     t = 0.5f - 0.5f * std::cos (2.0f * juce::MathConstants<float>::twoPi * (float) k / (float) n); break;
        case CStairs:    t = std::floor (x * 3.999f) / 3.0f; break;
        case CAlternate: t = k % 2 == 0 ? 0.0f : 1.0f; break;
        default:         t = held[(size_t) k]; break;
    }
    return a0 + (a1 - a0) * t;
}

// Random levels held for 2 or 4 steps (the sample and hold contour).
std::array<float, maxSteps> heldLevels (Gen& g)
{
    std::array<float, maxSteps> held {};
    const int every = g.pick ({ 2, 4 });
    float h = 0.0f;
    for (int k = 0; k < maxSteps; ++k)
    {
        if (k % every == 0)
            h = g.uni (0, 1);
        held[(size_t) k] = h;
    }
    return held;
}

// Values over the lane from a contour between amounts a0 and a1. Returns the template.
int contour (Gen& g, Lane& l, int shape, float a0, float a1)
{
    const auto held = heldLevels (g);
    for (int k = 0; k < l.length; ++k)
        l.value[(size_t) k] = amount (l.target, contourAt (shape, k, l.length, a0, a1, held));
    return TContour + shape;
}

// The lane on the steps of a rhythm (amount onA) and between them (offA).
int rhythmic (Lane& l, int id, int rot, float onA, float offA)
{
    const auto r = rhythm (id, rot);
    for (int k = 0; k < l.length; ++k)
        l.value[(size_t) k] = amount (l.target, r[(size_t) (k % 16)] ? onA : offA);
    return TRhythm + id;
}

// The effect only on some steps (the rest neutral).
int hits (Lane& l, std::initializer_list<int> steps, float a, int id)
{
    for (int s : steps)
        if (s < l.length)
            l.value[(size_t) s] = amount (l.target, a);
    return THits + id;
}

// Anchura narrower and wider by turns, around as it is (0.35 to 0.65: never mono, never more than about 1.4 times).
int widthValues (Gen& g, Lane& l, int shape)
{
    const auto held = heldLevels (g);
    const float a = g.uni (0.5f, 1.0f);
    for (int k = 0; k < l.length; ++k)
        l.value[(size_t) k] = 0.5f + 0.15f * a * contourAt (shape, k, l.length, -1.0f, 1.0f, held);
    return TContour + 40 + shape;
}

void pan (Lane& l, int k, float a, bool left) { l.value[(size_t) k] = left ? 1.0f - amount (Pan, a) : amount (Pan, a); }

void envelope (Gen& g, Lane& l, float attackHi, float releaseHi)
{
    l.attack = g.uni (0.0f, attackHi);
    l.release = g.uni (0.0f, releaseHi);
    l.hold = 1.0f;
}

enum SfxRecipe { FTranceGate, FPump, FFilterSeq, FStutter, FDub, FReverbThrow, FAutoPan, FLofi, FRiser, FTexture, FDriveRhythm, FPitchSeq,
                 FMetallic, FEchoRhythm, FPolyrhythm, FSubtle, FGlitch, FWah, numSfxRecipes };

std::vector<std::pair<int, float>> sfxWeights (int flavour)
{
    std::vector<std::pair<int, float>> w;
    for (int r = 0; r < numSfxRecipes; ++r)
        w.push_back ({ r, 1.0f });
    const auto lean = [&w] (std::initializer_list<std::pair<int, float>> list)
    {
        for (auto& [r, x] : w)
            x = 0.1f;
        for (const auto& [r, x] : list)
            w[(size_t) r].second = x;
    };
    switch (flavour)
    {
        case Soft:       lean ({ { FSubtle, 3 }, { FAutoPan, 2 }, { FFilterSeq, 1.5f }, { FTexture, 1.5f }, { FReverbThrow, 1.5f }, { FWah, 1 }, { FTranceGate, 1 }, { FRiser, 0.7f } }); break;
        case Rhythmic:   lean ({ { FTranceGate, 3 }, { FStutter, 2 }, { FFilterSeq, 2 }, { FPump, 2 }, { FDub, 1.5f }, { FDriveRhythm, 1.5f }, { FGlitch, 1.5f }, { FEchoRhythm, 1.5f }, { FPolyrhythm, 1.5f } }); break;
        case Bass:       lean ({ { FPump, 3 }, { FFilterSeq, 3 }, { FDriveRhythm, 2 }, { FWah, 1.5f }, { FSubtle, 1 } }); break;
        case Lead:       lean ({ { FDub, 2 }, { FEchoRhythm, 2 }, { FFilterSeq, 2 }, { FPitchSeq, 1.5f }, { FAutoPan, 1.5f }, { FWah, 1.5f }, { FReverbThrow, 1.5f } }); break;
        case Ambient:    lean ({ { FTexture, 3 }, { FSubtle, 2 }, { FRiser, 2 }, { FAutoPan, 2 }, { FReverbThrow, 2 }, { FMetallic, 1 }, { FPolyrhythm, 1.5f } }); break;
        case Lofi:       lean ({ { FLofi, 4 }, { FStutter, 2 }, { FGlitch, 1.5f }, { FDriveRhythm, 1.5f } }); break;
        case Percussive: lean ({ { FStutter, 2 }, { FGlitch, 2 }, { FReverbThrow, 2 }, { FDub, 2 }, { FDriveRhythm, 2 }, { FMetallic, 1.5f }, { FPump, 1 } }); break;
        default: break;
    }
    return w;
}

// A lane's values in a template that suits its effect (the lane's own die, and the polyrhythms).
int laneValues (Gen& g, Lane& l)
{
    switch (l.target)
    {
        case Off: return -1;
        case Volume:
            return rhythmic (l, g.pick ({ REu11, REu13, RSkip, RGallop, RHouse, RTrance1, RTrance2, REu9 }), g.below (2) * 2, 0.0f, g.uni (0.6f, 1.0f));
        case Drive: case DelaySend: case ReverbSend: case Bitcrush: case Downsample: case Ring: case Chorus: case Flanger: case Exciter: case EchoFeedback:
            return rhythmic (l, g.pick ({ ROffbeat, RFloor, REu3, REu5, REu7, RTresillo, RClave, RRumba }), g.below (4), g.uni (0.45f, 0.9f), 0.0f);
        case Repeat:
        {
            const int from = g.pick ({ 12, 14, 8 });
            for (int k = from; k < 16 && k < l.length; ++k)
                l.value[(size_t) k] = 0.2f + 0.7f * (float) (k - from) / (float) std::max (1, 15 - from);
            return THits + from;
        }
        case Reverse: case Freeze: case HalfSpeed:
            return hits (l, { g.pick ({ 3, 7, 11, 15 }), g.pick ({ 6, 14 }) }, 1.0f, 1);
        case TapeStop:
            return hits (l, { 14, 15 }, 1.0f, 2);
        case EchoTime:
            for (int k = 0; k < l.length; ++k)
                l.value[(size_t) k] = k % 4 == 0 ? ((float) g.pick ({ 2, 4, 5, 6 }) + 0.5f) / 9.0f : 0.0f;
            return THits + 3;
        case Pitch:
        {
            const int set = g.below (4);
            static const int st[][4] = { { 0, 12, 0, 7 }, { 0, 0, 12, 0 }, { 0, 7, 12, 7 }, { 0, -12, 0, 5 } };
            for (int k = 0; k < l.length; ++k)
                l.value[(size_t) k] = 0.5f + (float) st[set][k % 4] / 24.0f;
            return TStepped + set;
        }
        case Pan:
        {
            // from left to right through the middle, as far as a
            const int shape = g.pick ({ CAlternate, CSine, CSine2, CHold });
            const float a = g.uni (0.3f, 0.7f);
            const auto held = heldLevels (g);
            for (int k = 0; k < l.length; ++k)
                l.value[(size_t) k] = juce::jlimit (0.0f, 1.0f, 0.5f + 0.5f * a * contourAt (shape, k, l.length, -1.0f, 1.0f, held));
            return TContour + 20 + shape;
        }
        case Width:
            return widthValues (g, l, g.pick ({ CAlternate, CSine, CStairs }));
        case Formant:
            for (int k = 0; k < l.length; ++k)
                l.value[(size_t) k] = g.pickf ({ 0.15f, 0.35f, 0.55f, 0.75f, 0.95f });
            return TStepped + 10;
        case Comb:
            for (int k = 0; k < l.length; ++k)
                l.value[(size_t) k] = g.pickf ({ 0.30f, 0.38f, 0.45f, 0.53f, 0.60f });
            return TStepped + 11;
        default:    // the filters and the phaser: a contour
            return contour (g, l, g.below (numContours), g.uni (0.1f, 0.35f), g.uni (0.5f, 0.85f));
    }
}

struct SfxBuild
{
    Gen& g;
    Pattern p;
    std::array<int, numLanes> tpl { -1, -1, -1 };
    Lane& lane (int k) { return p.lane[(size_t) k]; }
    void off (int k) { laneSetup (lane (k), Off, 5, 16, 1.0f); tpl[(size_t) k] = -1; }
};

Pattern makeSfxRecipe (Gen& g, int recipe, std::array<int, numLanes>& tpl)
{
    SfxBuild b { g, {} };
    for (int k = 0; k < numLanes; ++k)
        b.off (k);
    auto& L0 = b.lane (0);
    auto& L1 = b.lane (1);
    auto& L2 = b.lane (2);
    auto& t = b.tpl;

    switch (recipe)
    {
        case FTranceGate:
        {
            const int rate = g.weighted ({ { 5, 6 }, { 6, 1.5f }, { 7, 1 } });
            laneSetup (L0, Volume, rate, g.pick ({ 16, 32 }), 1.0f);
            const float cut = g.uni (0.75f, 1.0f);
            t[0] = rhythmic (L0, g.pick ({ REu11, REu13, RSkip, RGallop, RHouse, RTrance1, RTrance2, REu9 }), g.below (2) * 2, 0.0f, cut);
            if (L0.length == 32)        // the second bar answers the first: a few steps the other way round
                for (int k = 17; k < 32; ++k)
                    if (g.chance (0.2f)) L0.value[(size_t) k] = L0.value[(size_t) k] > 0.99f ? amount (Volume, cut) : 1.0f;
            L0.attack = g.uni (0.04f, 0.12f); L0.release = g.uni (0.05f, 0.2f); L0.hold = 1.0f;
            if (g.chance (0.6f))
            {
                laneSetup (L1, LowPass, 5, 64, g.uni (0.7f, 1.0f), g.uni (0.6f, 1.0f));
                t[1] = contour (g, L1, g.pick ({ CTriangle, CUp, CSine }), g.uni (0.1f, 0.3f), g.uni (0.55f, 0.75f));
            }
            if (g.chance (0.35f))
            {
                laneSetup (L2, Pan, 3, 2, g.uni (0.3f, 0.6f), g.uni (0.2f, 0.5f));
                pan (L2, 0, 1.0f, true); pan (L2, 1, 1.0f, false);
                t[2] = TStepped + 20;
            }
            if (g.chance (0.25f))
                L0.swing = L1.swing = g.uni (0.15f, 0.35f);
            break;
        }
        case FPump:
        {
            const int rate = g.weighted ({ { 2, 3 }, { 3, 1 } });
            laneSetup (L0, Volume, rate, rate == 2 ? 4 : 8, 1.0f);
            const float duck = g.uni (0.55f, 0.85f);
            for (int k = 0; k < L0.length; ++k)
                L0.value[(size_t) k] = amount (Volume, duck);
            L0.attack = 0.0f; L0.hold = g.uni (0.0f, 0.1f); L0.release = g.uni (0.45f, 0.8f);
            t[0] = THits + 50;
            if (g.chance (0.4f))
            {
                laneSetup (L1, HighPass, rate, L0.length, 1.0f);
                for (int k = 0; k < L1.length; ++k)
                    L1.value[(size_t) k] = amount (HighPass, g.uni (0.15f, 0.35f));
                L1.attack = 0.0f; L1.hold = 0.0f; L1.release = g.uni (0.5f, 0.8f);
                t[1] = THits + 51;
            }
            if (g.chance (0.35f))
            {
                laneSetup (L2, g.pick ({ Width, DelaySend }), 5, 16, g.uni (0.5f, 0.8f));
                t[2] = L2.target == Width ? widthValues (g, L2, CAlternate) : rhythmic (L2, ROffbeat, 0, g.uni (0.5f, 0.8f), 0.0f);
            }
            break;
        }
        case FFilterSeq:
        {
            const int target = g.weighted ({ { LowPass, 7 }, { BandPass, 2 }, { Peak, 1 } });
            laneSetup (L0, target, g.pick ({ 5, 3, 6 }), g.pick ({ 16, 8, 12, 32 }), g.uni (0.7f, 1.0f), g.uni (0.0f, 0.35f));
            t[0] = contour (g, L0, g.pick ({ CHold, CStairs, CAlternate, CSine2 }), g.uni (0.1f, 0.3f), g.uni (0.55f, 0.85f));
            if (g.chance (0.5f))
            {
                laneSetup (L1, Drive, 5, 16, g.uni (0.6f, 0.85f));
                t[1] = rhythmic (L1, g.pick ({ RFloor, ROffbeat, REu5 }), 0, g.uni (0.3f, 0.6f), 0.0f);
            }
            if (g.chance (0.4f))
            {
                const bool panLane = g.chance (0.5f);
                laneSetup (L2, panLane ? Pan : Volume, 5, panLane ? 32 : 16, panLane ? g.uni (0.3f, 0.5f) : 1.0f, panLane ? 0.8f : 0.0f);
                t[2] = panLane ? laneValues (g, L2) : rhythmic (L2, g.pick ({ RSkip, REu13 }), 0, 0.0f, g.uni (0.3f, 0.5f));
            }
            break;
        }
        case FStutter:
        {
            laneSetup (L0, Repeat, 5, g.pick ({ 16, 32 }), 1.0f);
            const int fill = g.below (4);
            const int last = L0.length - 1;
            switch (fill)
            {
                case 0:  for (int k = last - 3; k <= last; ++k) L0.value[(size_t) k] = 0.3f + 0.2f * (float) (k - last + 3); break;
                case 1:  L0.value[(size_t) (last - 1)] = 0.5f; L0.value[(size_t) last] = 0.9f; break;
                case 2:  for (int k : { 6, 7, 14, 15 }) if (k <= last) L0.value[(size_t) k] = g.uni (0.15f, 0.95f); break;
                default: for (int k : { 3, 11 }) L0.value[(size_t) k] = g.uni (0.3f, 0.7f); L0.value[(size_t) last] = 0.9f; break;
            }
            t[0] = THits + fill;
            if (g.chance (0.75f))
            {
                const bool stop = g.chance (0.3f);
                laneSetup (L1, stop ? TapeStop : Reverse, 5, L0.length, 1.0f);
                t[1] = stop ? hits (L1, { last }, 1.0f, 2) : hits (L1, { g.pick ({ 7, 4, 10 }) }, 1.0f, 3);
            }
            if (g.chance (0.5f))
            {
                laneSetup (L2, g.pick ({ Bitcrush, Downsample }), 5, 16, g.uni (0.7f, 1.0f));
                t[2] = rhythmic (L2, g.pick ({ REu3, REu5 }), g.below (4), g.uni (0.45f, 0.8f), 0.0f);
            }
            break;
        }
        case FDub:
        {
            laneSetup (L0, DelaySend, 5, g.pick ({ 16, 32 }), g.uni (0.7f, 1.0f));
            t[0] = g.chance (0.5f) ? rhythmic (L0, g.pick ({ ROffbeat, RTresillo, REu3 }), 0, g.uni (0.6f, 1.0f), 0.0f)
                                   : hits (L0, { 6, 14 }, g.uni (0.7f, 1.0f), 4);
            L0.release = g.uni (0.0f, 0.3f);
            laneSetup (L1, EchoFeedback, 5, L0.length, 1.0f);
            t[1] = hits (L1, { L0.length - 4, L0.length - 3, L0.length - 2, L0.length - 1 }, g.uni (0.4f, 0.8f), 5);
            if (g.chance (0.6f))
            {
                laneSetup (L2, g.pick ({ HighPass, LowPass }), 5, 64, g.uni (0.5f, 0.9f), 1.0f);
                t[2] = contour (g, L2, g.pick ({ CTriangle, CSine }), 0.0f, g.uni (0.3f, 0.6f));
            }
            break;
        }
        case FReverbThrow:
        {
            laneSetup (L0, ReverbSend, 5, g.pick ({ 16, 32 }), g.uni (0.7f, 1.0f));
            const int where = g.below (3);
            t[0] = where == 0 ? hits (L0, { 4, 12 }, g.uni (0.6f, 1.0f), 6) : where == 1 ? hits (L0, { L0.length - 1 }, 1.0f, 7)
                                                                               : hits (L0, { 7, L0.length - 1 }, g.uni (0.7f, 1.0f), 8);
            L0.attack = 0.0f; L0.release = g.uni (0.1f, 0.3f);
            if (g.chance (0.6f))
            {
                laneSetup (L1, Volume, 5, 16, 1.0f);
                t[1] = rhythmic (L1, g.pick ({ RSkip, REu13, REu11 }), 0, 0.0f, g.uni (0.3f, 0.5f));
                L1.attack = 0.05f; L1.release = 0.1f;
            }
            if (g.chance (0.4f))
            {
                laneSetup (L2, HighPass, 5, L0.length, 1.0f);
                for (int k = 0; k < L0.length; ++k)
                    if (L0.value[(size_t) k] > 0.0f) L2.value[(size_t) k] = amount (HighPass, g.uni (0.2f, 0.4f));
                t[2] = THits + 60;
            }
            break;
        }
        case FAutoPan:
        {
            laneSetup (L0, Pan, g.pick ({ 3, 5 }), g.pick ({ 2, 4, 8, 16 }), g.uni (0.35f, 0.75f), g.uni (0.0f, 0.6f));
            const int kind = g.below (3);
            for (int k = 0; k < L0.length; ++k)
            {
                const bool left = kind == 0 ? k % 2 == 0 : kind == 1 ? (k / 2) % 2 == 0 : std::sin (juce::MathConstants<float>::twoPi * (float) k / (float) L0.length) < 0.0f;
                pan (L0, k, kind == 2 ? std::abs (std::sin (juce::MathConstants<float>::twoPi * (float) k / (float) L0.length)) : 1.0f, left);
            }
            t[0] = TStepped + 30 + kind;
            if (g.chance (0.5f))
            {
                laneSetup (L1, Width, 5, g.pick ({ 8, 16 }), 1.0f);
                t[1] = widthValues (g, L1, g.pick ({ CAlternate, CStairs, CSine }));
            }
            if (g.chance (0.4f))
            {
                laneSetup (L2, g.pick ({ Chorus, Flanger }), 5, 16, g.uni (0.6f, 1.0f));
                t[2] = rhythmic (L2, g.pick ({ REu5, RFloor, ROffbeat }), 0, g.uni (0.4f, 0.8f), 0.0f);
            }
            break;
        }
        case FLofi:
        {
            laneSetup (L0, g.pick ({ Bitcrush, Downsample }), 5, 16, g.uni (0.7f, 1.0f));
            t[0] = rhythmic (L0, g.pick ({ REu5, REu7, RClave, ROffbeat }), g.below (4), g.uni (0.45f, 0.8f), 0.0f);
            const bool stop = g.chance (0.4f);
            laneSetup (L1, stop ? TapeStop : HalfSpeed, 5, g.pick ({ 16, 32 }), 1.0f);
            if (stop)
            {
                L1.value[(size_t) (L1.length - 2)] = 1.0f; L1.value[(size_t) (L1.length - 1)] = 1.0f;
                L1.tie[(size_t) (L1.length - 2)] = 1;
                t[1] = THits + 70;
            }
            else
                t[1] = hits (L1, { L1.length - 4, L1.length - 3 }, 1.0f, 71);
            if (g.chance (0.7f))
            {
                laneSetup (L2, LowPass, 5, g.pick ({ 32, 64 }), 1.0f, 1.0f);
                t[2] = contour (g, L2, g.pick ({ CSine, CTriangle }), g.uni (0.1f, 0.2f), g.uni (0.3f, 0.5f));
            }
            break;
        }
        case FRiser:
        {
            const int len = g.pick ({ 64, 32 });
            if (g.chance (0.6f))
            {
                laneSetup (L0, HighPass, 5, len, 1.0f, 1.0f);
                t[0] = contour (g, L0, CUp, 0.0f, g.uni (0.6f, 0.9f));
                for (int k = 0; k < len; ++k)       // slower at first, faster at the end
                    L0.value[(size_t) k] = amount (HighPass, std::pow ((float) k / (float) (len - 1), 1.8f) * 0.85f);
                laneSetup (L1, g.pick ({ ReverbSend, DelaySend }), 5, len, 1.0f, 1.0f);
                t[1] = contour (g, L1, CUp, 0.0f, g.uni (0.5f, 0.8f));
                if (g.chance (0.6f))
                {
                    laneSetup (L2, Repeat, 5, len, 1.0f);
                    for (int k = len - 4; k < len; ++k)
                        L2.value[(size_t) k] = 0.3f + 0.2f * (float) (k - len + 4);
                    t[2] = THits + 80;
                }
            }
            else
            {
                laneSetup (L0, LowPass, 5, len, 1.0f, 1.0f);
                t[0] = contour (g, L0, CUp, 0.0f, g.uni (0.6f, 0.85f)) + 10;
                laneSetup (L1, EchoFeedback, 5, len, 1.0f, 1.0f);
                t[1] = contour (g, L1, CUp, 0.0f, g.uni (0.5f, 0.9f));
                if (g.chance (0.6f))
                {
                    laneSetup (L2, TapeStop, 5, len, 1.0f);
                    L2.value[(size_t) (len - 2)] = 1.0f; L2.value[(size_t) (len - 1)] = 1.0f;
                    L2.tie[(size_t) (len - 2)] = 1;
                    t[2] = THits + 81;
                }
            }
            break;
        }
        case FTexture:
        {
            laneSetup (L0, Freeze, g.pick ({ 5, 3 }), g.pick ({ 16, 32 }), 1.0f);
            const int n = 1 + g.below (3);
            for (int h = 0; h < n; ++h)
            {
                const int s = g.below (L0.length);
                L0.value[(size_t) s] = 1.0f;
                L0.gate[(size_t) s] = g.uni (0.6f, 1.0f);
                if (g.chance (0.5f) && s + 1 < L0.length) { L0.tie[(size_t) s] = 1; L0.value[(size_t) (s + 1)] = 1.0f; }
            }
            t[0] = THits + 90 + n;
            laneSetup (L1, Formant, g.pick ({ 3, 5 }), g.pick ({ 8, 16 }), g.uni (0.6f, 1.0f), g.uni (0.3f, 0.7f));
            t[1] = laneValues (g, L1);
            if (g.chance (0.7f))
            {
                laneSetup (L2, Phaser, 5, g.pick ({ 16, 32 }), g.uni (0.5f, 0.9f), 0.5f);
                t[2] = contour (g, L2, g.pick ({ CSine, CTriangle }), 0.2f, 0.9f);
            }
            break;
        }
        case FDriveRhythm:
        {
            const int id = g.pick ({ RFloor, ROffbeat, REu5, RClave, RTresillo });
            const int rot = g.below (2) * 2;
            laneSetup (L0, Drive, 5, 16, g.uni (0.6f, 0.85f));
            t[0] = rhythmic (L0, id, rot, g.uni (0.35f, 0.7f), 0.0f);
            laneSetup (L1, LowPass, 5, 16, 1.0f);
            rhythmic (L1, id, rot, g.uni (0.2f, 0.4f), 0.0f);
            t[1] = TRhythm + 40 + id;
            if (g.chance (0.4f))
            {
                laneSetup (L2, Exciter, 5, 16, g.uni (0.6f, 1.0f));
                const auto r = rhythm (id, rot);
                for (int k = 0; k < 16; ++k)
                    L2.value[(size_t) k] = r[(size_t) k] ? 0.0f : (k % 2 == 1 ? g.uni (0.4f, 0.8f) : 0.0f);
                t[2] = TRhythm + 60 + id;
            }
            break;
        }
        case FPitchSeq:
        {
            laneSetup (L0, Pitch, g.pick ({ 3, 2, 5 }), g.pick ({ 8, 16 }), 1.0f);
            static const int sets[][4] = { { 0, 12, 0, 12 }, { 0, 7, 0, 7 }, { 0, 12, 7, 0 }, { 0, -12, 0, 0 }, { 0, 5, 7, 12 }, { 0, 0, 0, 12 } };
            const int s = g.below (6);
            for (int k = 0; k < L0.length; ++k)
                L0.value[(size_t) k] = 0.5f + (float) sets[s][k % 4] / 24.0f;
            if (g.chance (0.5f))
                for (int k = 0; k < L0.length; ++k)
                    L0.gate[(size_t) k] = g.uni (0.5f, 1.0f);
            L0.attack = 0.02f; L0.release = 0.05f;
            t[0] = TStepped + 40 + s;
            if (g.chance (0.5f))
            {
                laneSetup (L1, DelaySend, L0.rate, L0.length, 1.0f);
                for (int k = 0; k < L0.length; ++k)
                    if (sets[s][k % 4] != 0) L1.value[(size_t) k] = g.uni (0.4f, 0.7f);
                t[1] = THits + 100 + s;
            }
            if (g.chance (0.3f))
            {
                laneSetup (L2, LowPass, 5, 32, g.uni (0.5f, 0.8f), 1.0f);
                t[2] = contour (g, L2, CTriangle, 0.0f, 0.4f);
            }
            break;
        }
        case FMetallic:
        {
            laneSetup (L0, Comb, g.pick ({ 3, 5 }), g.pick ({ 8, 16 }), g.uni (0.4f, 0.7f), g.uni (0.0f, 0.3f));
            t[0] = laneValues (g, L0);
            laneSetup (L1, Ring, 5, 16, g.uni (0.5f, 0.8f));
            t[1] = rhythmic (L1, g.pick ({ REu3, REu5 }), g.below (4), g.uni (0.25f, 0.6f), 0.0f);
            if (g.chance (0.5f))
            {
                laneSetup (L2, HighPass, 5, 16, 1.0f);
                for (int k = 0; k < 16; ++k)
                    L2.value[(size_t) k] = amount (HighPass, 0.18f);
                t[2] = THits + 110;
            }
            break;
        }
        case FEchoRhythm:
        {
            const bool beats = g.chance (0.6f);
            laneSetup (L0, EchoTime, beats ? 2 : 3, beats ? 4 : 8, 1.0f);
            for (int k = 0; k < L0.length; ++k)
                L0.value[(size_t) k] = g.chance (0.2f) ? 0.0f : ((float) g.pick ({ 2, 3, 4, 5, 6, 7, 8 }) + 0.5f) / 9.0f;
            L0.value[0] = (4.0f + 0.5f) / 9.0f;
            t[0] = TStepped + 50 + (beats ? 1 : 0);
            laneSetup (L1, EchoFeedback, 5, 16, 1.0f);
            t[1] = rhythmic (L1, g.pick ({ REu3, ROffbeat, RTresillo }), 0, g.uni (0.3f, 0.6f), 0.0f);
            if (g.chance (0.5f))
            {
                laneSetup (L2, Pan, 3, 2, g.uni (0.3f, 0.5f));
                pan (L2, 0, 1.0f, true); pan (L2, 1, 1.0f, false);
                t[2] = TStepped + 20;
            }
            break;
        }
        case FPolyrhythm:
        {
            std::vector<int> targets { LowPass, Pan, Volume, Width, Phaser, Chorus, HighPass, Formant };
            std::vector<int> lengths { 3, 5, 7, 6, 12 };
            for (int k = 0; k < numLanes; ++k)
            {
                const int ti = g.below ((int) targets.size()), li = g.below ((int) lengths.size());
                laneSetup (b.lane (k), targets[(size_t) ti], 5, lengths[(size_t) li], g.uni (0.4f, 0.8f), g.uni (0.0f, 0.5f));
                targets.erase (targets.begin() + ti);
                lengths.erase (lengths.begin() + li);
                auto& l = b.lane (k);
                if (l.target == Volume)
                {
                    for (int s = 0; s < l.length; ++s)
                        l.value[(size_t) s] = s == 0 ? 1.0f : amount (Volume, g.chance (0.5f) ? g.uni (0.35f, 0.6f) : 0.0f);
                    t[(size_t) k] = THits + 120;
                }
                else
                    t[(size_t) k] = laneValues (g, l);
            }
            break;
        }
        case FSubtle:
        {
            const int lanes = 1 + g.below (2);
            std::vector<int> targets { LowPass, Pan, Width, Chorus, Exciter, Phaser };
            for (int k = 0; k < lanes; ++k)
            {
                const int ti = g.below ((int) targets.size());
                auto& l = b.lane (k);
                laneSetup (l, targets[(size_t) ti], 5, g.pick ({ 16, 32, 64 }), g.uni (0.3f, 0.6f), g.uni (0.3f, 1.0f));
                targets.erase (targets.begin() + ti);
                t[(size_t) k] = l.target == Chorus || l.target == Exciter ? rhythmic (l, g.pick ({ RFloor, ROffbeat, REu5 }), 0, g.uni (0.3f, 0.5f), 0.0f)
                              : l.target == LowPass ? contour (g, l, g.pick ({ CTriangle, CSine }), 0.0f, g.uni (0.15f, 0.3f))
                                                    : laneValues (g, l);
            }
            break;
        }
        case FGlitch:
        {
            const int rate = g.pick ({ 7, 5 });
            laneSetup (L0, Repeat, rate, 16, 1.0f);
            const auto r = rhythm (g.pick ({ REu3, REu5 }), g.below (16));
            for (int k = 0; k < 16; ++k)
                if (r[(size_t) k]) L0.value[(size_t) k] = g.uni (0.15f, 0.95f);
            t[0] = THits + 130;
            laneSetup (L1, Pan, rate, 16, g.uni (0.5f, 0.8f));
            for (int k = 0; k < 16; ++k)
                pan (L1, k, g.uni (0.0f, 1.0f), g.chance (0.5f));
            t[1] = TStepped + 60;
            laneSetup (L2, g.pick ({ Bitcrush, Downsample, Reverse }), rate, 16, g.uni (0.7f, 1.0f));
            t[2] = L2.target == Reverse ? hits (L2, { g.below (16) }, 1.0f, 131) : rhythmic (L2, g.pick ({ REu3, REu5 }), g.below (16), g.uni (0.45f, 0.85f), 0.0f);
            break;
        }
        default:        // FWah
        {
            laneSetup (L0, g.pick ({ BandPass, Peak, Notch }), 5, 16, g.uni (0.7f, 1.0f), g.uni (0.4f, 0.8f));
            const auto r = rhythm (g.pick ({ RFloor, ROffbeat, REu5, RTresillo, RHouse }), 0);
            for (int k = 0; k < 16; ++k)
                L0.value[(size_t) k] = amount (L0.target, r[(size_t) k] ? g.uni (0.6f, 0.8f) : g.uni (0.2f, 0.4f));
            L0.swing = g.uni (0.1f, 0.4f);
            t[0] = TRhythm + 80;
            if (g.chance (0.6f))
            {
                laneSetup (L1, Formant, 5, g.pick ({ 8, 16 }), g.uni (0.5f, 0.9f), 0.5f);
                t[1] = laneValues (g, L1);
                L1.swing = L0.swing;
            }
            if (g.chance (0.4f))
            {
                laneSetup (L2, Volume, 5, 16, 1.0f);
                t[2] = rhythmic (L2, g.pick ({ RSkip, REu13 }), 0, 0.0f, g.uni (0.3f, 0.5f));
                L2.swing = L0.swing;
            }
            break;
        }
    }
    tpl = t;
    return b.p;
}

Signature sfxSignature (int recipe, const Pattern& p, const std::array<int, numLanes>& tpl)
{
    Signature s { recipe };
    for (int k = 0; k < numLanes; ++k)
    {
        const auto& l = p.lane[(size_t) k];
        s.push_back (l.target);
        s.push_back (l.target == Off ? -1 : l.rate);
        s.push_back (l.target == Off ? -1 : l.length);
        s.push_back (tpl[(size_t) k]);
        s.push_back (l.target == Off ? -1 : hashOf (l.value.data(), l.length) % 97);
    }
    s.push_back (juce::roundToInt (p.lane[0].swing * 5.0f));
    s.push_back (p.xy[0] * 100 + p.xy[2]);
    return s;
}

//==============================================================================
// The deck
juce::File& storeOverride()
{
    static juce::File f;
    return f;
}

juce::PropertiesFile::Options storeOptions()
{
    juce::PropertiesFile::Options o;
    o.applicationName = "Reanima";
    o.folderName = "Blackpanda/Reanima";
    o.filenameSuffix = ".dados";
    o.osxLibrarySubFolder = "Application Support";
    o.millisecondsBeforeSaving = -1;
    return o;
}

// One at a time with the file of the dice: among the Reanimas of this program (the lock between programs lets in any thread of
// the one that has it) and then among programs (SEQ-07, 27-12-2026). Another program is waited for two seconds at most.
struct StoreTurn
{
    StoreTurn() : inside (mutex()), mine (between().enter (2000)) {}
    ~StoreTurn() { if (mine) between().exit(); }
    static std::mutex& mutex() { static std::mutex m; return m; }
    static juce::InterProcessLock& between() { static juce::InterProcessLock lock ("ReanimaDados"); return lock; }
    const std::lock_guard<std::mutex> inside;
    const bool mine;
};

std::vector<int> shuffled (juce::int64 seed, int n)
{
    std::vector<int> v ((size_t) n);
    std::iota (v.begin(), v.end(), 0);
    juce::Random r (seed);
    for (int i = n - 1; i > 0; --i)
        std::swap (v[(size_t) i], v[(size_t) r.nextInt (i + 1)]);
    return v;
}

// The catalogue's print: a different list of rolls (a new version of the recipes) starts a new cycle.
juce::int64 printOf (const std::vector<int>& list, int kind)
{
    juce::uint64 h = 1469598103934665603ULL ^ (juce::uint64) (juce::int64) kind;     // (without sign: it goes over, UB-01)
    for (int i : list)
        h = (h ^ (juce::uint64) (juce::int64) i) * 1099511628211ULL;
    return (juce::int64) (h & 0x7fffffffffffffffULL);
}
} // namespace

//==============================================================================
int cycleLength (int kind) noexcept { return isGlobalDeck (kind) ? 1000 : 500; }
int minDifference (int) noexcept { return 3; }

int globalDeck (int risk) noexcept { return risk == RiskSoft ? (int) DeckSoft : risk == RiskWild ? (int) DeckWild : (int) Global; }
int riskOf (int deck) noexcept { return deck == DeckSoft ? (int) RiskSoft : deck == DeckWild ? (int) RiskWild : deck == Global ? (int) RiskMusical : -1; }
const char* riskName (int risk) noexcept
{
    static const char* names[] = { "Suave", "Musical", "Salvaje" };
    return names[juce::jlimit (0, numRisks - 1, risk)];
}

const char* kindName (int kind) noexcept
{
    static const char* names[] = { "general", "fx", "arpseq", "stepfx", "general_suave", "general_salvaje" };
    return names[juce::jlimit (0, numDecks - 1, kind)];
}

FxRoll makeFx (juce::Random& rng, int flavour, Signature* sig, int maxMain)
{
    Gen g { rng };
    FxBuild b { g, maxMain, {} };
    const int recipe = g.weighted (fxWeights (flavour));
    switch (recipe)
    {
        case Polish:
            b.addEq (0, g.pick ({ EqClean, EqWarm, EqBright }));
            b.addComp (0, false);
            if (g.chance (0.5f)) b.addMod (0, Fx::Chorus);
            b.addReverb (1, g.pick ({ Room, Plate }));
            b.send (1, 0.15f, 0.3f);
            if (g.chance (0.3f)) { b.addDelay (2, Straight); b.send (2, 0.1f, 0.2f); }
            break;
        case Hall_:
            if (g.chance (0.4f)) b.addEq (0, g.pick ({ EqClean, EqWarm }));
            if (g.chance (0.3f)) b.addMod (0, Fx::Chorus);
            b.addReverb (0, g.pick ({ Room, Plate, Hall }));
            if (g.chance (0.4f)) { b.addDelay (1, g.pick ({ PingPong, Slap })); b.send (1, 0.1f, 0.25f); }
            break;
        case Echo:
        {
            const bool filterFirst = g.chance (0.4f);
            if (filterFirst) b.addFilter (0, g.pick ({ FTone, FBand }));
            b.addDelay (0, g.pick ({ Straight, PingPong, Tap, Poly }));
            if (g.chance (0.5f)) b.addReverb (0, g.pick ({ Room, Plate }));
            break;
        }
        case Modulation:
        {
            const bool timeFirst = g.chance (0.3f);
            b.order (timeFirst ? 1 : 0);
            const int mod = b.anyMod();
            const bool echo = g.chance (0.5f);
            if (timeFirst) echo ? b.addDelay (0, g.pick ({ Straight, PingPong })) : b.addReverb (0, g.pick ({ Plate, Room }));
            b.addMod (0, mod);
            if (g.chance (0.4f)) b.addEq (0, g.pick ({ EqClean, EqWarm }));
            if (! timeFirst) echo ? b.addDelay (0, g.pick ({ Straight, PingPong })) : b.addReverb (0, g.pick ({ Plate, Room }));
            break;
        }
        case Warmth:
        {
            const bool eqFirst = g.chance (0.3f);
            b.order (eqFirst ? 1 : 0);
            if (eqFirst) b.addEq (0, EqWarm);
            b.addDist (0, Warm);
            if (! eqFirst) b.addEq (0, EqWarm);
            if (g.chance (0.5f)) b.addComp (0, false);
            b.addReverb (1, g.pick ({ Plate, Hall }));
            b.send (1, 0.12f, 0.3f);
            break;
        }
        case Aggressive:
            if (g.chance (0.35f)) b.addPhaseDist (0); else b.addDist (0, Harsh);
            b.addEq (0, g.pick ({ EqScoop, EqClean }));
            b.addComp (0, true);
            if (g.chance (0.3f)) b.addMod (0, Fx::Phaser);
            break;
        case LoFi:
            b.addDist (0, Crushed);
            b.addFilter (0, g.pick ({ FBand, FTone }));
            b.add (0, Fx::Chorus, g.uni (0.3f, 0.6f), { { 0, g.logu (0.15f, 0.6f) }, { 1, g.uni (8, 15) }, { 2, g.uni (12, 22) }, { 3, g.uni (0.4f, 0.8f) }, { 5, g.logu (3000, 7000) } });
            if (g.chance (0.6f)) b.addReverb (0, Room);
            break;
        case Experimental:
        {
            const int core = g.below (3);
            if (core == 0) b.addBode (0, true); else if (core == 1) b.addFilter (0, FComb); else b.addPhaseDist (0);
            b.addDelay (0, g.pick ({ Poly, PingPong }));
            if (g.chance (0.5f)) b.addReverb (0, Hall);
            if (g.chance (0.4f)) { b.addMod (1, Fx::Flanger); b.addReverb (1, Huge); b.send (1, 0.12f, 0.25f); }
            break;
        }
        case Parallel:
            if (g.chance (0.6f)) b.addEq (0, EqClean);
            if (g.chance (0.6f)) b.addComp (0, false);
            b.addDist (1, g.pick ({ Warm, Harsh }));
            b.addEq (1, g.pick ({ EqScoop, EqPhone, EqWarm }));
            b.send (1, 0.2f, 0.4f);
            if (g.chance (0.6f)) { b.addReverb (2, g.pick ({ Hall, Huge })); b.send (2, 0.12f, 0.3f); }
            break;
        case MovingFilter:
            b.addFilter (0, FMorph);
            b.addMod (0, g.pick ({ Fx::Phaser, Fx::Chorus }));
            b.addDelay (0, g.pick ({ Straight, PingPong }));
            break;
        case Wide:
            b.addMod (0, g.pick ({ Fx::HyperDim, Fx::Chorus }));
            b.addUtility (0);
            b.add (0, Fx::Delay, g.uni (0.12f, 0.25f), delay (g, PingPong));
            b.variant (200 + PingPong);
            if (g.chance (0.4f)) { b.addReverb (1, Plate); b.send (1, 0.12f, 0.25f); }
            break;
        case Ambience:
            b.addMod (0, g.pick ({ Fx::Chorus, Fx::HyperDim }));
            b.addReverb (0, Huge);
            if (g.chance (0.5f)) b.addEq (0, EqClean);
            if (g.chance (0.6f)) { b.addDelay (1, g.pick ({ PingPong, Straight })); b.send (1, 0.15f, 0.3f); }
            break;
        case Radio:
            if (g.chance (0.6f)) b.addEq (0, EqPhone); else b.addFilter (0, FBand);
            b.addDist (0, Warm);
            if (g.chance (0.6f)) b.addReverb (0, Room);
            break;
        case Dub:
            b.add (0, Fx::Filter, 1.0f, { { 0, 1 }, { 1, 0 }, { 2, (float) g.below (5) }, { 3, g.logu (120, 400) }, { 4, g.uni (0.05f, 0.3f) } });
            b.variant (550);
            b.addDelay (0, g.pick ({ Tap, Straight }));
            b.addReverb (1, g.pick ({ Hall, Huge }));
            b.send (1, 0.15f, 0.3f);
            if (g.chance (0.4f)) { b.addMod (2, Fx::Phaser); b.send (2, 0.1f, 0.25f); }
            break;
        case Shine:
            b.addEq (0, EqBright);
            if (g.chance (0.6f)) b.addComp (0, g.chance (0.3f));
            b.addMod (0, g.pick ({ Fx::Phaser, Fx::Chorus, Fx::HyperDim }));
            b.addReverb (0, g.pick ({ Plate, Room }));
            if (g.chance (0.4f)) { b.addDelay (1, g.pick ({ Straight, PingPong })); b.send (1, 0.1f, 0.2f); }
            break;
        case SubtleMotion:
            if (g.chance (0.5f)) b.addBode (0, false); else b.add (0, Fx::Phaser, g.uni (0.2f, 0.4f), phaser (g));
            if (g.chance (0.4f)) b.addEq (0, g.pick ({ EqClean, EqWarm }));
            b.addReverb (0, g.pick ({ Room, Plate }));
            if (g.chance (0.3f)) { b.addDelay (1, Slap); b.send (1, 0.1f, 0.2f); }
            break;
        case TwoBuses:
            b.addEq (0, EqClean);
            b.addDelay (1, PingPong);
            b.addFilter (1, FTone);
            b.send (1, 0.2f, 0.35f);
            b.addReverb (2, Hall);
            b.addMod (2, Fx::Chorus);
            b.send (2, 0.15f, 0.3f);
            break;
        case Free:
            buildFree (g, b, maxMain);
            break;
        default:        // Crystal
            if (g.chance (0.4f)) b.addMod (0, g.pick ({ Fx::Chorus, Fx::HyperDim }));
            b.addReverb (0, g.pick ({ Hall, Huge }));
            b.addBode (0, false);
            if (g.chance (0.5f)) b.addEq (0, EqBright);
            if (g.chance (0.4f)) { b.addDelay (1, PingPong); b.send (1, 0.1f, 0.25f); }
            break;
    }
    if (sig != nullptr)
    {
        *sig = { recipe };
        sig->insert (sig->end(), b.types.begin(), b.types.end());
        for (int k = 0; k < 8; ++k)
            sig->push_back (k < (int) b.variants.size() ? b.variants[(size_t) k] : -1);
    }
    return b.out;
}

ArpRoll makeArp (juce::Random& rng, int flavour, Signature* sig)
{
    Gen g { rng };
    const int recipe = g.weighted (arpWeights (flavour));
    int velShape = 0;
    auto r = makeArpRecipe (g, recipe, velShape);
    if (sig != nullptr)
        *sig = arpSignature (recipe, velShape, r);
    return r;
}

StepFx::Pattern makeStepFx (juce::Random& rng, int flavour, Signature* sig)
{
    Gen g { rng };
    const int recipe = g.weighted (sfxWeights (flavour));
    std::array<int, numLanes> tpl {};
    auto p = makeSfxRecipe (g, recipe, tpl);
    // the XY pad, now and then: X the first lane's depth or glide, Y the mix or the second lane's depth
    if (g.chance (0.25f))
    {
        p.xy[0] = g.pick ({ XyDepth1, XyGlide1 });
        p.xy[2] = p.lane[1].target != Off && g.chance (0.5f) ? XyDepth2 : XyMix;
    }
    if (sig != nullptr)
        *sig = sfxSignature (recipe, p, tpl);
    return p;
}

bool addAutoPan (StepFx::Pattern& p, juce::Random& rng)
{
    for (const auto& l : p.lane)
        if (l.target == Pan)
            return false;
    for (auto& l : p.lane)
        if (l.target == Off)
        {
            Gen g { rng };
            laneSetup (l, Pan, g.pick ({ 3, 5 }), g.pick ({ 2, 4, 8, 16 }), g.uni (0.35f, 0.75f), g.uni (0.0f, 0.6f));
            const int kind = g.below (3);
            for (int k = 0; k < l.length; ++k)
            {
                const float turn = juce::MathConstants<float>::twoPi * (float) k / (float) l.length;
                const bool left = kind == 0 ? k % 2 == 0 : kind == 1 ? (k / 2) % 2 == 0 : std::sin (turn) < 0.0f;
                pan (l, k, kind == 2 ? std::abs (std::sin (turn)) : 1.0f, left);
            }
            return true;
        }
    return false;
}

void makeStepFxLane (StepFx::Pattern& p, int lane, juce::Random& rng)
{
    Gen g { rng };
    auto& l = p.lane[(size_t) juce::jlimit (0, numLanes - 1, lane)];
    if (l.target == Off)
        return;
    l.value.fill (neutralValue (l.target));
    laneValues (g, l);
}

//==============================================================================
juce::int64 seedOf (int kind, int index) noexcept
{
    return (juce::int64) 0x5EED0000 * (kind + 1) + (juce::int64) index * 7919;
}

Signature signatureOf (int kind, int index) { return signatureOfSeed (kind, seedOf (kind, index)); }

Signature signatureOfSeed (int kind, juce::int64 seed)
{
    juce::Random rng (seed);
    Signature s;
    switch (kind)
    {
        case Global: case DeckSoft: case DeckWild:
                      Randomizer::make (rng, false, 0x3f, &s, riskOf (kind)); break;
        case Effects: makeFx (rng, AnyFlavour, &s, 6); break;
        case ArpSeq:  makeArp (rng, AnyFlavour, &s); break;
        default:      makeStepFx (rng, AnyFlavour, &s); break;
    }
    return s;
}

static const std::vector<int>& makeCatalogue (int kind, const std::atomic<bool>* cancel)
{
    static std::mutex mutex;
    static std::array<std::vector<int>, numDecks> lists;
    // Another Reanima may be making its deck (a quarter of a second): waited for only while this one still wants it (SEQ-13)
    std::unique_lock<std::mutex> guard (mutex, std::defer_lock);
    while (! guard.try_lock())
    {
        static const std::vector<int> none;
        if (cancel != nullptr && cancel->load())
            return none;
        std::this_thread::sleep_for (std::chrono::milliseconds (2));
    }
    auto& list = lists[(size_t) juce::jlimit (0, numDecks - 1, kind)];
    if (! list.empty())
        return list;
    const int n = cycleLength (kind), need = minDifference (kind);
    // The tab dice share their deck out among their recipes (a recipe with more inner variety would otherwise take
    // most of it): as many of each as there is room for, then the rest from any recipe. The general die keeps the
    // weights of its kinds of sound.
    const int recipes = kind == Effects ? numFxRecipes : kind == ArpSeq ? numArpRecipes : kind == Steps ? numSfxRecipes : 0;
    // (08-12-2026) the FX die by its recipes' weights: Libre, built anew each time, takes about half the deck
    std::vector<int> quotas ((size_t) std::max (1, recipes), recipes > 0 ? (n + recipes - 1) / recipes : n);
    if (kind == Effects)
    {
        const auto w = fxWeights (AnyFlavour);
        float total = 0.0f;
        for (const auto& [r, x] : w)
            total += x;
        for (const auto& [r, x] : w)
            quotas[(size_t) r] = (int) std::ceil ((float) n * x / total);
    }
    std::vector<Signature> kept;
    std::vector<int> perRecipe ((size_t) std::max (1, recipes), 0);
    std::vector<bool> taken ((size_t) n * 60, false);
    kept.reserve ((size_t) n);
    for (int pass = 0; pass < 2 && (int) list.size() < n; ++pass)
        for (int i = 0; (int) list.size() < n && i < n * 60; ++i)
        {
            if (taken[(size_t) i])
                continue;
            if (cancel != nullptr && cancel->load (std::memory_order_relaxed))
            {
                list.clear();
                return list;
            }
            const auto s = signatureOf (kind, i);
            if (pass == 0 && recipes > 0 && perRecipe[(size_t) juce::jlimit (0, recipes - 1, s[0])] >= quotas[(size_t) juce::jlimit (0, recipes - 1, s[0])])
                continue;
            bool unlike = true;
            for (const auto& other : kept)
            {
                int differ = (int) std::max (s.size(), other.size()) - (int) std::min (s.size(), other.size());
                for (size_t f = 0; f < std::min (s.size(), other.size()) && differ < need; ++f)
                    differ += s[f] != other[f] ? 1 : 0;
                if (differ < need)
                {
                    unlike = false;
                    break;
                }
            }
            if (unlike)
            {
                kept.push_back (s);
                list.push_back (i);
                taken[(size_t) i] = true;
                if (recipes > 0)
                    ++perRecipe[(size_t) juce::jlimit (0, recipes - 1, s[0])];
            }
        }
    return list;
}

const std::vector<int>& catalogue (int kind) { return makeCatalogue (kind, nullptr); }
bool prepare (int kind, const std::atomic<bool>& cancel) { return ! makeCatalogue (kind, &cancel).empty(); }

juce::String describe (int kind, juce::int64 seed)
{
    static const char* fxNames[] = { "Pulido", "Sala", "Eco", "Modulación", "Calidez", "Agresivo", "Lo-fi", "Experimental", "Paralelo",
                                     "Filtro en movimiento", "Ancho", "Ambiente", "Radio", "Dub", "Brillo", "Movimiento sutil", "Dos buses", "Cristal", "Libre" };
    static const char* arpNames[] = { "Arpegio clásico", "Arpegio roto", "Acordes rítmicos", "Trance", "Tresillos", "Repeticiones", "Generativo",
                                      "Polirritmo", "Lento", "Saltos de octava", "Groove", "Bajo", "Melodía", "Nota repetida", "Acid", "Berlín",
                                      "Riff", "Escalas", "Pedal", "Secuencia generativa", "Polirritmo melódico", "Notas del acorde" };
    static const char* stepNames[] = { "Trance gate", "Bombeo", "Filtro en secuencia", "Stutter", "Dub", "Golpes de reverb", "Auto-pan", "Lo-fi",
                                       "Subida", "Textura", "Distorsión rítmica", "Tono en secuencia", "Metálico", "Eco rítmico", "Polirritmo",
                                       "Sutil", "Glitch", "Wah" };
    static const char* kindNames[] = { "Pad", "Pluck", "Keys", "Bajo", "Lead", "Drone", "Percusión", "Textura", "Rítmico", "Lo-fi" };
    static const char* engineNames[] = { "A Reconstrucción", "B Reenvolvente", "C Resíntesis", "D Híbrido", "E Granular", "F Drone" };
    const auto s = signatureOfSeed (kind, seed);
    const auto name = [] (const char* const* list, int count, int i) { return i >= 0 && i < count ? juce::String::fromUTF8 (list[i]) : juce::String ("-"); };
    switch (kind)
    {
        case Effects: return "FX " + name (fxNames, numFxRecipes, s[0]);
        case ArpSeq:  return (s[1] == 1 ? "SEQ " : "ARP ") + name (arpNames, numArpRecipes, s[0]);
        case Steps:   return "STEP FX " + name (stepNames, numSfxRecipes, s[0]);
        default:
        {
            auto text = name (kindNames, 10, s[0]) + juce::String::fromUTF8 (" · ") + name (engineNames, 6, s[1]);
            if (s[14] >= 0) text << juce::String::fromUTF8 (" · ARP ") << name (arpNames, numArpRecipes, s[14]);
            if (s[16] >= 0) text << juce::String::fromUTF8 (" · STEP FX ") << name (stepNames, numSfxRecipes, s[16]);
            if (s.size() > 24 && s[24] > 0) text << juce::String::fromUTF8 (" · CHD");
            text << juce::String::fromUTF8 (" · FX ") << name (fxNames, numFxRecipes, s[11]);
            if (s[10] > 0) text << juce::String::fromUTF8 (" · ") << s[10] << (s[10] == 1 ? " macro" : " macros");
            return text;
        }
    }
}

void setStoreFile (const juce::File& f) { storeOverride() = f; }

juce::File storeFile()
{
    return storeOverride() != juce::File() ? storeOverride() : storeOptions().getDefaultFile();
}

juce::File defaultStoreFolder() { return storeOptions().getDefaultFile().getParentDirectory(); }

Draw draw (int kind)
{
    const auto& list = catalogue (kind);
    const int n = (int) list.size();
    if (n == 0)
        return {};
    const StoreTurn turn;
    const auto file = storeFile();
    file.getParentDirectory().createDirectory();
    juce::PropertiesFile store (file, storeOptions());
    const juce::String key (kindName (kind));
    auto order = store.getValue (key + ".orden").getLargeIntValue();
    int position = store.getIntValue (key + ".tirada", 0);
    int cycle = store.getIntValue (key + ".ciclo", 1);
    const int last = store.getIntValue (key + ".ultima", -1);
    const auto print = printOf (list, kind);
    const bool sameCatalogue = store.getValue (key + ".catalogo").getLargeIntValue() == print;
    if (! sameCatalogue || order == 0 || position < 0 || position >= n)
    {
        if (sameCatalogue && position >= n)
            ++cycle;
        else if (! sameCatalogue)
            cycle = 1;
        // a new order, which does not start with the roll that ended the last one
        do
            order = juce::Random::getSystemRandom().nextInt64() & 0x7fffffffffffffffLL;
        while (order == 0 || (n > 1 && shuffled (order, n)[0] == last));
        position = 0;
    }
    const int index = shuffled (order, n)[(size_t) position];
    ++position;
    store.setValue (key + ".orden", juce::String (order));
    store.setValue (key + ".tirada", position);
    store.setValue (key + ".ciclo", cycle);
    store.setValue (key + ".ultima", index);
    store.setValue (key + ".catalogo", juce::String (print));
    if (turn.mine)
        store.save();           // (another program has had it for two seconds: the roll is drawn and the cycle stays where it was)
    return { seedOf (kind, list[(size_t) index]), position, n, cycle };
}

std::pair<int, int> progress (int kind)
{
    const int n = cycleLength (kind);
    const StoreTurn turn;
    juce::PropertiesFile store (storeFile(), storeOptions());
    const int position = store.getIntValue (juce::String (kindName (kind)) + ".tirada", 0);
    return { juce::jlimit (0, n, position), n };
}
} // namespace Dice
