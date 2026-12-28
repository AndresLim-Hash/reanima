#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <array>

// Every plugin parameter, by index. The audio thread reads them into a flat
// snapshot (ParamSnapshot) once per block; the UI attaches by string id.
namespace P
{
enum Id : int
{
    // Engine / sample
    Engine, SustainMode, SustainType, Stretch, Flatten, GrainMs, Spray, GranSpeed, Breath,
    TransientMs, TransientGain, StartPos, Reverse, Transpose, Fine, SnapC,
    Bits, Downsample, Variation,

    // Timbre follows the envelope (bow/breath attack, darker release, velocity brightness)
    Bow, RelDark, VelBright, RelNoise,

    // Engine C (resynthesis)
    Partials, NoiseLevel,

    // Amp envelope (reconstructed)
    AmpA, AmpCurve, AmpD, AmpS, AmpFade, AmpR, VelAmp,

    // Voicing
    PolyMode, Glide, Unison, UniDetune, UniBlend, UniWidth, Volume, Width, MonoOut, EnvLock, EnvMode, Punch, AtAmount, VibDepth, VibRate, BendRange,
    GrainPos, GrainDensity, GrainPitch, GrainReverse, GrainWidth, GrainMix,
    EndPos, FadeIn, FadeOut, LoopOn, LoopStart, LoopEnd, LoopXfade, SampleGain, Normalize, PitchEnvAmt, PitchEnvTime,
    MechType, MechAdapt, MechDown, MechUp, MechOn, WarpMode,

    // Engine F (drone maker)
    DroneStretch, DroneFreeze, DroneSize, DroneHarm, DroneHarmWidth, DroneTonal, DroneSpread,
    DroneSub2, DroneSub1, DroneFifth, DroneUp1, DroneUp2, DroneShift, DroneWidth, DroneCurveOn,

    // Filter (Auto Filter clone)
    FltOn, FltType, FltSlope, FltCircuit, FltFreq, FltRes, FltDrive, FltMorph,
    FltKey, FltEnvAmt, FltFollow, FltFolAtk, FltFolRel, FltMix,

    // Envelope 2
    E2A, E2D, E2S, E2R,

    // LFOs (6 params each). Suavidad: how gently the LFO moves (a glide over its steps; with Deriva, how little
    // quick wobble it has); 0 leaves every shape as it was before it existed.
    Lfo1Rate, Lfo1Sync, Lfo1Div, Lfo1Shape, Lfo1Retrig, Lfo1Smooth,
    Lfo2Rate, Lfo2Sync, Lfo2Div, Lfo2Shape, Lfo2Retrig, Lfo2Smooth,
    Lfo3Rate, Lfo3Sync, Lfo3Div, Lfo3Shape, Lfo3Retrig, Lfo3Smooth,

    Macro1, Macro2, Macro3, Macro4,

    // Mod matrix (3 params per slot)
    M1Src, M1Dst, M1Amt, M2Src, M2Dst, M2Amt, M3Src, M3Dst, M3Amt, M4Src, M4Dst, M4Amt,
    M5Src, M5Dst, M5Amt, M6Src, M6Dst, M6Amt, M7Src, M7Dst, M7Amt, M8Src, M8Dst, M8Amt,

    // FX rack routing (Serum 2 style: main chain + two parallel buses)
    FxMainLevel, FxBus1Send, FxBus2Send, FxBus1Level, FxBus2Level, FxBus1ToMain, FxBus2ToMain,

    // Output: the lows made mono below this frequency (0: off). Engines B and D: how the sample hands over
    // to its granular sustain (time, and how much of the granular part there is in the end).
    MonoBass, GrainFade, GrainBlend,

