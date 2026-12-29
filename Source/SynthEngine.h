#pragma once

#include "Params.h"
#include "StepFx.h"
#include "SampleAnalysis.h"
#include "DspUtil.h"
#include "LiveTelemetry.h"
#include <atomic>
#include <memory>
#include <vector>

class Voice;
struct LoopStretcher;

// LOOP "Rubber Band": the loop stretched by Rubber Band R3 offline (at the file's rate), for one tempo and pitch.
// Made by the processor in the background; the engine reads it.
struct RubberRender
{
    std::vector<float> l, r;
    int length = 0;                         // samples (the loop's length over the tempo)
    double tempo = 1.0, pitch = 1.0;
    const SampleData* sample = nullptr;
    // The sample it was made from, kept alive with it: otherwise a later sample could be made where this one was
    // freed, and `sample` would match it (the render of one loop played, and never made again, for another).
    std::shared_ptr<const SampleData> owner;
    int loopLength = 0, loopStart = 0;      // the part of the file rendered (Ventana)
};
class FxRack;
class Mechanism;
namespace Drone { class Shared; class Stream; }

// Everything that makes sound: voices, MIDI handling, FX and master stage.
// Used by the processor in real time and offline to render the drag-out file.
class SynthEngine
{
public:
    // The sample the audio thread plays now (tests only, from the thread that calls process).
    const SampleData* sampleForTest() const noexcept { return sample.get(); }
    // Every voice sounding and what holds it (tests only, with no block being processed).
    juce::String voicesForTest() const;
    // The keys the engine takes for held, as "note/channel" (tests only, likewise).
    juce::StringArray keysForTest() const;
    static constexpr float minReshapedRelease = 0.06f;  // seconds; below this a sustained sound stops with a knock

    // The granular sustain of B and D laid in tune (LoopGrains::inTune, on by default since 23-11); off for A/B renders.
    static void setGranularSustainInTune (bool on, bool varied = false) noexcept;
    // Engine F at half the rate at 88.2/96 kHz (on by default since 23-11); off for A/B renders.
    static void setHalfRateDrone (bool on) noexcept;
    // Engine F's frames prepared on a worker thread (on by default since 30-11-2026); off: all on the audio thread, as
    // before (for A/B and null tests). Takes effect for engines prepared after it is set.
    static void setDroneThread (bool on) noexcept;
    // Message thread, the audio stopped for good: engine F's worker ends (before what it reads is freed).
    void stopWorker();
    static void setEvenDroneStages (bool on) noexcept;
    // true: engine A's Warp Tonos with the improvements of 29-11-2026 (B to F have them). For its A/B only, until approved.
    static void setTonesEngineA (bool on) noexcept;      // false: engine F's stages as before 29-11-2026 (A/B)
    // Engine F sounding from the first moment, grains filling in while its frames arrive (on since 23-11); off for A/B.
    static void setDroneGrainStart (bool on) noexcept;
    // Engine F with a low hit (a kick): played as engine A does (on), or made a drone of (off; with the partials at
    // their true frequency its low body holds as a clean tone). A/B 23-11.
    static void setDroneHitAsIs (bool on) noexcept;
    // X07 (audit 08-12, A/B 13-12-2026): engine A with Warp, the original faded out over its last 60 ms (on) instead of
    // cut at its end (off, as approved). OFF until the user approves it by ear.
    static void setWarpEndFade (bool on) noexcept;

    static constexpr int maxVoices = 32;
    // Spares so stolen voices can fade out (COST-01, 27-12-2026: eight of them. A chord of 30 over another of 30 left twenty
    // without one, and their fades, 4 ms each, were made at once in the block of the chord; with 32 they go on by themselves)
    static constexpr int physicalVoices = maxVoices + 32;
    static constexpr int stretchedVoices = maxVoices + 8;  // those that may play LOOP or engine F: each has a stretcher or a stream of its own

    SynthEngine();
    ~SynthEngine();

    void prepare (double sampleRate);
    void reset();

