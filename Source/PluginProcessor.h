#pragma once

#include "DroneStretch.h"
#include "Params.h"
#include "SampleAnalysis.h"
#include "MasterStage.h"
#include "OutputMeasure.h"
#include "TunerCapture.h"
#include "SynthEngine.h"
#include "EngineAdvice.h"
#include "HitEdits.h"
#include "KeyDetect.h"
#include "MasterLink.h"
#include "StepSeq.h"
#include "ChordGen.h"
#include "PatternPresets.h"
#include "KeyboardCalibration.h"
#include "DspUtil.h"
#include "FactoryPresets.h"
#include "Dice.h"
#include "Diagnostics.h"
#include "JobPool.h"

class ReanimaProcessor : public juce::AudioProcessor,
                         public juce::ChangeBroadcaster,
                         private juce::AsyncUpdater,
                         private juce::Timer,
                         private juce::AudioProcessorValueTreeState::Listener,
                         private juce::AudioProcessorParameter::Listener
{
public:
    ReanimaProcessor();
    ~ReanimaProcessor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;
    void processBlockBypassed (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlockBypassed;
    void reset() override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool supportsMPE() const override { return true; }     // the host may send MPE (and VST3 note expression)
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override;

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return "Reanima"; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    //==============================================================================
    // Message thread. The analysis takes a while, so it runs in the background: the sample
    // arrives through a change message. Offline tools can wait for it with loadSampleNow().
    void loadSample (const juce::File& file);
    // «Clip de Live» (28-12-2026): the audio clip selected in Ableton Live, told by MASTER LINK; only the part of its file the
    // clip uses, and the tempo of its warp as BPM original. Message thread. Returns why it could not be, to be shown.
    juce::String loadLiveClip();
    // Why the clip selected now cannot be loaded; empty: it can.
    static juce::String whyNotLiveClip (bool linked, const masterlink::Clip&);
    // Snap a C may use the note of the file name for this sample (CP9: samples loaded from 0.9.6 on).
    bool usesNameRoot() const noexcept { return nameRootHint.load() > 0; }
    bool loadSampleNow (const juce::File& file);
    bool isLoading() const noexcept { return loading.load(); }
    // Offline tools without a message loop: what the timer and the async updates would do now.
    void serviceMessageThread() { timerCallback(); handleAsyncUpdate(); }
    const SampleData* engineSampleForTest() const noexcept { return engine.sampleForTest(); }   // tests only, audio thread
    juce::String takeLoadError();

    // A new, empty instance plays a demonstration sample (built into the plugin) so there is something to
    // play and to follow the guides with. Only once, only if nothing else came first: a project being
    // opened, a preset, a sample loaded by the user. Tools that make their own instances can turn it off.
    static inline bool offerDemo = true;
    static constexpr const char* demoName = "Demo · synth pluck";
    // Only when there is no audio at all: a project carries its sample inside.
    bool sampleIsMissing() const { return uiSample == nullptr && sampleFile != juce::File() && ! sampleFile.existsAsFile(); }
    juce::String sampleFileName() const { return sampleFile.getFileName(); }
    std::shared_ptr<const SampleData> getSample() const { return uiSample; }

    // The engine that suits the sample in use (EngineAdvice, 23-12-2026). Asked for by the window while it is open: the
    // first time it is worked out in the background, and until then the answer has no engine. None in LOOP either.
    const EngineAdvice::Result& engineAdvice();
    // «Auto»: a new sample comes with that engine set. The user's choice, for every project (the window reads and keeps it).
    static std::atomic<bool>& autoEngine() noexcept { static std::atomic<bool> on { false }; return on; }
    void resetEnvelopeToDetected();


    // The drawn filter of engine F, in dB per point (Drone::curvePoints). Saved with the project.
    float getDroneCurve (int point) const noexcept { return droneCurve[(size_t) point].load(); }
    void setDroneCurve (int point, float db) noexcept;
    void snapshot (ParamSnapshot& out) const;

    // Editing the sample itself (message thread). Positions are samples of the sample as it is shown,
    // reversed or not. The original file is never touched: the edited audio is kept in the project.
    enum class Edit { Trim, Delete, Silence, Cut, Paste, Reverse, FadeIn, FadeOut, Normalize, Gain, SeamlessLoop };
    bool edit (Edit what, int from, int to, float amount = 0.0f);
    void copyAudio (int from, int to);
    bool hasClipboard() const noexcept { return clipboard.getNumSamples() > 0; }
    bool isEdited() const noexcept { return edited; }

    // Undo and redo of what the user does: knobs and menus, presets, loaded samples and edits.
    // A knob turned by hand is one step; automation from the host is not recorded.
    bool undo();
    bool redo();
    bool canUndo() const noexcept { return historyPos > 0; }
    bool canRedo() const noexcept { return historyPos < (int) history.size(); }
    void endOpenGestures();             // the window goes with a knob or a handle held: let go here
    void holdStroke (bool down) noexcept;       // something drawn by hand that is not a parameter: no step of the history until it ends
    void noteUserChange() noexcept;     // for changes made without a parameter gesture (a step of the history)

    // What the output did since the last call, for the meter.
    // 17-12-2026: measured on the final output (after MASTER: what the host receives). peak: the true peak (4x, as
    // BS.1770); meanSquare: of the signal; kMeanSquare: of the K-weighted signal (loudness); samples and rate: how
    // much the reading covers (the meter's loudness windows).
    struct MeterReading { std::array<float, 2> peak {}, meanSquare {}, kMeanSquare {}; int samples = 0; double rate = 48000.0;
                          float inputPeak = 0.0f; };     // inputPeak: the sample peak that enters MASTER (the tests' drive)

    // The calibration of the MIDI keyboard (KeyboardCalibration.h): this computer's, read when the instance is made,
    // set from its panel. The last velocity and pressure the keyboard sent, as it sent them, for the panel (and the
    // number of notes received, to tell a new one).
    void setKeyboardCalibration (const KeyboardCalibration::Settings& s) { keyboardCalibration = s; calibrationMaps.set (s); }
    const KeyboardCalibration::Settings& getKeyboardCalibration() const noexcept { return keyboardCalibration; }
    static KeyboardCalibration::Settings savedKeyboardCalibration();
    static void calibrateAll (const KeyboardCalibration::Settings& s);      // every Reanima open in this program
    static inline bool loadKeyboardCalibration = true;      // tools that measure the plugin turn it off
    std::atomic<int> rawVelocity { -1 }, rawPressure { -1 }, rawNotes { 0 };

    // The matrix from a drop or a menu (29-11-2026), always through its own parameters (saved, automatable, the same
    // row the MATRIZ page shows). Connect: the row that already joins the two (Existed), else the first free row,
    // at +25 % (Created), or none free (Full). slot: the row.
    enum class Connect { Created, Existed, Full, Invalid };
    Connect connectModulation (int source, int destination, int& slot);
    void setModulationAmount (int slot, float amount);
    void removeModulation (int slot);
    // The rows that move a destination (in order), for the knob's menu.
    std::vector<int> modulationSlotsFor (int destination) const;
    MeterReading takeMeterReading();
    // What leaves, for the tuner of SALIDA (21-12-2026): written by the audio thread while a tuner asks for it.
    TunerCapture tunerCapture;
    // The MASTER stage's meters (the valve's activity, the true peak out, the limiter's reduction): the editor reads them.
    // The correlation of the plugin's output, L and R (16-12-2026: the bar under STEREO WIDTH): -1 to +1 over ~300 ms.
    struct Correlation { float value = 1.0f, levelDb = -120.0f; bool active = false; };
    Correlation correlationNow() const noexcept;
    // MASTER's limiter: Apagado, True Peak or Directo (16-12-2026: one choice instead of two switches)
    void measureCorrelation (const juce::AudioBuffer<float>& buffer) noexcept;
    std::array<double, 3> corrMean {};                      // the audio thread's running means (L*L, R*R, L*R)
    std::array<std::atomic<float>, 3> corrShared {};        // the same, for the editor
    static void upgradeToVersion7 (juce::ValueTree& state);      // an older project or preset (setStateInformation)
    int limiterMode() const noexcept { return P::limiterModeOf (paramValue (P::MstLimiter)); }
    MasterStage::Telemetry& masterTelemetry() noexcept { return directShown ? masterDirect.telemetry() : masterStage.telemetry(); }
    // the delay the output stage has with Modo directo on or off and the valve and the limiter as they are now
    int masterLatency (bool direct) const
    {
        return masterLatencyFor (masterKey (direct, paramValue (P::MstValveOn) > 0.5f, limiterMode() != P::LimiterOff));
    }

    // Presets: the whole state, sample path included, in a file the user names (message thread).
    static constexpr const char* presetExtension = ".reanimapreset";
    juce::File getPresetFolder() const;
    void setPresetFolder (const juce::File& folder) { presetFolder = folder; }
    juce::Array<juce::File> getPresets() const;
    // Moves a preset of the user's to the computer's trash (deleted if there is none). Only files of the
    // preset folder with the preset extension: the factory ones are not files and cannot be reached.
    // What is loaded stays as it is: a project carries its whole state, not a link to the file.
    bool deletePreset (const juce::File& file);
    // Two kinds of preset (06-12-2026). With its sample: the whole sound, the sample's audio inside the file (FLAC), with
    // its path and the print of its audio; loading it brings that sample back. Only the settings: no sample in it;
    // loading it keeps the sample that is loaded and what belongs to it (its start and end, its loop points, its
    // slices and edited hits), and sets everything else. Presets saved before have their sample inside: with sample.
    enum class PresetKind { Settings, WithSample };
    bool savePreset (const juce::String& name, bool withSample = true);
    static PresetKind presetKindOf (const juce::File& file);
    // The two versions of a preset saved at once (06-12-2026): each its own file, the same base name and the kind after
    // it («Nombre — Parámetros», «Nombre — Parámetros + Sample»), so that neither ever writes over the other. A name
    // that already ends in one of them gives its base (saving a loaded version again). The version with the sample
    // needs a sample loaded. `written`: the names saved; false if any asked for could not be.
    static juce::String presetBaseName (const juce::String& name);
    static juce::String presetVersionName (const juce::String& base, bool withSample);
    juce::Array<juce::File> presetVersionFiles (const juce::String& base, bool settingsOnly, bool withSample) const;
    bool savePresetVersions (const juce::String& base, bool settingsOnly, bool withSample, juce::StringArray* written = nullptr);
    float autoGainNow() const;
    bool hasSampleLoaded() const noexcept { return rawAudio != nullptr; }
    // What a preset load found. sampleMissing: the preset names a sample file that is not there and has no audio of its
    // own; its settings were set on the sample that is loaded (as a settings-only preset), the sample left as it was.
    struct PresetLoad
    {
        bool ok = false, sampleMissing = false;
        juce::String sampleName;
        juce::File samplePath;
        juce::uint64 samplePrint = 0;
    };
    bool loadPreset (const juce::File& file, PresetLoad* result = nullptr);
    // The preset again, with its sample found elsewhere (moved, or chosen by hand).
    bool loadPresetWithSample (const juce::File& preset, const juce::File& sample);
    // A preset's name as shown: the factory ones are known inside (projects, favourites) as "Fábrica · X", which tells
    // them from a preset of the user's called the same; only X is shown (11-12-2026).
    static juce::String shownPresetName (const juce::String& name);
    juce::String getPresetName() const { return apvts.state.getProperty ("presetName").toString(); }

    // Factory presets: templates that keep the loaded sample (see FactoryPresets.h).
    void applyFactoryPreset (int index);

    // The dice: a random sound (Randomizer), checked and levelled by playing a note offline first; a sound
    // that comes out silent or far too loud is thrown away and another made. One step of the history.
    // 07-12-2026: the rolls come from a deck of 1000 (Dice.h), none twice in a cycle; the preset's name says which.
    void randomize();
    // The dice of the tabs (07-12-2026), each from its own deck of 500 and touching only its own module (and turning
    // it on): FX (the three chains, the sends and levels; its level matched to the sound without effects), ARP · SEQ
    // (how it plays and its pattern; the key, Sync, Tempo, Latch and Densidad stay the user's) and STEP FX (its three
    // lanes and the pad's destinations; Inicio stays the user's). One step of the history each. They return the
    // roll's place in its cycle ("12/500").
    juce::String rollFx();
    juce::String rollArp();
    std::pair<float, float> measure (float* loudest = nullptr, bool chord = false, float* monoLoss = nullptr) const;  // loudness (RMS dB) and peak (dB) of a note played now, offline
                                                                    // (a chord when ARP · SEQ is on); loudest: its loudest 400 ms (dB)
    juce::String rollStepFx();
    // The same rolls asked for by a click (11-12-2026): worked out on a thread of their own, heard when ready; of
    // several clicks on a die the last counts. isRolling: one of that kind (-1: any) is on its way.
    void rollInBackground (int kind);
    // 13-12-2026: the general die's risk (Dice::Risk), chosen beside it; a preference of this computer, kept by the editor.
    std::atomic<int> diceRisk { Dice::RiskMusical };
    bool isRolling (int kind = -1) const noexcept;
    void prepareDice();              // their decks made ahead (the window opens)
    Dice::Draw lastRoll;            // the last roll of any die (its seed: for the tests)

    // Snap a C as the user's own choice: once turned on it stays on through presets, the dice, other
    // changes and saving, and is saved with the project. Off, each preset decides as before.
    void setSnapPreference (bool on);
    bool snapPinned() const { return (bool) apvts.state.getProperty ("snapPinned", false); }
    // The host's tempo as the last block saw it; 0 when the host gives none.
    double getHostBpm() const noexcept { return lastBpm.load(); }

    // SLICE: where each slice starts (samples of the sample, from 0), as the engine plays them; the first key
    // (Primera nota) plays the first. Moving, adding or removing a marker by hand turns Cortes to "MANUAL".
    std::vector<int> getSlices() const { return slicePoints; }
    // The loop as a MIDI clip of its slices (a temporary .mid), for dragging into the DAW; empty if none.
    juce::File writeSliceMidi() const;
    // EDICIÓN: the order of the slices on the keys (key k plays slice order[k]); saved with the project.
    std::vector<int> getSliceOrder() const { return sliceOrder; }
    void setSliceOrder (const std::vector<int>& order);

    // Trozo ONE SHOT (13-12-2026): in LOOP · Slice, every key plays the slice chosen as a one shot of its own. The
    // slices are copied (the loop and its cuts are never touched), their edges cleaned of clicks, and analysed as a
    // one shot just loaded, on a thread of their own: the one chosen first, then the nearest. Message thread.
    bool shotModeOn() const;                        // its switch on, in LOOP · Slice (off elsewhere: paused, kept)
    int shotPick() const;                           // the slice chosen, 1 to the number of slices (0: none)
    void stepShot (int delta);                      // the arrows: one slice back or on, round from the ends
    void setShotOn (bool on);                       // the switch: on, the slice last chosen, else the last played
    std::shared_ptr<const SampleData> shotChosen() const;   // the copy of the slice chosen (null while it is analysed)
    std::shared_ptr<const SampleData> shotSounding() const; // what the keys play now: the one chosen, else the one before
    int shotsAnalysed() const;                      // how many slices are ready (the one chosen and its neighbours are kept)
    bool shotsBusy() const { return shotRunning.load() > 0; }
    int shotsWaitingToBeFreed() const { return (int) shotsRetired.size(); }     // tests
    // Tests: the copy of a slice made as the job makes it (its edges, before the analysis); fade in ms at its end.
    static juce::AudioBuffer<float> sliceShotAudio (const SampleData& s, int from, int to, double fadeMs);
    struct SliceNote { int key; double beat, length; };
    std::vector<SliceNote> sliceSequence (double& bpm, double& beats) const;
    // EXPORTAR AUDIO: what the plug-in plays, rendered offline (format 0 WAV, 1 AIFF, 2 FLAC; bits 16/24/32).
    bool renderExport (const juce::File& out, int format, double rate, int bits, juce::String& error) const;
    bool renderSound (double rate, juce::AudioBuffer<float>& result, juce::String& error) const;
    // The same without holding the window (EST-09, UI-22; 27-12-2026): the sound as it is now, made on a thread of its own; the
    // answer comes on the message thread, unless the plugin has gone.
    void exportInBackground (const juce::File& out, int format, double rate, int bits, std::function<void (bool, const juce::String&)> done);
    void dragFileInBackground (std::function<void (const juce::File&, const juce::String&)> done);
    void resampleInBackground (std::function<void (bool, const juce::String&)> done);
    static bool writeAudioFile (const juce::File& out, const juce::AudioBuffer<float>& audio, int format, double rate, int bits, juce::String& error);
    // EXPORTAR dragged to a track: a WAV of what plays (empty file: nothing to render)
    juce::File renderDragFile (juce::String& error) const;
    // Remuestrear: what plays becomes the sample (one step of the history)
    bool resample (juce::String& error);
    void setSliceMarks (std::vector<int> marks);

    // The sample browser's preview: a file heard as it is (its first 15 s, at -6 dB), mixed into the output
    // after the instrument, without touching the loaded sample. Message thread; nothing allocated or freed on the
    // audio thread (the clip goes in through a mailbox, the one it replaces comes back through another).
    // The file is read on a thread of its own (30-11-2026: up to 15 s were decoded on the message thread at each row
    // chosen); a request made after it, or stopPreview, makes it come to nothing. True if the file exists.
    bool previewFile (const juce::File& file);
    std::shared_ptr<void> browserKeeps;     // the catalogue and the disks' threads, from the first time the browser opens (see it)
    void stopPreview() noexcept { ++previewRequest; previewStop.store (true, std::memory_order_release); }
    bool isPreviewDecoding() const noexcept { return previewDecoding.load() > 0; }
    bool isPreviewing() const noexcept { return previewOn.load (std::memory_order_acquire); }
    // 17-12-2026: the preview's volume, in dB (the browser's bar; -48 or less is silence). Default -6 dB, as it always was.
    void setPreviewVolumeDb (float db) noexcept { previewVolume.store (db <= -48.0f ? 0.0f : juce::Decibels::decibelsToGain (db), std::memory_order_relaxed); }

    // The key (message thread). What the sample says (its name, else its sound: worked out in the background
    // after each load), what the notes played say, and the one in use: by hand, or the estimate of the chosen
    // source when it is sure enough (60 %), else the last one that was (a doubtful one is shown, not applied).
    KeyDetect::Estimate sampleKey() const;
    KeyDetect::Estimate midiKey() const { return midiHistogram.estimate(); }
    KeyDetect::Estimate externalKey() const { return sideStream.estimate(); }      // the sidechain's
    // The chord: of the keys down now, of the sidechain's sound now, and the last ones played or heard (up to 8).
    KeyDetect::Chord midiChord() const;
    KeyDetect::Chord externalChord() const { return sideStream.chord(); }
    std::vector<KeyDetect::Chord> chordProgression() const { return progression; }
    static constexpr float chordHeardSure = 0.2f;      // the sound's chord: shown and kept from here (7 times in 10)
    void clearProgression() { progression.clear(); }
    double externalSeconds() const { return sideStream.secondsHeard(); }       // pitched seconds heard (fading)
    bool hasSidechain() const { return getBusCount (true) > 0; }
    juce::VST3ClientExtensions* getVST3ClientExtensions() override { return &vst3Extensions; }
    // scale: a StepSeq::ScaleId (by hand any of them; estimated, major or minor)
    // fromLive: Live's key (SYNC DAW with REANIMA Link's signal); liveWaiting: SYNC DAW on and no signal (the key is
    // then the one of Tonalidad de); liveScaleOff: the signal says Live's Scale Mode is off (same).
    struct KeyInUse { int root = 0; bool minor = false; int scale = 0; bool doubtful = false; KeyDetect::Estimate estimate;
                      bool fromLive = false, liveWaiting = false, liveScaleOff = false; };
    KeyInUse keyInUse();
    // SYNC DAW (07-12-2026): the key follows Live's (Live sends it to the REANIMA Link device, a MIDI effect of Max for
    // Live before Reanima, which passes it on as controllers 102 to 105). The project's, never a preset's.
    bool keySync() const { return (bool) apvts.state.getProperty ("keySync", false); }
    void setKeySync (bool on)
    {
        if (on) apvts.state.setProperty ("keySync", true, nullptr); else apvts.state.removeProperty ("keySync", nullptr);
        noteUserChange();
    }
    bool linkHeard();                                   // REANIMA Link's signal (2.5 s) or MASTER LINK's (3 s)
    // MASTER LINK (27-12-2026): one device in any track of the Live Set tells every Blackpanda plugin its scale, over
    // UDP within this computer (Source/MasterLink.h, a copy of the common receiver). Listened to only once SYNC DAW is
    // on. The controllers of the own track, when they come, are heard first. false: only the controllers (tests).
    static inline bool masterLinkDefault = true;        // (the tests of the window: whatever Live is open on this computer)
    bool masterLinkOn = masterLinkDefault;
    // Ajustar al acorde: what the window says of it. Message thread only.
    struct LiveChord { bool wanted = false, linked = false, track = false, playing = false, sounding = false; juce::String name; };
    LiveChord liveChord();
    // Afinación de Live, for the window: the La in use, in Hz; 0: not asked for. usable: false, the Set's cannot be followed.
    struct LiveTuningNow { double a4 = 0.0; bool usable = true; };
    LiveTuningNow liveTuningNow() const;
    masterlink::Receiver* masterLink();                 // message thread only; nullptr with SYNC DAW off
    // The same receiver whatever SYNC DAW says, for «Clip de Live»: the window opens it (28-12-2026). Message thread only.
    masterlink::Receiver* liveLink();
    // CHD: the notes it plays now, as a chord (for the detector), and the notes themselves.
    KeyDetect::Chord chdChord() const;
    std::vector<int> chdNotes() const;
    // CHD's eleven buttons as they act now (bit per button: Mayor ... Dis, 6 ... 13), with the keyboard's
    int chdButtonsShown() const noexcept { return chdKeys.shown.load (std::memory_order_relaxed); }
    // CHD's keyboard panel (09-12-2026), read by the message thread at its frame rate: what each key does now, one bit
    // per MIDI note. `in`: the keys down as they come (the keyboard, the host, the panel's mouse); `chord`: CHD's notes;
    // `playing` / `held`: what the voices play (after ARP · SEQ), key down / kept by the pedal.
    struct PanelKeys { std::uint64_t in[2] {}, chord[2] {}, playing[2] {}, held[2] {}; int buttons = 0; };
    PanelKeys panelKeys() const noexcept;
    // The panel's mouse: a key pressed (velocity 1-127) or let go (0), played as if it came from the MIDI keyboard at
    // the next block. Message thread only (one writer).
    void playFromPanel (int note, int velocity) noexcept;
    static Chd::Settings chdSettings (const ParamSnapshot& p) noexcept;
    void fixKey (const KeyDetect::Estimate& e);       // the estimate set by hand (Tonalidad de: MANUAL)
    static constexpr float keySure = 0.6f;
    // ARP · SEQ: the pattern (message thread; saved with the project and the preset), the player's steps for
    // the grid, the MIDI clip of the pattern (as the DAW would play it: `bars` bars at its tempo, or 120).
    StepSeq::Pattern seqPattern() const { return StepSeq::Pattern::fromString (apvts.state.getProperty ("seqPattern").toString()); }
    void setSeqPattern (const StepSeq::Pattern& p);
    // STEP FX (06-12-2026): its lanes (message thread; saved with the project and the preset) and the steps playing.
    StepFx::Pattern stepFxPattern() const { return StepFx::Pattern::fromString (apvts.state.getProperty ("stepFxPattern").toString()); }
    void setStepFxPattern (const StepFx::Pattern& p);
    const StepFx::Processor& stepFxPlayer() const noexcept { return engine.stepFx; }
    const StepSeq::Player& seqPlayer() const noexcept { return arp; }
    juce::File writeSeqMidi (int bars = 0) const;          // 0: as long as the lanes take to meet again (up to 8 bars)
    static juce::File patternFolder();
    // The factory presets of STEP FX and ARP · SEQ (PatternPresets.h, 06-12-2026): applied (the module switched on),
    // and the one that matches what is set now (-1: none, the patterns drawn or changed by hand).
    void applyStepFxPreset (int index);
    void applyArpPreset (int index);
    int currentStepFxPreset() const;
    int currentArpPreset() const;
    // LOOP: the hits the user turned off or added (saved with the project and the preset, kept when the sample is
    // analysed again; a new sample starts without). They apply to SLICE's Transitorios, Por golpe and Beats.
    void setHitEdits (const HitEdits& edits);
    HitEdits getHitEdits() const;
    // Beats's cuts as they play with those corrections (empty: none, the analysis's own).
    std::vector<int> getBeatCuts() const { return beatPoints; }
    // The cuts of the loop as they play now (SLICE's slices, Por golpe's hits, or Beats's cuts), and whether a
    // click may turn them off or on (LOOP Normal, or SLICE by Transitorios). Shared by SAMPLE and EDICIÓN.
    std::vector<int> getLoopCuts() const;
    bool hitsEditable() const;
    // A click on a cut (isCut) or on a hit turned off: off, or back on. A new hit at `at`. Message thread.
    void toggleHit (int at, bool isCut);
    void addHit (int at);
    // The loop's length in beats as LOOP plays it (BPM original, Tiempos, or what was detected); 0 unknown.
    double loopBeatsNow() const;

    // The welcome tour belongs to the instance: shown once when it is new, closed, never again in it (through
    // presets, closing and opening the window, saving and reopening the project, duplicating the track). A new
    // instance on another track starts over. Kept in the instance's own state, not in a preference of the computer.
    bool welcomeShown() const { return (bool) apvts.state.getProperty ("welcomeShown", false); }
    void setWelcomeShown() { apvts.state.setProperty ("welcomeShown", true, nullptr); }
    static juce::String factoryPresetName (int index);

    // FX rack editing (message thread).
    void setFxSlotType (int slot, int type);
    void moveFxSlot (int fromSlot, int toChain, int toIndex);
    float paramValue (int index) const { return paramPtrs[(size_t) index]->load(); }

    juce::AudioProcessorValueTreeState apvts;
    SynthEngine engine;
    bool cpuGuardInTests = false;      // the tests switch Protección de CPU on (a host has it on when playing live)

private:
    using Audio = std::shared_ptr<const juce::AudioBuffer<float>>;

    // The error log (Diagnostics.h): its thread, shared by every instance, only inside a host or the standalone app.
    // First of all, so that it is the last to go.
    std::unique_ptr<juce::SharedResourcePointer<Diagnostics::Monitor>> monitor;
    std::shared_ptr<Diagnostics::Telemetry> diagnostics = std::make_shared<Diagnostics::Telemetry>();
    int diagnosticTicks = 0;
    juce::String stateInWords() const;

    // What a load has to do, and what it produced.
    struct Load
    {
        int id = 0;
        juce::File file;                                        // read it, unless audio is already there
        std::shared_ptr<const juce::AudioBuffer<float>> audio;
        double rate = 44100.0;
        juce::String name;
        bool reverse = false, forAllEngines = true, applyDetected = true;
        bool modern = true;                                     // the models of the new engines (P::NewEngines)
        bool growing = true;                                    // (SampleData::growing)
        std::shared_ptr<std::atomic<bool>> stop;                // set while it runs: it gives up at its next stage
        bool sameSound = false;                                 // only more analysis of the sample that sounds
        bool inPlace = false;                                   // the sample there is, analysed once more (Reverse, the other engines): it stays if that fails
        float oldStart = -1.0f;                                 // "Inicio" saved by an earlier version
        float bpm = 0.0f;                                       // a clip of Live with warp: its tempo
        bool earlierDetection = false;                          // saved before the attack of a swelling note was read where it settles
        bool edit = false, structural = false, followDetected = false;  // an edit, one that moved the timing, an envelope left as detected
        juce::String encoded;                                   // the audio as saved in a project, to decode
        bool cut = false;                                       // the file was longer than what is loaded (120 s)
        bool damaged = false;                                   // that copy is not the one that was saved: the file first, if it is there
        // Reverse moved by something that brings its own settings (a preset, the dice): of what the analysis detects only what
        // was still as the one before detected it is set; moved by the host: nothing is set, the engine follows (flipFrom)
        bool keepOwn = false, byHost = false;
        SampleData::Following follow;
        bool record = false;                                    // a step of the history, made by the user
        bool fresh = false;                                     // a sample the user loaded: a session of its own starts
        bool advise = false;                                    // «Auto»: with the engine that suits it (advice)
        EngineAdvice::Result advice;
        Audio before;                                           // ...and what it replaces
        double rateBefore = 44100.0;
        juce::String nameBefore;
        juce::File fileBefore;
        bool editedBefore = false;
        int nameRootBefore = 0;
        std::shared_ptr<SampleData> data;
    };

    // The sample being analysed (22-12-2026): until its analysis ends, a project saved keeps this one, not the one it
    // replaces (or none). Kept from startLoad to finishLoad; guarded by savedLock.
    struct Arriving
    {
        int id = 0;                                             // its load
        bool active = false, fresh = false, applyDetected = false;
        bool replacing = false;                                 // over another sample, still the one in rawAudio
        juce::File file;
        juce::String name, encoded;
        Audio audio;
        double rate = 44100.0;
        juce::File fileBefore;                                  // the one it replaces, if it cannot be read
        juce::String nameBefore;
        bool editedBefore = false;
        int nameRootBefore = 0;
    } arriving;
    // What a project saved now takes, whole: its name, its audio, its file and its marks are those of one sample, whatever thread
    // the host saves from (EST-23, 27-12-2026: in the middle of a load it could take the audio of one with the name of another).
    // Changed in one go (keepForSaving), at the end of what changes the sample; guarded by savedLock.
    struct Kept
    {
        juce::File file;
        Audio audio;
        double rate = 44100.0;
        juce::String name;
        bool edited = false;
        int nameRoot = 0;
        Arriving arriving;
    } kept;
    int changingSample = 0;                                     // message thread: a load is being put in, kept stays until it is
    void keepForSaving();
    void writeSample (juce::ValueTree& state);
    void unloadSample();
    static void sectionBypass (ParamSnapshot& p, float filterGain, float matrixGain) noexcept;
    static void settledSections (ParamSnapshot& p) noexcept;

    juce::AudioBuffer<float> shownAudio() const;
    void rememberCurrentSample (Load& load);
    // Chosen while a new sample is analysed (EST-04, 27-12-2026): the preset is put again once the sample is in, and the
    // controls taken by hand meanwhile stay where they were left. Before, the new sample's fresh start threw it all away.
    std::function<void()> chosenMeanwhile;
    std::array<std::atomic<bool>, P::Count> movedMeanwhile {};
    std::atomic<bool> freshOnItsWay { false };
    bool freshLoading() const noexcept { return freshOnItsWay.load() && loading.load(); }
    // Who moved Reverse last (parameterChanged): the user, the plug-in itself (a preset, the dice, undo) or the host.
    enum ReverseBy { ByHost, ByHand, ByItself };
    std::atomic<int> reverseBy { ByHost };
    std::atomic<bool> reverseGesture { false };
    bool reverseRestored = false;                    // by Deshacer or Rehacer, which bring the envelope too
    std::atomic<bool> engineChoiceMoved { false };   // Reverse, Motor... moved from another thread: seen to by the timer
    void applyFollowing (const SampleData& before, const SampleData& now);
    // What a factory preset or the dice put in place of the user's own Graves mono and key of the song: given back when
    // the next one does not name them (EST-27, 27-12-2026).
    void giveBackOwn (ParamSnapshot& p) const;
    void keepOwn (const ParamSnapshot& own);
    // An export started right after opening the project (EST-10, 27-12-2026): the audio waits for its sample.
    void takeSampleOffline();
    int offlineGaveUp = 0;                           // the load that took too long: not waited for again (audio thread)
    std::weak_ptr<const juce::AudioBuffer<float>> demoAudio;        // the demo, while it is the sample loaded
    void installEdit (Audio audio, bool structural);
    bool envelopeIsDetected() const;
    static juce::String encodeAudio (const juce::AudioBuffer<float>& audio, double rate, const std::atomic<bool>* giveUp = nullptr);
    static bool decodeAudio (const juce::String& text, juce::AudioBuffer<float>& audio, double& rate);
    juce::String savedAudio (const Audio& audio, double rate);
    static bool isIntact (const juce::String& text);
    void encodeInBackground();

    bool needsAllEngines() const;
    bool wantsModern() const { return paramPtrs[P::NewEngines]->load() > 0.5f; }
    void startLoad (Load load);
    static void runLoad (Load& load, const std::function<bool()>& giveUp = nullptr);
    static void readAndAnalyse (Load& load, const std::function<bool()>& giveUp);
    void finishLoad (Load& load);
    void install (std::shared_ptr<SampleData> data, bool applyDetected, bool sameSound = false);
    void keepLingering();
    void applyDetected (const SampleData& data);
    struct DiceJob;
    void fillDiceJob (DiceJob& job, int kind) const;
    void workOutDice (DiceJob& job) const;          // any thread
    void applyDice (const DiceJob& job);
    juce::String rollNow (int kind);
    void dropDice() noexcept;
    void startNextDice();
    void finishDice();
    std::pair<float, float> measureOf (const std::shared_ptr<const SampleData>& s, const ParamSnapshot& p, const StepSeq::Pattern& pattern,
                                       const StepFx::Pattern& stepFx, const std::atomic<bool>* cancel, float* loudest, bool chord, float* monoLoss, bool whole = false,
                                       double ahead = 0.0) const;
    std::shared_ptr<DiceJob> diceRunning;           // message thread
    std::array<unsigned, Dice::numKinds> diceWanted {}, diceWantedIn {};
    unsigned diceClicks = 0;
    std::atomic<unsigned> diceGeneration { 0 };     // another one: what was being rolled before is dropped
    std::atomic<bool> diceDone { false }, diceStop { false };
    std::atomic<bool> leaving { false };        // the instance is going: an analysis under way gives up at its next stage
    bool dicePrepared = false;
    JobPool dicePool { "Reanima dice" };
    void startFresh();
    void applyLoopGate();
    void setParam (int index, float value);
    void parameterChanged (const juce::String& parameterID, float newValue) override;
    void measureOutput (const juce::AudioBuffer<float>& buffer) noexcept;
    void handleAsyncUpdate() override;
    void timerCallback() override;
    void loadDemo();
    void saturateOutput (juce::AudioBuffer<float>& buffer) noexcept;
    void runMaster (float* l, float* r, int n) noexcept;
    MasterStage masterStage;
    // Modo directo (13-12-2026): the second stage, which one the message thread wants, the switch's fade
    MasterStage masterDirect;
    std::atomic<bool> directWanted { false };
    bool directShown = false;
    // the output stage in the path: 1 Modo directo, 2 the valve's oversampling, 4 the limiter's lookahead (14-12-2026:
    // off, they add no delay). masterNow: the audio thread's; masterShownKey: the one the host was told.
    int masterNow = 4, masterShownKey = -1;
    // a restart of the host that only follows our own delay change keeps what plays (prepareToPlay, 17-12-2026)
    std::atomic<int> latencyToldAt { 0 };
    std::atomic<juce::uint32> latencyToldTime { 0 };
    double preparedRate = 0.0;
    int preparedBlock = 0;
public:
    std::atomic<int> restartsKept { 0 };        // how many (tests)
private:
    static int masterKey (bool direct, bool valveOn, bool limiterOn) noexcept { return (direct ? 1 : 0) | (valveOn ? 2 : 0) | (limiterOn ? 4 : 0); }
    int masterLatencyFor (int key) const noexcept
    {
        return ((key & 1) != 0 ? masterDirect : masterStage).latencyFor ({ (key & 2) != 0, (key & 4) != 0 });
    }
    int masterKeyFromParams() const { return masterKey (limiterMode() == P::LimiterDirect, paramValue (P::MstValveOn) > 0.5f, limiterMode() != P::LimiterOff); }
    int directFade = 0, directFadeLength = 1;      // > 0: fading out; < 0: coming in (its delay, then up)
public:
    static inline bool skipMasterStageForTests = false;     // tests: the signal as it enters the output stage
    // Blocks whose output had a sample that was not a number (NaN or infinite) and was silenced (see processBlock);
    // tests: a NaN put into the next block before the output check.
    std::atomic<int> nonFiniteBlocks { 0 };
    static inline std::atomic<bool> injectNonFiniteForTests { false };
private:
    static constexpr int monoScratchSize = 256;
    std::array<float, monoScratchSize> monoScratch {};
    void applySetup (const std::vector<Factory::Setting>& values, const std::vector<std::pair<int, float>>& effects,
                     const std::vector<Factory::FxSetting>& fx, bool keepEnvelope);
    juce::Random dice;
    int demoCountdown = 4;          // timer ticks (0,1 s) before the demo is offered
    bool demoSettled = false;       // the demo was loaded, or something else came first
    void parameterValueChanged (int, float) override {}
    void parameterGestureChanged (int, bool starting) override;

    using Curve = std::array<float, Drone::curvePoints>;
    // What the history keeps besides the parameters (08-12-2026): the state's own texts the user changes
    // (ARP · SEQ's steps, STEP FX's lanes, EDICIÓN's slices and hits, SYNC DAW, the preset's name).
    struct Props
    {
        juce::String seq, stepFx, sliceMarks, sliceOrder, hitEdits, presetName;
        bool keySync = false, snapPinned = false;
        bool operator== (const Props& o) const
        {
            return seq == o.seq && stepFx == o.stepFx && sliceMarks == o.sliceMarks && sliceOrder == o.sliceOrder
                   && hitEdits == o.hitEdits && presetName == o.presetName && keySync == o.keySync && snapPinned == o.snapPinned;
        }
        bool operator!= (const Props& o) const { return ! (*this == o); }
    };
    Props currentProps() const;
    void applyProps (const Props& p);
    struct Step
    {
        ParamSnapshot before {}, after {};
        Props propsBefore, propsAfter;
        Curve curveBefore {}, curveAfter {};
        Audio audioBefore, audioAfter;          // empty when the sample did not change
        double rateBefore = 0, rateAfter = 0;
        juce::String nameBefore, nameAfter;
        juce::File fileBefore, fileAfter;
        bool editedBefore = false, editedAfter = false;
        int nameRootBefore = 0, nameRootAfter = 0;
    };
    Curve currentCurve() const;
    void commitHistory (bool atOnce = false);
    void pushStep (Step step);
    void restore (const Step& step, bool forward);

    std::array<std::atomic<float>*, P::Count> paramPtrs {};
    ParamSnapshot audioParams {};
    // The on/off switches of the FILTRO · MOD and MATRIZ tabs, as gains gliding to 0 or 1 (see applySectionBypass).
    float secFilterGain = 1.0f, secMatrixGain = 1.0f;
    static constexpr double sectionFadeSeconds = 0.04;
    void applySectionBypass (ParamSnapshot& p, int numSamples) noexcept;

    juce::SpinLock swapLock;
    // What the engine builds on demand (LOOP's stretchers, the rack's effects, engine F) is built by prepareToPlay and by the timer
    // of the message thread, and a host may prepare the plug-in on a thread of its own (an AU, on macOS): one at a time
    // (27-12-2026). The audio thread never takes it.
    juce::CriticalSection engineBuildLock;
    std::shared_ptr<const SampleData> pending;
    bool hasPending = false;
    bool pendingSameSound = false;                  // the same audio analysed further: notes are not cut
    std::shared_ptr<const SampleData> lingering;    // an analysis notes still play: freed here once they end

    std::shared_ptr<const SampleData> uiSample;
    std::vector<float> sliceGains;                  // Auto Gain of each slice (dB), in the file's order
    std::shared_ptr<const juce::AudioBuffer<float>> rawAudio;
    double rawRate = 44100.0;
    juce::File sampleFile;
    juce::File presetFolder;
    juce::String loadError;
    std::atomic<double> lastBpm { 0.0 };
    std::atomic<double> sliceRings { 0.0 }, echoesRing { 0.0 };     // for the tail told to the host
    void updateTail();
    std::array<std::atomic<float>, Drone::curvePoints> droneCurve {};

    std::vector<Step> history;
    int historyPos = 0;                     // steps applied; the rest can be redone
    ParamSnapshot committed {};             // the state the last step ended in
    Curve committedCurve {};
    Props committedProps;
    std::atomic<bool> touched { false };    // the user changed something since then
    // What EXPORTAR needs of the instance, taken on the message thread: the render itself touches nothing of it.
    struct SoundNow;
    std::shared_ptr<const SoundNow> soundNow() const;
    static bool renderSound (const SoundNow& now, double rate, juce::AudioBuffer<float>& result, juce::String& error, const std::atomic<bool>* giveUp = nullptr);
    static juce::File writeDragFile (const SoundNow& now, juce::String& error, const std::atomic<bool>* giveUp = nullptr);
    double exportRate() const;
    bool takeResampled (std::shared_ptr<juce::AudioBuffer<float>> audio, double rate, juce::String& error);
    JobPool exportPool { "Reanima exportar" };
    std::shared_ptr<std::atomic<bool>> gone = std::make_shared<std::atomic<bool>> (false);       // for the answers still on their way
    std::array<std::atomic<bool>, (size_t) P::Count> gestureOpen {};
    std::atomic<bool> tellHost { false };       // something of the project that is not a parameter has changed (UI-08)
    int tellHostTicks = 0;
    std::atomic<int> gestures { 0 };
    std::atomic<double> lastGesture { 0.0 };
    bool extendLast = false;
    int queuedSteps = 0;                    // Deshacer (-) / Rehacer (+) asked for while a sample was being analysed                // a sample step still taking the values its analysis sets
    bool restoring = false, presetLoading = false;

    juce::AudioBuffer<float> clipboard;
    double clipboardRate = 44100.0;
    bool edited = false;
    // Snap a C may use the note of the file name (CP9): for samples loaded from 0.9.6 on; a project saved before
    // has no such mark and plays as it did. 2 (27-12-2026): its note is looked for in all of it (SampleData::growing).
    static constexpr int readsAsNow = 2;
    std::atomic<int> nameRootHint { 0 };

    // The sample as it goes into a project, prepared in the background after each load.
    juce::CriticalSection savedLock;
    Audio savedFor;
    juce::String saved;
    int knownPlayMode = 0;
    juce::String sliceSignature;
    std::vector<int> slicePoints, sliceOrder, beatPoints;
    // The key: the sample's estimate (made on the analysis pool), the notes played (from the audio thread through a
    // ring of note-ons), the last key that was sure.
    mutable juce::CriticalSection keyLock;
    KeyDetect::Estimate sampleKeyEstimate;
    const SampleData* keyEstimatedFor = nullptr;
    KeyDetect::MidiHistogram midiHistogram;
    std::array<std::atomic<int>, 256> noteRing {};
    std::array<std::atomic<int>, 64> panelRing {};       // the panel's mouse: note | velocity << 8
    std::atomic<unsigned> panelRingWrite { 0 };
    unsigned panelRingRead = 0;
    juce::MidiBuffer panelMidi;
    std::atomic<unsigned> noteRingWrite { 0 };
    unsigned noteRingRead = 0;
    double keyClock = 0.0;
    int lastSureRoot = 0;
    bool lastSureMinor = false;
    void serviceKey();
    StepSeq::Player arp;
    StepSeq::SharedPattern arpPattern;
    StepFx::SharedPattern stepFxShared;
    juce::String stepFxText { "-" };
    StepSeq::Pattern arpPatternAudio;
    juce::String arpPatternText;
    juce::MidiBuffer arpMidi;
    std::atomic<int> keyRootNow { 0 };
    std::array<std::atomic<std::uint64_t>, 2> keysDown {};
    KeyDetect::Chord chordCandidate;
    int chordTicks = 0;
    std::vector<KeyDetect::Chord> progression;
    std::atomic<bool> keyMinorNow { false };
    std::atomic<int> keyScaleNow { 0 };
    // Ajustar a la escala (29-11-2026): the notes played straight to the engine (ARP · SEQ off) moved to the nearest
    // note of the key. Each key remembers where it went (its note-off goes there even if the key changed meanwhile),
    // and two keys that land on the same note are that note once: it ends when the last of them is let go.
    std::atomic<bool> keySnapNow { false };
    // Ajustar al acorde (28-12-2026): the receiver to ask for Live's chord; nullptr: off, or no MASTER LINK. Once made it
    // lives as long as the processor, so the audio thread may use it.
    std::atomic<const masterlink::Receiver*> chordNet { nullptr };
    std::atomic<const masterlink::Receiver*> arpNet { nullptr };       // Acordes de Live on and MASTER LINK heard
    StepSeq::SongChords songChords;
    juce::MidiBuffer songMidi;
    // Afinación de Live: how far the Set's La is from 440, in cents (0: off, or the usual one)
    std::atomic<float> tuningCents { 0.0f };
    double tuningHeardFrom = -1.0;                     // since when MASTER LINK is heard without a gap; -1: it is not
    std::atomic<double> chordBeatNow { -1.0e9 };      // the song's position, for the window; -1e9: stopped
    double chordBeat = 0.0, chordBeatsPerSample = 0.0; // the audio thread's
    int chordMask = 0, chordRoot = -1;                 // the last chord read (kept while the list is being changed)
    struct SnapState
    {
        std::array<std::array<std::int8_t, 128>, 16> to {};           // per channel and key, the note it plays; -1: not down
        std::array<std::array<std::uint8_t, 128>, 16> count {};       // the keys down on each note
        void clear() noexcept
        {
            for (auto& row : to)
                row.fill (-1);
            for (auto& row : count)
                row.fill (0);
        }
    };
    // 27-12-2026: one for the keys CHD takes and one for what goes to the engine (with one for both, a key pressed with CHD on
    // and let go with it off stayed noted as down: silent the next time), and they count every note, moved or not.
    SnapState engineSnap, chdSnap;
    // The notes as the host gives them, put in order before anything reads them (23-12-2026; see tidyNotes)
    struct HostKey { std::uint8_t down = 0, velocity = 0; bool kept = false; juce::int64 at = 0; };      // down: starts without their end
    std::array<std::array<HostKey, 128>, 16> hostKeys {};
    struct HostEvent { const juce::uint8* data; int bytes, at; bool gone; };
    std::vector<HostEvent> hostEvents;
    juce::MidiBuffer orderedMidi;
    juce::int64 hostClock = 0;          // samples since prepareToPlay
    bool wasPlaying = false, keysKept = false;
    void tidyNotes (juce::MidiBuffer& midi, int numSamples, bool stopped, bool chordsMatter) noexcept;
    juce::MidiBuffer snapMidi, calibratedMidi;
    // ARP · SEQ switched on or off with keys down (its tab's switch): the keys held are handed over, so no note hangs
    // and none goes silent. Off to on: the notes playing as they came end and the arpeggiator takes the chord; on to
    // off: its notes end and the keys held play as they came.
    std::array<std::array<juce::uint8, 128>, 16> keyHeldVelocity {};      // by channel and note; 0: not down
    std::atomic<bool> resetAsked { false };         // the host asked for silence: done at the start of the next block
    bool bypassedNow = false;
    void silenceEverything() noexcept;
    juce::MidiBuffer inMidi;                        // the block's MIDI, in a buffer of our own (without SysEx)
    bool arpWasOn = false;
    juce::MidiBuffer arpInMidi, handOverMidi;
    KeyboardCalibration::Settings keyboardCalibration;
    KeyboardCalibration::Maps calibrationMaps;
    void snapToKey (const juce::MidiBuffer& in, juce::MidiBuffer& out, SnapState& state, bool on, bool chords = false) noexcept;
    // CHD's player, before ARP · SEQ (or after it: Acordes por paso); the notes it plays are not moved to the key again
    Chd::Player chd;
    Chd::Keyboard chdKeys;             // Do2..La#2 the buttons, from Do3 the degrees (CHD on)
    unsigned chdKeysApplied = 0;
    juce::MidiBuffer chdMidi, chdInMidi, chdTail, chdMove, chdPre, chdKeysMidi, linkMidi;
    bool chdPerStepWas = false, snapBypass = false;
    // REANIMA Link: Live's tonic, Scale Mode and the scale's notes (two halves of 6 bits), as last received; -1: none yet
    std::atomic<int> linkRoot { -1 }, linkMode { -1 }, linkLow { -1 }, linkHigh { -1 };
    std::atomic<unsigned> linkCount { 0 };
    unsigned linkCountSeen = 0;
    double linkSeenAt = -100.0;
    std::shared_ptr<masterlink::Receiver> masterLinkReceiver;      // shared by the instances; the port closes with the last
    StepSeq::Settings seqSettings (const ParamSnapshot& p, bool modulated) const noexcept;     // modulated: with the matrix (audio thread only)
    // the sidechain: mono, from the audio thread through a ring (some 2.7 s at 48 kHz) to the key's stream
    // The sidechain of the block, copied before the engine writes its output over the same channels (the input and
    // the output share them): the matrix's Sidechain source and the Impronta effect read it.
    juce::AudioBuffer<float> sideCopy;
    juce::AbstractFifo sideFifo { 1 << 17 };
    std::vector<float> sideRing = std::vector<float> (1 << 17);
    std::atomic<double> sideRate { 0.0 };
    double sideStreamRate = 0.0, lastSideFade = 0.0;
    KeyDetect::AudioStream sideStream;
    static BusesProperties buses();
    // VST3: the input is an auxiliary one (a sidechain), not the main input of an effect: Live shows it in the
    // device's Sidechain panel.
    struct Vst3Extensions : juce::VST3ClientExtensions
    {
        bool getPluginHasMainInput() const override { return false; }
    } vst3Extensions;
    struct PreviewClip { juce::AudioBuffer<float> audio; double rate = 44100.0; };
    std::atomic<PreviewClip*> previewMail { nullptr }, previewTrash { nullptr };
    PreviewClip* previewPlaying = nullptr;      // audio thread
    double previewPos = 0.0;
    float previewGain = 0.0f;
    std::atomic<float> previewVolume { 0.5f };     // linear, set by the browser's bar
    float previewVolumeNow = 0.5f;                 // audio thread: glides to previewVolume (no clicks while dragging)
    std::atomic<bool> previewStop { false }, previewOn { false };
    std::atomic<int> previewRequest { 0 }, previewDecoding { 0 };
    JobPool previewPool { "Reanima preview" };
    void mixPreview (juce::AudioBuffer<float>& buffer) noexcept;
    void updateSlices();
    int knownEnvMode = P::EnvReshape;   // to tell a switch of the ADSR mode from a restored state

    std::array<std::atomic<float>, 2> meterPeak {}, meterSquares {}, meterKSquares {};
    std::atomic<float> meterInPeak { 0.0f };
    OutputMeasure outputMeasure;        // audio thread: the SALIDA meter's true peak and K-weighting (17-12-2026)
    std::atomic<int> meterSamples { 0 };

    // Low priority: the analysis and the encoding always give way to the audio and to the host.
    // LOOP "Rubber Band": the render being made (pool of one thread), the one the engine reads, and the ones it
    // read before, kept a second before they are freed (a block uses one at most).
    JobPool rubberPool { "Reanima Rubber Band" };
    std::atomic<RubberRender*> rubberDone { nullptr };
    std::atomic<bool> rubberBusy { false };
    std::atomic<bool> rubberCancel { false };      // the processor is going: a render under way gives up
    std::unique_ptr<RubberRender> rubberCurrent;
    std::vector<std::pair<std::unique_ptr<RubberRender>, juce::int64>> rubberRetired;   // and audioSamplesDone then
    std::atomic<juce::int64> audioSamplesDone { 0 };    // samples the audio thread has processed (Rubber Band's grace)
    void serviceRubber();
    juce::CriticalSection rubberLock;
    // Trozo ONE SHOT's copies (see shotModeOn): by slice (the file's order); retired ones wait, with the generation they
    // left the engine's table at, until no note plays them. The inbox gets each analysis as it ends.
    void serviceShots();
    // Trozo ONE SHOT Tal cual (15-12-2026): the envelope knobs show the slice's own shape, and moving one turns Sostener
    // on, so that the slice is reshaped as in ONE SHOT; the loop's own envelope comes back when the mode is left.
    void serviceShotEnvelope();
    void writeQuietly (const std::array<float, 5>& values);
    std::array<float, 5> envelopeNow() const;
    const SampleData* shotEnvOf = nullptr;          // the copy whose shape the knobs show
    std::array<float, 5> shotEnvWritten {};
    std::atomic<bool> envelopeByHand { false };     // a knob of the envelope taken by hand (the editor, or the host)
    std::atomic<bool> selfWriting { false };         // setParam: the plug-in's own changes (dice, Detectado...)
    void retireShots (bool bridge = false);
    struct ShotDone { int job = 0, slice = 0; std::shared_ptr<SampleData> data; };
    juce::CriticalSection shotLock;
    std::vector<ShotDone> shotInbox;
    int shotKeptSlice = -1;                         // the last slice chosen that was ready (the keys play it meanwhile)
    // The copy the keys were playing when what the copies are made from changed (another Fundido, other cuts, an edit):
    // it goes on sounding, in the place of the slice chosen, until that one is ready again (Live 13-12-2026: with none,
    // the keys fell back to plain Slice, a slice each, for those seconds).
    std::shared_ptr<const SampleData> shotBridge;
    // The audio the copies come from, by content: changing engine analyses the sample again (another SampleData, the
    // same audio), and keying on the pointer threw every copy away for nothing (Live 13-12-2026).
    int samplesTaken = 0;                       // one more with each sample put in: a new one may live where an old one did (AUD-19)
    int shotPrintOf = -1;
    juce::String shotPrint;
    std::vector<std::shared_ptr<SampleData>> shots;
    std::vector<std::pair<std::shared_ptr<const SampleData>, unsigned>> shotsRetired;
    juce::String shotSource;                        // what the copies were made from (sample, cuts, Thru, Fundido)
    std::atomic<int> shotJob { 0 }, shotRunning { 0 };
    JobPool shotPool { "Reanima slices", juce::Thread::Priority::low };
    JobPool loader { "Reanima analysis", juce::Thread::Priority::low };
    std::atomic<int> latestLoad { 0 };
    std::shared_ptr<std::atomic<bool>> loadStop;                // the one of the last load (message thread)
    // 13-12-2026: the analysis for all engines, made in the background as soon as a sample analysed for engine A alone
    // is in, so that the dice and a change of engine find it ready (the first roll of a loop waited 5-13 s for it). On
    // 14-12-2026: on this instance's own thread, stopped between stages when the plugin is removed or another sample
    // comes (SampleAnalysis::cancelFlag) and waited for. It was on a static pool shared by all instances, let go
    // rather than waited: still analysing when the program or the plugin's library was closed, it crashed (the night
    // bench, 25 of 197 runs, always at exit).
    struct UpgradeBox
    {
        juce::CriticalSection lock;
        ReanimaProcessor* owner = nullptr;
        std::shared_ptr<SampleData> ready;
        const SampleData* forSample = nullptr;
        std::shared_ptr<std::atomic<bool>> stop;    // the running job's
    };
    std::shared_ptr<UpgradeBox> upgradeBox = std::make_shared<UpgradeBox>();
    JobPool upgrader { "Reanima all engines", juce::Thread::Priority::low };
    // engineAdvice: the sample it is of, the one it was last asked for, and what the thread left.
    EngineAdvice::Result advice;
    std::weak_ptr<const SampleData> adviceOf, adviceAsked;
    struct AdviceMail { std::weak_ptr<const SampleData> sample; EngineAdvice::Result result; };
    juce::CriticalSection adviceLock;
    std::unique_ptr<AdviceMail> adviceMail;
    std::shared_ptr<std::atomic<bool>> adviceStop;
    JobPool advisor { "Reanima engine advice", juce::Thread::Priority::low };
    void upgradeInBackground (const std::shared_ptr<SampleData>& analysed, std::shared_ptr<const juce::AudioBuffer<float>> audio, double rate, bool reverse, bool modern);
    void installUpgrade();
    std::atomic<bool> loading { false };
    // The load running only adds the other engines' analysis of the sample that sounds (an engine left A, after the
    // dice for one): it changes no knob and no step of the history, so undo and redo need not wait for it (30-11-2026:
    // Deshacer right after a roll of the dice was ignored while it ran).
    std::atomic<bool> analysisOnlyLoad { false };
    bool wantedReverse = false;
    juce::CriticalSection finishedLock;
    std::unique_ptr<Load> finished;

    JUCE_DECLARE_WEAK_REFERENCEABLE (ReanimaProcessor)
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ReanimaProcessor)
};