    // How the sample plays: as a note (one shot) or as a loop that follows the host's tempo.
    PlayMode, LoopWarp, LoopSync, LoopBeats, LoopAlgo,
    // LOOP: NORMAL (warped to the host) or SLICE (a slice per key from C3), the loop's own tempo (0: detected),
    // and how the slices are found.
    LoopKind, LoopBpm, SliceBy, SliceDivision, SliceSensitivity, SliceStart,
    // LOOP Normal: plays by itself with the host's transport (keys then only move its pitch). SLICE: a slice plays
    // on to the end of the sample (Thru), and the fade before its end.
    LoopPlay, SliceThru, SliceFade,
    // LOOP: Envolvente and the filter's envelope start again at each hit (Normal) or follow each slice with its
    // own release (Slice).
    LoopHitEnv,
    // Por golpe: Mecanismo strikes again at each hit as well (TIMBRE).
    MechPerHit,
    // LOOP Normal: the part of the loop that plays (Ventana, in beats; Completo: all of it) and where it starts
    // (Posición, in beats from the loop's start).
    LoopWinLen, LoopWinPos,
    // The key of the music (the arpeggiator and sequencer follow it): where it comes from (set by hand, estimated
    // from the sample, or from the notes played) and, by hand, its tonic and scale.
    KeySource, KeyRoot, KeyScale,
    // ARP · SEQ: the step engine (StepSeq.h): on, mode, the arpeggio's order and the sequence's direction, the
    // step's length, octaves, swing, gate, latch, the DAW's tempo or its own, and how full Generar makes it.
    ArpOn, ArpMode, ArpStyle, SeqDir, ArpRate, ArpOctaves, ArpSwing, ArpGate, ArpLatch, ArpSync, ArpBpm, ArpDensity,
    // Engine E: grains placed a whole number of the note's periods apart (Coherente), so that they add up in phase.
    GrainCoherent,
    // Filter type Armónico: how much the harmonics of the note in its region are raised (+) or lowered (-), and how
    // wide that region is (octaves around Frecuencia). Morph/DJ is then the balance of odd and even harmonics.
    FltHarmGain, FltHarmRegion,
    // Engines B and D: the sustain takes on the colour the sample itself had at that moment (0: as before, still).
    SustainMotion,
    // The sidechain as a source of the matrix: how much it is raised, how its level is followed, and what of it.
    ScSens, ScAttack, ScRelease, ScResponse,
    // Engine F: its drawn filter follows how the sample's colour changes in time (0: still, as before).
    DroneFollow,
    // Soft notes take longer to rise (0: as before); engine E's grains born on the host's tempo (0 Libre: as before).
    VelAttack, GrainSync,
    // MASTER (24-11-2026): the valve (on, how much, its character), the gain after it, and the true peak limiter at
    // the very end (on, its ceiling). Off by default, the limiter on at -1 dBTP: older projects sound as before
    // wherever the old stage was clean.
    // 16-12-2026: MstLimiter, one choice instead of "Limitador" and "Directo" (they could not both be meant): Apagado,
    // True Peak (the approved stage, 1.5 ms lookahead) or Directo (the whole stage with the least delay, for playing live:
    // the limiter's 0.75 ms lookahead and the valve's minimum-phase oversampling). Old projects are converted on load.
    MstValveOn, MstAmount, MstCharacter, MstOutput, MstLimiter, MstCeiling,
    // 29-11-2026: the notes played straight to the engine moved to the key (off: as played); the controller the
    // expression pedal sends; the valve's circuit (Suave: the one of 24-11, Intenso: a denser one).
    KeySnap, ExprCC, MstCircuit,
    // 06-12-2026: Denso's colour (what its parallel path saturates: the lows, all of it, the highs).
    MstColour,
    // 06-12-2026: STEP FX on, and where its steps start (the song's bars, each note, a clock of their own).
    StepFxOn, StepFxStart,
    // 06-12-2026: each tab's on/off on the tab itself (the "?" went to the general help): FILTRO · MOD (the filter and
    // the modulation of ENV 2, the LFOs and the macros), MATRIZ (every row) and FX (the whole rack) let through untouched.
    // ARP · SEQ and STEP FX use their own ArpOn and StepFxOn.
    SecFilterMod, SecMatrix, SecFx,
    // 07-12-2026: STEP FX's XY pad (0 to 1 each; the destinations are in the pattern). At the top right by default.
    StepFxX, StepFxY,
    // 07-12-2026: CHD, the chord generator (ChordGen.h): on, Tonalidad or Fijo, the chord's type (Auto: the key's),
    // the extensions, the voicing dial and the smooth voice leading, the bass (which note, how low), the strum (its
    // time, its direction), humanising, and the order with ARP · SEQ (off: CHD first; on: a chord on every step).
    ChdOn, ChdMode, ChdType, Chd6, Chd7, ChdMaj7, Chd9, Chd11, Chd13, ChdVoicing, ChdLead, ChdBass, ChdBassOct,
    ChdStrum, ChdStrumDir, ChdHumanize, ChdPerStep, ChdButtons, ChdOctave,
    // 09-12-2026: the tab CHD · ARP · SEQ's own switch (before, the tab showed ArpOn): off, CHD and ARP · SEQ are let
    // through (the keys play as they come) whatever their own switches say. A click on it also opens and closes CHD's
    // keyboard panel under the window.
    SecChdSeq,
    // 13-12-2026: rows 9 to 16 of the matrix (rows 1 to 8 are M1Src... above; P::slotBase finds any of them).
    M9Src, M9Dst, M9Amt, M10Src, M10Dst, M10Amt, M11Src, M11Dst, M11Amt, M12Src, M12Dst, M12Amt,
    M13Src, M13Dst, M13Amt, M14Src, M14Dst, M14Amt, M15Src, M15Dst, M15Amt, M16Src, M16Dst, M16Amt,
    // 13-12-2026: LOOP · Slice's Trozo ONE SHOT: on, every key plays the slice chosen (its place in the keys' order,
    // 1 to 128) as a one shot of its own, at the key's pitch, through all of ONE SHOT (engines, ADSR, filter, FX).
    SliceShot, SliceShotPick,
    // 13-12-2026: Trozo ONE SHOT's Sostener: off (Tal cual, the default), a slice ends where it ends, as a sampler plays
    // it (its copy has no beds: ready in milliseconds); on, engine A holds it past its end with its beds, as before.
    SliceShotHold,
    // 22-12-2026: Auto Gain, every sample at one loudness: Apagado (as before), Sample (one gain for all of it) or Por
    // trozo (in LOOP · Slice and Trozo ONE SHOT, each slice its own). A fixed gain per note, measured by the analysis.
    SampleAuto,
    // 23-12-2026: engine A's Vida (how much the held note moves: 0 as before, left stiller, right as the sample itself
    // moves and more) and engine E's Forma (the grain's shape: 0 as before, left rounder, right percussive).
    BedLife, GrainShape,
    // 23-12-2026: engines B, C, D and F as they are made now (on: every new sound) or as they were (what was saved before).
    NewEngines,
    // 23-12-2026: engine D's three parts, each at its own level: Tono, Golpe (TransientGain) and Ruido (engine F's too), and
    // whether the hit follows the note or keeps the pitch it has in the sample.
    ToneGain, AirGain, HitPitch,
    // 28-12-2026: the notes played moved to the nearest one of the chord sounding in Live (MASTER LINK's chord track).
    ChordSnap,
    // 28-12-2026: ARP · SEQ plays the chords of Live's song with no keys held, and Reanima takes the tuning of the Live Set.
    ArpChords, LiveTuning,