    // Message thread (or offline): creates the effect modules the rack needs.
    // prepareToPlay: the FX tab's switch where its parameter is, without a fade.
    void settleFxSection (const ParamSnapshot& p) noexcept;
    void prepareFx (const ParamSnapshot& params);

    // Audio thread. Stops all voices if the sample changes and returns the previous
    // sample so the caller can release it off the audio thread.
    std::shared_ptr<const SampleData> setSample (std::shared_ptr<const SampleData> newSample);

    // Audio thread. The same sound analysed further (another engine needs more of it): the notes that sound
    // finish with the analysis they started with, new ones take the new one, so nothing is cut. Returns the
    // sample that was current, which the caller must keep alive (and free off the audio thread) while
    // previousInUse is true. Not possible while an earlier one is still in use: canUpgrade().
    std::shared_ptr<const SampleData> upgradeSample (std::shared_ptr<const SampleData> newSample);
    bool canUpgrade() const noexcept { return previous == nullptr; }
    std::atomic<bool> previousInUse { false };

    void process (juce::AudioBuffer<float>& buffer, const juce::MidiBuffer& midi, const ParamSnapshot& params, double bpm);
    // Audio thread, before process(): the sidechain's audio for the coming block (null: none), for the matrix's
    // Sidechain source and the Impronta effect. It must stay valid until process() returns.
    void setSidechain (const float* left, const float* right, int length) noexcept;
    // The Sidechain source as the voices last read it (0..1), for the panel.
    std::atomic<float> sideShown { 0.0f };
    // The host's transport at the start of the next block: playing, and where (quarter notes from the start).
    void setTransport (bool playing, double ppq) noexcept { hostPlaying = playing; hostPpq = ppq; }

    // STEP FX (06-12-2026): its lanes and what they play, after the rack's effects. The pattern is the audio thread's
    // copy (the processor reads it from the shared one before process()).
    StepFx::Processor stepFx;
    StepFx::Pattern stepFxPattern;

    // The drawn filter of engine F: Drone::curvePoints gains in dB. Audio thread, before process().
    void setDroneCurve (const float* gainsDb) noexcept;

    // What is heard, to judge Mecanismo by ear (set from the panel, never saved): everything, the note
    // alone (no Mecanismo) or Mecanismo alone (the note muted; its level still drives the bow and the air).
    enum Listen { ListenAll, ListenSample, ListenMechanism };
    std::atomic<int> listen { ListenAll };
    // Tests: each note's random seed from its key only (ReanimaAudit estres), so that it can be set against itself alone.
    std::atomic<bool> keySeeds { false };
    // Since 09-12-2026 (on; off = as up to 2.8): the voices' control grid of 32 samples counted from the start, not
    // from each block or note, and the sample-and-hold LFOs on a sequence of their own, so that 64, 128 or
    // 512 samples give the same audio.
    static inline bool fixedGridForTests = true;       // tests (SIN_REJILLA = the old grid): every new engine
    std::atomic<bool> fixedGrid { fixedGridForTests };
    static inline bool voiceCeilingForTests = true;     // tests: false = no soft ceiling per voice
    static inline float voiceRiderOver = 2.0f;          // E and F: the voice is turned down 6 dB over the sample's peak (tests: RIDER_DB)
    static inline bool voiceCeilingRoundForTests = false; // tests: true = E and F rounded off as before 06-12-2026 (A/B)

    // Playback position (in samples) of each voice for the UI, or -1.
    std::array<std::atomic<float>, physicalVoices> playheads;
    // SLICE: the slice each voice plays (-1: none), beside its playhead; the window reads both.
    std::array<std::atomic<int>, physicalVoices> playSlices;

    // Key that plays the sample at its root (after "Snap a C").
    // Do3: the key that plays the sample as it is, or moved to its nearest C with Snap a C.
    static constexpr int rootKey = 60;

