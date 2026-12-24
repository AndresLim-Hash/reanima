#include "Randomizer.h"
#include "FxRack.h"
#include "ChordGen.h"

namespace Randomizer
{
namespace
{
struct Gen
{
    juce::Random& rng;
    Result out;

    float uni (float lo, float hi) { return lo + (hi - lo) * rng.nextFloat(); }
    float logu (float lo, float hi) { return lo * std::pow (hi / lo, rng.nextFloat()); }
    bool chance (float p) { return rng.nextFloat() < p; }
    int pick (std::initializer_list<int> list) { return *(list.begin() + rng.nextInt ((int) list.size())); }
    int weighted (std::initializer_list<std::pair<int, float>> list)
    {
        float total = 0.0f;
        for (const auto& [v, w] : list)
            total += w;
        float x = rng.nextFloat() * total;
        for (const auto& [v, w] : list)
            if ((x -= w) <= 0.0f)
                return v;
        return list.begin()->first;
    }
    void set (int param, float value) { out.values.push_back ({ param, value }); }
    float valueOf (int param) const     // the last value set (its default if none)
    {
        for (auto it = out.values.rbegin(); it != out.values.rend(); ++it)
            if (it->param == param)
                return it->value;
        return P::defs()[(size_t) param].def;
    }
    float sign() { return chance (0.5f) ? 1.0f : -1.0f; }
};

// 29-11-2026: what kind of sound the roll aims at first. Each one leans the engine, the envelope, the voice, the
// filter, the movement and the effects its own way, so that a roll is a pad, a pluck, a bass... that holds together,
// and every kind can come out of every sample.
enum Kind { Pad, Pluck, Keys, Bass, Lead, Drone, Perc, Texture, Rhythm, Lofi, numKinds };

// What the module recipes lean to for each kind (Dice::Flavour).
int flavourOf (int kind)
{
    switch (kind)
    {
        case Pad: case Keys: return Dice::Soft;
        case Pluck: case Rhythm: return Dice::Rhythmic;
        case Bass: return Dice::Bass;
        case Lead: return Dice::Lead;
        case Drone: case Texture: return Dice::Ambient;
        case Perc: return Dice::Percussive;
        default: return Dice::Lofi;
    }
}

int hashOf (const std::vector<int>& v)
{
    juce::uint32 h = 2166136261u;
    for (int x : v)
    {
        h ^= (juce::uint32) x;
        h *= 16777619u;
    }
    return (int) (h & 0x7fffffff);
}
} // namespace

Result make (juce::Random& rng, bool keepEnvelope, int engines, Dice::Signature* sig, int risk)
{
    using namespace P;
    Gen g { rng, {} };
    // 13-12-2026: the risk. Musical draws exactly as the die always did (its deck and its rolls are the same); Suave and
    // Salvaje lean the same choices one way or the other.
    const bool soft = risk == Dice::RiskSoft, wild = risk == Dice::RiskWild;
    const int kind = soft ? g.weighted ({ { Pad, 2.5f }, { Pluck, 2.0f }, { Keys, 2.5f }, { Bass, 1.5f }, { Lead, 1.5f }, { Drone, 0.6f },
                                          { Perc, 0.5f }, { Texture, 0.5f }, { Rhythm, 0.6f }, { Lofi, 0.3f } })
                     : wild ? g.weighted ({ { Pad, 1.2f }, { Pluck, 1.2f }, { Keys, 0.8f }, { Bass, 1.3f }, { Lead, 1.2f }, { Drone, 1.3f },
                                            { Perc, 1.3f }, { Texture, 1.8f }, { Rhythm, 1.6f }, { Lofi, 1.3f } })
                            : g.weighted ({ { Pad, 2.0f }, { Pluck, 2.0f }, { Keys, 1.5f }, { Bass, 1.5f }, { Lead, 1.5f }, { Drone, 1.0f },
                                            { Perc, 1.0f }, { Texture, 1.2f }, { Rhythm, 1.2f }, { Lofi, 0.8f } });
    const int flavour = soft && kind != Bass && kind != Perc ? (int) Dice::Soft : flavourOf (kind);

    // 07-12-2026: whether the roll plays through ARP · SEQ and moves with STEP FX, decided first (an arpeggio wants a
    // shorter envelope). About four rolls in ten have each, more where they belong (a rhythm, a texture).
    float arpChance, stepChance;
    switch (kind)
    {
        case Pad:     arpChance = 0.30f; stepChance = 0.50f; break;
        case Pluck:   arpChance = 0.55f; stepChance = 0.40f; break;
        case Keys:    arpChance = 0.45f; stepChance = 0.35f; break;
        case Bass:    arpChance = 0.45f; stepChance = 0.40f; break;
        case Lead:    arpChance = 0.40f; stepChance = 0.35f; break;
        case Drone:   arpChance = 0.12f; stepChance = 0.55f; break;
        case Perc:    arpChance = 0.45f; stepChance = 0.50f; break;
        case Texture: arpChance = 0.30f; stepChance = 0.65f; break;
        case Rhythm:  arpChance = 0.85f; stepChance = 0.65f; break;
        default:      arpChance = 0.45f; stepChance = 0.55f; break;
    }
    if (soft) { arpChance *= 0.6f; stepChance *= 0.5f; }
    if (wild) { arpChance = std::min (0.9f, arpChance * 1.3f); stepChance = std::min (0.9f, stepChance * 1.3f); }
    const bool arp = g.chance (arpChance), stepFx = g.chance (stepChance);

    // The engine, leaning by kind, and its own controls.
    int engine = EngineRebuild;
    for (int tries = 0; tries < 50; ++tries)
    {
        switch (kind)
        {
            case Pad:     engine = g.weighted ({ { EngineReenvelope, 3 }, { EngineHybrid, 3 }, { EngineResynth, 2 }, { EngineGranular, 2 }, { EngineDrone, 1 } }); break;
            case Pluck:   engine = g.weighted ({ { EngineRebuild, 4 }, { EngineHybrid, 2 }, { EngineResynth, 2 } }); break;
            case Keys:    engine = g.weighted ({ { EngineRebuild, 3 }, { EngineHybrid, 3 }, { EngineReenvelope, 1 } }); break;
            case Bass:    engine = g.weighted ({ { EngineRebuild, 2 }, { EngineResynth, 3 }, { EngineHybrid, 1 } }); break;
            case Lead:    engine = g.weighted ({ { EngineResynth, 3 }, { EngineRebuild, 2 }, { EngineReenvelope, 2 } }); break;
            case Drone:   engine = g.weighted ({ { EngineDrone, 5 }, { EngineGranular, 2 }, { EngineReenvelope, 1 } }); break;
            case Perc:    engine = g.weighted ({ { EngineRebuild, 3 }, { EngineResynth, 2 }, { EngineHybrid, 1 } }); break;
            case Texture: engine = g.weighted ({ { EngineGranular, 4 }, { EngineDrone, 2 }, { EngineHybrid, 1 } }); break;
            case Rhythm:  engine = g.weighted ({ { EngineRebuild, 3 }, { EngineResynth, 2 }, { EngineGranular, 2 } }); break;
            default:      engine = g.weighted ({ { EngineRebuild, 3 }, { EngineReenvelope, 2 }, { EngineResynth, 2 }, { EngineHybrid, 2 },
                                                 { EngineGranular, 2 }, { EngineDrone, 1.5f } }); break;
        }
        if ((engines >> engine) & 1)
            break;
        engine = EngineRebuild;
    }
    g.set (Engine, (float) engine);
    const bool sampled = engine <= EngineHybrid;
    int warp = WarpRepitch;
    if (engine != EngineDrone && g.chance ((kind == Texture ? 0.5f : 0.22f) * (soft ? 0.5f : wild ? 1.8f : 1.0f)))
        warp = g.pick ({ WarpTones, WarpTexture });
    g.set (WarpMode, (float) warp);

    switch (engine)
    {
        case EngineRebuild:
            if (g.chance (0.3f)) g.set (GrainMix, g.uni (0.1f, 0.45f));
            if (g.chance (0.35f)) g.set (Punch, g.uni (0.3f, 0.95f));
            if (g.chance (0.35f)) g.set (BedLife, g.uni (20, 100));
            break;
        case EngineReenvelope:
            g.set (SustainMode, (float) g.rng.nextInt (3));
            g.set (Breath, g.uni (0, 0.9f));
            g.set (Flatten, g.uni (0, 0.6f));
            g.set (Spray, g.uni (0, 0.8f));
            if (g.chance (0.4f)) g.set (SustainMotion, g.uni (0.2f, 1.0f));
            if (g.chance (0.3f)) g.set (GranSpeed, g.uni (-0.4f, 0.4f));
            break;
        case EngineResynth:
            g.set (Partials, (float) g.pick ({ 6, 12, 24, 48, 96 }));
            g.set (NoiseLevel, g.uni (0, 1.5f));
            break;
        case EngineHybrid:
            g.set (TransientMs, g.logu (10, 80));
            g.set (TransientGain, g.uni (-6, 8));
            if (g.chance (0.4f)) g.set (AirGain, g.uni (-18, 8));
            if (g.chance (0.2f)) g.set (ToneGain, g.uni (-9, 3));
            if (g.chance (0.3f)) g.set (HitPitch, HitKeeps);
            g.set (SustainMode, (float) g.rng.nextInt (3));
            if (g.chance (0.4f)) g.set (GrainMix, g.uni (0.1f, 0.5f));
            if (g.chance (0.4f)) g.set (SustainMotion, g.uni (0.2f, 1.0f));
            if (g.chance (0.3f)) { g.set (GrainFade, g.logu (50, 2000)); g.set (GrainBlend, g.uni (0.4f, 1.0f)); }
            break;
        case EngineGranular:
            g.set (GrainPos, g.uni (0.05f, 0.8f));
            g.set (GrainMs, g.logu (10, 300));
            g.set (GrainDensity, g.logu (5, 120));
            g.set (Spray, g.uni (0, 1));
            g.set (GranSpeed, g.chance (0.5f) ? 0.0f : g.uni (-0.4f, 0.4f));
            g.set (GrainPitch, g.chance (0.5f) ? 0.0f : (float) g.pick ({ -12, -5, 5, 7, 12, 19 }));
            g.set (GrainReverse, g.chance (0.6f) ? 0.0f : g.uni (0, 0.5f));
            g.set (GrainWidth, g.uni (0.5f, 1));
            if (g.chance (0.4f)) g.set (GrainCoherent, 1);
            if (g.chance (0.5f)) g.set (GrainShape, g.uni (-100, 100));
            if (kind == Rhythm || g.chance (0.15f)) g.set (GrainSync, (float) g.pick ({ 1, 2, 3, 4, 5 }));
            break;
        case EngineDrone:
            g.set (GrainPos, g.uni (0.1f, 0.6f));
            g.set (DroneStretch, g.logu (5, 1000));
            g.set (DroneSize, (float) g.pick ({ 2, 3, 4, 5 }));
            g.set (DroneHarm, g.chance (0.5f) ? 0.0f : g.uni (0, 0.7f));
            if (g.chance (0.3f)) g.set (DroneHarmWidth, g.logu (5, 120));
            g.set (DroneTonal, g.uni (-0.6f, 0.6f));
            g.set (DroneSpread, g.uni (0, 0.6f));
            g.set (DroneWidth, g.uni (0.5f, 1.0f));
            if (g.chance (0.4f)) g.set (AirGain, g.uni (-18, 9));
            g.set (DroneSub1, g.chance (0.5f) ? g.uni (0, 0.6f) : 0.0f);
            g.set (DroneSub2, g.chance (0.3f) ? g.uni (0, 0.4f) : 0.0f);
            g.set (DroneFifth, g.chance (0.3f) ? g.uni (0, 0.4f) : 0.0f);
            g.set (DroneUp1, g.chance (0.5f) ? g.uni (0, 0.5f) : 0.0f);
            g.set (DroneUp2, g.chance (0.3f) ? g.uni (0, 0.4f) : 0.0f);
            if (g.chance (0.15f)) g.set (DroneShift, g.uni (-50, 50));
            if (g.chance (0.4f)) g.set (DroneFollow, g.uni (0.3f, 1.0f));
            if (g.chance (0.15f)) g.set (DroneFreeze, 1);
            break;
        default: break;
    }

    // Envelope, by kind (made also when it is locked, so that a roll is the same either way; then not set).
    const bool synth = engine <= EngineHybrid && g.chance (kind == Lead || kind == Bass ? 0.6f : 0.35f);
    {
        float a, d, s, r;
        switch (kind)
        {
            case Pad: case Drone: a = g.logu (200, 3000); d = g.logu (500, 3000); s = g.uni (0.6f, 1); r = g.logu (800, 4000); break;
            case Pluck:           a = g.logu (1, 8); d = g.logu (120, 900); s = g.chance (0.6f) ? 0.0f : g.uni (0.1f, 0.4f); r = g.logu (80, 600); break;
            case Keys:            a = g.logu (1, 15); d = g.logu (400, 3000); s = g.uni (0.2f, 0.7f); r = g.logu (150, 1200); break;
            case Bass:            a = g.logu (1, 15); d = g.logu (150, 1200); s = g.uni (0.4f, 1); r = g.logu (40, 300); break;
            case Lead:            a = g.logu (1, 60); d = g.logu (200, 1500); s = g.uni (0.6f, 1); r = g.logu (100, 800); break;
            case Perc:            a = g.logu (1, 4); d = g.logu (60, 500); s = 0.0f; r = g.logu (40, 400); break;
            case Rhythm:          a = g.logu (1, 10); d = g.logu (80, 400); s = g.uni (0, 0.6f); r = g.logu (40, 250); break;
            default:              a = g.chance (0.3f) ? g.logu (200, 2500) : g.logu (1, 60); d = g.logu (100, 3000);
                                  s = g.chance (0.3f) ? 0.0f : g.uni (0.3f, 1); r = g.logu (60, 3000); break;
        }
        // an arpeggio of a slow sound: its notes must still be heard one by one
        if (arp && a > 120.0f)
        {
            a = std::min (a, g.logu (5, 120));
            r = std::min (r, 1500.0f);
        }
        const float curve = g.uni (0.5f, 2);
        const float fade = (kind == Pluck || kind == Perc || kind == Keys) && g.chance (0.5f) ? g.uni (1, 20) : 0.0f;
        const bool hold = sampled && (kind == Pad || kind == Lead || kind == Drone || g.chance (0.3f));
        const float velAttack = g.chance (0.3f) ? g.uni (0.2f, 0.8f) : 0.0f;
        if (! keepEnvelope)
        {
            if (synth) g.set (EnvMode, EnvSynth);
            g.set (AmpA, a);
            g.set (AmpD, d);
            g.set (AmpS, s);
            g.set (AmpR, r);
            g.set (AmpCurve, curve);
            if (fade > 0.0f) g.set (AmpFade, fade);
            if (hold) g.set (SustainType, SustainHold);
            if (velAttack > 0.0f) g.set (VelAttack, velAttack);
        }
    }

    // Voice. Unison costs a voice per copy: fewer of them with Warp.
    const int poly = kind == Bass || kind == Lead ? g.weighted ({ { Poly, 2 }, { Mono, 2 }, { Legato, 3 } })
                                                  : g.weighted ({ { Poly, 8 }, { Mono, 1 }, { Legato, 1 } });
    g.set (PolyMode, (float) poly);
    if (poly != Poly) g.set (Glide, g.logu (20, 200));
    int unison = kind == Pad || kind == Lead ? g.pick ({ 1, 2, 3, 4 }) : (g.chance (0.6f) ? 1 : g.pick ({ 2, 3 }));
    unison = std::min (unison, warp == WarpRepitch ? 4 : 2);
    g.set (Unison, (float) unison);
    if (soft)
        unison = std::min (unison, 2);
    if (unison > 1)
    {
        g.set (UniDetune, soft ? g.uni (4, 15) : wild ? g.uni (10, 60) : g.uni (5, 35));
        g.set (UniWidth, g.uni (0.5f, 1));
        g.set (UniBlend, g.uni (0.3f, 0.8f));
    }
    int transpose = 0;
    if (kind == Bass)
        transpose = g.pick ({ -12, -12, -24 });
    else if (g.chance (soft ? 0.08f : wild ? 0.4f : 0.25f))
        transpose = wild ? g.pick ({ -12, 12, -7, 7, -24, 5, -5, 19 }) : g.pick ({ -12, -12, 12, -7, 7, -24 });
    if (transpose != 0) g.set (Transpose, (float) transpose);
    if (kind == Lead && g.chance (0.6f))
    {
        g.set (VibDepth, g.uni (0.2f, 0.7f));
        g.set (VibRate, g.uni (4.5f, 6.5f));
        g.set (AtAmount, g.uni (0.4f, 0.9f));
    }

    // Timbre and Mecanismo (the real recordings among them), and the saturation of Bits.
    g.set (VelBright, g.uni (0.2f, 0.9f));
    g.set (RelDark, g.uni (0.2f, 0.9f));
    if (g.chance (0.25f)) g.set (Bow, g.uni (0.2f, 0.9f));
    if (g.chance (0.4f)) g.set (Variation, g.uni (0, 0.35f));
    const bool lofiBits = ! soft && (kind == Lofi || g.chance (wild ? 0.25f : 0.08f));
    if (lofiBits)
    {
        g.set (Bits, (float) (wild ? g.pick ({ 4, 5, 6, 8, 10 }) : g.pick ({ 6, 8, 10, 12 })));
        g.set (Downsample, g.uni (1, 4));
    }
    int mech = -1;
    if (g.chance (kind == Keys || kind == Pluck ? 0.6f : 0.3f))
    {
        mech = g.rng.nextInt (11);
        g.set (MechType, (float) mech);
        g.set (RelNoise, g.uni (0.2f, 0.55f));
        if (g.chance (0.3f)) g.set (MechAdapt, g.uni (0.4f, 1.0f));
    }
    if (g.chance ((kind == Perc || kind == Bass ? 0.35f : 0.12f) * (soft ? 0.5f : wild ? 2.0f : 1.0f)))
    {
        g.set (PitchEnvAmt, g.sign() * (wild ? g.uni (5, 24) : g.uni (3, 12)));
        g.set (PitchEnvTime, g.logu (30, 800));
    }

    // Filter, the harmonic one and the follower among them.
    const bool filter = g.chance (kind == Bass || kind == Lead || kind == Rhythm ? 0.85f : 0.6f);
    int ftype = -1, circuit = -1;
    if (filter)
    {
        ftype = soft ? g.weighted ({ { LP, 6 }, { HP, 1 }, { BP, 0.6f }, { Morph, 1 }, { Harmonic, 1 } })
              : wild ? g.weighted ({ { LP, 2 }, { HP, 1 }, { BP, 1.5f }, { Morph, 1.2f }, { DJ, 0.8f }, { Comb, 1.5f }, { Vowel, 1.5f }, { Harmonic, 1.3f } })
                     : g.weighted ({ { LP, 5 }, { HP, 1.2f }, { BP, 1.3f }, { Morph, 1 }, { DJ, 0.5f }, { Comb, 0.7f }, { Vowel, 1 }, { Harmonic, 1.2f } });
        circuit = g.rng.nextInt (5);
        g.set (FltOn, 1);
        g.set (FltType, (float) ftype);
        g.set (FltSlope, (float) g.rng.nextInt (2));
        g.set (FltCircuit, (float) circuit);
        g.set (FltFreq, ftype == HP ? g.logu (80, 1500) : ftype == Harmonic ? g.logu (200, 3000) : g.logu (400, 8000));
        g.set (FltRes, soft ? g.uni (0, 0.35f) : wild ? g.uni (0.2f, 0.85f) : g.uni (0, 0.6f));
        g.set (FltDrive, soft ? 0.0f : g.chance (wild ? 0.6f : 0.4f) ? g.uni (0, wild ? 18.0f : 10.0f) : 0.0f);
        g.set (FltKey, g.uni (0, 0.6f));
        if (ftype == Harmonic)
        {
            g.set (FltHarmGain, g.uni (-6, 14));
            g.set (FltHarmRegion, g.uni (1.5f, 6));
        }
        if (ftype == Morph || ftype == DJ || ftype == Vowel || ftype == Comb || ftype == Harmonic) g.set (FltMorph, g.uni (0, 1));
        if (ftype == Vowel || ftype == Comb) g.set (FltMix, g.uni (0.5f, 0.9f));
        if (g.chance (0.5f))
        {
            g.set (FltEnvAmt, g.uni (-0.4f, 0.8f));
            g.set (E2A, g.logu (1, 800));
            g.set (E2D, g.logu (80, 2000));
            g.set (E2S, g.uni (0, 0.8f));
            g.set (E2R, g.logu (80, 2000));
        }
        else if (g.chance (0.25f))
        {
            g.set (FltFollow, g.uni (-0.6f, 0.8f));
            g.set (FltFolAtk, g.logu (1, 40));
            g.set (FltFolRel, g.logu (40, 600));
        }
    }

    // Modulation (MATRIZ): up to five routes, each to something in use, with amounts that move it audibly but
    // sanely; and (07-12-2026) the macros, now and then, each a knob that moves what matters most in the sound.
    struct Dest { int id; float lo, hi; bool bipolar; };
    // (16-12-2026) panWanted stands where "Pan" was: the matrix has no pan any more, STEP FX's Panorama does it; drawn
    // as before (the same numbers taken from the dice), so every other roll stays what it was.
    constexpr int panWanted = -1;
    bool wantPan = false;
    std::vector<Dest> dests { { DstPitch, 0.003f, 0.03f, true }, { DstVolume, 0.1f, 0.35f, false }, { panWanted, 0.2f, 0.7f, true },
                              { DstFine, 0.1f, 0.4f, true }, { DstLfo1Rate, 0.2f, 0.6f, true } };
    if (filter)
    {
        dests.push_back ({ DstCutoff, 0.2f, 0.6f, true });
        dests.push_back ({ DstRes, 0.1f, 0.3f, false });
        if (circuit != Clean || ftype == Harmonic)      // Clean does not saturate: Drive would do nothing there
            dests.push_back ({ DstDrive, 0.1f, 0.4f, false });
        if (ftype == Morph || ftype == DJ || ftype == Vowel || ftype == Comb || ftype == Harmonic) dests.push_back ({ DstMorph, 0.2f, 0.5f, true });
    }
    if (sampled) dests.push_back ({ DstStart, 0.1f, 0.4f, false });
    if (engine == EngineHybrid || engine == EngineResynth) dests.push_back ({ DstTransient, 0.1f, 0.4f, true });
    if (engine == EngineReenvelope || engine == EngineHybrid) dests.push_back ({ DstBreath, 0.2f, 0.6f, false });
    if (engine == EngineReenvelope || engine == EngineHybrid) dests.push_back ({ DstBow, 0.2f, 0.6f, false });
    dests.push_back ({ DstLfo2Rate, 0.2f, 0.6f, true });
    if (engine == EngineGranular || engine == EngineReenvelope || engine == EngineHybrid || engine == EngineDrone) dests.push_back ({ DstSpray, 0.2f, 0.6f, false });
    if (engine == EngineGranular) dests.push_back ({ DstGrain, 0.2f, 0.5f, true });
    if (unison > 1) dests.push_back ({ DstDetune, 0.2f, 0.5f, false });
    // 13-12-2026: the newer destinations (the 16 rows of the matrix), each where it acts. Not in Musical, whose rolls
    // stay those of its deck; in Suave the gentlest of them.
    if (! (risk == Dice::RiskMusical))
    {
        if (filter && wild) dests.push_back ({ DstFltMix, 0.2f, 0.5f, true });
        if (filter && (ftype == LP || ftype == BP || ftype == HP)) dests.push_back ({ DstFltEnv, 0.1f, 0.4f, true });
        if (engine == EngineGranular) { dests.push_back ({ DstGrainDensity, 0.1f, 0.4f, true }); if (wild) dests.push_back ({ DstGrainPitch, 0.1f, 0.4f, false }); dests.push_back ({ DstGrainWidth, 0.2f, 0.5f, true }); }
        if (engine == EngineReenvelope || engine == EngineHybrid) dests.push_back ({ DstMotion, 0.2f, 0.6f, true });
        if (engine == EngineResynth && wild) dests.push_back ({ DstNoise, 0.1f, 0.3f, false });
        if (engine == EngineDrone) { dests.push_back ({ DstDroneHarm, 0.1f, 0.4f, true }); dests.push_back ({ DstDroneWidth, 0.2f, 0.5f, true }); if (wild) dests.push_back ({ DstDroneTonal, 0.1f, 0.4f, true }); }
        if (wild) dests.push_back ({ DstLfo3Rate, 0.2f, 0.6f, true });
    }
    const int routes = soft ? g.weighted ({ { 0, 3 }, { 1, 3 }, { 2, 2 } })
                     : wild ? g.weighted ({ { 2, 1 }, { 3, 2 }, { 4, 2 }, { 5, 2 }, { 6, 1.5f } })
                            : g.weighted ({ { 0, 1 }, { 1, 3 }, { 2, 3 }, { 3, 2.5f }, { 4, 1.5f }, { 5, 0.7f } });
    const float depth = soft ? 0.6f : wild ? 1.5f : 1.0f;
    std::vector<int> used;
    int slot = 0, firstSrc = -1, firstDst = -1;
    for (int r = 0; r < routes; ++r)
    {
        const int src = g.pick ({ SrcLfo1, SrcLfo1, SrcLfo2, SrcLfo3, SrcEnv2, SrcAmpEnv, SrcVelocity, SrcModWheel, SrcAftertouch, SrcRandom, SrcNote,
                                  SrcExpression });
        const auto& d = dests[(size_t) g.rng.nextInt ((int) dests.size())];
        if (std::find (used.begin(), used.end(), d.id) != used.end())
            continue;
        used.push_back (d.id);
        if (d.id == panWanted)
        {
            wantPan = true;
            [[maybe_unused]] const float amount = g.uni (d.lo, d.hi) * depth * (d.bipolar ? g.sign() : 1.0f);
        }
        else
        {
            if (firstSrc < 0) { firstSrc = src; firstDst = d.id; }
            const int base = slotBase (slot++);
            g.set (base, (float) src);
            g.set (base + 1, (float) d.id);
            g.set (base + 2, juce::jlimit (-1.0f, 1.0f, g.uni (d.lo, d.hi) * depth * (d.bipolar ? g.sign() : 1.0f)));
        }
        if (src >= SrcLfo1 && src <= SrcLfo3)
        {
            const int lfo = Lfo1Rate + (src - SrcLfo1) * lfoStride;
            if (g.chance (kind == Rhythm ? 0.85f : 0.5f))
            {
                g.set (lfo + 1, 1);
                g.set (lfo + 2, (float) g.pick ({ 2, 3, 4, 5, 6, 7, 8 }));
            }
            else
                g.set (lfo, g.logu (0.05f, 8));
            g.set (lfo + 3, (float) g.rng.nextInt (7));            // Drift too
            if (g.chance (0.4f)) g.set (lfo + 4, 1);               // Retrig
            if (g.chance (0.3f)) g.set (lfo + 5, g.uni (0.2f, 0.8f));
        }
        if (src == SrcEnv2 && ! filter)
        {
            g.set (E2A, g.logu (1, 800));
            g.set (E2D, g.logu (80, 2000));
            g.set (E2S, g.uni (0, 0.8f));
        }
    }
    // MACROS: one to three of them, each on its own destination, set halfway so that both ways are there to play.
    int macros = 0;
    if (g.chance (soft ? 0.3f : wild ? 0.6f : 0.45f))
    {
        macros = g.weighted ({ { 1, 3 }, { 2, 2 }, { 3, 1 } });
        for (int m = 0; m < macros && slot < diceSlots; ++m)
        {
            const auto& d = dests[(size_t) g.rng.nextInt ((int) dests.size())];
            if (std::find (used.begin(), used.end(), d.id) != used.end())
                continue;
            used.push_back (d.id);
            if (d.id == panWanted)
            {
                wantPan = true;
                [[maybe_unused]] const float amount = g.uni (d.lo, d.hi) * 1.5f * (d.bipolar ? g.sign() : 1.0f);
                [[maybe_unused]] const float knob = g.uni (0.25f, 0.6f);
                continue;
            }
            const int base = slotBase (slot++);
            g.set (base, (float) (SrcMacro1 + m));
            g.set (base + 1, (float) d.id);
            g.set (base + 2, g.uni (d.lo, d.hi) * 1.5f * (d.bipolar ? g.sign() : 1.0f));
            g.set (Macro1 + m, g.uni (0.25f, 0.6f));
        }
    }

    // ARP · SEQ and STEP FX, with recipes for the kind (Dice).
    Dice::Signature arpSig, stepSig, fxSig;
    if (arp)
    {
        const auto r = Dice::makeArp (g.rng, flavour, &arpSig);
        g.out.values.insert (g.out.values.end(), r.values.begin(), r.values.end());
        g.out.arp = true;
        g.out.arpPattern = r.pattern;
    }
    if (stepFx)
    {
        g.out.stepFx = true;
        g.out.stepFxPattern = Dice::makeStepFx (g.rng, flavour, &stepSig);
        g.set (StepFxOn, 1);
    }
    // where the roll wanted the matrix's Pan: an auto-pan lane in STEP FX (turned on with it alone if it was off),
    // drawn from numbers of its own so the rest of the roll is unchanged
    if (wantPan)
    {
        juce::Random own (g.rng.getSeed() ^ 0x50A9A11ELL);
        if (! g.out.stepFx)
            g.out.stepFxPattern = StepFx::Pattern();
        if (Dice::addAutoPan (g.out.stepFxPattern, own) || g.out.stepFx)
        {
            g.out.stepFx = true;
            g.set (StepFxOn, 1);
        }
    }

    // (07-12-2026) The matrix on STEP FX's XY pad, now and then: an LFO, an envelope, the velocity, a macro... moving
    // the depth of a lane (or its glide, or the mix) around where the lane has it, so the pattern breathes.
    int xyRoutes = 0, xySrc = -1;
    if (stepFx && slot < diceSlots && g.chance (0.45f))
    {
        auto& pat = g.out.stepFxPattern;
        std::vector<int> lanesOn;
        for (int k = 0; k < StepFx::numLanes; ++k)
            if (pat.lane[(size_t) k].target != StepFx::Off)
                lanesOn.push_back (k);
        if (! lanesOn.empty())
        {
            // the pad's axes: kept when the pattern already uses them, otherwise X on a lane's depth, Y on another
            // lane's depth, a glide or the mix
            if (pat.xy == std::array<int, 4> {})
            {
                const int a = lanesOn[(size_t) g.rng.nextInt ((int) lanesOn.size())];
                pat.xy[0] = StepFx::XyDepth1 + a;
                const int b = lanesOn[(size_t) g.rng.nextInt ((int) lanesOn.size())];
                pat.xy[2] = b != a ? StepFx::XyDepth1 + b : g.pick ({ (int) StepFx::XyGlide1 + a, (int) StepFx::XyMix });
            }
            // each axis rests where the lane already was (its depth, its glide; the mix near the top)
            const auto restOf = [&] (int d)
            {
                if (d >= StepFx::XyDepth1 && d <= StepFx::XyDepth3) return pat.lane[(size_t) (d - StepFx::XyDepth1)].depth;
                if (d >= StepFx::XyGlide1 && d <= StepFx::XyGlide3) return juce::jlimit (0.1f, 0.9f, pat.lane[(size_t) (d - StepFx::XyGlide1)].glide + 0.2f);
                if (d >= StepFx::XySwing1 && d <= StepFx::XySwing3) return pat.lane[(size_t) (d - StepFx::XySwing1)].swing;
                return 0.85f;
            };
            const int dx = pat.xy[0] != StepFx::XyNone ? pat.xy[0] : pat.xy[1];
            const int dy = pat.xy[2] != StepFx::XyNone ? pat.xy[2] : pat.xy[3];
            g.set (StepFxX, dx != StepFx::XyNone ? juce::jlimit (0.25f, 0.85f, restOf (dx)) : 0.5f);
            g.set (StepFxY, dy != StepFx::XyNone ? juce::jlimit (0.25f, 0.85f, restOf (dy)) : 0.5f);
            const int wanted = dy != StepFx::XyNone && g.chance (0.45f) ? 2 : 1;
            for (int axis = 0; axis < wanted && slot < diceSlots; ++axis)
            {
                const int dst = axis == 0 && dx != StepFx::XyNone ? DstXyX : DstXyY;
                const int d = dst == DstXyX ? dx : dy;
                if (d == StepFx::XyNone || std::find (used.begin(), used.end(), dst) != used.end())
                    continue;
                used.push_back (dst);
                const int freeMacro = macros < 4 ? SrcMacro1 + macros : SrcNone;
                int src = g.pick ({ SrcLfo1, SrcLfo2, SrcLfo3, SrcLfo2, SrcEnv2, SrcAmpEnv, SrcVelocity, SrcModWheel, SrcRandom, SrcExpression });
                if (freeMacro != SrcNone && g.chance (0.2f))
                    src = freeMacro;
                const int base = slotBase (slot++);
                g.set (base, (float) src);
                g.set (base + 1, (float) dst);
                // the mix only dips; a depth or a glide goes both ways around its rest
                const float amount = d == StepFx::XyMix ? -g.uni (0.2f, 0.45f) : g.uni (0.15f, 0.4f) * g.sign();
                g.set (base + 2, amount);
                if (src >= SrcMacro1 && src <= SrcMacro4)
                {
                    g.set (Macro1 + (src - SrcMacro1), g.uni (0.25f, 0.6f));
                    ++macros;
                }
                if (src >= SrcLfo1 && src <= SrcLfo3)
                {
                    // a rhythmic LFO of its own (one already routed keeps its settings): bars or beats, in time
                    const int lfo = Lfo1Rate + (src - SrcLfo1) * lfoStride;
                    bool routed = false;
                    for (int s = 0; s < slot - 1; ++s)
                        routed = routed || (int) g.valueOf (slotBase (s)) == src;
                    if (! routed)
                    {
                        g.set (lfo + 1, 1);
                        g.set (lfo + 2, (float) g.pick ({ 4, 6, 7, 8, 9 }));      // 1/8 to 2 bars
                        g.set (lfo + 3, (float) g.pick ({ Sine, Triangle, SawDown, SampleHold, Drift }));
                    }
                }
                if (src == SrcEnv2 && ! filter)
                {
                    g.set (E2A, g.logu (50, 2000));
                    g.set (E2D, g.logu (300, 4000));
                    g.set (E2S, g.uni (0.2f, 0.8f));
                }
                if (xySrc < 0)
                    xySrc = src;
                ++xyRoutes;
            }
        }
    }

    // Effects: a recipe for the kind (Dice::makeFx), up to four in Main and the buses for an echo or a room.
    {
        const auto r = Dice::makeFx (g.rng, flavour, &fxSig, soft ? 3 : 4);
        g.out.fx = r.fx;
        g.out.values.insert (g.out.values.end(), r.values.begin(), r.values.end());
    }
    // Salvaje: a send of a bus in use, moved by an LFO of its own now and then (the echo or the room comes and goes).
    if (wild && slot < diceSlots && g.chance (0.4f))
        for (const int send : { (int) FxBus1Send, (int) FxBus2Send })
            if (g.valueOf (send) > 0.0f && slot < diceSlots)
            {
                const int base = slotBase (slot++);
                g.set (base, (float) SrcLfo3);
                g.set (base + 1, (float) (send == FxBus1Send ? DstBus1Send : DstBus2Send));
                g.set (base + 2, g.uni (0.15f, 0.35f));
                g.set (Lfo3Rate + 1, 1);
                g.set (Lfo3Rate + 2, (float) g.pick ({ 6, 7, 8, 9 }));
                break;
            }

    // The valve of the MASTER, now and then, Suave or Intenso.
    const bool valve = g.chance ((kind == Lofi || kind == Bass ? 0.45f : 0.18f) * (soft ? 0.4f : wild ? 1.8f : 1.0f));
    if (valve)
    {
        g.set (MstValveOn, 1);
        g.set (MstAmount, soft ? g.uni (15, 45) : wild ? g.uni (40, 95) : g.uni (20, 75));
        g.set (MstCharacter, g.uni (20, 90));
        g.set (MstCircuit, g.chance (0.4f) ? 1.0f : 0.0f);
    }

    // CHD (13-12-2026), drawn last so that every choice before it is the one the roll always had: a sound that holds
    // a chord (a pad, keys, a pluck, a drone) plays the chord of each degree in your key, now and then. With CHD on,
    // Do2 to La#2 are its buttons and from Do3 the white keys are the degrees (the tooltip of the die says so).
    int chd = 0;
    const bool chordy = kind == Pad || kind == Keys || kind == Pluck || kind == Drone || kind == Texture;
    if (chordy && poly == Poly && g.chance (soft ? 0.15f : wild ? 0.3f : 0.12f))
    {
        chd = 1 + g.rng.nextInt (4);                // 1 triad, 2 with the 7, 3 with the 9, 4 sus (Fijo, sus2 or sus4)
        g.set (ChdOn, 1);
        if (chd == 4)
        {
            g.set (ChdMode, (float) Chd::ModeFixed);
            g.set (ChdType, (float) g.pick ({ Chd::TypeSus2, Chd::TypeSus4 }));
        }
        if (chd == 2) g.set (Chd7, 1);
        if (chd == 3) { g.set (Chd7, 1); g.set (Chd9, 1); }
        g.set (ChdVoicing, (float) g.pick ({ -2, -1, 0, 0, 1, 2 }));
        if (kind != Pluck && g.chance (0.5f)) g.set (ChdBass, (float) Chd::BassRoot);
        if ((kind == Keys || kind == Pluck) && g.chance (0.4f)) g.set (ChdStrum, g.uni (15, wild ? 140.0f : 60.0f));
        if (g.chance (0.3f)) g.set (ChdHumanize, g.uni (10, 40));
    }

    if (sig != nullptr)
        *sig = { kind, engine, warp, poly, unison, ftype, circuit, routes, firstSrc, firstDst, macros,
                 fxSig.empty() ? -1 : fxSig[0], hashOf (fxSig) % 1009, valve ? 1 : 0,
                 arpSig.empty() ? -1 : arpSig[0], arpSig.empty() ? -1 : hashOf (arpSig) % 1009,
                 stepSig.empty() ? -1 : stepSig[0], stepSig.empty() ? -1 : hashOf (stepSig) % 1009,
                 transpose, mech, lofiBits ? 1 : 0, synth ? 1 : 0, xyRoutes, xySrc, chd };
    return g.out;
}
} // namespace Randomizer