    // FX slots follow: type, on, mix and fxParamsPerSlot generic values each.
    FxSlotBase
};

constexpr int fxMainSlots = 6, fxBusSlots = 4;
constexpr int numFxSlots = fxMainSlots + 2 * fxBusSlots;
constexpr int fxParamsPerSlot = 10;
constexpr int fxSlotStride = 3 + fxParamsPerSlot;
constexpr int Count = FxSlotBase + numFxSlots * fxSlotStride;

constexpr int fxType (int slot) noexcept { return FxSlotBase + slot * fxSlotStride; }
constexpr int fxOn (int slot) noexcept { return fxType (slot) + 1; }
constexpr int fxMix (int slot) noexcept { return fxType (slot) + 2; }
constexpr int fxParam (int slot, int k) noexcept { return fxType (slot) + 3 + k; }

constexpr int numLfos = 3;
constexpr int lfoStride = Lfo2Rate - Lfo1Rate;
constexpr int numSlots = 16;
constexpr int slotStride = M2Src - M1Src;
constexpr int slotBase (int slot) noexcept { return slot < 8 ? M1Src + slot * slotStride : M9Src + (slot - 8) * slotStride; }
// The matrix row of a parameter (-1: none) and which of its three it is (source, destination, amount).
constexpr int matrixRowOf (int index) noexcept
{
    return index >= M1Src && index <= M8Amt ? (index - M1Src) / slotStride : index >= M9Src && index <= M16Amt ? 8 + (index - M9Src) / slotStride : -1;
}
constexpr int matrixPartOf (int index) noexcept { return matrixRowOf (index) < 0 ? -1 : index - slotBase (matrixRowOf (index)); }
constexpr int diceSlots = 8;        // the dice's rolls use the first 8 rows, as they always did

enum EngineMode { EngineRebuild, EngineReenvelope, EngineResynth, EngineHybrid, EngineGranular, EngineDrone };
enum AutoGainMode { AutoGainOff, AutoGainSample, AutoGainSlice };
enum SustainTypeId { SustainNatural, SustainHold };
enum SustainModeId { SustainLoop, SustainGranular, SustainFreeze };
enum EnvModeId { EnvReshape, EnvSynth };
enum HitPitchId { HitFollows, HitKeeps };
enum WarpModeId { WarpRepitch, WarpTones, WarpTexture };
enum PlayModeId { PlayOneShot, PlayLoop };
// 2 was Tonal (overlapping grains) up to 0.9.5: measured, its grains beat against each other (the peaks of a
// chord moved, a note smeared into its neighbours), so a project saved with it now plays Complex.
enum LoopAlgoId { LoopAuto, LoopBeatsAlgo, LoopComplex, LoopComplexPro, LoopRubberBand };
enum LoopKindId { LoopNormal, LoopSlice };
enum SliceById { SliceTransients, SliceGrid, SliceManual };
// Loop length choices (LoopBeats), in beats; 0 = as detected.
constexpr int maxSlices = 128;
constexpr int loopBeatChoices[] = { 0, 1, 2, 3, 4, 6, 8, 12, 16, 24, 32, 48, 64 };
// Ventana: its length in beats for each choice (0: Completo, the whole loop).
constexpr double loopWindowBeats[] = { 0.0, 16.0, 8.0, 4.0, 2.0, 1.5, 1.0, 2.0 / 3.0, 0.75, 0.5, 1.0 / 3.0, 0.25, 1.0 / 6.0, 0.125 };
enum PolyModeId { Poly, Mono, Legato };
enum FilterType { LP, HP, BP, Notch, Morph, DJ, Comb, Vowel, Harmonic };
enum FilterCircuit { Clean, OSR, MS2, SMP, PRD };
enum LfoShape { Sine, Triangle, SawUp, SawDown, Square, SampleHold, Drift };
// What the sidechain source follows: its level, the level of its lows, mids or highs, or its brightness.
enum ScResponseId { ScLevel, ScLows, ScMids, ScHighs, ScBright };

enum ModSource
{
    SrcNone, SrcLfo1, SrcLfo2, SrcLfo3, SrcEnv2, SrcAmpEnv, SrcVelocity, SrcNote,
    SrcModWheel, SrcAftertouch, SrcMacro1, SrcMacro2, SrcMacro3, SrcMacro4, SrcRandom, SrcSidechain,
    SrcExpression,      // 29-11-2026: the expression pedal (its CC, ExprCC)
    NumSources
};

enum ModDest
{
    // (16-12-2026: "Pan", each note's pan, went away with the output's Pan: STEP FX's Panorama does it now. Old rows
    // to it are emptied on load and the later destinations moved down one.)
    DstNone, DstPitch, DstVolume, DstCutoff, DstRes, DstDrive, DstMorph,
    DstStart, DstSpray, DstGrain, DstDetune, DstLfo1Rate, DstLfo2Rate, DstTransient, DstBow, DstBreath, DstFine,
    DstXyX, DstXyY,     // 07-12-2026: STEP FX's XY pad (after the voices: the newest note's modulation, or the sources that need none)
    // 13-12-2026. In each voice: the filter's Dry/Wet and Env 2 amount, LFO 3's speed, engine E's grains (density, random
    // pitch, width), B and D's Movimiento and Mezcla gran., C's noise, F's harmonics, tone/noise and stereo.
    DstFltMix, DstFltEnv, DstLfo3Rate, DstGrainDensity, DstGrainPitch, DstGrainWidth, DstMotion, DstGrainBlend, DstNoise,
    DstDroneHarm, DstDroneTonal, DstDroneWidth,
    // After the voices, as the XY pad: the rack's levels and sends, ARP · SEQ's Gate, Swing and Densidad, MASTER's
    // Amount and Character.
    DstFxMain, DstBus1Send, DstBus2Send, DstBus1Level, DstBus2Level, DstArpGate, DstArpSwing, DstArpDensity,
    DstMstAmount, DstMstCharacter,
    // 23-12-2026, in each voice: engine A's Vida, engine E's Forma.
    DstLife, DstGrainShape,
    // engine D's Tono and Ruido (Ruido in F too).
    DstToneGain, DstAirGain,
    NumDests
};

// MstLimiter's choices (16-12-2026).
enum LimiterMode { LimiterOff, LimiterTruePeak, LimiterDirect };
inline int limiterModeOf (float value) noexcept { return value < 0.5f ? LimiterOff : value < 1.5f ? LimiterTruePeak : LimiterDirect; }

struct Def
{
    enum Kind { Float, Choice, Bool };

    const char* id;
    const char* name;           // UTF-8
    Kind kind;
    float min = 0, max = 1, def = 0;
    float centre = 0;           // skew centre, 0 = linear
    float step = 0;
    const char* choices = "";   // "a|b|c"
    const char* unit = "";
};

const std::array<Def, Count>& defs();
juce::String fxSlotName (int slot);   // "Main 1", "Bus 2 · 3"
juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
juce::StringArray choicesOf (int index);

inline juce::String u8 (const char* s) { return juce::String::fromUTF8 (s); }
// The key of Slice's first slice: Primera nota, or lower while the slices from it would not fit under the top key (127)
// (13-12-2026, the user: «bajar Primera nota sola», without moving the knob; back to it when they fit again).
inline int sliceFirstKey (float sliceStart, int count) noexcept
{
    const int wanted = (int) std::lround (sliceStart);
    return count <= 0 ? wanted : std::max (0, std::min (wanted, 128 - count));
}
} // namespace P

using ParamSnapshot = std::array<float, P::Count>;