    // Semitones the sample moves at the root key: 0, or up to C with Snap a C.
    static float snapShift (const SampleData& s, bool snap, bool nameRoot = false) noexcept;
    // Snap a C may use the note of the file name for a sample with none found (set by the processor: samples loaded
    // from 0.9.6 on; projects saved before keep playing as they did).
    std::atomic<bool> nameRootOn { false };
    // Original (CP9): while on, the notes that start play the sample as it is (engine A, its detected envelope, the
    // default settings, your Volumen), with no filter, Mecanismo, modulation or effects, to compare with your sound.
    std::atomic<bool> listenOriginal { false };
    // Protección de CPU (13-12-2026, the user's choice): in a host, playing live, a block whose voices took over 60 % of
    // its time makes the quietest note in Release fade out over 20 ms (two over 85 %), so that the tails that pile up
    // (a dense engine E under a fast arpeggio with a long Release) do not break the audio. Never a held note; off
    // offline and in the tests, where nothing changes. guardFades: how many it has faded (for the tests).
    bool cpuGuard = false;
    std::atomic<int> guardFades { 0 };
    ParamSnapshot originalParams {};
    std::array<std::vector<float>, 2> originalBuf;      // mixed in after the effects; made in prepare()
    bool originalVoices = false;

    // Analysis thread, while the sample is built: tries Warp's Tonos on it and sets tonesHold and
    // tonesGrid. Where Tonos would miss the note, engines A, B and D play it as Textura.
    static void checkTones (SampleData& s);
    static constexpr float tonesPass = 0.7f;     // least share on the right harmonics (set on 176 one shots of the library)

    // Under Warp Tonos, whether this sample is played as Textura instead (engines A, B and D).
    // One note, clear: its cycles repeat and most of its energy is on its harmonics (engine E starts with Coherente on).
    static bool clearNote (const SampleData& s) noexcept;
    static bool tonesFallBack (const SampleData& s, int engine) noexcept;

    // LOOP Normal's Ventana: the part of the loop that plays (samples of the file), from its length in beats and its
    // Posición; the whole loop with Completo, without a tempo, or in SLICE.
    struct LoopWindow { int start = 0, length = 0; bool on = false; };
    static LoopWindow loopWindow (const SampleData& s, const ParamSnapshot& p) noexcept;
    // The Ventana's seam (30-11-2026): a part of a loop read round and round jumps from its end back to its start. The
    // Cruce (LoopXfade, ms) blends it with the audio that follows on in the file: before the end, with what lies just
    // before the Ventana's start (`pre` samples, when there is room there), else after its start with what lies just
    // after its end (`post`). None for the whole loop (the file goes on from its last sample into its first).
    struct LoopSeam { int pre = 0, post = 0; };
    static LoopSeam loopSeam (const SampleData& s, const ParamSnapshot& p, const LoopWindow& w) noexcept;
    static double loopBpmOf (const SampleData& s, const ParamSnapshot& p) noexcept;

    // The matrix's modulation as the knobs show it (their outer ring): that of the last note played (its LFOs,
    // envelopes, velocity, macros...), or with no note sounding the macros alone. Audio thread writes, UI reads.
    std::array<std::atomic<float>, P::NumDests> modShown {};
    // The live drawings (LFOs, envelopes, MIDI expression, the matrix rows): the newest note's modulation, or with
    // no note the LFOs' free phases and the expression of the keyboard. Audio thread writes once per block.
    LiveTelemetry live;
    // An LFO's wave as the voices make it (phase 0-1; S&H: its held value), for the drawings.
    static float lfoShapeValue (int shape, double phase, float sampleHold) noexcept;
    std::pair<float, float> xyModulation (const ParamSnapshot& p) const noexcept;    // the matrix's XY: X and XY: Y now
    // 13-12-2026: the destinations that act after the voices (the XY pad, the rack's levels and sends, ARP · SEQ, MASTER):
    // the newest note's modulation, or with none the sources that need no note. All zero when no row goes to them.
    void globalModulation (const ParamSnapshot& p, std::array<float, P::NumDests>& out) const noexcept;
    static bool isGlobalDest (int dst) noexcept { return dst == P::DstXyX || dst == P::DstXyY || (dst >= P::DstFxMain && dst <= P::DstMstCharacter); }
    // ARP · SEQ's and MASTER's, for the processor (they act outside the engine): the last block's. Audio thread.
    std::array<float, P::NumDests> globalModNow {};
private:
    // the rack's parameters with their modulation (audio thread); on the heap: tools keep processors on their stack
    std::unique_ptr<ParamSnapshot> rackParams = std::make_unique<ParamSnapshot>();
public:
    // An LFO's rate in cycles per second, without its modulation.
    static double lfoRate (const ParamSnapshot& p, int lfo, double bpm) noexcept;
    // The destination that moves a knob's parameter (DstNone: none), and its value moved by `amount` of that
    // destination, in the parameter's own units, as the voices apply it.
    static int destOf (int paramId) noexcept;
    static float modulated (int paramId, float value, float amount) noexcept;

    // The Mecanismo knob, or 0 while its On/Off is off.
    static float mechanismAmount (const ParamSnapshot& p) noexcept;

    // SLICE: where each slice starts (samples of the sample), set on the message thread, read at note-on.
    static constexpr int maxSlices = 128;
    void setSlices (const std::vector<int>& starts) noexcept;
    // The cuts in time order, and which slice each key plays (slot k from Primera nota: slice order[k]).
    void setSlices (const std::vector<int>& cuts, const std::vector<int>& order, const std::vector<float>& gains = {}) noexcept;      // gains: Auto Gain's of each cut, in dB
    int sliceCount() const noexcept { return slicesUsed.load (std::memory_order_acquire); }
    // Whether engine F's worker may still be in a stage of a note that has ended (its sample is not to be freed yet).
    bool dronesLeaving() const noexcept;
    // Engines made to try sounds out in the background (the engine suggested, the dice) go without F's worker, whose
    // priority is high (ANA-20, 27-12-2026): the same sound to the bit. Before prepareFx.
    void withoutWorker() noexcept { workerWanted = false; }
    // LOOP Beats: its cuts as the user left them (hits turned off or added, HitEdits), for the sample they were
    // worked out on; empty: the analysis's own (SampleData::LoopInfo::slices). Message thread.
    static constexpr int maxBeatCuts = 1024;
    void setBeatCuts (const SampleData* owner, const std::vector<int>& cuts) noexcept;
    // Audio thread: the cuts Beats plays for this sample.
    const std::vector<int>& beatSlices (const SampleData& s) const noexcept;
    // Por golpe in TIMBRE: a hit's peak over its first 15 ms, and the peak that counts as full (Brillo darkens the
    // weaker hits as softer keys): that of the loop's strong hits (three quarters of its hits stay under). Message thread.
    static float hitPeak (const SampleData& s, int at) noexcept;
    std::atomic<float> hitStrengthRef { 1.0f };
    // LOOP "Rubber Band": what a voice asks for (tempo, pitch), and the render ready (set on the message thread).
    std::atomic<double> rubberWantTempo { 1.0 }, rubberWantPitch { 1.0 };
    std::atomic<int> rubberWantStart { 0 }, rubberWantLength { 0 };     // the part of the loop (Ventana)
    std::atomic<bool> rubberWanted { false };
    std::atomic<const RubberRender*> rubberReady { nullptr };
    // SLICE diagnosis for the window: the last key received and the slice its voice took (-1: none).
    std::atomic<int> lastSliceNote { -1 }, lastSliceIndex { -1 }, lastSliceFrom { 0 }, lastSliceTo { 0 };
    // CHD's keyboard panel (09-12-2026): the keys the voices play now, one bit per MIDI note, written once per block
    // from the voices themselves (after ARP · SEQ and CHD). `keysPlaying`: its key down; `keysHeld`: its key up but
    // held by the sustain pedal or the sostenuto. A note in its release tail is in neither.
    std::array<std::atomic<std::uint64_t>, 2> keysPlaying {}, keysHeld {};

    // Trozo ONE SHOT (13-12-2026): the slices of the loop copied and analysed as one shots of their own (owned by the
    // processor, which fills this table by the slices' place in the keys' order as their analyses end). Every new note
    // plays the one chosen, a note keeps the one it started with to its end, whatever is chosen meanwhile.
    std::array<std::atomic<const SampleData*>, maxSlices> shotTable {};
    // The processor empties the table, then moves this on; the audio thread forgets the slice it kept and answers
    // with shotSeen. Each voice's slice after every block (null: none) says which copies may still be freed.
    std::atomic<unsigned> shotGeneration { 0 }, shotSeen { 0 };
    std::array<std::atomic<const SampleData*>, physicalVoices> shotInUse {};
    // Audio thread, before process(): whether the mode plays now (LOOP · Slice with Trozo ONE SHOT on) and the slice
    // chosen (Trozo elegido: its place in the keys' order). The new notes play the one chosen, or while its analysis
    // is not ready the one chosen before it; none ready yet: Slice plays as it is. While a slice plays, `p` becomes
    // ONE SHOT's: PlayMode One shot, and what belongs to the loop's file (EDICIÓN's Final, fades and Bucle) left out;
    // Inicio moves into the slice as much as it was moved past the loop's own start. Returns the slice (or null).
    const SampleData* beginShotBlock (ParamSnapshot& p) noexcept;
    // The parameters as Trozo ONE SHOT plays `shot` (a plain ONE SHOT of it; Tal cual: its own shape). `start`: Inicio
    // within it. Also for the dice, which measure the slice that sounds (13-12-2026).
    static void shotParams (ParamSnapshot& p, const SampleData& shot, float start) noexcept;
    // Asked from any thread, done at the start of the next block (27-12-2026): the note Glide starts from forgotten, and the
    // timbre of CC74 back in the middle.
    std::atomic<bool> forgetLastNote { false }, centreTimbre { false };
    // The envelope, Transitorio and Inicio detected (as the parameters hold them), and those of a sample turned round by the
    // host (SampleData::following) put in their place.
    static constexpr int followingParams[8] = { P::AmpA, P::AmpCurve, P::AmpD, P::AmpS, P::AmpFade, P::AmpR, P::TransientMs, P::StartPos };
    static std::array<float, 8> detectedOf (const SampleData& data) noexcept;
    static bool sameValue (float a, float b) noexcept { return std::abs (a - b) <= 1.0e-3f * std::max (std::abs (a), std::abs (b)) + 1.0e-3f; }
    static bool shotWanted (const ParamSnapshot& p) noexcept
    {
        return p[P::SliceShot] > 0.5f && (int) p[P::PlayMode] == P::PlayLoop && (int) p[P::LoopKind] == P::LoopSlice;
    }

private:
    const SampleData* shotNow = nullptr;        // what new notes play in this block (null: not the mode)
    const SampleData* shotKept = nullptr;       // the last slice ready that was chosen
    unsigned shotGenerationSeen = 0;
private:
    void handleMidi (const juce::MidiMessage& m, const ParamSnapshot& p);
    void noteOn (int note, float velocity, const ParamSnapshot& p, int channel = 1);
    void noteOff (int note, const ParamSnapshot& p, int channel = 1);
    void renderVoices (juce::AudioBuffer<float>& buffer, int start, int num, const ParamSnapshot& p);
    void renderAndExpress (juce::AudioBuffer<float>& buffer, int start, int num, const ParamSnapshot& p)
    {
        renderVoices (buffer, start, num, p);
        applyExpression (buffer, start, num);
    }
    // The matrix's Sidechain source over samples [start, start + num) of the block.
    void followSidechain (int start, int num, const ParamSnapshot& p) noexcept;
    Voice* allocateVoice (const ParamSnapshot& p);
    // A voice taken while it still sounds (none free: more notes at once than the spares): the rest of its 4 ms
    // fade is worked out at that moment and played from this ring, instead of cut (approved 23-11). Made in
    // prepare(); the ring is read and cleared as the voices are rendered.
    void fadeStolen (Voice& v, const ParamSnapshot& p) noexcept;
    std::array<std::vector<float>, 2> stolenTail;
    std::array<float, 32> stolenScratchL {}, stolenScratchR {};
    juce::int64 voicesRendered = 0;     // samples the voices have rendered (where the ring is read)
    int stolenMask = 0;
    juce::int64 stolenUntil = 0;       // the ring holds a fade up to here
    Drone::Stream* acquireDrone() noexcept;
    LoopStretcher* acquireStretcher() noexcept;

    // LOOP Complex / Complex Pro and Beats's tails: a stretcher (Bungee, Signalsmith) per note, made in prepare(),
    // never on the audio thread. One for every voice, stolen ones fading out included: with fewer (there were 8),
    // the 9th note sounding at once, release tails counted, found none and played as Textura, broken until
    // an earlier note ended (ReanimaAudit estres).
    static constexpr int numStretchers = stretchedVoices;
    std::vector<std::unique_ptr<LoopStretcher>> stretchers;
    std::atomic<bool> stretchersReady { false };
    void buildStretchers (double sr);

    // Engine F needs long buffers; they are made the first time it is chosen, off the audio thread. One for
    // every voice (with 16, the 17th note at once had none and was left empty).
    static constexpr int numDroneStreams = stretchedVoices;
    std::unique_ptr<Drone::Shared> droneShared;
    std::unique_ptr<Drone::Shared> workerShared;           // the worker's own scratch (never the audio thread's)
    std::unique_ptr<juce::Thread> droneWorker;             // prepares engine F's frames (see Drone::Stream::lock)
    std::vector<std::unique_ptr<Drone::Stream>> droneStreams;
    std::atomic<bool> dronesReady { false };
    std::array<float, 16> droneCurve {};
    bool workerWanted = true;
    std::array<std::atomic<int>, maxSlices> sliceStarts {};
    std::array<std::atomic<float>, maxSlices> sliceAutoGain {};
    std::array<std::atomic<int>, maxSlices> sliceEnds {}, sliceOriginal {}, cutPoints {};      // end -1: the sample's end
    std::atomic<int> slicesUsed { 0 };
    // Under a sequence number too, as Beats's cuts (MOT2-16, 27-12-2026): a note struck while they were being written found
    // no slices and was lost. What the voices read is the audio thread's copy, taken at the start of a block.
    std::atomic<unsigned> slicesSeq { 0 };
    struct Slices
    {
        int count = 0;
        std::array<int, maxSlices> starts {}, ends {}, original {}, cuts {};
        std::array<float, maxSlices> gains {};
    };
    Slices slicesLive, slicesRead;
    unsigned slicesLiveSeq = 0;
    void takeSlices() noexcept;
    // Beats's cuts: written on the message thread under a sequence number (odd while writing), copied by the
    // audio thread at the start of a block when it has moved on and is even (never torn, nothing allocated).
    std::array<std::atomic<int>, maxBeatCuts> beatCutsShared {};
    std::atomic<int> beatCutsCount { 0 };
    std::atomic<const SampleData*> beatCutsOwner { nullptr };
    std::atomic<unsigned> beatCutsSeq { 0 };
    std::vector<int> beatCutsLive;              // the audio thread's copy (room for maxBeatCuts)
    const SampleData* beatCutsLiveOwner = nullptr;
    unsigned beatCutsLiveSeq = 0;
    void takeBeatCuts() noexcept;
    double stretcherRate = 0.0;

    std::vector<std::unique_ptr<Voice>> voices;
    std::unique_ptr<FxRack> fx;
    std::unique_ptr<Mechanism> pedalNoise;     // the sustain pedal of a piano, under Mecanismo
    std::shared_ptr<const SampleData> sample;
    std::shared_ptr<const SampleData> previous;     // the analysis older notes still play (see upgradeSample)
    const SampleData& sampleFor (const Voice& v) const noexcept;

    double sampleRate = 44100.0;
    double bpm = 120.0;
    bool tempoKnown = false;        // the host gave its tempo (LOOP follows it only then)
    // LOOP with Play con el host: the one voice the transport plays, where the host is (quarter notes, at the
    // chunk being rendered), and the key that tunes it.
    bool hostPlaying = false;
    double hostPpq = 0.0, transportPpqNow = 0.0;
    Voice* transportVoice = nullptr;
    double lastLoad = 0.0;          // Protección de CPU: the share of its time the last block took (or the last millisecond)
    double loadSeconds = 0.0;
    int loadSamples = 0;
    int expressionCcWas = -1;
    ParamSnapshot followed {};
    const ParamSnapshot& following (const ParamSnapshot& given) noexcept;
    void guardCpu() noexcept;
    int grainBudget = 0;            // LOOP Complex: grains the notes starting in this block may still compute
    int transportNote = 60;
    void manageTransport (const ParamSnapshot& p);
    struct HeldKey { int note, channel; };
    std::vector<HeldKey> heldNotes;
    bool forgetKey (int note, int channel) noexcept;
    bool pedalDown = false;
    // Sostenuto (CC66, 29-11-2026): the notes held down when it is pressed keep sounding after their keys are let go,
    // until it is released; the notes played after it are not held by it.
    bool sostenutoDown = false;
    float modWheel = 0, aftertouch = 0, breath = 0, expression = 1, pitchBend = 0;     // pitch bend from -1 to 1
    // Expression (29-11-2026): the pedal's value followed sample by sample (about 8 ms), as a level (its square, as a
    // fader) and a brightness (a gentle low pass that closes as it goes down: playing softer), on the voices before
    // the effects, so that their tails go on. At 1 (no pedal) nothing is touched.
    float exprNow = 1.0f;
    std::array<float, 2> exprLow {};
    void applyExpression (juce::AudioBuffer<float>& buffer, int start, int num) noexcept;
    static int expressionController (const ParamSnapshot& p) noexcept;

    // MPE: each note on a channel of its own, with its own bend (in semitones of that channel's range), its
    // pressure and its timbre (CC74). Found from the notes (several channels at once) or from an MPE
    // configuration message; until then every channel acts as one keyboard, as before.
    bool mpe = false;
    std::array<float, 17> chanBend {}, chanPressure {}, chanTimbre {}, chanBendRange {};
    std::array<bool, 17> timbreSeen {};
    std::array<int, 17> rpnMsb {}, rpnLsb {};
    float lastNotePitch = -1.0f;
    int lastBlock = 512;
    float limiterGain = 1.0f;
    Dsp::Biquad bassHigh1, bassHigh2, bassAll;     // Graves mono: the side above the cut, the centre in the same phase
    float bassMonoHz = -1.0f;
    float bassMix = 0.0f;               // how far Graves mono is in (its switch takes 10 ms)
    bool bassFresh = true;              // nothing has sounded since the reset: it is where it is set
    float masterGainL = 1.0f, masterGainR = 1.0f, monoMix = 0.0f;
    juce::LinearSmoothedValue<float> widthNow { 1.0f };      // STEREO WIDTH, gliding (16-12-2026)
    bool masterGainsReady = false;
    juce::uint32 noteCounter = 0;

    // The sidechain (setSidechain) and its follower: the level of what Respuesta listens to, and of its highs for Brillo.
    const float* sideL = nullptr;
    const float* sideR = nullptr;
    int sideLen = 0;
    float sideValue = 0.0f;
    float sideEnv = 0.0f, sideHighEnv = 0.0f;
    int sideResponse = -1;
    Dsp::Biquad sideBand, sideHigh;

    std::array<double, P::numLfos> globalLfoPhase {};
    std::array<float, P::numLfos> globalSampleHold {};
    juce::Random rng { 0x5eed };
    juce::Random holdRng { 0x5eed51ab };      // fixedGrid: the sample-and-hold LFOs' own sequence

    friend class Voice;
};
