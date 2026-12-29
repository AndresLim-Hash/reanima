#include "PluginProcessor.h"
#include "WholeFile.h"
#include <utility>
#include <mutex>
#include <tuple>
#include "SampleLibrary.h"
#include <numeric>
#include "HitEdits.h"
#include <rubberband/RubberBandStretcher.h>
#include "PluginEditor.h"
#include "FxRack.h"
#include "FactoryPresets.h"
#include "MechanismData.h"
#include "Randomizer.h"
#include "Dice.h"

namespace
{
constexpr int currentStateVersion = 7;      // 2: "Inicio" is a fraction of the whole file; 3: engines renamed; 4: Soplo;
                                            // 5: the attack of a swelling note ends where it settles;
                                            // 7 (16-12-2026): Stereo Width instead of Pan, one MASTER limiter choice,
                                            // no "Pan" destination in the matrix
}

// A roll of the dice being worked out (see workOutDice).
struct ReanimaProcessor::DiceJob
{
    int kind = 0;
    int risk = Dice::RiskMusical;                       // the general die's (its deck)
    unsigned generation = 0;
    std::shared_ptr<const SampleData> sample;
    ParamSnapshot base {}, p {};
    StepSeq::Pattern seq;
    StepFx::Pattern step;
    bool seqSet = false, stepSet = false, pinned = false;
    Audio raw;                  // the sample itself, to analyse it for the other engines if it was not yet
    double rawRate = 0.0;
    bool reverse = false;
    // Trozo ONE SHOT on (13-12-2026): the slice the keys play, measured instead of the loop (before, a roll was matched
    // to the whole loop and the slice could come out anywhere from -9 to -85 dBFS); its start (Inicio within it)
    std::shared_ptr<const SampleData> shot;
    float shotStart = 0.0f;
    Dice::Draw drawn;
    std::atomic<bool> cancel { false };
    const double began = juce::Time::getMillisecondCounterHiRes();
    bool stopped() const noexcept { return cancel.load (std::memory_order_relaxed); }
};

// The Reanimas open in this program.
namespace
{
struct OpenInstances { juce::CriticalSection guard; juce::Array<ReanimaProcessor*> list; };
OpenInstances& openInstances() { static OpenInstances all; return all; }
}

void ReanimaProcessor::calibrateAll (const KeyboardCalibration::Settings& s)
{
    const juce::ScopedLock lock (openInstances().guard);
    for (auto* one : openInstances().list)
        one->setKeyboardCalibration (s);
}

KeyboardCalibration::Settings ReanimaProcessor::savedKeyboardCalibration()
{
    // the editor's settings file (PresetBar::settingsFile), read here without the editor
    juce::PropertiesFile::Options o;
    o.applicationName = "Reanima";
    o.folderName = "Blackpanda/Reanima";
    o.filenameSuffix = ".settings";
    o.osxLibrarySubFolder = "Application Support";
    juce::PropertiesFile file (o);
    return KeyboardCalibration::Settings::fromString (file.getValue ("keyboardCalibration"));
}

namespace
{
// 17-12-2026: the tables built once (factory presets, STEP FX and ARP presets, the parameters) are written as long
// lists, and building one keeps a lot of the stack for a moment (the factory list ~240 KB, the ARP one ~110 KB in a
// release build). Built on the host's thread, that adds to whatever the host already uses there: a host that makes
// the plugin on a thread with a small stack (512 KB is the default for a secondary thread on macOS) could run out.
// So they are built here, the first time a Reanima is made, on a thread of their own with 8 MB of stack, and the
// host's thread only waits for it (a few milliseconds, once per process). The tables are the same.
void buildTablesOnTheirOwnStack()
{
    static std::once_flag once;
    std::call_once (once, []
    {
        struct Builder : juce::Thread
        {
            Builder() : juce::Thread ("Reanima tables", 8 * 1024 * 1024) {}
            void run() override
            {
                (void) P::defs();
                (void) Factory::presets();
                (void) PatternPresets::stepFx();
                (void) PatternPresets::arp();
            }
        } builder;
        if (builder.startThread())
            builder.waitForThreadToExit (-1);
        else
            builder.run();          // no thread to be had: built here, as before
    });
}
}

ReanimaProcessor::ReanimaProcessor()
    : AudioProcessor (buses()),
      apvts (*this, nullptr, "REANIMA", P::createLayout())
{
    buildTablesOnTheirOwnStack();
    if (wrapperType != wrapperType_Undefined || Diagnostics::enabledForTests())
    {
        monitor = std::make_unique<juce::SharedResourcePointer<Diagnostics::Monitor>>();
        (*monitor)->add (diagnostics, getWrapperTypeDescription (wrapperType));
        Diagnostics::note ("Reanima abierto");
    }
    if (loadKeyboardCalibration)
        setKeyboardCalibration (savedKeyboardCalibration());
    {
        const juce::ScopedLock lock (openInstances().guard);
        openInstances().list.add (this);
    }
    for (int i = 0; i < P::Count; ++i)
    {
        paramPtrs[(size_t) i] = apvts.getRawParameterValue (P::defs()[(size_t) i].id);
        jassert (paramPtrs[(size_t) i] != nullptr);
    }

    apvts.addParameterListener (P::defs()[P::Reverse].id, this);
    apvts.addParameterListener (P::defs()[P::Engine].id, this);
    apvts.addParameterListener (P::defs()[P::NewEngines].id, this);
    apvts.addParameterListener (P::defs()[P::EnvMode].id, this);
    for (auto* param : getParameters())
        param->addListener (this);
    snapshot (committed);
    startTimerHz (10);
}

ReanimaProcessor::~ReanimaProcessor()
{
    if (monitor != nullptr)
    {
        Diagnostics::note ("Reanima quitado");
        (*monitor)->remove (diagnostics);
    }
    masterReference.clear();        // a key estimate still on its way finds no processor
    stopTimer();
    engine.stopWorker();            // engine F's thread reads the sample, and the slices of Trozo ONE SHOT, freed before the engine is (27-12-2026)
    // A Rubber Band render still running (seconds on a long loop) is told to give up and waited for here, while the
    // members it writes to still exist: left to the pool's own destructor it was cut after 5 s, or wrote into a
    // processor already half gone (removing the plugin while it rendered).
    leaving = true;
    *gone = true;
    exportPool.finish();                    // (a render for EXPORTAR gives up)
    {
        const juce::ScopedLock lock (openInstances().guard);
        openInstances().list.removeFirstMatchingValue (this);
    }
    if (loadStop != nullptr)
        loadStop->store (true);
    diceStop = true;
    dropDice();                             // a roll of the dice under way gives up, and is waited for
    if (diceRunning != nullptr)
        diceRunning->cancel = true;
    dicePool.finish();
    rubberCancel = true;
    rubberPool.finish();
    ++shotJob;                              // Trozo ONE SHOT: the slices still being analysed are given up
    shotPool.finish();
    ++previewRequest;                       // a preview still being read comes to nothing, and is waited for
    previewPool.finish();
    delete rubberDone.exchange (nullptr);
    delete previewMail.exchange (nullptr);
    delete previewTrash.exchange (nullptr);
    delete previewPlaying;
    previewPlaying = nullptr;
    apvts.removeParameterListener (P::defs()[P::Reverse].id, this);
    apvts.removeParameterListener (P::defs()[P::Engine].id, this);
    apvts.removeParameterListener (P::defs()[P::NewEngines].id, this);
    apvts.removeParameterListener (P::defs()[P::EnvMode].id, this);
    for (auto* param : getParameters())
        param->removeListener (this);
    ++latestLoad;
    {
        const juce::ScopedLock lock (upgradeBox->lock);
        upgradeBox->owner = nullptr;            // an analysis for all engines still running stops at its next stage
        if (upgradeBox->stop != nullptr)
            upgradeBox->stop->store (true);
    }
    upgrader.finish();
    if (adviceStop != nullptr)
        adviceStop->store (true);               // (and so does the engine being looked for)
    advisor.finish();
    loader.finish();
    cancelPendingUpdate();
}

double ReanimaProcessor::getTailLengthSeconds() const
{
    // The release reaches -100 dB at 1.67 times its value; delays and reverbs ring on after it.
    // A slice goes on to its end once its key is up (AUD-12, 27-12-2026).
    const double tail = std::max (std::max (paramValue (P::AmpR) * 0.001f, SynthEngine::minReshapedRelease) * 1.67, sliceRings.load()) + 0.03;
    const double ringing = std::max (20.0, echoesRing.load());
    // STEP FX has its own echoes (feedback up to 95 %) and reverb: a host trusting a release-only tail cut them
    // (an offline render, a track suspended after its last note).
    if (paramValue (P::StepFxOn) > 0.5f)
        return tail + ringing;
    for (int slot = 0; slot < P::numFxSlots; ++slot)
    {
        const int type = juce::roundToInt (paramValue (P::fxType (slot)));
        if (type == Fx::Delay || type == Fx::Reverb)
            return tail + ringing;
    }
    return tail;
}

// What getTailLengthSeconds tells the host, worked out here (message thread) from the slices and the delays as they are.
void ReanimaProcessor::updateTail()
{
    const double bpm = lastBpm.load() > 0.0 ? lastBpm.load() : 120.0;
    double slice = 0.0;
    if (const auto shot = shotModeOn() ? shotSounding() : nullptr)
        slice = shot->length / std::max (1.0, shot->sampleRate);
    else if (uiSample != nullptr && (int) paramValue (P::PlayMode) == P::PlayLoop && (int) paramValue (P::LoopKind) == P::LoopSlice)
    {
        for (size_t i = 0; i < slicePoints.size(); ++i)
            slice = std::max (slice, (double) ((i + 1 < slicePoints.size() ? slicePoints[i + 1] : uiSample->length) - slicePoints[i]));
        slice /= std::max (1.0, uiSample->sampleRate);
        if (paramValue (P::LoopWarp) > 0.5f)
        {
            ParamSnapshot p;
            snapshot (p);
            slice *= std::max (1.0, SynthEngine::loopBpmOf (*uiSample, p) / bpm);
        }
    }
    const double lower = std::max (0.0f, -(paramValue (P::Transpose) + (paramValue (P::Fine) + tuningCents.load()) * 0.01f));
    sliceRings.store (std::min (120.0, slice * std::exp2 (lower / 12.0)));

    // How long an echo takes to be 60 dB down, up to two minutes (FX-23, 27-12-2026: with much Feedback, over the 20 s told)
    const auto echoes = [] (double seconds, double feedback)
    { return seconds * (1.0 + (feedback > 0.001 ? 60.0 / (-20.0 * std::log10 (std::min (0.999, feedback))) : 0.0)); };
    double rings = 0.0;
    for (int slot = 0; slot < P::numFxSlots; ++slot)
        if (juce::roundToInt (paramValue (P::fxType (slot))) == Fx::Delay && paramValue (P::fxOn (slot)) > 0.5f)
        {
            const auto& spec = Fx::spec (Fx::Delay);
            const auto value = [this, &spec, slot] (int k) { return (double) Fx::toValue (spec.params[(size_t) k], paramValue (P::fxParam (slot, k))); };
            const auto time = [&] (int ms, int division) { return value (0) > 0.5 ? Dsp::beatsForDivision ((int) value (division)) * 60.0 / bpm : value (ms) * 0.001; };
            rings += echoes (std::min (6.0, value (5) > 0.5 ? time (1, 3) : std::max (time (1, 3), time (2, 4))), value (6));
        }
    if (StepFx::Pattern pattern; paramValue (P::StepFxOn) > 0.5f && stepFxShared.read (pattern))
        for (const auto& lane : pattern.lane)
        {
            float most = 0.0f;
            for (int i = 0; i < lane.length; ++i)
                most = std::max (most, lane.value[(size_t) i] * lane.depth);
            if (lane.target == StepFx::EchoFeedback)
                rings += echoes (0.75 * 60.0 / bpm, 0.35 + 0.6 * most);
            else if (lane.target == StepFx::EchoTime || lane.target == StepFx::DelaySend)
                rings += echoes (2.0 * 60.0 / bpm, 0.45);
        }
    echoesRing.store (std::min (120.0, rings));
}

// The switches on the FILTRO · MOD and MATRIZ tabs bypass their section in about 40 ms, as if the matrix amounts
// were turned down by hand (and the filter blends out in each voice): no click. FILTRO · MOD off: the filter out of the voice and the
// matrix rows fed by its LFOs, Envolvente 2 and macros silent. MATRIZ off: every row silent. On (the default), the
// values reach the engine as they are, so the sound is the same bit for bit.
void ReanimaProcessor::applySectionBypass (ParamSnapshot& p, int numSamples) noexcept
{
    const double rate = getSampleRate() > 0.0 ? getSampleRate() : 48000.0;
    const float step = (float) std::min (1.0, (double) std::max (1, numSamples) / (sectionFadeSeconds * rate));
    auto glide = [step] (float& g, bool on)
    {
        const float target = on ? 1.0f : 0.0f;
        g = std::abs (target - g) <= step ? target : g + (target > g ? step : -step);
    };
    glide (secFilterGain, p[(size_t) P::SecFilterMod] > 0.5f);
    glide (secMatrixGain, p[(size_t) P::SecMatrix] > 0.5f);
    sectionBypass (p, secFilterGain, secMatrixGain);
}

// The switches as they are, with no glide: for what is played offline (EXPORTAR, Remuestrear, the dice's measure).
void ReanimaProcessor::settledSections (ParamSnapshot& p) noexcept
{
    sectionBypass (p, p[(size_t) P::SecFilterMod] > 0.5f ? 1.0f : 0.0f, p[(size_t) P::SecMatrix] > 0.5f ? 1.0f : 0.0f);
}

void ReanimaProcessor::sectionBypass (ParamSnapshot& p, float filterGain, float matrixGain) noexcept
{
    // CHD · ARP · SEQ's tab switch off: both let through (their hand-overs end their notes as when they are switched off)
    if (p[(size_t) P::SecChdSeq] < 0.5f)
    {
        p[(size_t) P::ChdOn] = 0.0f;
        p[(size_t) P::ArpOn] = 0.0f;
    }
    if (filterGain >= 1.0f && matrixGain >= 1.0f)
        return;

    // (the filter itself blends sample by sample in each voice, from SecFilterMod)
    for (int slot = 0; slot < P::numSlots; ++slot)
    {
        const int base = P::slotBase (slot);
        const int src = (int) p[(size_t) base];
        const bool fromFilterMod = (src >= P::SrcLfo1 && src <= P::SrcEnv2) || (src >= P::SrcMacro1 && src <= P::SrcMacro4);
        p[(size_t) base + 2] *= matrixGain * (fromFilterMod ? filterGain : 1.0f);
    }
}

void ReanimaProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    // 17-12-2026, the user: switching the valve, LIMITER or DIRECT cut the note being held with ARP · SEQ on, and the key
    // had to be pressed again. The delay those switches change is told to the host (timerCallback), and Live answers by
    // restarting the plugin: this call. When that restart only follows our own delay change (same rate and block size,
    // in real time, within a few seconds), everything that plays is kept: the keys held, the arpeggio, the voices and the
    // MASTER stage on its way from one delay to the other. Any other restart clears everything, as before.
    const bool ownDelayChange = latencyToldAt.exchange (0) != 0
                             && juce::Time::getMillisecondCounter() - latencyToldTime.load() < 5000
                             && preparedRate == sampleRate && samplesPerBlock <= preparedBlock && ! isNonRealtime();
    if (ownDelayChange)
    {
        ++restartsKept;
        // 23-12-2026: with the DAW playing a clip, the end of a note that falls while Live restarts the plug-in never comes, and
        // the note went on over the chords after it. What was down is marked, and ends when the next note comes (tidyNotes).
        if (wasPlaying)
            for (auto& channel : hostKeys)
                for (auto& key : channel)
                    if (key.down > 0)
                        key.kept = keysKept = true;
        return;
    }
    preparedRate = sampleRate;
    preparedBlock = samplesPerBlock;
    sideRate.store (sampleRate);
    // Room for the blocks of an export too: some hosts render offline in blocks far larger than they announced
    // (with 4096, a bounce in blocks of 8192 played Impronta and the Sidechain source without their sidechain).
    sideCopy.setSize (2, std::max (65536, samplesPerBlock));
    arp.prepare (sampleRate);
    songChords.reset();
    chd.prepare (sampleRate);
    chdKeys.reset();
    (void) StepSeq::scaleOf (StepSeq::ScaleLive);       // its table is made here, not on the audio thread
    // They change places with one another: all with the same room (some 7000 events).
    for (auto* b : { &chdMidi, &chdInMidi, &chdTail, &chdMove, &chdPre, &chdKeysMidi, &linkMidi, &panelMidi, &arpMidi, &snapMidi,
                     &songMidi, &arpInMidi, &handOverMidi, &calibratedMidi, &orderedMidi, &inMidi })
        b->ensureSize (65536);
    for (auto& row : keyHeldVelocity)
        row.fill (0);
    for (auto& k : keysDown)            // the panel's keys too (AUD-09: one down at the restart stayed lit)
        k.store (0, std::memory_order_relaxed);
    resetAsked = false;
    bypassedNow = false;
    hostEvents.reserve (2048);
    for (auto& channel : hostKeys)
        channel.fill ({});
    hostClock = 0;
    wasPlaying = keysKept = false;
    engineSnap.clear();
    chdSnap.clear();
    {
        const juce::ScopedLock lock (engineBuildLock);
        engine.prepare (sampleRate);
    }
    masterStage.prepare (sampleRate, std::max (64, samplesPerBlock));
    outputMeasure.prepare (sampleRate);
    tunerCapture.prepare (sampleRate);
    // Modo directo (13-12-2026): its own stage, made ready here (nothing is made on the audio thread); the switch
    // between the two fades over 10 ms and the host is told the new delay from the message thread (timerCallback)
    masterDirect.prepare (sampleRate, std::max (64, samplesPerBlock), true);
    directShown = limiterMode() == P::LimiterDirect;
    directWanted.store (directShown);
    masterNow = masterKeyFromParams();
    for (auto* stage : { &masterStage, &masterDirect })
        stage->setLayout ({ (masterNow & 2) != 0, (masterNow & 4) != 0 });
    directFade = 0;
    masterShownKey = masterNow;
    setLatencySamples (masterLatencyFor (masterNow));   // the output stage's oversampling and lookahead, if in the path
    ParamSnapshot p;
    snapshot (p);
    secFilterGain = p[(size_t) P::SecFilterMod] > 0.5f ? 1.0f : 0.0f;
    secMatrixGain = p[(size_t) P::SecMatrix] > 0.5f ? 1.0f : 0.0f;
    arpWasOn = p[(size_t) P::ArpOn] > 0.5f;
    const juce::ScopedLock lock (engineBuildLock);
    engine.settleFxSection (p);
    engine.prepareFx (p);
}

// Which modules are on, for the error log.
juce::String ReanimaProcessor::stateInWords() const
{
    const auto on = [this] (int i) { return paramValue (i) > 0.5f; };
    juce::StringArray parts { "motor " + P::choicesOf (P::Engine)[(int) paramValue (P::Engine)].substring (0, 1) };
    if (on (P::PlayMode)) parts.add ("LOOP");
    if (on (P::SecFilterMod) && on (P::FltOn)) parts.add ("filtro");
    if (on (P::SecChdSeq) && on (P::ChdOn)) parts.add ("CHD");
    if (on (P::SecChdSeq) && on (P::ArpOn)) parts.add (on (P::ArpMode) ? "SEQ" : "ARP");
    int effects = 0;
    for (int s = 0; s < P::numFxSlots; ++s)
        effects += on (P::fxType (s)) && on (P::fxOn (s)) ? 1 : 0;
    if (effects > 0) parts.add (juce::String (effects) + " efectos" + (on (P::SecFx) ? "" : " (FX apagado)"));
    if (on (P::StepFxOn)) parts.add ("STEP FX");
    if (on (P::MstValveOn)) parts.add (P::u8 ("válvula"));
    if (uiSample != nullptr) parts.add ("sample de " + juce::String (uiSample->length / std::max (1.0, uiSample->sampleRate), 1) + " s");
    else parts.add ("sin sample");
    if (loading.load()) parts.add ("analizando");
    if (isRolling()) parts.add ("dado rodando");
    return parts.joinIntoString (P::u8 (" · "));
}

void ReanimaProcessor::timerCallback()
{
    if (monitor != nullptr)
    {
        (*monitor)->beat();
        if (--diagnosticTicks <= 0)
        {
            diagnosticTicks = 10;
            diagnostics->setState (stateInWords());
        }
    }
    const Diagnostics::Operation operation ("Trabajo de fondo de Reanima");
    // A step drawn, a cut moved, the sample edited...: no parameter moves, and the host is told that the project has changed, once a
    // second at most (UI-08, 27-12-2026: it could be closed without asking whether to save it).
    if (tellHostTicks > 0)
        --tellHostTicks;
    else if (tellHost.exchange (false))
    {
        tellHostTicks = 10;
        updateHostDisplay (ChangeDetails().withNonParameterStateChanged (true));
    }
    if (engineChoiceMoved.exchange (false))
        handleAsyncUpdate();
    // A moment after an instance is made: if it is still empty, the demo.
    if (! demoSettled && --demoCountdown <= 0)
    {
        demoSettled = true;
        if (offerDemo && uiSample == nullptr && rawAudio == nullptr && ! loading.load() && sampleFile == juce::File())
            loadDemo();
    }

    // Modo directo: the delay the host compensates changes with it (told from here, the message thread)
    // and so does the valve or the limiter switched on or off (14-12-2026: off, they add no delay)
    if (const bool direct = limiterMode() == P::LimiterDirect; direct != directShown)
    {
        directShown = direct;
        directWanted.store (direct);
    }
    if (const int key = masterKeyFromParams(); key != masterShownKey)
    {
        masterShownKey = key;
        const int delay = masterLatencyFor (key);
        if (delay != getLatencySamples())
        {
            latencyToldTime.store (juce::Time::getMillisecondCounter());
            latencyToldAt.store (1);         // the host may restart the plugin now (prepareToPlay keeps what plays)
        }
        setLatencySamples (delay);
    }

    // Creates effect modules for newly chosen rack types (never on the audio thread).
    ParamSnapshot p;
    snapshot (p);
    {
        const juce::ScopedLock lock (engineBuildLock);
        engine.prepareFx (p);
    }

    finishDice();
    commitHistory();
    updateSlices();
    updateTail();
    serviceShots();
    serviceShotEnvelope();
    serviceRubber();
    serviceKey();

    // The audio thread hands the replaced sample back here, to be freed away from it (once no note
    // plays it any more).
    const juce::SpinLock::ScopedTryLockType lock (swapLock);
    if (lock.isLocked() && ! hasPending)
    {
        keepLingering();
        // (while engine F's worker is still in a stage of a note that has just ended, it reads the sample: next time)
        const bool inUse = engine.previousInUse.load (std::memory_order_acquire);
        if (! engine.dronesLeaving())
        {
            pending.reset();
            if (! inUse)
                lingering.reset();
        }
    }
}

// Rubber Band leaves each hit up to 6.5 ms from its place, one early and the next late (LOOP-03, 28-12-2026). Here each hit of the
// render goes to it: how far it is comes from comparing how the level rises there and in the file, and what sounds from it to the
// next one moves whole, so the pitch does not change; the joins are crossfades of up to 12 ms that end just before a hit.
void placeHits (RubberRender& render, const float* a, const float* b, int length, const std::vector<std::pair<int, float>>& hits, int start, double tempo, double rate)
{
    const int out = render.length, w = std::max (1, (int) (0.001 * rate)), most = (int) (0.009 * rate);
    const int before = (int) (0.005 * rate), after = (int) (0.012 * rate);
    if (hits.empty() || std::abs (tempo - 1.0) < 1.0e-6 || std::min (out, length) < 4 * (before + after + most))
        return;
    // how much the level (over a millisecond) rises in a millisecond, round the loop; of the changes from sample to sample, where the
    // attack is and not the slow waves of a drum after it
    const auto rises = [w] (const float* l, const float* r, int n)
    {
        std::vector<float> level ((size_t) n), rise ((size_t) n);
        double sum = 0.0;
        const auto at = [&] (int i) { i = (i % n + n) % n; const int j = i > 0 ? i - 1 : n - 1; return (double) (std::abs (l[i] - l[j]) + std::abs (r[i] - r[j])); };
        for (int i = -w; i < 0; ++i) sum += at (i);
        for (int i = 0; i < n; ++i) { sum += at (i) - at (i - w); level[(size_t) i] = (float) sum; }
        for (int i = 0; i < n; ++i) rise[(size_t) i] = std::max (0.0f, level[(size_t) i] - level[(size_t) ((i - w + n) % n)]);
        return rise;
    };
    const auto file = rises (a, b, length), made = rises (render.l.data(), render.r.data(), out);

    // the hits of the part that loops, and its start, which may be one (the analysis does not say); the weak ones follow the others
    std::vector<std::pair<int, double>> found;
    double strongest = 0.0;
    const auto add = [&] (int from)
    {
        double own = 0.0;
        for (int i = -before; i < after; ++i) { const double x = file[(size_t) ((from + i + length) % length)]; own += x * x; }
        found.push_back ({ from, own });
        strongest = std::max (strongest, own);
    };
    add (0);
    for (const auto& hit : hits)
        if (hit.first - start > (int) (0.02 * rate) && hit.first - start < length)
            add (hit.first - start);
    struct Place { int at, off; };
    std::vector<Place> places;
    for (const auto& [from, own] : found)
    {
        const int at = (int) std::lround (from / tempo) % out;
        if (! places.empty() && at - places.back().at < (int) (0.04 * rate))
            continue;
        double best = 0.0;
        int off = 0;
        if (own <= 0.02 * strongest)
            continue;
        for (int d = -most; d <= most; ++d)
        {
            double cross = 0.0, theirs = 0.0;
            for (int i = -before; i < after; ++i)
            {
                const double x = file[(size_t) ((from + i + length) % length)], y = made[(size_t) (((at + i + d) % out + out) % out)];
                cross += x * y;
                theirs += y * y;
            }
            // (of two that look the same, the nearer)
            const double far = (double) d / most, alike = theirs > 0.0 ? cross / std::sqrt (own * theirs) * (1.0 - 0.1 * far * far) : 0.0;
            if (alike > best) { best = alike; off = d; }
        }
        // A hit that comes out smeared looks alike at more than one place: what is heard is where it begins (a third of its most),
        // if it can be told from what was sounding.
        const auto begins = [&] (const std::vector<float>& rise, int centre, int n)
        {
            const auto value = [&] (int i) { return rise[(size_t) (((centre + i) % n + n) % n)]; };
            float peak = 0.0f;
            for (int i = -most; i < after; ++i) peak = std::max (peak, value (i));
            int i = -most;
            while (i < after && value (i) < peak / 3.0f) ++i;
            return i;
        };
        const int inFile = begins (file, from, length), inRender = begins (made, at, out);
        if (inFile > -most && inRender > -most && std::abs (inRender - inFile - off) > (int) (0.0015 * rate) && std::abs (inRender - inFile) <= most)
            off = inRender - inFile;
        if (best < 0.6)             // not the same hit, or none to speak of: it stays with the one before
            continue;
        if (! places.empty() && std::abs (off - places.back().off) < (int) (0.0002 * rate))
            off = places.back().off;
        places.push_back ({ at, off });
    }
    if (places.empty())
        return;

    const auto l = render.l, r = render.r;
    const auto read = [out] (const std::vector<float>& x, int i) { return x[(size_t) (((i % out) + out) % out)]; };
    const int count = (int) places.size(), guard = (int) (0.0015 * rate), longest = (int) (0.012 * rate);
    for (int k = 0; k < count; ++k)
    {
        const auto here = places[(size_t) k], next = places[(size_t) ((k + 1) % count)];
        const int until = next.at + (k + 1 == count ? out : 0);         // the next hit's place, round the loop
        const int end = until - guard - std::max (0, here.off - next.off);
        const int fade = here.off == next.off ? 0 : std::clamp ((end - here.at) / 2, 1, longest);
        double cross = 0.0, one = 1.0e-12, two = 1.0e-12;
        for (int i = end - fade; i < end; ++i)
        {
            const double x = read (l, i + here.off), y = read (l, i + next.off);
            cross += x * y; one += x * x; two += y * y;
        }
        const float alike = (float) std::clamp (cross / std::sqrt (one * two), 0.0, 1.0);
        // from just before this hit to just before the next, where the one that comes takes over
        for (int i = here.at - guard; i < until - guard; ++i)
        {
            const size_t to = (size_t) (((i % out) + out) % out);
            if (i < end - fade)     { render.l[to] = read (l, i + here.off); render.r[to] = read (r, i + here.off); }
            else if (i >= end)      { render.l[to] = read (l, i + next.off); render.r[to] = read (r, i + next.off); }
            else
            {
                const float x = 0.5f - 0.5f * std::cos (juce::MathConstants<float>::pi * ((float) (i - end + fade) + 0.5f) / (float) fade), y = 1.0f - x;
                const float even = 1.0f / std::sqrt (x * x + y * y + 2.0f * alike * x * y);         // the same level all along
                render.l[to] = even * (y * read (l, i + here.off) + x * read (l, i + next.off));
                render.r[to] = even * (y * read (r, i + here.off) + x * read (r, i + next.off));
            }
        }
    }
}

// The loop stretched offline by Rubber Band R3 for one tempo and pitch: three rounds, the middle one kept, its
// seam closed. Runs on the background thread (and offline renders wait for it).
// start, length: the part of the file that loops (the whole loop, or the Ventana).
// cancel (may be null): checked between the chunks of the render, which then gives up (returns null).
std::unique_ptr<RubberRender> makeRubberRender (std::shared_ptr<const SampleData> data, int start, int length, double tempo, double pitch,
                                               const std::atomic<bool>* cancel = nullptr)
{
    using RB = RubberBand::RubberBandStretcher;
    const auto& buf = data->loopAudio.getNumSamples() >= data->length ? data->loopAudio : data->audio;
    start = juce::jlimit (0, std::max (0, buf.getNumSamples() - length), start);
    const float* a = buf.getReadPointer (0) + start;
    const float* b = buf.getReadPointer (std::min (1, buf.getNumChannels() - 1)) + start;
    const int total = 3 * length;
    std::vector<float> inL ((size_t) total), inR ((size_t) total);
    for (int i = 0; i < total; ++i)
    {
        inL[(size_t) i] = a[i % length];
        inR[(size_t) i] = b[i % length];
    }
    RB rb ((size_t) std::lround (data->sampleRate), 2, RB::OptionProcessOffline | RB::OptionEngineFiner | RB::OptionChannelsTogether,
           1.0 / tempo, pitch);
    rb.setExpectedInputDuration ((size_t) total);
    const float* in[2] = { inL.data(), inR.data() };
    // a piece at a time: with two minutes of sound this took seconds, and the plugin being taken out waited for it (AUD-17)
    for (int pos = 0; pos < total; pos += 65536)
    {
        if (cancel != nullptr && cancel->load (std::memory_order_relaxed))
            return {};
        const int n = std::min (65536, total - pos);
        const float* p[2] = { in[0] + pos, in[1] + pos };
        rb.study (p, (size_t) n, pos + n >= total);
    }
    const int outTotal = (int) std::lround (total / tempo);
    std::vector<float> outL ((size_t) outTotal + 16384, 0.0f), outR ((size_t) outTotal + 16384, 0.0f);
    int got = 0;
    for (int pos = 0; pos < total; pos += 8192)
    {
        if (cancel != nullptr && cancel->load (std::memory_order_relaxed))
            return {};
        const int n = std::min (8192, total - pos);
        const float* p[2] = { inL.data() + pos, inR.data() + pos };
        rb.process (p, (size_t) n, pos + n >= total);
        while (rb.available() > 0 && got < (int) outL.size())
        {
            float* w[2] = { outL.data() + got, outR.data() + got };
            got += (int) rb.retrieve (w, (size_t) std::min ((int) rb.available(), (int) outL.size() - got));
        }
    }
    auto render = std::make_unique<RubberRender>();
    render->length = std::max (1, (int) std::lround (length / tempo));
    render->l.assign (outL.begin() + render->length, outL.begin() + 2 * render->length);
    render->r.assign (outR.begin() + render->length, outR.begin() + 2 * render->length);
    // Its seam closed: R3's rounds are not exactly the loop's length apart (measured: 20 samples short at
    // 0.83x), so the end did not join the start (a click each round). Over its first 50 ms the render goes
    // from what follows its end to its own start (raised cosine): the end runs on into the start.
    const int seam = std::min (render->length / 4, (int) (0.05 * data->sampleRate));
    for (int i = 0; i < seam && 2 * render->length + i < (int) outL.size(); ++i)
    {
        const float w = 0.5f - 0.5f * std::cos (juce::MathConstants<float>::pi * (float) i / (float) seam);
        render->l[(size_t) i] = w * render->l[(size_t) i] + (1.0f - w) * outL[(size_t) (2 * render->length + i)];
        render->r[(size_t) i] = w * render->r[(size_t) i] + (1.0f - w) * outR[(size_t) (2 * render->length + i)];
    }
    placeHits (*render, a, b, length, data->loopInfo.hits, start, tempo, data->sampleRate);
    render->tempo = tempo;
    render->pitch = pitch;
    render->sample = data.get();
    render->owner = data;
    render->loopLength = length;
    render->loopStart = start;
    return render;
}

// LOOP "Rubber Band": when a voice asks for a tempo and pitch the render does not have, the loop is stretched
// offline by Rubber Band R3 on a background thread (three rounds of it, the middle one kept, its seam closed),
// then handed to the engine; a replaced render is freed a second later.
void ReanimaProcessor::serviceRubber()
{
    const juce::ScopedLock lock (rubberLock);
    // A replaced render is freed once the audio thread has played half a second past its replacement (a voice fades
    // out of the one it was reading over 60 ms). Counted in audio played, not in time: with the host's processing
    // stopped mid-fade, a second of clock time freed a render a voice would still read when it started again.
    const auto played = audioSamplesDone.load (std::memory_order_acquire);
    const auto grace = (juce::int64) (0.5 * std::max (8000.0, getSampleRate()));
    for (auto it = rubberRetired.begin(); it != rubberRetired.end();)
        it = played - it->second > grace ? rubberRetired.erase (it) : it + 1;
    // Another sample: its render no longer plays (and its sample, which it keeps alive, can go).
    if (rubberCurrent != nullptr && rubberCurrent->sample != uiSample.get())
    {
        engine.rubberReady.store (nullptr, std::memory_order_release);
        rubberRetired.push_back ({ std::move (rubberCurrent), played });
    }
    if (auto* done = rubberDone.exchange (nullptr))
    {
        std::unique_ptr<RubberRender> fresh (done);
        if (fresh->sample == uiSample.get())
        {
            engine.rubberReady.store (fresh.get(), std::memory_order_release);
            if (rubberCurrent != nullptr)
                rubberRetired.push_back ({ std::move (rubberCurrent), played });
            rubberCurrent = std::move (fresh);
        }
    }
    if (! engine.rubberWanted.exchange (false) || rubberBusy.load() || uiSample == nullptr)
        return;
    const double tempo = engine.rubberWantTempo.load(), pitch = engine.rubberWantPitch.load();
    const auto data = uiSample;
    const int full = std::max (1, data->loopInfo.length > 0 ? std::min (data->loopInfo.length, data->length) : data->length);
    // The part the voice plays (Ventana), as it asked for it.
    const int length = juce::jlimit (1, full, engine.rubberWantLength.load() > 0 ? engine.rubberWantLength.load() : full);
    const int start = juce::jlimit (0, full - length, engine.rubberWantStart.load());
    if (rubberCurrent != nullptr && rubberCurrent->sample == data.get() && rubberCurrent->loopLength == length && rubberCurrent->loopStart == start
        && std::abs (rubberCurrent->tempo - tempo) < 1.0e-6 && std::abs (rubberCurrent->pitch - pitch) < 1.0e-6)
        return;
    if (tempo < 0.05 || tempo > 20.0 || pitch < 0.05 || pitch > 20.0)
        return;
    rubberBusy = true;
    rubberPool.addJob ([this, data, tempo, pitch, start, length]
    {
        const juce::ScopeGuard done { [this] { rubberBusy = false; } };
        delete rubberDone.exchange (makeRubberRender (data, start, length, tempo, pitch, &rubberCancel).release());
    });
}

double ReanimaProcessor::loopBeatsNow() const
{
    if (uiSample == nullptr)
        return 0.0;
    const auto& s = *uiSample;
    const int length = std::max (1, s.loopInfo.length > 0 ? std::min (s.loopInfo.length, s.length) : s.length);
    if (paramValue (P::LoopBpm) > 0.0f)
        return paramValue (P::LoopBpm) * (length / s.sampleRate) / 60.0;
    const int chosen = P::loopBeatChoices[(size_t) juce::jlimit (0, 12, (int) paramValue (P::LoopBeats))];
    return chosen > 0 ? chosen : s.loopInfo.beats;
}

// The slices of SLICE, worked out again when the sample or how they are found changes:
//  - Transitorios: the hits the analysis found, the weaker ones left out as Sensibilidad goes down, at least
//    30 ms apart (two hits closer than that are one: a flam, a hit and its echo);
//  - Rejilla: the bar divided as División says, from the loop's length in beats (a bar of 4); each line moves
//    back to a hit that begins up to 12 ms before it, so that no slice starts after its hit's attack;
//  - MANUAL: the markers the user placed (saved with the project).
// Always from the start, at most 128 (a key each from Primera nota).
void ReanimaProcessor::updateSlices()
{
    const auto data = uiSample;
    const auto marks = apvts.state.getProperty ("sliceMarks").toString();
    const auto orderText = apvts.state.getProperty ("sliceOrder").toString();
    const auto editsText = apvts.state.getProperty ("hitEdits").toString();
    const auto edits = HitEdits::fromString (editsText);
    const int by = (int) paramValue (P::SliceBy), division = (int) paramValue (P::SliceDivision);
    const float sensitivity = paramValue (P::SliceSensitivity);
    const double beats = loopBeatsNow();
    const juce::String signature = juce::String (samplesTaken) + "|" + juce::String (by) + "|"
                                 + juce::String (division) + "|" + juce::String (sensitivity, 3) + "|" + juce::String (beats, 4) + "|" + marks + "|" + orderText
                                 + "|" + editsText;
    if (signature == sliceSignature)
        return;
    sliceSignature = signature;
    std::vector<int> points { 0 };
    if (data != nullptr)
    {
        const auto& s = *data;
        const int length = std::max (1, s.loopInfo.length > 0 ? std::min (s.loopInfo.length, s.length) : s.length);
        const int minGap = std::max (1, (int) (0.03 * s.sampleRate));
        if (by == P::SliceManual)
        {
            for (const auto& t : juce::StringArray::fromTokens (marks, ",", ""))
                if (const int at = t.getIntValue(); at > 0 && at < length)
                    points.push_back (at);
        }
        else if (by == P::SliceGrid)
        {
            constexpr double perBeat[] = { 0.25, 0.5, 1.0, 2.0, 4.0, 8.0 };
            const double count = std::max (1.0, (beats > 0.0 ? beats : 4.0) * perBeat[(size_t) juce::jlimit (0, 5, division)]);
            const int n = std::min (P::maxSlices, (int) std::round (count));
            const int back = (int) (0.012 * s.sampleRate);
            for (int k = 1; k < n; ++k)
            {
                int at = (int) std::round (k * (double) length / count);
                for (const auto& h : s.loopInfo.hits)
                    if (h.first <= at && at - h.first <= back)
                        at = h.first;
                points.push_back (at);
            }
        }
        else
        {
            // Only where the sound rises: its peak over the next 15 ms above the 10 ms before (+0.4 dB). A
            // spectral flux peak in a decaying tone (measured: a cut 45 ms after a hit, which moved every key
            // after it one slice back) falls there, and is no hit. 3 dB left a chord loop with 6 cuts of 134.
            const auto& buf = s.loopAudio.getNumSamples() >= s.length ? s.loopAudio : s.audio;
            const auto peak = [&] (int from, int to)
            {
                float m = 0.0f;
                for (int c = 0; c < buf.getNumChannels(); ++c)
                    for (int i = std::max (0, from); i < std::min (to, buf.getNumSamples()); ++i)
                        m = std::max (m, std::abs (buf.getSample (c, i)));
                return m;
            };
            const int before = (int) (0.010 * s.sampleRate), after = (int) (0.015 * s.sampleRate);
            const float threshold = 0.1f + 1.9f * (1.0f - sensitivity) * (1.0f - sensitivity);
            for (const auto& h : s.loopInfo.hits)
                if (h.second >= threshold && peak (h.first, h.first + after) >= 1.047f * peak (h.first - before, h.first))
                    points.push_back (h.first);
            // The hits the user turned off or added (HitEdits).
            std::sort (points.begin(), points.end());
            points = edits.apply (points, length, minGap, HitEdits::tolerance (s.sampleRate));
        }
        std::sort (points.begin(), points.end());
        std::vector<int> kept { 0 };
        for (const int at : points)
            if (at - kept.back() >= minGap && length - at >= minGap)
                kept.push_back (at);
        if (kept.size() > (size_t) P::maxSlices)
            kept.resize ((size_t) P::maxSlices);
        points = std::move (kept);
    }
    slicePoints = points;
    // Beats's cuts with the same corrections (none: the analysis's own, as they always were).
    beatPoints.clear();
    if (data != nullptr && ! edits.empty())
    {
        const auto& s = *data;
        const int length = std::max (1, s.loopInfo.length > 0 ? std::min (s.loopInfo.length, s.length) : s.length);
        beatPoints = edits.apply (s.loopInfo.slices, length, std::max (1, (int) (0.04 * s.sampleRate)), HitEdits::tolerance (s.sampleRate));
    }
    engine.setBeatCuts (data.get(), beatPoints);
    // Por golpe in TIMBRE: a hit whose peak is that of the loop's strong hits (three quarters under it) counts as full.
    {
        float ref = 1.0f;
        if (data != nullptr && ! data->loopInfo.hits.empty())
        {
            std::vector<float> strengths;
            for (const auto& h : data->loopInfo.hits)
                strengths.push_back (SynthEngine::hitPeak (*data, h.first));
            const size_t k = (size_t) (0.75 * (double) (strengths.size() - 1));
            std::nth_element (strengths.begin(), strengths.begin() + (long) k, strengths.end());
            ref = std::max (1.0e-6f, strengths[k]);
        }
        engine.hitStrengthRef.store (ref, std::memory_order_relaxed);
    }
    // The order of the slices on the keys (EDICIÓN): kept while it fits these slices, else the file's order.
    sliceOrder.clear();
    for (const auto& t : juce::StringArray::fromTokens (orderText, ",", ""))
        sliceOrder.push_back (t.getIntValue());
    std::vector<int> check (sliceOrder);
    std::sort (check.begin(), check.end());
    bool valid = check.size() == points.size();
    for (size_t k = 0; k < check.size() && valid; ++k)
        valid = check[k] == (int) k;
    if (! valid)
    {
        sliceOrder.resize (points.size());
        for (size_t k = 0; k < points.size(); ++k)
            sliceOrder[k] = (int) k;
    }
    sliceGains.clear();             // Auto Gain · Por trozo
    if (data != nullptr)
        for (size_t k = 0; k < points.size(); ++k)
            sliceGains.push_back (data->autoGainFor (points[k], k + 1 < points.size() ? points[k + 1] : data->length));
    engine.setSlices (points, sliceOrder, sliceGains);
}

// The gain Auto Gain gives now, in dB, as its control shows it: the sample's, or that of the slice last played.
float ReanimaProcessor::autoGainNow() const
{
    const int mode = juce::roundToInt (paramValue (P::SampleAuto));
    if (mode == P::AutoGainOff || uiSample == nullptr)
        return 0.0f;
    if (mode == P::AutoGainSlice && shotModeOn())
    {
        const auto shot = shotSounding();
        return shot != nullptr ? shot->autoGain : uiSample->autoGain;
    }
    if (mode == P::AutoGainSlice && (int) paramValue (P::PlayMode) == P::PlayLoop && (int) paramValue (P::LoopKind) == P::LoopSlice && ! sliceGains.empty())
    {
        const int played = juce::jlimit (0, (int) sliceGains.size() - 1, engine.lastSliceIndex.load (std::memory_order_relaxed));
        const int slice = (size_t) played < sliceOrder.size() ? sliceOrder[(size_t) played] : played;
        return sliceGains[(size_t) juce::jlimit (0, (int) sliceGains.size() - 1, slice)];
    }
    return uiSample->autoGain;
}

void ReanimaProcessor::setSliceOrder (const std::vector<int>& order)
{
    juce::StringArray text;
    bool identity = true;
    for (size_t k = 0; k < order.size(); ++k)
    {
        text.add (juce::String (order[k]));
        identity = identity && order[k] == (int) k;
    }
    if (identity)
        apvts.state.removeProperty ("sliceOrder", nullptr);
    else
        apvts.state.setProperty ("sliceOrder", text.joinIntoString (","), nullptr);
    noteUserChange();
    updateSlices();
}

//==============================================================================
// Trozo ONE SHOT (13-12-2026)

bool ReanimaProcessor::shotModeOn() const
{
    return paramValue (P::SliceShot) > 0.5f && (int) paramValue (P::PlayMode) == P::PlayLoop
        && (int) paramValue (P::LoopKind) == P::LoopSlice;
}

int ReanimaProcessor::shotPick() const
{
    const int count = (int) slicePoints.size();
    return count > 0 ? juce::jlimit (1, count, juce::roundToInt (paramValue (P::SliceShotPick))) : 0;
}

void ReanimaProcessor::stepShot (int delta)
{
    const int count = (int) slicePoints.size();
    if (count <= 0 || paramValue (P::SliceShot) < 0.5f)
        return;
    // round from the ends: after the last the first, before the first the last (the user, 13-12-2026)
    const int next = ((shotPick() - 1 + delta) % count + count) % count + 1;
    setParam (P::SliceShotPick, (float) next);
    apvts.state.setProperty ("sliceShotChosen", true, nullptr);
}

void ReanimaProcessor::setShotOn (bool on)
{
    // Switched on: the slice last chosen with the arrows; never chosen, the slice last played on a key in Slice; else 1.
    if (on && ! (bool) apvts.state.getProperty ("sliceShotChosen", false))
    {
        const int played = engine.lastSliceIndex.load (std::memory_order_relaxed);
        if (played >= 0 && played < (int) slicePoints.size())
            setParam (P::SliceShotPick, (float) (played + 1));
    }
    setParam (P::SliceShot, on ? 1.0f : 0.0f);
}

std::shared_ptr<const SampleData> ReanimaProcessor::shotChosen() const
{
    const int pick = shotPick();
    if (pick <= 0 || (size_t) (pick - 1) >= sliceOrder.size())
        return {};
    const int slice = sliceOrder[(size_t) (pick - 1)];
    return slice >= 0 && (size_t) slice < shots.size() ? shots[(size_t) slice] : nullptr;
}

std::shared_ptr<const SampleData> ReanimaProcessor::shotSounding() const
{
    if (auto chosen = shotChosen())
        return chosen;
    if (shotKeptSlice >= 0 && (size_t) shotKeptSlice < shots.size() && shots[(size_t) shotKeptSlice] != nullptr)
        return shots[(size_t) shotKeptSlice];
    return shotBridge;
}

int ReanimaProcessor::shotsAnalysed() const
{
    int n = 0;
    for (const auto& shot : shots)
        n += shot != nullptr ? 1 : 0;
    return n;
}

// The slice from `from` to `to` (samples of the loop) copied as a one shot of its own. Its edges without a click and
// without cutting into its hit: it starts at the zero crossing nearest before its cut (at most 1 ms earlier, where
// the audio before a hit lies) and rises over 0.5 ms from there; it ends at the zero crossing nearest before its end
// (at most 1 ms), faded over Fundido (SliceFade, as Slice does) up to it. The loop's file as it is (loopAudio), never
// the reading with micro-fades at its ends.
juce::AudioBuffer<float> ReanimaProcessor::sliceShotAudio (const SampleData& s, int from, int to, double fadeMs)
{
    const auto& buf = s.loopAudio.getNumSamples() >= s.length ? s.loopAudio : s.audio;
    const int total = std::min (buf.getNumSamples(), s.length);
    const int channels = std::max (1, std::min (2, buf.getNumChannels()));
    from = juce::jlimit (0, std::max (0, total - 1), from);
    to = juce::jlimit (from + 1, total, to);
    const auto mono = [&] (int i) { float v = 0.0f; for (int c = 0; c < channels; ++c) v += buf.getSample (c, i); return v; };
    const int reach = std::max (1, (int) std::lround (0.001 * s.sampleRate));
    // the zero crossing nearest before `at` (within reach, not before `floor`): the sample where the sign turns
    const auto crossingBefore = [&] (int at, int floor)
    {
        for (int i = at; i > std::max (floor, at - reach); --i)
            if (i - 1 >= 0 && i < total && (mono (i - 1) <= 0.0f) != (mono (i) <= 0.0f))
                return i;
        return at;
    };
    const int start = crossingBefore (from, 0);
    const int end = std::max (start + 1, crossingBefore (to, start + 1));
    juce::AudioBuffer<float> out (channels, end - start);
    for (int c = 0; c < channels; ++c)
        out.copyFrom (c, 0, buf, c, start, end - start);
    const int n = out.getNumSamples();
    const int rise = std::min (n / 2, std::max (1, (int) std::lround (0.0005 * s.sampleRate)));
    const int fall = std::min (n / 2, (int) std::lround (std::max (0.0, fadeMs) * 0.001 * s.sampleRate));
    for (int c = 0; c < channels; ++c)
    {
        float* d = out.getWritePointer (c);
        for (int i = 0; i < rise; ++i)
            d[i] *= 0.5f - 0.5f * std::cos (juce::MathConstants<float>::pi * (float) i / (float) rise);
        for (int i = 0; i < fall; ++i)
            d[n - 1 - i] *= 0.5f - 0.5f * std::cos (juce::MathConstants<float>::pi * (float) i / (float) fall);
    }
    return out;
}

void ReanimaProcessor::retireShots (bool bridge)
{
    // `bridge`: the copy the keys play now stays (in the chosen one's place) until the new chosen one is ready
    std::shared_ptr<const SampleData> keep;
    if (bridge)
    {
        keep = shotSounding();
        if (keep != nullptr && keep == shotBridge)
            shotBridge = nullptr;           // (kept below)
    }
    for (auto& entry : engine.shotTable)
        if (keep == nullptr || entry.load (std::memory_order_relaxed) != keep.get())
            entry.store (nullptr, std::memory_order_release);
    const unsigned generation = engine.shotGeneration.load() + 1;
    engine.shotGeneration.store (generation, std::memory_order_release);
    for (auto& shot : shots)
        if (shot != nullptr && shot != keep)
            shotsRetired.emplace_back (std::move (shot), generation);
    if (shotBridge != nullptr && shotBridge != keep)
        shotsRetired.emplace_back (std::move (shotBridge), generation);
    shotBridge = keep;
    shots.clear();
    shotSource = {};
    shotKeptSlice = -1;
    ++shotJob;
}

// Message thread (the timer, and as each analysis ends). Each slice analysed takes about 70 MB (engine A's two beds of
// 43 s, whatever the slice's length) and 1.3 s (measured 13-12-2026), so only the slice chosen and the one on each side
// of it (in the keys' order, round) are kept, and the last one ready that the keys still play: analysed one at a time,
// the one chosen first. The others are let go once no note plays them.
void ReanimaProcessor::serviceShots()
{
    const auto data = uiSample;
    const bool wanted = paramValue (P::SliceShot) > 0.5f && data != nullptr && ! slicePoints.empty();
    if (! wanted)
    {
        if (! shots.empty() || shotSource.isNotEmpty())
            retireShots();
    }
    else if (shotModeOn())
    {
        // what the copies are made from: the sample's audio, its cuts, Thru and Fundido (the order of the keys only maps them)
        if (shotPrintOf != samplesTaken)
        {
            // the audio by content: its length, rate and 4096 samples spread over it (both channels)
            const auto& buf = data->loopAudio.getNumSamples() >= data->length ? data->loopAudio : data->audio;
            juce::uint64 sum = 0;          // (it wraps round: unsigned)
            const int total = std::min (buf.getNumSamples(), data->length);
            for (int k = 0; k < 4096 && total > 0; ++k)
            {
                const int i = (int) ((juce::int64) k * total / 4096);
                for (int c = 0; c < buf.getNumChannels(); ++c)
                    sum = sum * 31 + (juce::uint64) (juce::int64) std::lround (buf.getSample (c, i) * 1.0e6f);
            }
            shotPrint = juce::String (data->length) + "/" + juce::String (data->sampleRate) + "/" + juce::String (data->reversed ? 1 : 0) + "/" + juce::String ((juce::int64) sum);
            shotPrintOf = samplesTaken;
        }
        juce::String source;
        source << shotPrint << "|" << (paramValue (P::SliceThru) > 0.5f ? 1 : 0)
               << "|" << juce::String (paramValue (P::SliceFade), 2) << "|" << (paramValue (P::SliceShotHold) > 0.5f ? "S" : "T") << "|";
        for (const int at : slicePoints)
            source << at << ",";
        if (source != shotSource)
        {
            retireShots (true);
            shotSource = source;
            shots.assign (slicePoints.size(), nullptr);
            shotKeptSlice = -1;
        }
    }

    // the analyses that ended (of the copies still wanted)
    std::vector<ShotDone> inbox;
    {
        const juce::ScopedLock lock (shotLock);
        inbox.swap (shotInbox);
    }
    // a copy made again for engines B, C, D or F (with the sustain sources) takes the place of the one that played
    // meanwhile; that one is let go once the table no longer has it (below)
    std::vector<std::shared_ptr<const SampleData>> replaced;
    for (auto& d : inbox)
        if (d.job == shotJob.load() && d.slice >= 0 && (size_t) d.slice < shots.size())
        {
            if (shots[(size_t) d.slice] != nullptr)
                replaced.push_back (std::move (shots[(size_t) d.slice]));
            shots[(size_t) d.slice] = std::move (d.data);
        }
    const bool allEngines = needsAllEngines(), modern = wantsModern();

    const int count = (int) shots.size();
    if (count > 0 && shotModeOn())
    {
        const auto sliceAt = [&] (int key)
        {
            key = ((key % count) + count) % count;
            return (size_t) key < sliceOrder.size() && sliceOrder[(size_t) key] >= 0 && sliceOrder[(size_t) key] < count ? sliceOrder[(size_t) key] : key;
        };
        const int pick = shotPick() - 1;
        const int chosen = sliceAt (pick);
        if (shots[(size_t) chosen] != nullptr)
            shotKeptSlice = chosen;         // what the keys play (until another chosen is ready)
        // kept: the one chosen, its neighbours, and the last ready one chosen
        std::vector<int> keep { chosen, sliceAt (pick + 1), sliceAt (pick - 1) };
        if (shotKeptSlice >= 0)
            keep.push_back (shotKeptSlice);
        bool evicted = false;
        for (int k = 0; k < count; ++k)
            if (shots[(size_t) k] != nullptr && std::find (keep.begin(), keep.end(), k) == keep.end())
            {
                for (auto& entry : engine.shotTable)
                    if (entry.load (std::memory_order_relaxed) == shots[(size_t) k].get())
                        entry.store (nullptr, std::memory_order_release);
                shotsRetired.emplace_back (std::move (shots[(size_t) k]), engine.shotGeneration.load() + 1);
                shots[(size_t) k] = nullptr;
                evicted = true;
            }
        if (evicted)
            engine.shotGeneration.store (engine.shotGeneration.load() + 1, std::memory_order_release);
        // the next to analyse, one at a time: the one chosen, then its neighbours
        if (shotRunning.load() == 0)
            for (const int slice : { keep[0], keep[1], keep[2] })
                if (shots[(size_t) slice] == nullptr || (allEngines && (! shots[(size_t) slice]->forAllEngines || shots[(size_t) slice]->modern != modern)))
                {
                    const int job = shotJob.load();
                    const int from = slicePoints[(size_t) slice];
                    const int length = std::max (1, data->loopInfo.length > 0 ? std::min (data->loopInfo.length, data->length) : data->length);
                    const int to = slice + 1 < count && paramValue (P::SliceThru) < 0.5f ? slicePoints[(size_t) slice + 1] : length;
                    const double fadeMs = paramValue (P::SliceFade);
                    const bool hold = paramValue (P::SliceShotHold) > 0.5f;
                    // the sustain sources of engines B, C, D and F (88 % of a copy's time without beds) only when the
                    // engine needs them (13-12-2026): engine A and E play without them
                    ++shotRunning;
                    shotPool.addJob ([this, job, data, slice, from, to, fadeMs, hold, allEngines, modern]
                    {
                        const juce::ScopeGuard done { [this] { --shotRunning; triggerAsyncUpdate(); } };
                        if (shotJob.load() == job)
                        {
                            auto audio = sliceShotAudio (*data, from, to, fadeMs);
                            const SampleAnalysis::Turn turn (true, [this, job] { return leaving.load() || shotJob.load() != job; });
                            if (! turn.granted())
                                return;
                            const juce::ScopedValueSetter<const std::atomic<bool>*> stop (SampleAnalysis::cancelFlag, &leaving);
                            auto shot = SampleAnalysis::analyse (audio, data->sampleRate, data->name + P::u8 (" · trozo ") + juce::String (slice + 1), false, allEngines, hold, modern, data->growing);
                            if (shot != nullptr && shotJob.load() == job)
                            {
                                const juce::ScopedLock lock (shotLock);
                                shotInbox.push_back ({ job, slice, std::move (shot) });
                            }
                        }
                    });
                    break;
                }
    }

    // the copy that bridged a change: let go once a new one plays (the one chosen, or the last chosen that is ready)
    const bool newOneReady = shotKeptSlice >= 0 || shotChosen() != nullptr;
    if (shotBridge != nullptr && (newOneReady || ! shotModeOn()))
    {
        for (auto& entry : engine.shotTable)
            if (entry.load (std::memory_order_relaxed) == shotBridge.get())
                entry.store (nullptr, std::memory_order_release);
        const unsigned generation = engine.shotGeneration.load() + 1;
        engine.shotGeneration.store (generation, std::memory_order_release);
        shotsRetired.emplace_back (std::move (shotBridge), generation);
        shotBridge = nullptr;
    }
    // the engine's table, by the slices' place in the keys' order; the bridge, if any, in the chosen one's place
    const int pickKey = shotPick() - 1;
    for (int k = 0; k < SynthEngine::maxSlices; ++k)
    {
        const int slice = (size_t) k < sliceOrder.size() ? sliceOrder[(size_t) k] : -1;
        const SampleData* ready = slice >= 0 && (size_t) slice < shots.size() ? shots[(size_t) slice].get() : nullptr;
        if (ready == nullptr && k == pickKey && shotBridge != nullptr)
            ready = shotBridge.get();
        if (engine.shotTable[(size_t) k].load (std::memory_order_relaxed) != ready)
            engine.shotTable[(size_t) k].store (ready, std::memory_order_release);
    }
    if (! replaced.empty())
    {
        const unsigned generation = engine.shotGeneration.load() + 1;
        engine.shotGeneration.store (generation, std::memory_order_release);
        for (auto& old : replaced)
            shotsRetired.emplace_back (std::move (old), generation);
    }
    // the copies taken out of the table: freed once the audio thread has seen it emptied and no note plays them
    const unsigned seen = engine.shotSeen.load (std::memory_order_acquire);
    shotsRetired.erase (std::remove_if (shotsRetired.begin(), shotsRetired.end(), [&] (const auto& r)
    {
        if ((int) (seen - r.second) < 0 || engine.dronesLeaving())
            return false;
        for (const auto& used : engine.shotInUse)
            if (used.load (std::memory_order_acquire) == r.first.get())
                return false;
        return true;
    }), shotsRetired.end());
}

// The slices as the keys play them in order (key k: slice order[k]), one after another, each as long as it is:
// the loop rebuilt in the order of EDICIÓN. Beats from the loop's start; the loop's tempo.
std::vector<ReanimaProcessor::SliceNote> ReanimaProcessor::sliceSequence (double& bpm, double& beats) const
{
    std::vector<SliceNote> notes;
    bpm = beats = 0.0;
    if (uiSample == nullptr || slicePoints.empty())
        return notes;
    const auto& s = *uiSample;
    const int length = s.loopInfo.length > 0 ? std::min (s.loopInfo.length, s.length) : s.length;
    const double seconds = length / s.sampleRate;
    beats = loopBeatsNow();
    if (beats <= 0.0)
        beats = 4.0 * std::max (1.0, std::round (seconds / 2.0));        // unknown: bars of 120 BPM
    bpm = beats * 60.0 / seconds;
    const int first = P::sliceFirstKey (paramValue (P::SliceStart), (int) slicePoints.size());
    double at = 0.0;
    for (size_t k = 0; k < slicePoints.size() && first + (int) k <= 127; ++k)
    {
        const int slice = k < sliceOrder.size() ? sliceOrder[k] : (int) k;
        const int from = slicePoints[(size_t) slice];
        const int to = slice + 1 < (int) slicePoints.size() ? slicePoints[(size_t) slice + 1] : length;
        const double len = (to - from) / s.sampleRate * bpm / 60.0;
        notes.push_back ({ first + (int) k, at, len });
        at += len;
    }
    return notes;
}

// The loop as a MIDI clip: a note per slice (Primera nota upwards, the keys that play them), each where its slice
// falls in the loop and as long as it, at the loop's tempo in 4/4, the clip as long as the loop. Dragged into
// the DAW it plays the loop back through SLICE; its notes can then be moved, removed or copied.
juce::File ReanimaProcessor::writeSliceMidi() const
{
    double bpm = 0.0, beats = 0.0;
    const auto notes = sliceSequence (bpm, beats);
    if (notes.empty())
        return {};
    constexpr int ppq = 9600;       // a tick is a sample or two at 120 BPM: the slices fall where they were
    juce::MidiMessageSequence track;
    track.addEvent (juce::MidiMessage::tempoMetaEvent ((int) std::round (60000000.0 / bpm)), 0.0);
    track.addEvent (juce::MidiMessage::timeSignatureMetaEvent (4, 4), 0.0);
    for (const auto& n : notes)
    {
        const double from = std::round (n.beat * ppq), to = std::round ((n.beat + n.length) * ppq);
        // Full velocity: the loop rebuilt as loud and as bright as it is (Vel -> Amp and Fuerza -> brillo).
        track.addEvent (juce::MidiMessage::noteOn (1, n.key, (juce::uint8) 127), from);
        track.addEvent (juce::MidiMessage::noteOff (1, n.key), std::max (from + 1.0, to - 1.0));
    }
    track.addEvent (juce::MidiMessage::endOfTrack(), std::round (beats * ppq));
    track.updateMatchedPairs();
    juce::MidiFile file;
    file.setTicksPerQuarterNote (ppq);
    file.addTrack (track);
    const auto folder = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("Reanima MIDI");
    folder.createDirectory();
    const auto out = folder.getChildFile (juce::File::createLegalFileName (uiSample->name.isNotEmpty() ? uiSample->name : juce::String ("loop")) + " slices.mid");
    out.deleteFile();
    juce::FileOutputStream stream (out);
    if (! stream.openedOk() || ! file.writeTo (stream, 1))
        return {};
    return out;
}

// What the plug-in plays, rendered offline through its own engine (motors, envelopes, filters, effects and
// buses, modulation) and its output stage, at the rate asked:
//  - SLICE: the slices in the order of EDICIÓN, one after another (the MIDI clip), at the host's tempo if known;
//  - LOOP Normal: one loop held, as long as the loop at the tempo it plays (the host's with Warp and Tempo del
//    host, else its own);
//  - ONE SHOT: Do3 held for the sample's length, then its release (up to 4 s).
// What EXPORTAR renders (to a file, to drag, or to load as the sample again): what the plug-in plays, offline.
struct ReanimaProcessor::SoundNow
{
    std::shared_ptr<const SampleData> data;
    ParamSnapshot p;
    StepFx::Pattern steps;
    double host = 0.0, loopBeats = 0.0, sliceBpm = 0.0, sliceBeats = 0.0, rate = 48000.0;
    std::vector<SliceNote> notes;
    bool nameRoot = false;
    std::array<float, Drone::curvePoints> curve {};
    std::vector<int> slices, order, beats;
    std::vector<float> gains;
    float hitRef = 1.0f;
};

double ReanimaProcessor::exportRate() const { return getSampleRate() > 8000.0 ? getSampleRate() : 48000.0; }

std::shared_ptr<const ReanimaProcessor::SoundNow> ReanimaProcessor::soundNow() const
{
    auto now = std::make_shared<SoundNow>();
    now->data = uiSample;
    now->rate = exportRate();
    if (now->data == nullptr)
        return now;
    snapshot (now->p);
    settledSections (now->p);   // a tab switched off is off here too (22-12-2026: MATRIZ off was exported with its modulation)
    now->steps = stepFxPattern();
    now->host = lastBpm.load();
    now->loopBeats = loopBeatsNow();
    if ((int) now->p[P::PlayMode] == P::PlayLoop && (int) now->p[P::LoopKind] == P::LoopSlice)
        now->notes = sliceSequence (now->sliceBpm, now->sliceBeats);
    now->nameRoot = nameRootHint.load() > 0;
    for (size_t i = 0; i < now->curve.size(); ++i)
        now->curve[i] = droneCurve[i].load (std::memory_order_relaxed);
    now->slices = slicePoints;
    now->order = sliceOrder;
    now->beats = beatPoints;
    now->gains = sliceGains;
    now->hitRef = engine.hitStrengthRef.load (std::memory_order_relaxed);
    return now;
}

bool ReanimaProcessor::renderSound (double rate, juce::AudioBuffer<float>& result, juce::String& error) const
{
    return renderSound (*soundNow(), rate, result, error);
}

bool ReanimaProcessor::renderSound (const SoundNow& now, double rate, juce::AudioBuffer<float>& result, juce::String& error, const std::atomic<bool>* giveUp)
{
    const auto data = now.data;
    if (data == nullptr)
    {
        error = P::u8 ("No hay sample.");
        return false;
    }
    const auto& p = now.p;
    const auto& s = *data;
    const double host = now.host;
    const bool looping = (int) p[P::PlayMode] == P::PlayLoop, slicing = looping && (int) p[P::LoopKind] == P::LoopSlice;
    const int length = s.loopInfo.length > 0 ? std::min (s.loopInfo.length, s.length) : s.length;
    struct Ev { double at; int key; bool on; };
    std::vector<Ev> events;
    double seconds = 0.0, tempo = host > 0.0 ? host : 120.0;
    if (slicing)
    {
        const double beats = now.sliceBeats;
        tempo = host > 0.0 ? host : now.sliceBpm;
        for (const auto& n : now.notes)
        {
            events.push_back ({ n.beat * 60.0 / tempo, n.key, true });
            events.push_back ({ (n.beat + n.length) * 60.0 / tempo, n.key, false });
        }
        seconds = beats * 60.0 / tempo;
    }
    else if (looping)
    {
        const double beats = now.loopBeats;
        const bool follow = p[P::LoopWarp] > 0.5f && p[P::LoopSync] > 0.5f && host > 0.0 && beats > 0.0;
        tempo = follow ? host : (beats > 0.0 ? beats * 60.0 / (length / s.sampleRate) : tempo);
        seconds = follow ? beats * 60.0 / host : length / s.sampleRate;
        events.push_back ({ 0.0, SynthEngine::rootKey, true });
        events.push_back ({ seconds, SynthEngine::rootKey, false });
    }
    else
    {
        const double held = (s.length - s.startPosition (p[P::StartPos])) / s.sampleRate;
        events.push_back ({ 0.0, SynthEngine::rootKey, true });
        events.push_back ({ held, SynthEngine::rootKey, false });
        seconds = held + std::min (4.0, p[P::AmpR] * 0.001 + 0.2);
    }
    std::sort (events.begin(), events.end(), [] (const Ev& a, const Ev& b) { return a.at < b.at || (a.at == b.at && ! a.on && b.on); });

    const auto engineCopy = std::make_unique<SynthEngine>();    // not on the stack: it is large, and a host's is small
    auto& e = *engineCopy;
    e.prepare (rate);
    e.setSample (data);
    e.prepareFx (p);
    e.stepFxPattern = now.steps;            // the steps drawn, and Snap a C by the name (22-12-2026: they were left out)
    e.nameRootOn.store (now.nameRoot);
    e.setDroneCurve (now.curve.data());
    e.setSlices (now.slices, now.order, now.gains);
    e.setBeatCuts (data.get(), now.beats);
    e.hitStrengthRef.store (now.hitRef, std::memory_order_relaxed);
    constexpr int block = 256;
    std::unique_ptr<RubberRender> rubber;
    if (looping && ! slicing && (int) p[P::LoopAlgo] == P::LoopRubberBand && ! events.empty())
    {
        // Rubber Band: what tempo and pitch the note asks for (a first block), its render, then the export.
        const auto probeCopy = std::make_unique<SynthEngine>();
        auto& probe = *probeCopy;
        probe.prepare (rate);
        probe.setSample (data);
        probe.prepareFx (p);
        probe.nameRootOn.store (now.nameRoot);
        juce::AudioBuffer<float> b (2, block);
        juce::MidiBuffer m;
        m.addEvent (juce::MidiMessage::noteOn (1, events.front().key, 1.0f), 0);
        probe.setTransport (false, 0.0);
        // It asks once its pitch and tempo have held still for some sub-blocks: one block was one short, and the file came out
        // with Complex instead (MOT2-07, 27-12-2026).
        for (int k = 0; k < 8 && ! probe.rubberWanted.load(); ++k)
        {
            b.clear();
            probe.process (b, m, p, tempo);
            m.clear();
        }
        if (probe.rubberWanted.load())
        {
            const int wantLength = probe.rubberWantLength.load() > 0 ? std::min (probe.rubberWantLength.load(), length) : length;
            rubber = makeRubberRender (data, juce::jlimit (0, length - wantLength, probe.rubberWantStart.load()), wantLength,
                                       probe.rubberWantTempo.load(), probe.rubberWantPitch.load(), giveUp);
            e.rubberReady.store (rubber.get());
        }
    }
    const auto stageCopy = std::make_unique<MasterStage>();
    auto& stage = *stageCopy;
    stage.prepare (rate, block);
    stage.setSettings (MasterStage::settingsFrom (p.data()));
    stage.setLayout (MasterStage::layoutFor (stage.settings()));     // the valve and the limiter in the path only if on, as in the plugin
    const int latency = stage.latency();
    const int total = (int) std::ceil (seconds * rate);
    result.setSize (2, total, false, true, false);
    juce::AudioBuffer<float> buf (2, block);
    result.clear();
    size_t next = 0;
    // The engine runs on the latency of the output stage more, so the file starts with the first sample.
    for (int pos = 0; pos < total + latency; pos += block)
    {
        if (giveUp != nullptr && giveUp->load (std::memory_order_relaxed))
            return false;
        juce::MidiBuffer midi;
        while (next < events.size() && (int) std::llround (events[next].at * rate) < pos + block)
        {
            const auto& ev = events[next++];
            const int at = juce::jlimit (0, block - 1, (int) std::llround (ev.at * rate) - pos);
            midi.addEvent (ev.on ? juce::MidiMessage::noteOn (1, ev.key, 1.0f) : juce::MidiMessage::noteOff (1, ev.key), at);
        }
        e.setTransport (false, 0.0);
        buf.clear();
        e.process (buf, midi, p, tempo);
        stage.setSettings (MasterStage::settingsFrom (p.data(), &e.globalModNow));
        stage.process (buf.getWritePointer (0), buf.getWritePointer (1), block);
        for (int i = 0; i < block; ++i)
        {
            const int to = pos + i - latency;
            if (to >= 0 && to < total)
            {
                result.setSample (0, to, buf.getSample (0, i));
                result.setSample (1, to, buf.getSample (1, i));
            }
        }
    }

    return total > 0;
}

bool ReanimaProcessor::writeAudioFile (const juce::File& out, const juce::AudioBuffer<float>& result, int format, double rate, int bits,
                                       juce::String& error)
{
    const int total = result.getNumSamples();
    std::unique_ptr<juce::AudioFormat> fmt;
    if (format == 1)
        fmt = std::make_unique<juce::AiffAudioFormat>();
    else if (format == 2)
        fmt = std::make_unique<juce::FlacAudioFormat>();
    else
        fmt = std::make_unique<juce::WavAudioFormat>();
    if (format == 2)
        bits = std::min (bits, 24);
    // Written apart and put in its place once whole (22-12-2026): an export that fails leaves the file that was there.
    const juce::TemporaryFile temporary (out);
    // The last of it, and the header, are written as the file is closed: a disk that fills up right there is told too (EST-17)
    wholefile::Written written;
    {
        auto file = std::make_unique<wholefile::Stream> (temporary.getFile(), written);
        if (! file->openedOk())
        {
            error = P::u8 ("No se puede escribir el archivo.");
            return false;
        }
        std::unique_ptr<juce::OutputStream> stream = std::move (file);
        auto options = juce::AudioFormatWriterOptions().withSampleRate (rate).withNumChannels (2).withBitsPerSample (bits);
        if (bits == 32 && format == 0)
            options = options.withSampleFormat (juce::AudioFormatWriterOptions::SampleFormat::floatingPoint);
        auto writer = fmt->createWriterFor (stream, options);
        if (writer == nullptr)
        {
            error = P::u8 ("El formato no admite esos ajustes.");
            return false;
        }
        if (! writer->writeFromAudioSampleBuffer (result, 0, total))
        {
            error = P::u8 ("No se pudo escribir el archivo entero (¿disco lleno?).");
            return false;
        }
    }
    if (! written.all (temporary.getFile()))
    {
        error = P::u8 ("No se pudo escribir el archivo entero (¿disco lleno?).");
        return false;
    }
    if (! temporary.overwriteTargetFileWithTemporary())
    {
        error = P::u8 ("No se puede escribir el archivo: puede que otro programa lo tenga abierto.");
        return false;
    }
    return true;
}

bool ReanimaProcessor::renderExport (const juce::File& out, int format, double rate, int bits, juce::String& error) const
{
    juce::AudioBuffer<float> result;
    return renderSound (rate, result, error) && writeAudioFile (out, result, format, rate, bits, error);
}

// EXPORTAR dragged: the sound as a WAV (24 bits, the host's rate) in a folder of its own, to drop on an audio track.
juce::File ReanimaProcessor::renderDragFile (juce::String& error) const { return writeDragFile (*soundNow(), error); }

juce::File ReanimaProcessor::writeDragFile (const SoundNow& now, juce::String& error, const std::atomic<bool>* giveUp)
{
    juce::AudioBuffer<float> result;
    if (! renderSound (now, now.rate, result, error, giveUp))
        return {};
    const auto folder = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("Reanima audio");
    folder.createDirectory();
    const auto name = juce::File::createLegalFileName (now.data->name + " (Reanima)");
    const auto file = folder.getNonexistentChildFile (name, ".wav", false);
    return writeAudioFile (file, result, 0, now.rate, 24, error) ? file : juce::File();
}

void ReanimaProcessor::exportInBackground (const juce::File& out, int format, double rate, int bits, std::function<void (bool, const juce::String&)> done)
{
    exportPool.addJob ([now = soundNow(), out, format, rate, bits, done = std::move (done), away = gone]
    {
        juce::AudioBuffer<float> result;
        juce::String error;
        bool ok = false;
        try { ok = renderSound (*now, rate, result, error, away.get()) && writeAudioFile (out, result, format, rate, bits, error); }
        catch (...) { error = P::u8 ("No hay memoria para exportar algo tan largo."); }
        juce::MessageManager::callAsync ([ok, error, done, away] { if (! *away) done (ok, error); });
    });
}

void ReanimaProcessor::dragFileInBackground (std::function<void (const juce::File&, const juce::String&)> done)
{
    exportPool.addJob ([now = soundNow(), done = std::move (done), away = gone]
    {
        juce::String error;
        juce::File file;
        try { file = writeDragFile (*now, error, away.get()); }
        catch (...) { error = P::u8 ("No hay memoria para exportar algo tan largo."); }
        juce::MessageManager::callAsync ([file, error, done, away] { if (! *away) done (file, error); });
    });
}

void ReanimaProcessor::resampleInBackground (std::function<void (bool, const juce::String&)> done)
{
    exportPool.addJob ([this, now = soundNow(), of = rawAudio, done = std::move (done), away = gone]
    {
        auto audio = std::make_shared<juce::AudioBuffer<float>>();
        juce::String error;
        bool ok = false;
        try { ok = renderSound (*now, now->rate, *audio, error, away.get()); }
        catch (...) { error = P::u8 ("No hay memoria para remuestrear algo tan largo."); }
        juce::MessageManager::callAsync ([this, ok, audio, error, of, rate = now->rate, done, away]
        {
            if (*away)
                return;
            auto said = error;
            bool taken = ok && rawAudio == of;
            if (ok && ! taken)
                said = P::u8 ("El sample ha cambiado mientras se remuestreaba: se queda el nuevo.");
            taken = taken && takeResampled (audio, rate, said);
            done (taken, said);
        });
    });
}

// Remuestrear (14-12-2026): what plays, rendered and loaded as the sample, so it can be shaped again. One step of the
// history: Deshacer brings the sample before back.
bool ReanimaProcessor::resample (juce::String& error)
{
    const double rate = exportRate();
    auto audio = std::make_shared<juce::AudioBuffer<float>>();
    return renderSound (rate, *audio, error) && takeResampled (audio, rate, error);
}

bool ReanimaProcessor::takeResampled (std::shared_ptr<juce::AudioBuffer<float>> audio, double rate, juce::String& error)
{
    const float peak = audio->getMagnitude (0, audio->getNumSamples());
    if (peak < 1.0e-4f)                 // below -80 dBFS: nothing to bring up
    {
        error = P::u8 ("No suena nada que remuestrear.");
        return false;
    }
    // The render already went through Volumen and MASTER (its -4 dB of room); as the new sample it goes through them
    // again. Brought to the peak the sample before had (0 dBFS at most), remuestrear again and again keeps its level
    // instead of losing some 10 dB each time (found in Live, 14-12-2026: five times, -92 dB).
    const float before = rawAudio != nullptr && rawAudio->getNumSamples() > 0 ? rawAudio->getMagnitude (0, rawAudio->getNumSamples()) : 0.0f;
    const float wanted = juce::jlimit (0.05f, 1.0f, before > 1.0e-5f ? before : juce::Decibels::decibelsToGain (-1.0f));
    audio->applyGain (wanted / peak);
    // The silent end off (below -80 dB from the peak, 20 ms kept): otherwise each pass adds the release's empty
    // tail again (found in Live, 14-12-2026: three passes, 8 s for 0.3 s of sound).
    {
        const float floor = wanted * 1.0e-4f;
        int last = 0;
        for (int ch = 0; ch < audio->getNumChannels(); ++ch)
        {
            const float* x = audio->getReadPointer (ch);
            for (int i = audio->getNumSamples() - 1; i > last; --i)
                if (std::abs (x[i]) > floor)
                {
                    last = i;
                    break;
                }
        }
        const int keep = std::min (audio->getNumSamples(), last + 1 + (int) (0.02 * rate));
        if (keep < audio->getNumSamples())
            audio->setSize (audio->getNumChannels(), keep, true, true, true);
    }
    dropDice();
    commitHistory (true);
    Load load;
    rememberCurrentSample (load);
    const juce::String base = uiSample != nullptr ? uiSample->name : juce::String ("Reanima");
    load.name = base.endsWith (P::u8 (" (remuestreado)")) ? base : base + P::u8 (" (remuestreado)");
    setParam (P::Reverse, 0.0f);            // the render already plays it as it sounded
    load.reverse = false;
    load.audio = audio;
    load.rate = rate;
    edited = true;                          // no file of its own: the project keeps it
    sampleFile = juce::File();
    rawAudio = audio;
    rawRate = rate;
    startLoad (std::move (load));
    return true;
}

void ReanimaProcessor::setHitEdits (const HitEdits& edits)
{
    const auto text = edits.toString();
    if (text.isEmpty())
        apvts.state.removeProperty ("hitEdits", nullptr);
    else
        apvts.state.setProperty ("hitEdits", text, nullptr);
    noteUserChange();
    updateSlices();
}

HitEdits ReanimaProcessor::getHitEdits() const
{
    return HitEdits::fromString (apvts.state.getProperty ("hitEdits").toString());
}

std::vector<int> ReanimaProcessor::getLoopCuts() const
{
    if (uiSample == nullptr)
        return {};
    if ((int) paramValue (P::LoopKind) == P::LoopSlice || paramValue (P::LoopHitEnv) > 0.5f)
        return slicePoints;
    return beatPoints.empty() ? uiSample->loopInfo.slices : beatPoints;
}

bool ReanimaProcessor::hitsEditable() const
{
    if (uiSample == nullptr || (int) paramValue (P::PlayMode) != P::PlayLoop)
        return false;
    return (int) paramValue (P::LoopKind) != P::LoopSlice || (int) paramValue (P::SliceBy) == P::SliceTransients;
}

void ReanimaProcessor::toggleHit (int at, bool isCut)
{
    if (uiSample == nullptr)
        return;
    auto edits = getHitEdits();
    if (edits.toggle (at, isCut, HitEdits::tolerance (uiSample->sampleRate)))
        setHitEdits (edits);
}

void ReanimaProcessor::addHit (int at)
{
    if (uiSample == nullptr)
        return;
    auto edits = getHitEdits();
    edits.add (at, HitEdits::tolerance (uiSample->sampleRate));
    setHitEdits (edits);
}

void ReanimaProcessor::setSliceMarks (std::vector<int> marks)
{
    std::sort (marks.begin(), marks.end());
    juce::StringArray text;
    for (const int m : marks)
        if (m > 0)
            text.add (juce::String (m));
    apvts.state.setProperty ("sliceMarks", text.joinIntoString (","), nullptr);
    if ((int) paramValue (P::SliceBy) != P::SliceManual)
        setParam (P::SliceBy, (float) P::SliceManual);
    noteUserChange();
    updateSlices();
}

namespace
{
// An effect put in a slot, with its own defaults. set (index, value): the live parameters, or a roll being tried.
template <class Set>
void fxTypeWith (Set&& set, int slot, int type)
{
    // Off while it changes, and the effect itself once its values are there: a block that falls in between never plays the
    // new one with the old one's (FX-24, 27-12-2026).
    const auto& spec = Fx::spec (type);
    set (P::fxOn (slot), 0.0f);
    set (P::fxMix (slot), spec.defaultMix);
    for (int k = 0; k < P::fxParamsPerSlot; ++k)
        set (P::fxParam (slot, k), k < (int) spec.params.size() ? Fx::toNorm (spec.params[(size_t) k], spec.params[(size_t) k].def) : 0.5f);
    set (P::fxType (slot), (float) type);
    set (P::fxOn (slot), 1.0f);
}

// The envelope and transient the sample's analysis found.
template <class Set>
void detectedWith (Set&& set, const SampleData& data)
{
    const auto& d = data.detected;
    set (P::AmpA, d.attack * 1000.0f);
    set (P::AmpCurve, d.curve);
    set (P::AmpD, d.decay * 1000.0f);
    set (P::AmpS, d.sustain);
    set (P::AmpFade, d.fadeDbPerSec);
    set (P::AmpR, d.release * 1000.0f);
    set (P::TransientMs, data.transientMs);
}
}

void ReanimaProcessor::setFxSlotType (int slot, int type)
{
    fxTypeWith ([this] (int i, float v) { setParam (i, v); }, slot, type);
    timerCallback();
}

void ReanimaProcessor::moveFxSlot (int fromSlot, int toChain, int toIndex)
{
    using State = std::array<float, P::fxSlotStride>;
    auto read = [this] (int slot)
    {
        State s {};
        for (int j = 0; j < P::fxSlotStride; ++j)
            s[(size_t) j] = paramValue (P::fxType (slot) + j);
        return s;
    };
    State empty {};
    empty[0] = 0.0f; empty[1] = 1.0f; empty[2] = 1.0f;
    for (int j = 3; j < P::fxSlotStride; ++j)
        empty[(size_t) j] = 0.5f;

    std::array<std::vector<State>, 3> chains;
    int fromChain = 0, fromIndex = 0;
    for (int c = 0; c < 3; ++c)
    {
        for (int i = 0; i < FxRack::chainSize (c); ++i)
        {
            const int slot = FxRack::chainStart (c) + i;
            chains[(size_t) c].push_back (read (slot));
            if (slot == fromSlot) { fromChain = c; fromIndex = i; }
        }
    }

    toChain = juce::jlimit (0, 2, toChain);
    toIndex = juce::jlimit (0, FxRack::chainSize (toChain) - 1, toIndex);
    if (fromChain == toChain && fromIndex == toIndex)
        return;

    auto& src = chains[(size_t) fromChain];
    auto& dst = chains[(size_t) toChain];
    const State moving = src[(size_t) fromIndex];

    auto hasEmpty = [] (const std::vector<State>& v) { for (const auto& s : v) if (s[0] < 0.5f) return true; return false; };

    if (fromChain != toChain && ! hasEmpty (dst))
    {
        std::swap (src[(size_t) fromIndex], dst[(size_t) toIndex]);   // full chain: swap places
    }
    else
    {
        src.erase (src.begin() + fromIndex);
        src.push_back (empty);
        dst.insert (dst.begin() + toIndex, moving);
        // Keep the chain size: drop an empty slot (the last one) to make room.
        for (int i = (int) dst.size() - 1; i >= 0 && (int) dst.size() > FxRack::chainSize (toChain); --i)
            if (dst[(size_t) i][0] < 0.5f)
                dst.erase (dst.begin() + i);
        dst.resize ((size_t) FxRack::chainSize (toChain));
    }

    // The slots that change go off first and come on last (as fxTypeWith: FX-24), so that no block plays an effect with
    // another's values or the same one in two places.
    const auto changes = [this, &chains] (int c, int i)
    {
        const int slot = FxRack::chainStart (c) + i;
        for (int j = 0; j < P::fxSlotStride; ++j)
            if (std::abs (paramValue (P::fxType (slot) + j) - chains[(size_t) c][(size_t) i][(size_t) j]) > 1.0e-6f)
                return true;
        return false;
    };
    std::vector<std::pair<int, State>> changed;
    for (int c = 0; c < 3; ++c)
        for (int i = 0; i < FxRack::chainSize (c); ++i)
            if (changes (c, i))
                changed.push_back ({ FxRack::chainStart (c) + i, chains[(size_t) c][(size_t) i] });
    const auto write = [this] (int slot, const State& s, int j)
    {
        if (std::abs (paramValue (P::fxType (slot) + j) - s[(size_t) j]) > 1.0e-6f)
            setParam (P::fxType (slot) + j, s[(size_t) j]);
    };
    for (const auto& [slot, s] : changed)
        if (paramValue (P::fxOn (slot)) > 0.5f)
            setParam (P::fxOn (slot), 0.0f);
    for (const auto& [slot, s] : changed)
    {
        for (int j = 2; j < P::fxSlotStride; ++j)
            write (slot, s, j);
        write (slot, s, 0);
        write (slot, s, 1);
    }
    timerCallback();
}

juce::AudioProcessor::BusesProperties ReanimaProcessor::buses()
{
    // The output, and an input on the side (the sidechain: the key of another track). Not in the standalone
    // app, where an input would be the computer's microphone.
    auto b = BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true);
    if (juce::PluginHostType::getPluginLoadedAs() != wrapperType_Standalone)
        b = b.withInput ("Sidechain", juce::AudioChannelSet::stereo(), true);
    return b;
}

bool ReanimaProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    if (layouts.getMainOutputChannelSet() != juce::AudioChannelSet::stereo())
        return false;
    for (const auto& in : layouts.inputBuses)
        if (! in.isDisabled() && in != juce::AudioChannelSet::mono() && in != juce::AudioChannelSet::stereo())
            return false;
    return true;
}

void ReanimaProcessor::snapshot (ParamSnapshot& out) const
{
    for (size_t i = 0; i < out.size(); ++i)
        out[i] = paramPtrs[i]->load (std::memory_order_relaxed);
}

// The host asks for silence (it stops, or jumps; 27-12-2026): the voices, their tails, the arpeggio and the keys held are
// forgotten at the start of the next block, on the audio thread. The host's restart that follows our own change of delay
// asks for it too, and there everything goes on (prepareToPlay, 17-12-2026).
void ReanimaProcessor::reset()
{
    if (latencyToldAt.load() != 0 && juce::Time::getMillisecondCounter() - latencyToldTime.load() < 5000)
        return;
    resetAsked = true;
}

void ReanimaProcessor::silenceEverything() noexcept
{
    engine.reset();
    masterStage.reset();
    masterDirect.reset();
    arp.reset();
    songChords.reset();
    chd.reset();
    chdKeys.reset();
    engineSnap.clear();
    chdSnap.clear();
    for (auto& row : keyHeldVelocity)
        row.fill (0);
    for (auto& channel : hostKeys)
        channel.fill ({});
    keysKept = false;
    for (auto& k : keysDown)
        k.store (0, std::memory_order_relaxed);
}

// The host's bypass (27-12-2026). JUCE's own lets the input through, and here the input is the sidechain: another track was
// heard, and the notes let go meanwhile hung. Bypassed, an instrument is silent: the first block fades out, and what was
// playing is forgotten.
void ReanimaProcessor::processBlockBypassed (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    if (bypassedNow)
    {
        buffer.clear();
        return;
    }
    processBlock (buffer, midi);
    buffer.applyGainRamp (0, buffer.getNumSamples(), 1.0f, 0.0f);
    bypassedNow = true;
    resetAsked = true;
}

void ReanimaProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& hostMidi)
{
    juce::ScopedNoDenormals noDenormals;
    bypassedNow = false;
    if (resetAsked.exchange (false))
        silenceEverything();
    // The MIDI in a buffer of our own, with room (AUD-08, 27-12-2026): the host's was exchanged for ours, and a block with more
    // events than it had room for made it grow on the audio thread. SysEx stays out: Reanima does not use it, and each
    // message of it allocates.
    {
        bool plain = true;
        for (const auto meta : hostMidi)
            plain = plain && meta.numBytes <= 3;
        inMidi.clear();
        if (plain)
            inMidi.data.addArray (hostMidi.data);
        else
            for (const auto meta : hostMidi)
                if (meta.numBytes <= 3)
                    inMidi.addEvent (meta.data, meta.numBytes, meta.samplePosition);
    }
    juce::MidiBuffer& midi = inMidi;
    // how long the block took, for the error log (two reads of the clock and a few counters)
    struct Stopwatch
    {
        ReanimaProcessor& p;
        const int samples;
        const juce::int64 from = juce::Time::getHighResolutionTicks();
        const double cpuFrom = Diagnostics::threadCpuSeconds();     // its own work, apart from the time it was kept waiting
        ~Stopwatch()
        {
            if (p.monitor != nullptr)
            {
                const double cpuTo = cpuFrom >= 0.0 ? Diagnostics::threadCpuSeconds() : -1.0;
                p.diagnostics->blockDone (juce::Time::highResolutionTicksToSeconds (juce::Time::getHighResolutionTicks() - from),
                                          cpuTo >= 0.0 ? cpuTo - cpuFrom : -1.0, samples, p.getSampleRate(), p.isNonRealtime());
            }
        }
    };
    if (isNonRealtime() && loading.load())
        takeSampleOffline();
    const Stopwatch stopwatch { *this, buffer.getNumSamples() };

    {
        const juce::SpinLock::ScopedTryLockType lock (swapLock);
        if (lock.isLocked() && hasPending)
        {
            // The old sample is released on the message thread.
            pending = pendingSameSound && engine.canUpgrade() ? engine.upgradeSample (std::move (pending))
                                                              : engine.setSample (std::move (pending));
            hasPending = false;
        }
    }

    double bpm = 0.0;           // 0: the host gave none (the engine then takes 120 for its LFOs, and a loop keeps its own)
    bool playing = false;
    double ppq = 0.0;
    if (auto* head = getPlayHead())
        if (const auto pos = head->getPosition())
        {
            if (const auto b = pos->getBpm())
                bpm = *b;
            playing = pos->getIsPlaying();
            if (const auto q = pos->getPpqPosition())
                ppq = *q;
            else if (const auto t = pos->getTimeInSeconds())
                ppq = *t * (bpm > 0.0 ? bpm : 120.0) / 60.0;
        }
    engine.setTransport (playing, ppq);
    arp.exactClock = engine.fixedGrid.load (std::memory_order_relaxed);       // A/B 08-12-2026 (off: as before)
    lastBpm.store (bpm);

    snapshot (audioParams);
    if (const float cents = tuningCents.load (std::memory_order_relaxed); cents != 0.0f)
        audioParams[(size_t) P::Fine] += cents;         // Afinación de Live: as Fino moved by hand
    applySectionBypass (audioParams, buffer.getNumSamples());
    // The keyboard as calibrated: its velocities and pressure brought to what Reanima plays (before anything reads them).
    {
        const bool neutral = calibrationMaps.neutral.load (std::memory_order_acquire);
        if (! neutral)
            calibratedMidi.clear();
        for (const auto meta : midi)
        {
            auto msg = meta.getMessage();
            if (msg.isNoteOn())
            {
                rawVelocity.store (msg.getVelocity(), std::memory_order_relaxed);
                rawNotes.fetch_add (1, std::memory_order_relaxed);
                if (! neutral)
                    msg = juce::MidiMessage::noteOn (msg.getChannel(), msg.getNoteNumber(),
                                                     calibrationMaps.velocity[(size_t) msg.getVelocity()].load (std::memory_order_relaxed));
            }
            else if (msg.isChannelPressure())
            {
                rawPressure.store (msg.getChannelPressureValue(), std::memory_order_relaxed);
                if (! neutral)
                    msg = juce::MidiMessage::channelPressureChange (msg.getChannel(),
                                                                    calibrationMaps.pressure[(size_t) msg.getChannelPressureValue()].load (std::memory_order_relaxed));
            }
            else if (msg.isAftertouch())
            {
                rawPressure.store (msg.getAfterTouchValue(), std::memory_order_relaxed);
                if (! neutral)
                    msg = juce::MidiMessage::aftertouchChange (msg.getChannel(), msg.getNoteNumber(),
                                                               calibrationMaps.pressure[(size_t) msg.getAfterTouchValue()].load (std::memory_order_relaxed));
            }
            if (! neutral)
                calibratedMidi.addEvent (msg, meta.samplePosition);
        }
        if (! neutral)
            midi.swapWith (calibratedMidi);
    }
    // REANIMA Link: Live's key, as controllers 102 to 105 (each sent as 127 and then its value, so that a value equal
    // to the last one still comes through the host). They never reach the engine.
    {
        bool any = false;
        for (const auto meta : midi)
            if (const auto msg = meta.getMessage(); msg.isController() && msg.getControllerNumber() >= 102 && msg.getControllerNumber() <= 105)
                any = true;
        if (any)
        {
            linkMidi.clear();
            for (const auto meta : midi)
            {
                const auto msg = meta.getMessage();
                const int cc = msg.isController() ? msg.getControllerNumber() : -1;
                if (cc < 102 || cc > 105)
                {
                    linkMidi.addEvent (msg, meta.samplePosition);
                    continue;
                }
                const int v = msg.getControllerValue();
                if (v == 127)
                    continue;
                (cc == 102 ? linkRoot : cc == 103 ? linkMode : cc == 104 ? linkLow : linkHigh).store (cc == 102 ? v % 12 : v & 63, std::memory_order_relaxed);
                linkCount.fetch_add (1, std::memory_order_release);
            }
            midi.swapWith (linkMidi);
        }
    }
    // CHD's keyboard panel: the keys clicked with the mouse, as if they came from the MIDI keyboard (at the block's start)
    if (const unsigned w = panelRingWrite.load (std::memory_order_acquire); w != panelRingRead)
    {
        panelMidi.clear();
        if (w - panelRingRead > panelRing.size())
            panelRingRead = w - (unsigned) panelRing.size();      // (no blocks for long: the oldest presses are gone)
        for (; panelRingRead != w; ++panelRingRead)
        {
            const int v = panelRing[panelRingRead % panelRing.size()].load (std::memory_order_relaxed);
            const int note = v & 127, velocity = (v >> 8) & 127;
            panelMidi.addEvent (velocity > 0 ? juce::MidiMessage::noteOn (1, note, (juce::uint8) velocity)
                                             : juce::MidiMessage::noteOff (1, note), 0);
        }
        panelMidi.addEvents (midi, 0, -1, 0);
        midi.swapWith (panelMidi);
    }
    tidyNotes (midi, buffer.getNumSamples(), wasPlaying && ! playing,
               audioParams[(size_t) P::ArpOn] > 0.5f || audioParams[(size_t) P::ChdOn] > 0.5f || arp.active() || chd.active());
    if (playing && ! wasPlaying)
        chd.transportStarted();
    wasPlaying = playing;
    std::array<float, Drone::curvePoints> curve;
    for (size_t i = 0; i < curve.size(); ++i)
        curve[i] = droneCurve[i].load (std::memory_order_relaxed);
    engine.setDroneCurve (curve.data());
    // the key from the notes played: each note-on (note and velocity in one int) into a ring the message thread empties
    for (const auto meta : midi)
    {
        const auto msg = meta.getMessage();
        if (msg.isNoteOn())
        {
            const unsigned w = noteRingWrite.load (std::memory_order_relaxed);
            noteRing[w % noteRing.size()].store (msg.getNoteNumber() | (msg.getVelocity() << 8), std::memory_order_relaxed);
            noteRingWrite.store (w + 1, std::memory_order_release);
        }
        // the keys down now (the chord played)
        if (msg.isNoteOn())
            keysDown[(size_t) (msg.getNoteNumber() / 64)].fetch_or (std::uint64_t (1) << (msg.getNoteNumber() % 64), std::memory_order_relaxed);
        else if (msg.isNoteOff())
            keysDown[(size_t) (msg.getNoteNumber() / 64)].fetch_and (~(std::uint64_t (1) << (msg.getNoteNumber() % 64)), std::memory_order_relaxed);
        else if (msg.isAllNotesOff() || msg.isAllSoundOff())
            for (auto& k : keysDown)
                k.store (0, std::memory_order_relaxed);
    }
    // CHD (07-12-2026): each key becomes a chord, before ARP · SEQ (which then plays the chord), or after it with Acordes
    // por paso (each step a chord). With Ajustar a la escala the keys are moved to the key before; the chord's own
    // notes (borrowed, or of a type forced) are never moved after.
    const int chdRoot = keyRootNow.load (std::memory_order_relaxed), chdScale = keyScaleNow.load (std::memory_order_relaxed);
    // the keyboard with CHD on: Do2..La#2 press its buttons, from Do3 the white keys are the degrees (before ARP · SEQ
    // too: with Acordes por paso the steps play the degrees)
    auto chdSet = chdSettings (audioParams);
    chdKeys.process (midi, chdKeysMidi, chdSet, audioParams[(size_t) P::ChdButtons] > 0.5f, chdRoot, chdScale);
    midi.swapWith (chdKeysMidi);
    chdSet = chdKeys.atStart();             // (and how its buttons change it within the block: changesNow)
    const bool arpOn = audioParams[(size_t) P::ArpOn] > 0.5f;
    // (27-12-2026: with ARP · SEQ just switched off it is already before; it stayed after for one block more, and the chord
    // held was struck twice)
    const bool perStep = audioParams[(size_t) P::ChdPerStep] > 0.5f && arpOn;
    const bool snapWanted = keySnapNow.load (std::memory_order_relaxed);
    // Ajustar al acorde: where the song is (stopped, no chord sounds)
    chordBeatsPerSample = (bpm > 0.0 ? bpm : 120.0) / (60.0 * std::max (1.0, getSampleRate()));
    chordBeat = ppq;
    chordBeatNow.store (playing ? ppq : -1.0e9, std::memory_order_relaxed);
    const bool chordWanted = playing && chordNet.load (std::memory_order_acquire) != nullptr;
    const auto keysHeldAsEvents = [this] (juce::MidiBuffer& into, bool on)
    {
        for (int ch = 0; ch < 16; ++ch)
            for (int n = 0; n < 128; ++n)
                if (const auto velocity = keyHeldVelocity[(size_t) ch][(size_t) n]; velocity > 0)
                    into.addEvent (on ? juce::MidiMessage::noteOn (ch + 1, n, velocity) : juce::MidiMessage::noteOff (ch + 1, n), 0);
    };
    chdTail.clear();
    const bool chdMoves = perStep != chdPerStepWas, chdMovedBefore = chdMoves && ! perStep;
    bool endsToTail = false;
    // With Ajustar a la escala, the keys CHD takes are moved to the key first. Each key remembers its note until it is let go,
    // wherever CHD is by then.
    const bool snapBefore = ! perStep && chdSet.on && snapWanted;
    if (chdMovedBefore)
    {
        // now before ARP · SEQ: the keys (which it played) go into CHD, and what follows lets go of them
        chdMove.clear();
        chdPre.clear();
        for (int ch = 0; ch < 16; ++ch)
            for (int n = 0; n < 128; ++n)
                if (const auto velocity = keyHeldVelocity[(size_t) ch][(size_t) n]; velocity > 0)
                {
                    const int to = snapBefore ? juce::jlimit (0, 127, StepSeq::snapToKey (n, chdRoot, chdScale)) : n;
                    if (to != n)
                    {
                        for (auto& key : chdSnap.to[(size_t) ch])
                            if (key == n)
                                key = (std::int8_t) to;
                        auto& count = chdSnap.count[(size_t) ch];
                        count[(size_t) to] = (std::uint8_t) (count[(size_t) to] + count[(size_t) n]);
                        count[(size_t) n] = 0;
                    }
                    chdMove.addEvent (juce::MidiMessage::noteOn (ch + 1, to, velocity), 0);
                    chdPre.addEvent (juce::MidiMessage::noteOff (ch + 1, n), 0);
                }
    }
    snapToKey (midi, chdInMidi, chdSnap, snapBefore);
    midi.swapWith (chdInMidi);
    if (chdMoves)
    {
        // CHD moved (before or after ARP · SEQ, mostly when ARP · SEQ is switched): its chord ends where it was, and
        // it starts anew in its new place with the keys still down
        chdInMidi.clear();
        chd.process (chdInMidi, chdTail, buffer.getNumSamples(), Chd::Settings(), chdRoot, chdScale);
        if (perStep)
        {
            // now after: ARP · SEQ lets go of the chord and takes the keys as they are played
            chdMove.clear();
            chdMove.addEvents (chdTail, 0, -1, 0);
            chd.heldAsEvents (chdMove);
            // The ends of what the engine has sounding go straight to it (27-12-2026: they went through CHD, which starts anew
            // and knows nothing of those notes: it dropped them, and they hung): the notes of ARP · SEQ, if it was on, or
            // those of the keys, below.
            chdTail.clear();
            if (arpWasOn)
                arp.soundingEnds (chdTail);
            else
                endsToTail = true;
        }
        chdMove.addEvents (midi, 0, -1, 0);
        midi.swapWith (chdMove);
        chd.reset();
        chdPerStepWas = perStep;
    }
    snapBypass = false;
    if (! perStep)
    {
        const bool was = chd.active();
        chd.process (midi, chdMidi, buffer.getNumSamples(), chdSet, chdRoot, chdScale, &chdKeys.changesNow());
        if (chdMovedBefore)
        {
            chdPre.addEvents (chdMidi, 0, -1, 0);
            chdMidi.swapWith (chdPre);
        }
        midi.swapWith (chdMidi);            // from here on, the chord's notes are the keys
        snapBypass = chdSet.on || was;
    }
    const bool snapNow = snapWanted && ! snapBypass;
    const bool chordNow = chordWanted && ! snapBypass;
    // ARP · SEQ: the keys pressed become the steps' notes, always in the key (off: the MIDI as it came, or with Ajustar
    // a la escala each note moved to the key's nearest)
    juce::MidiBuffer* engineMidi = &midi;
    // Acordes de Live (28-12-2026): the song's chord held for ARP · SEQ, while no key is down
    const auto playArp = [&] (juce::MidiBuffer& keys)
    {
        auto s = seqSettings (audioParams, true);
        const auto* net = arpNet.load (std::memory_order_acquire);
        const bool follow = net != nullptr && playing, was = songChords.playing();
        auto* from = &keys;
        if (! s.on)
            songChords.reset();
        else
        {
            songChords.process (keys, songMidi, buffer.getNumSamples(), follow, s.seq && ! s.chord, [&] (int at)
            {
                // (from the middle of the sample: the change is on the sample nearest to it, as a step of the same beat)
                const auto m = net->at (masterlink::Source::Chords, ppq + (at + 0.5) * chordBeatsPerSample);
                StepSeq::SongChords::Now n;
                n.busy = m.busy;
                if (m.hasNow && (m.now.mask & 0xFFF) != 0)
                {
                    n.mask = m.now.mask & 0xFFF;
                    n.root = m.now.root;
                }
                if (m.hasNext)
                    n.samples = m.until / chordBeatsPerSample;
                return n;
            });
            from = &songMidi;
            if (was || songChords.playing())
            {
                s.latch = false;                    // the song says when its chord ends
                s.outOfKey = true;
            }
        }
        arp.process (*from, arpMidi, buffer.getNumSamples(), s, arpPatternAudio, playing, ppq, bpm);
    };
    if (arpOn && ! arpWasOn)
    {
        // switched on with keys down: their notes (as they were played, with Ajustar a la escala) end, and the
        // arpeggiator takes them as its chord
        handOverMidi.clear();
        keysHeldAsEvents (handOverMidi, false);
        snapToKey (handOverMidi, snapMidi, engineSnap, snapNow, chordNow);
        songChords.reset();
        arpInMidi.clear();
        keysHeldAsEvents (arpInMidi, true);
        arpInMidi.addEvents (midi, 0, -1, 0);
        arpPattern.read (arpPatternAudio);
        playArp (arpInMidi);
        handOverMidi.clear();
        (endsToTail ? chdTail : handOverMidi).addEvents (snapMidi, 0, -1, 0);
        handOverMidi.addEvents (arpMidi, 0, -1, 0);
        engineMidi = &handOverMidi;
    }
    else if (! arpOn && arpWasOn)
    {
        // switched off: the arpeggiator's notes end, and the keys still down play as they came
        arpPattern.read (arpPatternAudio);
        arpInMidi.clear();
        playArp (arpInMidi);
        handOverMidi.clear();
        if (! chdMovedBefore)               // (CHD took them already, above)
            keysHeldAsEvents (handOverMidi, true);
        handOverMidi.addEvents (midi, 0, -1, 0);
        snapToKey (handOverMidi, snapMidi, engineSnap, snapNow, chordNow);
        handOverMidi.clear();
        handOverMidi.addEvents (arpMidi, 0, -1, 0);
        handOverMidi.addEvents (snapMidi, 0, -1, 0);
        engineMidi = &handOverMidi;
    }
    else if (arpOn || arp.active())
    {
        arpPattern.read (arpPatternAudio);
        playArp (midi);
        engineMidi = &arpMidi;
    }
    else
    {
        snapToKey (midi, snapMidi, engineSnap, snapNow, chordNow);
        engineMidi = &snapMidi;
    }
    arpWasOn = arpOn;
    if (perStep)
    {
        chd.process (*engineMidi, chdMidi, buffer.getNumSamples(), chdSet, chdRoot, chdScale, &chdKeys.changesNow());
        engineMidi = &chdMidi;
    }
    if (! chdTail.isEmpty())
    {
        chdTail.addEvents (*engineMidi, 0, -1, 0);
        engineMidi = &chdTail;
    }
    // the keys down after this block (for a later switch of ARP · SEQ)
    for (const auto meta : midi)
    {
        const auto msg = meta.getMessage();
        auto& row = keyHeldVelocity[(size_t) (juce::jlimit (1, 16, msg.getChannel()) - 1)];
        if (msg.isNoteOn())
            row[(size_t) msg.getNoteNumber()] = (juce::uint8) std::max (1, (int) msg.getVelocity());
        else if (msg.isNoteOff())
        {
            const auto n = (size_t) msg.getNoteNumber();
            if (row[n] == 0)                    // an end on a channel it was not pressed on ends it wherever it is
                for (auto& other : keyHeldVelocity)
                    other[n] = 0;
            row[n] = 0;
        }
        else if (msg.isAllNotesOff() || msg.isAllSoundOff())
            for (auto& other : keyHeldVelocity)
                other.fill (0);
    }
    // the sidechain (before the engine writes over the buffer), in mono, into a ring the message thread analyses
    bool sideGiven = false;
    if (getBusCount (true) > 0)
    {
        const auto side = getBusBuffer (buffer, true, 0);
        const int ch = side.getNumChannels(), n = side.getNumSamples();
        // and as it is, for the matrix's Sidechain source and Impronta (a block longer than the copy has room for
        // goes without: never an allocation here)
        if (ch > 0 && n <= sideCopy.getNumSamples() && sideCopy.getNumChannels() >= 2)
        {
            sideCopy.copyFrom (0, 0, side, 0, 0, n);
            sideCopy.copyFrom (1, 0, side, std::min (1, ch - 1), 0, n);
            // (a sample that is no number, or a wild one, from the plugin before: the source that follows it never came back.
            // MOT2-12, 27-12-2026)
            for (int c = 0; c < 2; ++c)
            {
                float* x = sideCopy.getWritePointer (c);
                for (int i = 0; i < n; ++i)
                    if (! (std::abs (x[i]) < 1.0e6f))
                        x[i] = 0.0f;
            }
            engine.setSidechain (sideCopy.getReadPointer (0), sideCopy.getReadPointer (1), n);
            sideGiven = true;
        }
        if (ch > 0)
        {
            int start1, size1, start2, size2;
            sideFifo.prepareToWrite (n, start1, size1, start2, size2);
            const auto copy = [&] (int to, int from, int count)
            {
                for (int i = 0; i < count; ++i)
                {
                    float v = 0.0f;
                    for (int c = 0; c < ch; ++c)
                        v += side.getSample (c, from + i);
                    sideRing[(size_t) (to + i)] = v;
                }
            };
            copy (start1, 0, size1);
            copy (start2, size1, size2);
            sideFifo.finishedWrite (size1 + size2);        // (a full ring: the rest of the block is dropped)
        }
    }
    if (! sideGiven)
        engine.setSidechain (nullptr, nullptr, 0);
    engine.nameRootOn.store (nameRootHint.load (std::memory_order_relaxed) > 0, std::memory_order_relaxed);
    if (audioParams[(size_t) P::StepFxOn] > 0.5f)
        stepFxShared.read (engine.stepFxPattern);
    engine.beginShotBlock (audioParams);         // Trozo ONE SHOT: the slice chosen, and the parameters as ONE SHOT's
    engine.cpuGuard = ! isNonRealtime() && (wrapperType != wrapperType_Undefined || cpuGuardInTests);
    engine.process (buffer, *engineMidi, audioParams, bpm);
    if (isNonRealtime() && engine.rubberWanted.load())
    {
        // An offline render (bounce, freeze, the DAW's export) runs faster than the background render: it
        // waits for it here (allowed offline), so that what is written is Rubber Band from its first blocks.
        serviceRubber();
        for (int k = 0; k < 2000 && rubberBusy.load(); ++k)
            juce::Thread::sleep (5);
        serviceRubber();
    }
    mixPreview (buffer);
    {
        float in = 0.0f;        // what enters MASTER, for the tests (the meter reads what leaves)
        for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
            in = std::max (in, buffer.getMagnitude (ch, 0, buffer.getNumSamples()));
        if (in > meterInPeak.load (std::memory_order_relaxed))
            meterInPeak.store (in, std::memory_order_relaxed);
    }
    masterStage.setSettings (MasterStage::settingsFrom (audioParams.data(), &engine.globalModNow));
    masterDirect.setSettings (MasterStage::settingsFrom (audioParams.data(), &engine.globalModNow));
    if (! skipMasterStageForTests)
        saturateOutput (buffer);
    // Nothing but numbers to the host (integral audit, 01-12-2026): a sample that is not one (NaN, infinite) can mute
    // or wreck the host's channel and everything after it. None has been found (the fuzz tests drive every control to
    // its ends), so this is a safeguard: it costs a comparison per sample, changes nothing in a normal block, and if it
    // ever happens the block is silenced and the engine and the output stage start clean (their state would carry it).
    if (injectNonFiniteForTests.exchange (false) && buffer.getNumSamples() > 0)
        buffer.setSample (0, 0, std::numeric_limits<float>::quiet_NaN());
    {
        bool finite = true;
        for (int ch = 0; ch < buffer.getNumChannels() && finite; ++ch)
        {
            const float* x = buffer.getReadPointer (ch);
            for (int i = 0; i < buffer.getNumSamples(); ++i)
                finite = finite && std::isfinite (x[i]);
        }
        if (! finite)
        {
            buffer.clear();
            engine.reset();
            masterStage.reset();
            masterDirect.reset();
            nonFiniteBlocks.fetch_add (1, std::memory_order_relaxed);
            diagnostics->badSamples.fetch_add (1, std::memory_order_relaxed);
        }
    }
    measureOutput (buffer);     // 17-12-2026: the meter reads what leaves (after MASTER), no longer what enters it
    if (buffer.getNumChannels() > 0)    // the tuner of SALIDA hears the same (21-12-2026)
        tunerCapture.push (buffer.getReadPointer (0), buffer.getNumChannels() > 1 ? buffer.getReadPointer (1) : nullptr,
                           buffer.getNumSamples());
    measureCorrelation (buffer);
    audioSamplesDone.fetch_add (buffer.getNumSamples(), std::memory_order_release);
}

// The correlation of what leaves the plugin (16-12-2026, the bar under STEREO WIDTH): the mean of L*L, R*R and L*R,
// each block's folded into a running mean of about 300 ms (three multiply-adds a sample, no allocation, no lock).
// The editor reads the three and works out L*R / sqrt (L*L * R*R) (correlationNow).
void ReanimaProcessor::measureCorrelation (const juce::AudioBuffer<float>& buffer) noexcept
{
    const int n = buffer.getNumSamples();
    if (n <= 0 || buffer.getNumChannels() < 2)
        return;
    const float* l = buffer.getReadPointer (0);
    const float* r = buffer.getReadPointer (1);
    double ll = 0.0, rr = 0.0, lr = 0.0;
    for (int i = 0; i < n; ++i)
    {
        ll += (double) l[i] * l[i];
        rr += (double) r[i] * r[i];
        lr += (double) l[i] * r[i];
    }
    const double keep = std::exp (-(double) n / (0.3 * std::max (1.0, getSampleRate())));
    corrMean[0] = keep * corrMean[0] + (1.0 - keep) * ll / n;
    corrMean[1] = keep * corrMean[1] + (1.0 - keep) * rr / n;
    corrMean[2] = keep * corrMean[2] + (1.0 - keep) * lr / n;
    for (int k = 0; k < 3; ++k)
    {
        if (std::abs (corrMean[(size_t) k]) < 1.0e-30)       // a long silence: zero, never tiny numbers that crawl
            corrMean[(size_t) k] = 0.0;
        corrShared[(size_t) k].store ((float) corrMean[(size_t) k], std::memory_order_relaxed);
    }
}

ReanimaProcessor::Correlation ReanimaProcessor::correlationNow() const noexcept
{
    const float ll = corrShared[0].load (std::memory_order_relaxed), rr = corrShared[1].load (std::memory_order_relaxed),
                lr = corrShared[2].load (std::memory_order_relaxed);
    Correlation c;
    c.levelDb = juce::Decibels::gainToDecibels (std::sqrt (0.5f * (ll + rr)), -120.0f);
    c.active = c.levelDb > -60.0f;                  // under -60 dBFS: silence, the bar goes out instead of reading 0
    // one side alone: 0, as correlation meters read it (the sides have nothing in common; summed to mono it does not
    // cancel, it is only one-sided)
    const float both = ll * rr;
    c.value = both > 1.0e-20f ? juce::jlimit (-1.0f, 1.0f, lr / std::sqrt (both)) : 0.0f;
    return c;
}

void ReanimaProcessor::serviceKey()
{
    // the notes played since the last tick, and the histogram fading (half in 30 s)
    const double now = juce::Time::getMillisecondCounterHiRes() * 0.001;
    if (keyClock > 0.0)
        midiHistogram.fade (now - keyClock);
    keyClock = now;
    const unsigned w = noteRingWrite.load (std::memory_order_acquire);
    if (w - noteRingRead > noteRing.size())
        noteRingRead = w - (unsigned) noteRing.size();          // fell behind: the newest only
    for (; noteRingRead != w; ++noteRingRead)
    {
        const int v = noteRing[noteRingRead % noteRing.size()].load (std::memory_order_relaxed);
        midiHistogram.noteOn (v & 0x7f, (float) ((v >> 8) & 0x7f) / 127.0f);
    }
    // ARP · SEQ: the key in use and the pattern, for the audio thread
    {
        // CHD's buttons pressed on the keyboard in Latch: written in the parameters (the chord already follows them)
        if (const unsigned seq = chdKeys.requestSeq.load (std::memory_order_acquire); seq != chdKeysApplied)
        {
            const int type = chdKeys.requestType.load(), mask = chdKeys.requestExtMask.load(), on = chdKeys.requestExtOn.load();
            const auto write = [this] (int index, float value)
            {
                if (auto* param = apvts.getParameter (P::defs()[(size_t) index].id))
                {
                    param->beginChangeGesture();
                    param->setValueNotifyingHost (param->convertTo0to1 (value));
                    param->endChangeGesture();
                }
            };
            if (type >= 0)
                write (P::ChdType, (float) type);
            if (const int latch = chdKeys.requestLatch.load(); latch >= 0)
                write (P::ChdButtons, (float) latch);
            const int exts[] = { P::Chd6, P::Chd7, P::ChdMaj7, P::Chd9, P::Chd11, P::Chd13 };
            for (int x = 0; x < 6; ++x)
                if ((mask >> x) & 1)
                    write (exts[x], (float) ((on >> x) & 1));
            chdKeysApplied = seq;
            chdKeys.ackSeq.store (seq, std::memory_order_release);
        }
        const auto k = keyInUse();
        keyRootNow.store (k.root);
        keyMinorNow.store (k.minor);
        keyScaleNow.store (k.scale);
        // the notes played adjusted: when asked, and not with a key that comes from those same notes
        {
            const auto* net = paramValue (P::ChordSnap) > 0.5f ? masterLink() : nullptr;
            chordNet.store (net != nullptr && net->alive() ? net : nullptr, std::memory_order_release);
            const auto* song = paramValue (P::ArpChords) > 0.5f ? masterLink() : nullptr;
            arpNet.store (song != nullptr && song->alive() ? song : nullptr, std::memory_order_release);
        }
        // Afinación de Live: the Set's La. The project keeps the last one heard: without the device it sounds the same.
        {
            const bool wanted = paramValue (P::LiveTuning) > 0.5f && keySync();
            const auto* net = wanted ? masterLink() : nullptr;
            if (net == nullptr || ! net->alive())
                tuningHeardFrom = -1.0;
            else if (tuningHeardFrom < 0.0)
                tuningHeardFrom = now;
            else if (now - tuningHeardFrom > 1.5)           // (it tells it every second: before the first, 440 is only what is assumed)
                if (const double a4 = net->info().a4; std::abs (a4 - (double) apvts.state.getProperty ("liveA4", 440.0)) > 0.005)
                    apvts.state.setProperty ("liveA4", a4, nullptr);
            const auto tuning = liveTuningNow();
            tuningCents.store (tuning.a4 > 0.0 ? (float) (1200.0 * std::log2 (tuning.a4 / 440.0)) : 0.0f, std::memory_order_relaxed);
        }
        keySnapNow.store (paramValue (P::KeySnap) > 0.5f && (k.fromLive || (int) paramValue (P::KeySource) != 2));
        const auto text = apvts.state.getProperty ("seqPattern").toString();
        if (text != arpPatternText)
        {
            arpPatternText = text;
            arpPattern.write (StepSeq::Pattern::fromString (text));
        }
        const auto fxText = apvts.state.getProperty ("stepFxPattern").toString();
        if (fxText != stepFxText)
        {
            stepFxText = fxText;
            stepFxShared.write (StepFx::Pattern::fromString (fxText));
        }
    }
    // the chord played or heard: a new one goes on the progression once it has held for two ticks (0.2 s; the
    // notes of a chord pressed one after another, an arpeggio, do not each count)
    {
        auto chord = midiChord();
        if (chord.root < 0)
        {
            const auto heard = externalChord();
            if (heard.confidence >= chordHeardSure)
                chord = heard;
        }
        if (chord.root >= 0 && chord == chordCandidate)
        {
            if (++chordTicks == 2 && (progression.empty() || progression.back() != chord))
            {
                progression.push_back (chord);
                if (progression.size() > 8)
                    progression.erase (progression.begin());
            }
        }
        else
        {
            chordCandidate = chord;
            chordTicks = chord.root >= 0 ? 1 : 0;
        }
    }
    // the sidechain's sound since the last tick
    {
        const double rate = sideRate.load();
        if (rate != sideStreamRate)
        {
            sideStreamRate = rate;
            sideStream.reset (rate);
        }
        if (keyClock > 0.0 && lastSideFade > 0.0)
            sideStream.fade (now - lastSideFade);
        lastSideFade = now;
        int start1, size1, start2, size2;
        const int ready = sideFifo.getNumReady();
        sideFifo.prepareToRead (ready, start1, size1, start2, size2);
        sideStream.push (sideRing.data() + start1, size1);
        sideStream.push (sideRing.data() + start2, size2);
        sideFifo.finishedRead (size1 + size2);
    }

    // the sample's key: its name at once, its sound on the analysis pool
    const auto data = uiSample;
    if (data.get() != keyEstimatedFor)
    {
        keyEstimatedFor = data.get();
        auto named = data != nullptr ? KeyDetect::fromName (sampleFile.getFileName().isNotEmpty() ? sampleFile.getFileName() : data->name) : KeyDetect::Estimate();
        if (named.root < 0 && data != nullptr)
            named = KeyDetect::fromName (data->name);
        {
            const juce::ScopedLock sl (keyLock);
            sampleKeyEstimate = named;
        }
        if (data != nullptr && named.root < 0)
        {
            const juce::WeakReference<ReanimaProcessor> self (this);
            loader.addJob ([self, data]
            {
                const auto heard = KeyDetect::fromAudio (data->audio, data->sampleRate);
                // The message only knows the sample, it does not keep it: holding the analysis (tens of MB) until the
                // message thread delivered it piled them up where that thread was busy or not running.
                const std::weak_ptr<const SampleData> which = data;
                juce::MessageManager::callAsync ([self, which, heard]
                {
                    if (auto* p = self.get())
                        if (const auto still = which.lock(); still != nullptr && p->uiSample == still)
                        {
                            const juce::ScopedLock sl (p->keyLock);
                            p->sampleKeyEstimate = heard;
                        }
                });
            });
        }
    }
}

KeyDetect::Estimate ReanimaProcessor::sampleKey() const
{
    const juce::ScopedLock sl (keyLock);
    return sampleKeyEstimate;
}

bool ReanimaProcessor::linkHeard()
{
    const double now = juce::Time::getMillisecondCounterHiRes() * 0.001;
    if (const unsigned c = linkCount.load (std::memory_order_acquire); c != linkCountSeen)
    {
        linkCountSeen = c;
        linkSeenAt = now;
    }
    if (now - linkSeenAt < 2.5)
        return true;
    const auto* net = masterLink();
    return net != nullptr && net->alive() && net->key().received;
}

ReanimaProcessor::LiveChord ReanimaProcessor::liveChord()
{
    LiveChord c;
    c.wanted = paramValue (P::ChordSnap) > 0.5f
            || (paramValue (P::ArpChords) > 0.5f && paramValue (P::ArpOn) > 0.5f && paramValue (P::SecChdSeq) > 0.5f);
    const auto* net = c.wanted ? masterLink() : nullptr;
    c.linked = net != nullptr && net->alive();
    if (! c.linked)
        return c;
    c.track = ! net->info().chordTrack.empty();
    const double beat = chordBeatNow.load (std::memory_order_relaxed);
    c.playing = beat > -1.0e8;
    if (c.playing)
        if (const auto m = net->at (masterlink::Source::Chords, beat); m.hasNow && (m.now.mask & 0xFFF) != 0)
        {
            c.sounding = true;
            c.name = juce::String::fromUTF8 (m.now.name);
        }
    return c;
}

ReanimaProcessor::LiveTuningNow ReanimaProcessor::liveTuningNow() const
{
    LiveTuningNow t;
    if (paramValue (P::LiveTuning) < 0.5f || ! keySync())
        return t;
    t.a4 = (double) apvts.state.getProperty ("liveA4", 440.0);
    // two semitones each way, from 392 to 494 Hz; 0 is one the device cannot work out
    t.usable = std::isfinite (t.a4) && t.a4 >= 391.9 && t.a4 <= 493.9;
    if (! t.usable)
        t.a4 = 440.0;
    return t;
}

masterlink::Receiver* ReanimaProcessor::masterLink()
{
    return keySync() ? liveLink() : nullptr;
}

masterlink::Receiver* ReanimaProcessor::liveLink()
{
    if (! masterLinkOn)
        return nullptr;
    if (masterLinkReceiver == nullptr)
        masterLinkReceiver = masterlink::Receiver::shared();
    return masterLinkReceiver.get();
}

ReanimaProcessor::PanelKeys ReanimaProcessor::panelKeys() const noexcept
{
    PanelKeys k;
    for (size_t i = 0; i < 2; ++i)
    {
        k.in[i] = keysDown[i].load (std::memory_order_relaxed);
        k.chord[i] = chd.shown[i].load (std::memory_order_relaxed);
        k.playing[i] = engine.keysPlaying[i].load (std::memory_order_relaxed);
        k.held[i] = engine.keysHeld[i].load (std::memory_order_relaxed);
    }
    k.buttons = chdKeys.shown.load (std::memory_order_relaxed);
    return k;
}

void ReanimaProcessor::playFromPanel (int note, int velocity) noexcept
{
    if (note < 0 || note > 127)
        return;
    const unsigned w = panelRingWrite.load (std::memory_order_relaxed);
    panelRing[w % panelRing.size()].store (note | (juce::jlimit (0, 127, velocity) << 8), std::memory_order_relaxed);
    panelRingWrite.store (w + 1, std::memory_order_release);
}

KeyDetect::Chord ReanimaProcessor::chdChord() const
{
    return KeyDetect::chordFromNotes (chdNotes());
}

std::vector<int> ReanimaProcessor::chdNotes() const
{
    std::vector<int> notes;
    for (int n = 0; n < 128; ++n)
        if ((chd.shown[(size_t) (n / 64)].load (std::memory_order_relaxed) >> (n % 64)) & 1u)
            notes.push_back (n);
    return notes;
}

Chd::Settings ReanimaProcessor::chdSettings (const ParamSnapshot& p) noexcept
{
    const auto on = [&p] (int i) { return p[(size_t) i] > 0.5f; };
    Chd::Settings s;
    s.on = on (P::ChdOn);
    s.mode = (int) p[(size_t) P::ChdMode];
    s.type = (int) p[(size_t) P::ChdType];
    s.ext6 = on (P::Chd6);
    s.ext7 = on (P::Chd7);
    s.extMaj7 = on (P::ChdMaj7);
    s.ext9 = on (P::Chd9);
    s.ext11 = on (P::Chd11);
    s.ext13 = on (P::Chd13);
    s.voicing = juce::roundToInt (p[(size_t) P::ChdVoicing]);
    s.octave = juce::roundToInt (p[(size_t) P::ChdOctave]);
    s.lead = on (P::ChdLead);
    s.bass = (int) p[(size_t) P::ChdBass];
    s.bassOctaves = (int) p[(size_t) P::ChdBassOct] + 1;
    s.strumMs = p[(size_t) P::ChdStrum];
    s.strumDown = (int) p[(size_t) P::ChdStrumDir] == 1;
    s.humanize = p[(size_t) P::ChdHumanize] / 100.0f;
    return s;
}

ReanimaProcessor::KeyInUse ReanimaProcessor::keyInUse()
{
    KeyInUse k;
    // SYNC DAW: Live's key when REANIMA Link is heard and Live's Scale Mode is on; else the key of Tonalidad de (and
    // the panel says why: never a key made up)
    if (keySync())
    {
        const bool heard = linkHeard();
        int root = linkRoot.load(), mode = linkMode.load(), low = linkLow.load(), high = linkHigh.load();
        // nothing by the own track's controllers: MASTER LINK's, from any track
        if (heard && juce::Time::getMillisecondCounterHiRes() * 0.001 - linkSeenAt >= 2.5)
            if (const auto* net = masterLink())
            {
                const auto key = net->key();
                root = key.root % 12;
                mode = key.scaleMode ? 1 : 0;
                low = key.mask & 63;
                high = (key.mask >> 6) & 63;
            }
        if (heard && mode == 1 && root >= 0 && low >= 0 && high >= 0)
        {
            k.root = root;
            k.scale = StepSeq::scaleForMask (low | (high << 6));
            k.minor = k.scale == StepSeq::ScaleMinor;
            k.fromLive = true;
            return k;
        }
        k.liveWaiting = ! heard;
        k.liveScaleOff = heard && mode == 0;
    }
    const int source = (int) paramValue (P::KeySource);
    if (source == 0)
    {
        k.root = (int) paramValue (P::KeyRoot);
        k.scale = (int) paramValue (P::KeyScale);
        k.minor = k.scale == StepSeq::ScaleMinor;
        return k;
    }
    k.estimate = source == 1 ? sampleKey() : source == 2 ? midiKey() : externalKey();
    // From the sample: what its name says applies; what its sound says is a suggestion only (measured: the key or
    // its relative some 3 times in 4 at best), applied with Fijar. From the notes played and from the sidechain
    // (measured: 9 times in 10 when it is sure, on 20 to 40 s of material in one key): when sure enough.
    const bool sure = k.estimate.root >= 0 && (source == 1 ? k.estimate.fromName : k.estimate.confidence >= keySure);
    if (sure)
    {
        lastSureRoot = k.estimate.root;
        lastSureMinor = k.estimate.minor;
    }
    else
        k.doubtful = true;
    k.root = lastSureRoot;
    k.minor = lastSureMinor;
    k.scale = k.minor ? StepSeq::ScaleMinor : StepSeq::ScaleMajor;
    return k;
}

KeyDetect::Chord ReanimaProcessor::midiChord() const
{
    std::vector<int> notes;
    for (int n = 0; n < 128; ++n)
        if ((keysDown[(size_t) (n / 64)].load (std::memory_order_relaxed) >> (n % 64)) & 1u)
            notes.push_back (n);
    return KeyDetect::chordFromNotes (notes);
}

StepSeq::Settings ReanimaProcessor::seqSettings (const ParamSnapshot& p, bool modulated) const noexcept
{
    StepSeq::Settings s;
    s.on = p[(size_t) P::ArpOn] > 0.5f;
    s.seq = p[(size_t) P::ArpMode] > 0.5f;
    // CHD before ARP · SEQ (not after it, with Acordes por paso): Seq plays its whole chord on each step
    s.chord = p[(size_t) P::ChdOn] > 0.5f && p[(size_t) P::ChdPerStep] < 0.5f;
    s.style = (int) p[(size_t) P::ArpStyle];
    s.direction = (int) p[(size_t) P::SeqDir];
    s.stepBeats = StepSeq::rateBeats ((int) p[(size_t) P::ArpRate]);
    s.octaves = juce::roundToInt (p[(size_t) P::ArpOctaves]);
    // the matrix (13-12-2026): the last block's modulation of the three. Only for the audio thread (27-12-2026): the clip
    // dragged and what the dice measure are the knobs as set, not wherever an LFO was at that moment.
    const auto with = [&] (int param, int dest)
    {
        return modulated ? SynthEngine::modulated (param, p[(size_t) param], engine.globalModNow[(size_t) dest]) : p[(size_t) param];
    };
    s.swing = juce::jlimit (0.0f, 100.0f, with (P::ArpSwing, P::DstArpSwing)) / 100.0f;
    s.gate = juce::jlimit (10.0f, 200.0f, with (P::ArpGate, P::DstArpGate)) / 100.0f;
    s.density = juce::jlimit (-100.0f, 100.0f, with (P::ArpDensity, P::DstArpDensity)) / 100.0f;
    s.latch = p[(size_t) P::ArpLatch] > 0.5f;
    s.sync = p[(size_t) P::ArpSync] < 0.5f;
    s.freeBpm = p[(size_t) P::ArpBpm];
    s.keyRoot = keyRootNow.load (std::memory_order_relaxed);
    s.keyScale = keyScaleNow.load (std::memory_order_relaxed);
    return s;
}

// The notes of a clip, as the host gives them (23-12-2026, the user: a clip of chords sounded wrong now and then, and right
// after stopping and starting it):
//  - A note that two chords in a row share ends and starts again at the same moment, and each host rounds both on its own:
//    the end of the old one may come with the start of the new one or a few samples after it. Taken as it came, it ended
//    both, and the chord lost the notes it shared with the one before. An end within 5 ms of the same note struck again
//    is the old one's, and goes before the start.
//  - With ARP · SEQ or CHD, the ends of the other notes too (1 ms): the chord is the new one, not both.
//  - The notes kept through a restart of the plug-in with the DAW playing (prepareToPlay): their end may have been lost, so
//    they end with the next note, or when the DAW stops. A key held by hand, alone, goes on.
// Nothing else moves, no pedal is crossed, and a block with nothing to put right is left as it is.
void ReanimaProcessor::tidyNotes (juce::MidiBuffer& midi, int numSamples, bool stopped, bool chordsMatter) noexcept
{
    const juce::int64 blockAt = hostClock;
    hostClock += numSamples;
    if (midi.isEmpty() && ! (stopped && keysKept))
        return;
    hostEvents.clear();
    for (const auto meta : midi)
    {
        if (hostEvents.size() == hostEvents.capacity())
            return;                         // thousands of events in one block: as they came
        hostEvents.push_back ({ meta.data, meta.numBytes, meta.samplePosition, false });
    }
    enum Kind { Start, End, Pedal, Clear, Other };
    const auto kindOf = [] (const HostEvent& e)
    {
        const int status = e.data[0] & 0xf0;
        if (e.bytes < 3 || status == 0xf0) return (int) Other;
        if (status == 0x90) return (int) (e.data[2] > 0 ? Start : End);
        if (status == 0x80) return (int) End;
        if (status == 0xb0) return (int) (e.data[1] == 64 || e.data[1] == 66 ? Pedal : e.data[1] == 120 || e.data[1] == 123 ? Clear : Other);
        return (int) Other;
    };
    const auto keyOf = [this] (const HostEvent& e) -> HostKey& { return hostKeys[(size_t) (e.data[0] & 0x0f)][(size_t) (e.data[1] & 0x7f)]; };
    const double rate = std::max (1.0, preparedRate);
    const int sameNote = (int) (0.005 * rate), otherNote = (int) (0.001 * rate);
    orderedMidi.clear();
    bool changed = false;
    const auto endKept = [&] (int at)
    {
        for (int ch = 0; ch < 16; ++ch)
            for (int n = 0; n < 128; ++n)
                if (auto& key = hostKeys[(size_t) ch][(size_t) n]; key.kept)
                {
                    orderedMidi.addEvent (juce::MidiMessage::noteOff (ch + 1, n), at);
                    key = {};
                    changed = true;
                }
        keysKept = false;
    };
    if (stopped && keysKept)
        endKept (0);
    for (size_t k = 0; k < hostEvents.size(); ++k)
    {
        const auto e = hostEvents[k];
        if (e.gone)
            continue;
        const int kind = kindOf (e);
        if (kind == Start)
        {
            if (keysKept)
                endKept (e.at);
            for (size_t j = k + 1; j < hostEvents.size() && hostEvents[j].at <= e.at + sameNote; ++j)
            {
                auto& late = hostEvents[j];
                const int what = kindOf (late);
                if (what == Pedal || what == Clear)
                    break;
                if (what != End || late.gone || keyOf (late).down == 0)
                    continue;
                const bool same = (late.data[0] & 0x0f) == (e.data[0] & 0x0f) && late.data[1] == e.data[1];
                if (! same && ! (chordsMatter && late.at <= e.at + otherNote))
                    continue;
                orderedMidi.addEvent (late.data, late.bytes, e.at);
                keyOf (late) = {};
                late.gone = changed = true;
            }
            auto& key = keyOf (e);
            key.down = (std::uint8_t) std::min (100, key.down + 1);
            key.velocity = e.data[2];
            key.at = blockAt + e.at;
            orderedMidi.addEvent (e.data, e.bytes, e.at);
        }
        else if (kind == End)
        {
            auto& key = keyOf (e);
            orderedMidi.addEvent (e.data, e.bytes, e.at);
            // struck again at the end of the block before, and this is the old one's end: the new one starts here
            if (key.down > 1 && blockAt + e.at - key.at <= sameNote && key.at < blockAt)
            {
                orderedMidi.addEvent (juce::MidiMessage::noteOn ((e.data[0] & 0x0f) + 1, e.data[1], (juce::uint8) key.velocity), e.at);
                key.down = 1;
                changed = true;
            }
            else
                key = {};
        }
        else
        {
            if (kind == Clear)
                hostKeys[(size_t) (e.data[0] & 0x0f)].fill ({});
            orderedMidi.addEvent (e.data, e.bytes, e.at);
        }
    }
    if (changed)
        midi.swapWith (orderedMidi);
}

void ReanimaProcessor::snapToKey (const juce::MidiBuffer& in, juce::MidiBuffer& out, SnapState& state, bool on, bool chords) noexcept
{
    out.clear();
    const auto* net = chords ? chordNet.load (std::memory_order_acquire) : nullptr;
    const int root = keyRootNow.load (std::memory_order_relaxed), scale = keyScaleNow.load (std::memory_order_relaxed);
    for (const auto meta : in)
    {
        const auto msg = meta.getMessage();
        const int ch = juce::jlimit (1, 16, msg.getChannel()) - 1;
        auto& to = state.to[(size_t) ch];
        auto& count = state.count[(size_t) ch];
        if (msg.isNoteOn())
        {
            const auto note = (size_t) msg.getNoteNumber();
            int chord = 0;
            if (net != nullptr)
            {
                // the chord at this very note, looking 40 ms ahead: a chord change is usually played a little early
                const double ahead = 0.04 * getSampleRate();
                const auto m = net->at (masterlink::Source::Chords, chordBeat + (meta.samplePosition + ahead) * chordBeatsPerSample);
                if (! m.busy)
                {
                    chordMask = m.hasNow ? m.now.mask & 0xFFF : 0;
                    chordRoot = m.hasNow ? m.now.root : -1;
                }
                chord = chordMask;
            }
            if (! on && chord == 0)
            {
                // off: as it came, and noted all the same (AUD-16, 27-12-2026: a key moved to this note later would end it)
                if (to[note] != (std::int8_t) note)
                {
                    if (const int before = to[note]; before >= 0 && count[(size_t) before] > 0 && --count[(size_t) before] == 0)
                        out.addEvent (juce::MidiMessage::noteOff (ch + 1, before), meta.samplePosition);
                    to[note] = (std::int8_t) note;
                    ++count[note];
                }
                out.addEvent (msg, meta.samplePosition);
                continue;
            }
            if (to[note] >= 0)
                continue;                   // the key is already down (a repeated note-on): as it is
            int moved = chord != 0 ? StepSeq::snapToChord ((int) note, chord, chordRoot) : StepSeq::snapToKey ((int) note, root, scale);
            if (moved < 0 || moved > 127)
                moved = chord != 0 ? moved + (moved < 0 ? 12 : -12) : juce::jlimit (0, 127, moved);
            to[note] = (std::int8_t) moved;
            if (count[(size_t) moved]++ > 0)
                continue;                   // the note already sounds, from another key
            out.addEvent (juce::MidiMessage::noteOn (ch + 1, moved, msg.getVelocity()), meta.samplePosition);
        }
        else if (msg.isNoteOff())
        {
            const auto note = (size_t) msg.getNoteNumber();
            const int moved = to[note];
            if (moved < 0)
            {
                out.addEvent (msg, meta.samplePosition);
                continue;
            }
            to[note] = -1;
            if (count[(size_t) moved] > 0 && --count[(size_t) moved] > 0)
                continue;                   // another key still holds it
            if (moved == (int) note)
                out.addEvent (msg, meta.samplePosition);
            else
                out.addEvent (juce::MidiMessage::noteOff (ch + 1, moved, msg.getVelocity()), meta.samplePosition);
        }
        else
        {
            if (msg.isAllNotesOff() || msg.isAllSoundOff())
            {
                to.fill (-1);
                count.fill (0);
            }
            out.addEvent (msg, meta.samplePosition);
        }
    }
}

void ReanimaProcessor::setStepFxPattern (const StepFx::Pattern& p)
{
    if (p == StepFx::Pattern())
        apvts.state.removeProperty ("stepFxPattern", nullptr);
    else
        apvts.state.setProperty ("stepFxPattern", p.toString(), nullptr);
    stepFxText = apvts.state.getProperty ("stepFxPattern").toString();
    stepFxShared.write (p);
    noteUserChange();
}

void ReanimaProcessor::setSeqPattern (const StepSeq::Pattern& p)
{
    if (p == StepSeq::Pattern())
        apvts.state.removeProperty ("seqPattern", nullptr);
    else
        apvts.state.setProperty ("seqPattern", p.toString(), nullptr);
    arpPatternText = apvts.state.getProperty ("seqPattern").toString();
    arpPattern.write (p);
    noteUserChange();
}

void ReanimaProcessor::applyStepFxPreset (int index)
{
    const auto& list = PatternPresets::stepFx();
    if (index < 0 || index >= (int) list.size())
        return;
    setStepFxPattern (list[(size_t) index].pattern);
    setParam (P::StepFxOn, 1.0f);
}

void ReanimaProcessor::applyArpPreset (int index)
{
    const auto& list = PatternPresets::arp();
    if (index < 0 || index >= (int) list.size())
        return;
    const auto& a = list[(size_t) index];
    setParam (P::ArpMode, (float) a.mode);
    setParam (P::ArpStyle, (float) a.style);
    setParam (P::SeqDir, (float) a.direction);
    setParam (P::ArpRate, (float) a.rate);
    setParam (P::ArpOctaves, (float) a.octaves);
    setParam (P::ArpSwing, a.swing);
    setParam (P::ArpGate, a.gate);
    setSeqPattern (a.pattern);
    setParam (P::ArpOn, 1.0f);
}

int ReanimaProcessor::currentStepFxPreset() const
{
    const auto pattern = stepFxPattern();
    const auto& list = PatternPresets::stepFx();
    for (size_t k = 0; k < list.size(); ++k)
        if (list[k].pattern == pattern)
            return (int) k;
    return -1;
}

int ReanimaProcessor::currentArpPreset() const
{
    const auto pattern = seqPattern();
    const auto& list = PatternPresets::arp();
    const auto near = [] (float a, float b) { return std::abs (a - b) < 0.01f; };
    for (size_t k = 0; k < list.size(); ++k)
    {
        const auto& a = list[k];
        // what Modo leaves aside does not tell two presets apart (Estilo and Octavas in Seq, Dirección in Arp)
        const bool seq = a.mode == 1;
        if (a.pattern == pattern && near (paramValue (P::ArpMode), (float) a.mode) && near (paramValue (P::ArpRate), (float) a.rate)
            && near (paramValue (P::ArpSwing), a.swing) && near (paramValue (P::ArpGate), a.gate)
            && (seq ? near (paramValue (P::SeqDir), (float) a.direction)
                    : near (paramValue (P::ArpStyle), (float) a.style) && near (paramValue (P::ArpOctaves), (float) a.octaves)))
            return (int) k;
    }
    return -1;
}

juce::File ReanimaProcessor::patternFolder()
{
    return juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("Blackpanda").getChildFile ("Reanima").getChildFile ("Patrones");
}

// The pattern as a MIDI clip: the step engine run offline as the DAW would play it from bar 1 (its tempo, or
// 120), with the chord last held (Arp; none yet: Do mayor from Do3) or the key last pressed (Seq; none: Do3).
// Probabilidad and the random orders come out as one take (a fixed seed: the same clip each time).
juce::File ReanimaProcessor::writeSeqMidi (int bars) const
{
    const auto pattern = seqPattern();
    ParamSnapshot p;
    snapshot (p);
    auto s = seqSettings (p, false);
    s.on = true;
    s.sync = true;
    s.outOfKey = p[(size_t) P::ArpChords] > 0.5f && keySync();
    const double bpm = lastBpm.load() > 0.0 ? lastBpm.load() : 120.0;
    if (bars <= 0)
    {
        // until the lanes meet again (their lengths' least common multiple), whole bars, 1 to 8
        juce::int64 steps = 1;
        for (const int len : pattern.length)
            steps = std::lcm (steps, (juce::int64) juce::jlimit (1, StepSeq::maxSteps, len));
        bars = juce::jlimit (1, 8, (int) std::ceil (steps * s.stepBeats / 4.0 - 1.0e-9));
    }
    const double rate = 48000.0;
    const int block = 480;
    StepSeq::Player player;
    player.prepare (rate);
    player.setSeed (2026);
    juce::MidiBuffer keys, out;
    auto chord = arp.lastChord();
    if (chord.count == 0)
    {
        chord.count = s.seq && ! s.chord ? 1 : 3;
        chord.note = { 60, 64, 67 };
        chord.velocity = { 100, 100, 100 };
    }
    if (s.seq && ! s.chord)             // (with CHD in front each step plays its whole chord, and so does the clip: SEQ-15)
    {
        // the key pressed last: the chord's last note as held
        chord.note[0] = chord.note[(size_t) chord.count - 1];
        chord.count = 1;
    }
    for (int i = 0; i < chord.count; ++i)
        keys.addEvent (juce::MidiMessage::noteOn (1, chord.note[(size_t) i], (juce::uint8) juce::jlimit (1, 127, chord.velocity[(size_t) i])), 0);
    constexpr int ppqTicks = 960;
    juce::MidiMessageSequence track;
    track.addEvent (juce::MidiMessage::tempoMetaEvent ((int) std::round (60000000.0 / bpm)), 0.0);
    track.addEvent (juce::MidiMessage::timeSignatureMetaEvent (4, 4), 0.0);
    const double beats = bars * 4.0;
    const double samplesPerBeat = rate * 60.0 / bpm;
    const auto total = (juce::int64) std::ceil (beats * samplesPerBeat);
    for (juce::int64 at = 0; at < total + block * 4; at += block)
    {
        const double ppq = at / samplesPerBeat;
        // past the clip's end: the keys let go, the last notes end
        juce::MidiBuffer in;
        if (at == 0)
            in = keys;
        else if (at >= total && at < total + block)
            for (int i = 0; i < chord.count; ++i)
                in.addEvent (juce::MidiMessage::noteOff (1, chord.note[(size_t) i]), 0);
        player.process (in, out, block, s, pattern, at < total, ppq, bpm);
        for (const auto meta : out)
        {
            const auto msg = meta.getMessage();
            if (! msg.isNoteOnOrOff())
                continue;
            const double tick = std::min (beats * ppqTicks, std::round ((at + meta.samplePosition) / samplesPerBeat * ppqTicks));
            if (msg.isNoteOn() && tick >= beats * ppqTicks)
                continue;
            // 27-12-2026: its time is the tick alone. The message brings its place in the block as its own time, and addEvent adds
            // the two: the notes fell late, by up to half a step.
            track.addEvent (msg.withTimeStamp (tick));
        }
    }
    track.sort();
    track.updateMatchedPairs();
    // A note left without its end (cut by the clip's end) ends there. Which ones they are is known before anything is added
    // (27-12-2026: adding while looking, a note that began after the end added for it was found again and again: the host hung).
    std::vector<int> open;
    for (int i = 0; i < track.getNumEvents(); ++i)
        if (const auto* e = track.getEventPointer (i); e->message.isNoteOn() && e->noteOffObject == nullptr)
            open.push_back (e->message.getNoteNumber());
    for (const int note : open)
        track.addEvent (juce::MidiMessage::noteOff (1, note), beats * ppqTicks);
    track.addEvent (juce::MidiMessage::endOfTrack(), beats * ppqTicks);
    track.sort();
    track.updateMatchedPairs();
    juce::MidiFile file;
    file.setTicksPerQuarterNote (ppqTicks);
    file.addTrack (track);
    const auto folder = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("Reanima MIDI");
    folder.createDirectory();
    const auto outFile = folder.getChildFile (juce::String (s.seq ? "Reanima secuencia " : "Reanima arpegio ") + juce::String (bars) + " comp.mid");
    outFile.deleteFile();
    juce::FileOutputStream stream (outFile);
    if (! stream.openedOk() || ! file.writeTo (stream, 1))
        return {};
    return outFile;
}

void ReanimaProcessor::fixKey (const KeyDetect::Estimate& e)
{
    if (e.root < 0)
        return;
    setParam (P::KeyRoot, (float) e.root);
    setParam (P::KeyScale, e.minor ? 1.0f : 0.0f);
    setParam (P::KeySource, 0.0f);
}

bool ReanimaProcessor::previewFile (const juce::File& file)
{
    delete previewTrash.exchange (nullptr, std::memory_order_acq_rel);     // the clip the audio thread let go of
    // (whether it is there is asked by the one that reads it, not here: a network drive may take long to say, EXP-06)
    const int id = ++previewRequest;
    previewStop.store (true, std::memory_order_release);        // what plays fades out at once; the new one follows
    ++previewDecoding;
    previewPool.addJob ([this, file, id]
    {
        const juce::ScopeGuard done { [this] { --previewDecoding; } };
        const auto stale = [this, id] { return id != previewRequest.load(); };
        if (! stale())
        {
            juce::AudioFormatManager formats;
            formats.registerBasicFormats();
            std::unique_ptr<juce::AudioFormatReader> reader (SampleAnalysis::openReader (formats, file));
            if (reader != nullptr && reader->sampleRate > 0.0 && ! stale())
            {
                auto clip = std::make_unique<PreviewClip>();
                const int length = (int) std::min<juce::int64> (reader->lengthInSamples, (juce::int64) (15.0 * reader->sampleRate));
                clip->audio.setSize (2, std::max (1, length));
                clip->audio.clear();
                reader->read (&clip->audio, 0, length, 0, true, reader->numChannels > 1);
                if (reader->numChannels == 1)
                    clip->audio.copyFrom (1, 0, clip->audio, 0, 0, length);
                SampleAnalysis::onlyNumbers (clip->audio);
                clip->rate = reader->sampleRate;
                if (! stale())          // a row chosen after this one, or a stop: this one is not heard
                {
                    delete previewTrash.exchange (nullptr, std::memory_order_acq_rel);
                    previewStop.store (false, std::memory_order_release);
                    delete previewMail.exchange (clip.release(), std::memory_order_acq_rel);   // one the audio thread never took
                }
            }
        }
    });
    return true;
}

void ReanimaProcessor::mixPreview (juce::AudioBuffer<float>& buffer) noexcept
{
    // A new clip is taken only when the one playing can be handed back (the message thread empties the trash before
    // each new clip): with the trash still full, putting the old one there lost the clip already in it (never freed).
    // Until then the new one waits in its mail for a block.
    PreviewClip* fresh = nullptr;
    // One that sounds goes out first, in its 5 ms, and the new one follows in the next block (EXP-14, 27-12-2026: read before the
    // next block, it cut the other at once).
    const bool waiting = previewMail.load (std::memory_order_acquire) != nullptr;
    const bool sounding = previewPlaying != nullptr && previewGain > 0.0f && (int) previewPos + 1 < previewPlaying->audio.getNumSamples();
    if (waiting && ! sounding
        && (previewPlaying == nullptr || previewTrash.load (std::memory_order_acquire) == nullptr))
        fresh = previewMail.exchange (nullptr, std::memory_order_acq_rel);
    if (fresh != nullptr)
    {
        if (previewPlaying != nullptr)
            previewTrash.store (previewPlaying, std::memory_order_release);     // handed back: freed on the message thread
        previewPlaying = fresh;
        previewPos = 0.0;
        previewGain = 1.0f;
        previewVolumeNow = previewVolume.load (std::memory_order_relaxed);     // a new file starts at the bar's volume
    }
    if (previewPlaying == nullptr || buffer.getNumChannels() < 2)
    {
        previewOn.store (false, std::memory_order_release);
        return;
    }
    const auto& a = previewPlaying->audio;
    const int length = a.getNumSamples();
    const double step = previewPlaying->rate / std::max (1.0, getSampleRate());
    const float fade = 1.0f / (float) std::max (1.0, 0.005 * getSampleRate());
    const bool stopping = (waiting && fresh == nullptr) || previewStop.load (std::memory_order_acquire);       // (not the one just taken)
    const float volume = previewVolume.load (std::memory_order_relaxed);
    float* L = buffer.getWritePointer (0);
    float* R = buffer.getWritePointer (1);
    const float* l = a.getReadPointer (0);
    const float* r = a.getReadPointer (1);
    for (int i = 0; i < buffer.getNumSamples() && previewGain > 0.0f; ++i)
    {
        const int k = (int) previewPos;
        if (k + 1 >= length)
        {
            previewGain = 0.0f;
            break;
        }
        if (stopping || k + (int) (0.005 * previewPlaying->rate) >= length)
            previewGain = std::max (0.0f, previewGain - fade);
        previewVolumeNow += 0.002f * (volume - previewVolumeNow);              // ~10 ms glide
        const float smooth = previewGain * previewGain * (3.0f - 2.0f * previewGain);     // (no corner where it ends)
        const float f = (float) (previewPos - k), g = previewVolumeNow * smooth;          // the bar's volume (-6 dB by default)
        L[i] += g * (l[k] + f * (l[k + 1] - l[k]));
        R[i] += g * (r[k] + f * (r[k + 1] - r[k]));
        previewPos += step;
    }
    previewOn.store (previewGain > 0.0f, std::memory_order_release);
}

MasterStage::Settings MasterStage::settingsFrom (const float* p, const std::array<float, P::NumDests>* modulation) noexcept
{
    Settings s;
    s.valveOn = p[P::MstValveOn] > 0.5f;
    // Amount and Character with the matrix's modulation (13-12-2026); the stage glides to them
    const float amount = modulation != nullptr ? SynthEngine::modulated (P::MstAmount, p[P::MstAmount], (*modulation)[P::DstMstAmount]) : p[P::MstAmount];
    const float character = modulation != nullptr ? SynthEngine::modulated (P::MstCharacter, p[P::MstCharacter], (*modulation)[P::DstMstCharacter]) : p[P::MstCharacter];
    s.amount = amount * 0.01f;
    s.character = character * 0.01f;
    s.intense = p[P::MstCircuit] > 0.5f && p[P::MstCircuit] < 1.5f;
    s.dense = p[P::MstCircuit] > 1.5f;
    s.colour = juce::jlimit (0, 2, (int) std::lround (p[P::MstColour]));
    s.outputDb = p[P::MstOutput];
    s.limiterOn = P::limiterModeOf (p[P::MstLimiter]) != P::LimiterOff;     // Directo too: its own short limiter
    s.ceilingDb = p[P::MstCeiling];
    return s;
}

// The output stage (MasterStage): 4 dB of room, the valve, OUTPUT and the true peak limiter.
void ReanimaProcessor::saturateOutput (juce::AudioBuffer<float>& buffer) noexcept
{
    if (buffer.getNumChannels() >= 2)
        runMaster (buffer.getWritePointer (0), buffer.getWritePointer (1), buffer.getNumSamples());
    else if (buffer.getNumChannels() == 1)
    {
        // A mono bus: the same stage on one channel (the other side runs on a copy and is dropped).
        auto* x = buffer.getWritePointer (0);
        for (int start = 0; start < buffer.getNumSamples(); start += monoScratchSize)
        {
            const int n = std::min (monoScratchSize, buffer.getNumSamples() - start);
            std::copy (x + start, x + start + n, monoScratch.begin());
            runMaster (x + start, monoScratch.data(), n);
        }
    }
}

// The output stage in use (Modo directo or not, with or without the valve's oversampling and the limiter's lookahead).
// A switch changes the delay, so the sound has to jump in time: the
// stage going out fades to silence over 5 ms, the one coming in starts clean and fades in over 5 ms once its delay
// has passed (a gap of its delay, 0.5 to 3 ms, instead of a click or two copies out of phase).
void ReanimaProcessor::runMaster (float* l, float* r, int n) noexcept
{
    const int fade = std::max (1, (int) std::lround (0.005 * getSampleRate()));
    // the stage and its parts wanted now, from the settings this block plays with (an offline render follows them too)
    const auto& wanted = masterStage.settings();
    const int want = masterKey (directWanted.load (std::memory_order_relaxed), wanted.valveOn, wanted.limiterOn);
    if (want != masterNow && directFade == 0)
        directFade = fade;                                  // fading out
    int start = 0;
    while (start < n)
    {
        auto& stage = (masterNow & 1) != 0 ? masterDirect : masterStage;
        if (directFade == 0)
        {
            stage.process (l + start, r + start, n - start);
            return;
        }
        if (directFade > 0)
        {
            // the stage going out, down to silence
            const int count = std::min (n - start, directFade);
            stage.process (l + start, r + start, count);
            for (int i = 0; i < count; ++i)
            {
                const float g = (float) (directFade - i - 1) / (float) fade;
                l[start + i] *= g;
                r[start + i] *= g;
            }
            directFade -= count;
            start += count;
            if (directFade == 0)
            {
                masterNow = want;
                auto& coming = (masterNow & 1) != 0 ? masterDirect : masterStage;
                coming.reset();
                coming.setLayout ({ (masterNow & 2) != 0, (masterNow & 4) != 0 });
                directFadeLength = coming.latency();
                directFade = -(directFadeLength + fade);   // coming in: silent for its delay, then up
            }
            continue;
        }
        // the stage coming in: its delay in silence, then up over 5 ms
        const int count = std::min (n - start, -directFade);
        stage.process (l + start, r + start, count);
        for (int i = 0; i < count; ++i)
        {
            const int done = directFadeLength + fade + directFade + i;      // samples since it came in
            const float g = juce::jlimit (0.0f, 1.0f, (float) (done - directFadeLength) / (float) fade);
            l[start + i] *= g;
            r[start + i] *= g;
        }
        directFade += count;
        start += count;
    }
}

void ReanimaProcessor::measureOutput (const juce::AudioBuffer<float>& buffer) noexcept
{
    // With the editor closed nobody empties the sums, so they stop growing.
    constexpr int maxSamples = 1 << 20;
    const int n = buffer.getNumSamples();
    const bool sum = meterSamples.load (std::memory_order_relaxed) < maxSamples;

    // a mono output shows its one channel on both bars
    for (int ch = 0; ch < 2 && buffer.getNumChannels() > 0; ++ch)
    {
        const float* x = buffer.getReadPointer (std::min (ch, buffer.getNumChannels() - 1));
        float peak;
        if (sum)
        {
            // the editor reads: the true peak and the sums (about 100 multiply-adds a sample and channel)
            const auto r = outputMeasure.process (ch, x, n);
            peak = r.truePeak;
            meterSquares[(size_t) ch].fetch_add ((float) r.squares, std::memory_order_relaxed);
            meterKSquares[(size_t) ch].fetch_add ((float) r.kSquares, std::memory_order_relaxed);
        }
        else
        {
            peak = juce::FloatVectorOperations::findMaximum (x, n);     // nobody reads: the sample peak, cheaply
            peak = std::max (peak, -juce::FloatVectorOperations::findMinimum (x, n));
        }
        if (peak > meterPeak[(size_t) ch].load (std::memory_order_relaxed))
            meterPeak[(size_t) ch].store (peak, std::memory_order_relaxed);
    }

    if (sum)
        meterSamples.fetch_add (n, std::memory_order_relaxed);
}

ReanimaProcessor::MeterReading ReanimaProcessor::takeMeterReading()
{
    MeterReading reading;
    const int n = meterSamples.exchange (0);
    for (size_t ch = 0; ch < 2; ++ch)
    {
        reading.peak[ch] = meterPeak[ch].exchange (0.0f);
        const float squares = meterSquares[ch].exchange (0.0f), kSquares = meterKSquares[ch].exchange (0.0f);
        reading.meanSquare[ch] = n > 0 ? squares / (float) n : 0.0f;
        reading.kMeanSquare[ch] = n > 0 ? kSquares / (float) n : 0.0f;
    }
    reading.samples = n;
    reading.inputPeak = meterInPeak.exchange (0.0f);
    reading.rate = getSampleRate() > 0.0 ? getSampleRate() : 48000.0;
    return reading;
}

//==============================================================================
void ReanimaProcessor::loadSample (const juce::File& file)
{
    const Diagnostics::Operation operation ("Cargar un sample");
    Diagnostics::note ("Cargar un sample");
    dropDice();
    commitHistory (true);       // what was done just before is its own step: Deshacer brings it back whole
    Load load;
    rememberCurrentSample (load);
    load.fresh = true;
    edited = false;
    nameRootHint = readsAsNow;
    load.file = file;
    load.name = file.getFileNameWithoutExtension();
    // A new sample plays forward: Reverse belongs to the sample it was set for (or to a preset).
    setParam (P::Reverse, 0.0f);
    load.reverse = false;
    startLoad (std::move (load));
}

juce::String ReanimaProcessor::whyNotLiveClip (bool linked, const masterlink::Clip& clip)
{
    using Kind = masterlink::Clip::Kind;
    if (! linked)                   return P::u8 ("Falta MASTER LINK en una pista MIDI de tu proyecto de Live.");
    if (clip.kind == Kind::Midi)    return P::u8 ("El clip seleccionado en Live es MIDI: selecciona uno de audio.");
    if (clip.kind != Kind::Audio)   return "Selecciona en Live un clip de audio.";
    if (clip.path.empty() || ! (clip.end > clip.start) || ! std::isfinite (clip.end - clip.start))
        return "No se encuentra el archivo del clip seleccionado en Live.";
    return {};
}

juce::String ReanimaProcessor::loadLiveClip()
{
    auto* net = liveLink();
    const auto clip = net != nullptr ? net->info().clip : masterlink::Clip();       // the one of now, not of the last look
    if (const auto why = whyNotLiveClip (net != nullptr && net->alive(), clip); why.isNotEmpty())
        return why;

    const juce::File file (juce::String::fromUTF8 (clip.path.c_str()));
    if (! file.existsAsFile())                      // (moved since Live told of it)
        return whyNotLiveClip (true, { clip.kind, clip.name, {} });
    Load load;
    auto audio = std::make_shared<juce::AudioBuffer<float>>();
    bool read = false;
    try { read = SampleAnalysis::loadFile (file, *audio, load.rate, &load.cut, clip.start, clip.end); }
    catch (const std::exception&) {}
    if (! read)
        return "No se pudo leer el archivo del clip de Live.";
    if (audio->getNumSamples() < load.rate * 0.005)
        return "El clip seleccionado en Live es demasiado corto.";

    const Diagnostics::Operation operation ("Cargar un clip de Live");
    Diagnostics::note ("Cargar un clip de Live");
    dropDice();
    commitHistory (true);
    rememberCurrentSample (load);
    load.fresh = true;
    load.audio = std::move (audio);
    load.name = file.getFileNameWithoutExtension();         // (its file's, not the clip's: the note is read in it)
    load.bpm = clip.warped && clip.bpm >= 20.0 && clip.bpm <= 250.0 ? (float) clip.bpm : 0.0f;
    edited = true;                                          // not the whole file: the project keeps this audio
    nameRootHint = readsAsNow;
    sampleFile = file;
    setParam (P::Reverse, 0.0f);
    startLoad (std::move (load));
    return {};
}

bool ReanimaProcessor::loadSampleNow (const juce::File& file)
{
    demoSettled = true;
    history.clear();
    historyPos = 0;
    edited = false;
    nameRootHint = readsAsNow;

    Load load;
    load.id = ++latestLoad;
    load.file = file;
    load.name = file.getFileNameWithoutExtension();
    setParam (P::Reverse, 0.0f);
    load.reverse = false;
    wantedReverse = false;
    load.forAllEngines = needsAllEngines();
    load.modern = wantsModern();
    load.growing = true;
    sampleFile = file;
    runLoad (load);
    const bool ok = load.data != nullptr;
    finishLoad (load);
    return ok;
}

void ReanimaProcessor::loadDemo()
{
    // The WAV inside the plugin (Resources/Demo): nothing to find on disk, the same on Windows and macOS.
    // If it is not there or cannot be read, the instance simply stays empty.
    int size = 0;
    const char* data = MechanismData::getNamedResource ("demo_pluck_wav", size);
    if (data == nullptr || size <= 0)
        return;
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::AudioFormatReader> reader (wav.createReaderFor (new juce::MemoryInputStream (data, (size_t) size, false), true));
    if (reader == nullptr || reader->lengthInSamples <= 0 || reader->lengthInSamples > 60 * (juce::int64) reader->sampleRate)
        return;
    auto audio = std::make_shared<juce::AudioBuffer<float>> ((int) std::max (2u, reader->numChannels), (int) reader->lengthInSamples);
    reader->read (audio.get(), 0, (int) reader->lengthInSamples, 0, true, true);
    if (reader->numChannels == 1)
        audio->copyFrom (1, 0, *audio, 0, 0, audio->getNumSamples());

    Load load;
    load.audio = std::move (audio);
    load.rate = reader->sampleRate;
    load.name = juce::String::fromUTF8 (demoName);
    demoAudio = load.audio;
    nameRootHint = readsAsNow;
    startLoad (std::move (load));
}

// Offline only (an export has no hurry). The sample is put in by the message thread, as always; if that one is waiting for this
// very export, the audio of the sample is taken as it is, and the rest is seen to when it is free again.
void ReanimaProcessor::takeSampleOffline()
{
    const int id = latestLoad.load();
    if (offlineGaveUp == id)
        return;
    const bool messages = juce::MessageManager::existsAndIsCurrentThread();
    const auto began = juce::Time::getMillisecondCounter();
    juce::uint32 readyAt = 0;
    while (loading.load() && latestLoad.load() == id && ! leaving.load())
    {
        std::shared_ptr<SampleData> ready;
        bool done = false;
        {
            const juce::ScopedLock lock (finishedLock);
            if (finished != nullptr && finished->id == id)
            {
                done = true;
                ready = finished->data;
            }
        }
        const auto now = juce::Time::getMillisecondCounter();
        if (done && messages)
        {
            handleAsyncUpdate();
            return;
        }
        if (done && readyAt == 0)
            readyAt = now;
        if (done && now - readyAt > 2000)
        {
            if (ready != nullptr)
            {
                const juce::SpinLock::ScopedLockType lock (swapLock);
                if (! hasPending)
                {
                    pending = std::move (ready);
                    pendingSameSound = false;
                    hasPending = true;
                }
            }
            offlineGaveUp = id;
            return;
        }
        if (now - began > 180000)
        {
            offlineGaveUp = id;
            return;
        }
        juce::Thread::sleep (2);
    }
}

void ReanimaProcessor::startLoad (Load load)
{
    demoSettled = true;
    load.id = ++latestLoad;
    load.advise = load.fresh && autoEngine().load();
    load.forAllEngines = load.advise || needsAllEngines();
    load.modern = load.fresh || wantsModern();          // (a new sample starts with every control where it starts)
    load.growing = nameRootHint.load() >= readsAsNow;
    // a flag of its own (ANA-06, 27-12-2026): the analysis of the sample before stops, not only when the plugin goes
    if (loadStop != nullptr)
        loadStop->store (true);
    loadStop = std::make_shared<std::atomic<bool>> (false);
    load.stop = loadStop;
    analysisOnlyLoad = load.sameSound && ! load.record && ! load.edit && ! load.fresh && ! load.applyDetected && load.audio != nullptr;
    loading = true;
    if (adviceStop != nullptr && ! load.sameSound)      // the engine of the sample that leaves is no longer looked for
    {
        adviceStop->store (true);
        adviceAsked.reset();
    }
    wantedReverse = load.reverse;
    freshOnItsWay = load.fresh;
    chosenMeanwhile = nullptr;
    for (auto& m : movedMeanwhile)
        m = false;
    {
        const juce::ScopedLock lock (savedLock);
        arriving = {};
        if (! load.sameSound)       // (only more analysis: the sample in rawAudio is the one to save)
        {
            arriving.id = load.id;
            arriving.active = true;
            arriving.fresh = load.fresh;
            arriving.applyDetected = load.applyDetected;
            arriving.replacing = load.record && load.audio == nullptr;
            arriving.file = load.file;
            arriving.name = load.name;
            arriving.encoded = load.encoded;
            arriving.audio = load.audio;
            arriving.rate = load.rate;
            arriving.fileBefore = load.fileBefore;
            arriving.nameBefore = load.nameBefore;
            arriving.editedBefore = load.editedBefore;
            arriving.nameRootBefore = load.nameRootBefore;
        }
    }
    if (load.file != juce::File())
        sampleFile = load.file;     // saved with the project even if it is saved before the analysis ends
    keepForSaving();

    loader.addJob ([this, load = std::move (load)]() mutable
    {
        if (load.id != latestLoad.load())
            return;

        runLoad (load, [this, id = load.id] { return id != latestLoad.load(); });

        const juce::ScopedLock lock (finishedLock);
        finished = std::make_unique<Load> (std::move (load));
        triggerAsyncUpdate();
    });
}

void ReanimaProcessor::runLoad (Load& load, const std::function<bool()>& giveUp)
{
    // 27-12-2026: whatever fails on the way (memory, above all) ends the load without a sample, and finishLoad says it. Before,
    // the plugin stayed «analizando» for good.
    try { readAndAnalyse (load, giveUp); }
    catch (const std::exception&)
    {
        load.data = nullptr;
        load.advice = {};
    }
}

void ReanimaProcessor::readAndAnalyse (Load& load, const std::function<bool()>& giveUp)
{
    if (load.audio == nullptr)
    {
        // A project brings its own copy; the file is only read when there is none (or it is damaged).
        auto audio = std::make_shared<juce::AudioBuffer<float>>();
        const auto ownCopy = [&]
        {
            try { return decodeAudio (load.encoded, *audio, load.rate); }
            catch (const std::exception&) { return false; }
        };
        // (a copy that is not the one saved, EST-29: its file, if it is there; else what can be read of it, and it is said)
        load.damaged = load.encoded.isNotEmpty() && ! isIntact (load.encoded);
        bool ok = load.damaged && SampleAnalysis::loadFile (load.file, *audio, load.rate, &load.cut);
        const bool fromFile = ok;
        ok = ok || (load.encoded.isNotEmpty() && ownCopy()) || SampleAnalysis::loadFile (load.file, *audio, load.rate, &load.cut);
        if (fromFile || ! load.damaged)
            load.encoded = {};
        if (! ok)
            return;
        load.audio = std::move (audio);
    }

    // one of the process's turns (SampleAnalysis::Turn): a newer load or the instance going leaves the queue
    const SampleAnalysis::Turn turn (true, giveUp);
    if (! turn.granted())
        return;
    const juce::ScopedValueSetter<const std::atomic<bool>*> stop (SampleAnalysis::cancelFlag, load.stop.get());
    load.data = SampleAnalysis::analyse (*load.audio, load.rate, load.name, load.reverse, load.forAllEngines, true, load.modern, load.growing);
    if (load.advise && load.data != nullptr && ! load.data->loopInfo.likely)        // (a loop plays without the engine)
        load.advice = EngineAdvice::of (load.data, [&] { return (giveUp != nullptr && giveUp()) || (load.stop != nullptr && load.stop->load()); });
}

void ReanimaProcessor::finishLoad (Load& load)
{
    if (load.id != latestLoad.load())
        return;

    loading = false;
    ++changingSample;           // (a save meanwhile takes the one that was arriving, whole)
    const juce::ScopeGuard inPlaceNow { [this] { --changingSample; keepForSaving(); } };
    const bool fresh = freshOnItsWay.exchange (false);
    const auto chosen = std::exchange (chosenMeanwhile, nullptr);
    const juce::ScopeGuard diceNext { [this] { startNextDice(); } };      // a roll asked for meanwhile waited for this sample
    Arriving was;
    {
        const juce::ScopedLock lock (savedLock);
        was = std::exchange (arriving, {});
    }

    const Diagnostics::Operation operation ("Poner un sample");
    Diagnostics::note ("Sample analizado");
    if (load.data == nullptr)
    {
        if (load.file.existsAsFile())
        {
            loadError = "No se pudo leer el archivo de audio.";
            Diagnostics::incident ("CARGA_SAMPLE", "Sample", P::u8 ("No se pudo leer un archivo de audio (") + load.file.getFileExtension()
                                   + ", " + juce::String (load.file.getSize() / 1024) + " KB).");
        }
        // A project whose sample is neither inside it nor where it was (moved, renamed, another computer): said, with
        // where it was looked for. Before, nothing was said and the instance simply had no sample.
        else if (load.file != juce::File())
        {
            Diagnostics::incident ("SAMPLE_PERDIDO", "Sample", P::u8 ("El sample de un proyecto o preset no está donde estaba."), Diagnostics::Severity::Info);
            loadError = juce::String::fromUTF8 ("No se encuentra el sample de este proyecto:\n") + load.file.getFullPathName()
                      + juce::String::fromUTF8 ("\n\nLos ajustes se han conservado. Carga el archivo de nuevo (o arrástralo) para que suene.");
        }
        else if (load.fresh)
            loadError = "No se pudo analizar el clip de Live.";
        // The sample there was stays whole (22-12-2026): its file, its name and its Reverse. Before, the project was left
        // with the name of the file that could not be read, and Reverse off over a sample still played backwards.
        if (load.record)
        {
            rawAudio = load.before;
            rawRate = load.rateBefore;
            sampleFile = load.fileBefore;
            edited = load.editedBefore;
            nameRootHint = load.nameRootBefore;
            if (uiSample != nullptr)
            {
                wantedReverse = uiSample->reversed;
                setParam (P::Reverse, uiSample->reversed ? 1.0f : 0.0f);
            }
        }
        else if (load.inPlace)
        {
            if (uiSample != nullptr && wantedReverse != uiSample->reversed)
            {
                wantedReverse = uiSample->reversed;
                setParam (P::Reverse, uiSample->reversed ? 1.0f : 0.0f);
            }
        }
        // A project (27-12-2026): it is left with no sample, and with what says which one it was: its path, and its own copy if it
        // brought one that could not be read. The sample of the project open before stayed in its place, and saving this one kept
        // that audio inside it, under the name of the one missing.
        else
        {
            const auto file = sampleFile;
            const bool wasEdited = edited;
            const int nameRoot = nameRootHint.load();
            unloadSample();
            sampleFile = file;
            edited = wasEdited;
            nameRootHint = nameRoot;
            if (was.encoded.isNotEmpty() || was.audio != nullptr)
            {
                const juce::ScopedLock lock (savedLock);
                arriving = std::move (was);
            }
        }
        sendChangeMessage();
        return;
    }

    if (load.record)
    {
        Step step;
        step.before = committed;
        step.curveBefore = committedCurve;
        step.propsBefore = committedProps;
        step.propsAfter = currentProps();
        step.audioBefore = load.before;
        step.rateBefore = load.rateBefore;
        step.nameBefore = load.nameBefore;
        step.fileBefore = load.fileBefore;
        step.editedBefore = load.editedBefore;
        step.audioAfter = load.audio;
        step.rateAfter = load.rate;
        step.nameAfter = load.name;
        step.fileAfter = sampleFile;
        step.editedAfter = edited;
        step.nameRootBefore = load.nameRootBefore;
        step.nameRootAfter = nameRootHint;
        // Deshacer pressed while it was analysed stays asked for, and undoes this step (EST-03: it was forgotten here)
        const int asked = queuedSteps;
        pushStep (std::move (step));
        queuedSteps = std::min (0, asked);
        extendLast = true;          // the values the new sample sets belong to this step
    }

    rawAudio = load.audio;
    rawRate = load.rate;
    if (load.fresh)
    {
        startFresh();
        apvts.state.removeProperty ("sliceMarks", nullptr);     // a new sample's slices are its own
        apvts.state.removeProperty ("sliceOrder", nullptr);
        apvts.state.removeProperty ("hitEdits", nullptr);       // and so are its hits
        if ((int) paramValue (P::SliceBy) == P::SliceManual)
            setParam (P::SliceBy, (float) P::SliceTransients);
    }
    // A new sample with a clear note: engine E's grains in phase from the start (Coherente, 23-12-2026; it was off, and
    // the note came out rough until it was found).
    const auto moved = [&] (int i) { return fresh && movedMeanwhile[(size_t) i].load(); };
    if (load.fresh && SynthEngine::clearNote (*load.data) && ! moved (P::GrainCoherent))
        setParam (P::GrainCoherent, 1.0f);
    if (load.advice.engine >= 0 && ! moved (P::Engine))            // «Auto»
    {
        setParam (P::Engine, (float) load.advice.engine);
        advice = load.advice;
        adviceOf = adviceAsked = load.data;
    }
    // the same sample analysed further goes on following as it did; turned round by the host, it follows from now on
    if (load.sameSound && uiSample != nullptr)
        load.data->following = uiSample->following;
    else if (load.byHost && uiSample != nullptr)
    {
        load.data->following.on = true;
        load.data->following.from = uiSample->following.on ? uiSample->following.from : SynthEngine::detectedOf (*uiSample);
    }
    else
        load.data->following = load.follow;
    const auto before = uiSample;
    install (load.data, load.applyDetected && ! load.keepOwn, load.sameSound);
    if (load.applyDetected && load.keepOwn && before != nullptr)
        applyFollowing (*before, *load.data);
    if (! load.data->forAllEngines)
        upgradeInBackground (load.data, load.audio, load.rate, load.reverse, load.modern);
    // A loop the analysis is sure of plays as a loop; in doubt the sample stays a one shot (the choice is the user's).
    if (load.fresh && load.data->loopInfo.likely && ! moved (P::PlayMode))
    {
        setParam (P::PlayMode, (float) P::PlayLoop);
        knownPlayMode = P::PlayLoop;
        if (paramValue (P::EnvLock) < 0.5f)
            applyLoopGate();
    }
    if (load.fresh && load.bpm > 0.0f && ! moved (P::LoopBpm))
        setParam (P::LoopBpm, load.bpm);
    encodeInBackground();

    // After an edit that moved the timing the note starts at the new onset and plays to the end.
    // An envelope that was still the detected one follows the new detection.
    if (load.edit)
    {
        const auto& d = *load.data;
        if (load.structural)
        {
            setParam (P::StartPos, d.length > 0 ? (float) (d.onset / d.length) : 0.0f);
            setParam (P::EndPos, 1.0f);
        }
        if (load.followDetected && paramValue (P::EnvLock) < 0.5f && (int) paramValue (P::EnvMode) != P::EnvSynth)
            applyDetected (d);
    }

    // A project from before the attack of a swelling note was read where it settles, with its envelope left
    // as detected then: the new detection, which still plays the file as it is.
    if (load.earlierDetection && load.data->hasEarlierDetected)
    {
        const auto& e = load.data->earlierDetected;
        auto same = [] (float a, float b) { return std::abs (a - b) <= 1.0e-3f * std::max (std::abs (a), std::abs (b)) + 1.0e-3f; };
        if (same (paramValue (P::AmpA), e.attack * 1000.0f) && same (paramValue (P::AmpCurve), e.curve)
            && same (paramValue (P::AmpD), e.decay * 1000.0f) && same (paramValue (P::AmpS), e.sustain)
            && same (paramValue (P::AmpFade), e.fadeDbPerSec))
        {
            const float release = paramValue (P::AmpR);
            applyDetected (*load.data);
            if (! same (release, e.release * 1000.0f))
                setParam (P::AmpR, release);        // a release of its own stays
        }
    }

    if (load.oldStart >= 0.0f && load.data->length > 0)
    {
        const auto& d = *load.data;
        setParam (P::StartPos, (float) ((d.onset + load.oldStart * (d.usableEnd - d.onset)) / d.length));
    }

    if (load.damaged)
        loadError = juce::String::fromUTF8 (load.encoded.isNotEmpty()
            ? "La copia del sample guardada en este proyecto o preset está dañada y su archivo no aparece: puede faltarle un trozo."
            : "La copia del sample guardada en este proyecto o preset está dañada: se ha usado su archivo.");
    else if (load.cut && load.fresh)        // (ANA-21, 27-12-2026: it came in cut and nothing was said)
        loadError = juce::String::fromUTF8 (load.file == juce::File() ? "Este clip dura más de 2 minutos: se han cargado los 2 primeros."
                                                                       : "Este archivo dura más de 2 minutos: se han cargado los 2 primeros.");
    if (chosen != nullptr)
        chosen();
}

// A sample turned round by a preset or the dice: what was still as detected before is as detected now; the rest is theirs.
void ReanimaProcessor::applyFollowing (const SampleData& before, const SampleData& now)
{
    const auto was = before.following.on ? before.following.from : SynthEngine::detectedOf (before);
    const auto is = SynthEngine::detectedOf (now);
    const bool envelope = paramValue (P::EnvLock) < 0.5f && (int) paramValue (P::EnvMode) != P::EnvSynth;
    for (size_t k = 0; k < is.size(); ++k)
        if ((envelope || k >= 6) && SynthEngine::sameValue (paramValue (SynthEngine::followingParams[k]), was[k]))
            setParam (SynthEngine::followingParams[k], is[k]);
}

void ReanimaProcessor::upgradeInBackground (const std::shared_ptr<SampleData>& analysed, std::shared_ptr<const juce::AudioBuffer<float>> audio,
                                            double rate, bool reverse, bool modern)
{
    if (audio == nullptr || analysed == nullptr)
        return;
    auto stop = std::make_shared<std::atomic<bool>> (false);
    {
        const juce::ScopedLock lock (upgradeBox->lock);
        upgradeBox->owner = this;
        upgradeBox->ready = nullptr;
        upgradeBox->forSample = analysed.get();
        if (upgradeBox->stop != nullptr)
            upgradeBox->stop->store (true);         // one for an older sample is no longer wanted
        upgradeBox->stop = stop;
    }
    auto box = upgradeBox;
    const SampleData* forSample = analysed.get();
    const juce::String name = analysed->name;
    upgrader.clear();
    upgrader.addJob ([box, forSample, audio, rate, reverse, modern, growing = analysed->growing, name, stop]
    {
        {
            const juce::ScopedLock lock (box->lock);
            if (box->owner == nullptr || box->forSample != forSample || stop->load())
                return;
        }
        const SampleAnalysis::Turn turn (false, [&stop] { return stop->load(); });
        if (! turn.granted())
            return;
        std::shared_ptr<SampleData> full;
        {
            const juce::ScopedValueSetter<const std::atomic<bool>*> flag (SampleAnalysis::cancelFlag, stop.get());
            full = SampleAnalysis::analyse (*audio, rate, name, reverse, true, true, modern, growing);
        }
        const juce::ScopedLock lock (box->lock);
        if (box->owner != nullptr && box->forSample == forSample && full != nullptr)
        {
            box->ready = std::move (full);
            box->owner->triggerAsyncUpdate();
        }
    });
}

// Message thread: the analysis for all engines in place of the one for engine A, if it is still of the sample in use
// (the same sound: only the other engines' part is new, as when a change of engine asks for it).
void ReanimaProcessor::installUpgrade()
{
    std::shared_ptr<SampleData> full;
    const SampleData* forSample = nullptr;
    {
        const juce::ScopedLock lock (upgradeBox->lock);
        full = std::move (upgradeBox->ready);
        forSample = upgradeBox->forSample;
    }
    if (full == nullptr || loading.load() || uiSample == nullptr || uiSample.get() != forSample || uiSample->forAllEngines)
        return;
    full->following = uiSample->following;
    install (full, false, true);
}

// Message thread, from the window: the engine that suits the sample in use, worked out once per analysis on a thread of
// its own at low priority, after the analysis for all engines (which comes by itself in the background).
const EngineAdvice::Result& ReanimaProcessor::engineAdvice()
{
    static const EngineAdvice::Result none;
    {
        const juce::ScopedLock lock (adviceLock);
        if (adviceMail != nullptr)
        {
            advice = std::move (adviceMail->result);
            adviceOf = adviceMail->sample;
            adviceMail = nullptr;
        }
    }
    if (uiSample == nullptr || loading.load() || ! uiSample->forAllEngines
        || ((int) paramValue (P::PlayMode) == P::PlayLoop && ! shotModeOn()))
        return none;
    if (adviceOf.lock() == uiSample)
        return advice;
    if (adviceAsked.lock() != uiSample)
    {
        adviceAsked = uiSample;
        if (adviceStop != nullptr)
            adviceStop->store (true);           // one for an older sample is no longer wanted
        adviceStop = std::make_shared<std::atomic<bool>> (false);
        advisor.clear();
        advisor.addJob ([this, sample = std::shared_ptr<const SampleData> (uiSample), stop = adviceStop]
        {
            const auto giveUp = [&stop] { return stop->load(); };
            const SampleAnalysis::Turn turn (false, giveUp);
            if (! turn.granted())
                return;
            auto mail = std::make_unique<AdviceMail>();
            mail->result = EngineAdvice::of (sample, giveUp);
            mail->sample = sample;
            if (! giveUp())
            {
                const juce::ScopedLock lock (adviceLock);
                adviceMail = std::move (mail);
            }
        });
    }
    return none;
}

juce::String ReanimaProcessor::takeLoadError()
{
    return std::exchange (loadError, {});
}

// Message thread, with swapLock held: while notes still play the analysis the audio thread handed back,
// it is kept here, so the audio thread never frees it.
void ReanimaProcessor::keepLingering()
{
    if (pending != nullptr && engine.previousInUse.load (std::memory_order_acquire) && lingering == nullptr)
        lingering = pending;
}

void ReanimaProcessor::install (std::shared_ptr<SampleData> data, bool applyDetectedValues, bool sameSound)
{
    {
        const juce::ScopedLock lock (rubberLock);       // (an offline render reads it in serviceRubber, on the audio thread)
        uiSample = data;
        ++samplesTaken;
    }

    {
        const juce::SpinLock::ScopedLockType lock (swapLock);
        if (! hasPending)
        {
            keepLingering();
            for (int i = 0; pending != nullptr && engine.dronesLeaving() && i < 200; ++i)       // (a stage of the worker: a millisecond or so)
                juce::Thread::sleep (1);
        }
        pending = data;
        // (with the audio stopped, a new sample and then its analysis for all engines come before a block takes either: together
        // they are a new sample, and the note of the old one ends. AUD-18, 27-12-2026)
        pendingSameSound = sameSound && (! hasPending || pendingSameSound);
        hasPending = true;
    }

    if (applyDetectedValues)
    {
        // Sintetizador keeps its ADSR: the sample's own envelope does not apply to it.
        if (paramValue (P::EnvLock) < 0.5f && (int) paramValue (P::EnvMode) != P::EnvSynth)
            applyDetected (*data);
        else
            setParam (P::TransientMs, data->transientMs);
        setParam (P::StartPos, data->length > 0 ? (float) (data->onset / data->length) : 0.0f);
    }
    updateSlices();         // its own cuts from the first note, not when the timer next comes round (AUD-11, 27-12-2026)

    sendChangeMessage();
}

// No sample again: Deshacer of the first one loaded (22-12-2026: its settings went back and the sample stayed).
void ReanimaProcessor::unloadSample()
{
    ++latestLoad;               // an analysis on its way comes to nothing
    loading = false;
    {
        const juce::ScopedLock lock (savedLock);
        arriving = {};
    }
    rawAudio = nullptr;
    sampleFile = juce::File();
    edited = false;
    nameRootHint = 0;
    wantedReverse = paramPtrs[P::Reverse]->load() > 0.5f;
    install (nullptr, false);
    keepForSaving();
}

ReanimaProcessor::Connect ReanimaProcessor::connectModulation (int source, int destination, int& slot)
{
    slot = -1;
    if (source <= P::SrcNone || source >= P::NumSources || destination <= P::DstNone || destination >= P::NumDests)
        return Connect::Invalid;
    for (int s = 0; s < P::numSlots; ++s)
    {
        const int base = P::slotBase (s);
        if ((int) paramValue (base) == source && (int) paramValue (base + 1) == destination)
        {
            slot = s;
            return Connect::Existed;
        }
    }
    for (int s = 0; s < P::numSlots; ++s)
    {
        const int base = P::slotBase (s);
        // a free row: no source, or no destination (half made by hand: it moved nothing)
        if ((int) paramValue (base) == P::SrcNone || (int) paramValue (base + 1) == P::DstNone)
        {
            setParam (base, (float) source);
            setParam (base + 1, (float) destination);
            setParam (base + 2, 0.25f);
            slot = s;
            return Connect::Created;
        }
    }
    return Connect::Full;
}

void ReanimaProcessor::setModulationAmount (int slot, float amount)
{
    if (slot >= 0 && slot < P::numSlots)
        setParam (P::slotBase (slot) + 2, juce::jlimit (-1.0f, 1.0f, amount));
}

void ReanimaProcessor::removeModulation (int slot)
{
    if (slot < 0 || slot >= P::numSlots)
        return;
    const int base = P::slotBase (slot);
    setParam (base, (float) P::SrcNone);
    setParam (base + 1, (float) P::DstNone);
    setParam (base + 2, 0.0f);
}

std::vector<int> ReanimaProcessor::modulationSlotsFor (int destination) const
{
    std::vector<int> found;
    for (int s = 0; s < P::numSlots; ++s)
    {
        const int base = P::slotBase (s);
        if ((int) paramValue (base) != P::SrcNone && (int) paramValue (base + 1) == destination)
            found.push_back (s);
    }
    return found;
}

void ReanimaProcessor::setParam (int index, float value)
{
    if (auto* param = apvts.getParameter (P::defs()[(size_t) index].id))
    {
        const bool was = selfWriting.exchange (true);
        const juce::ScopeGuard back { [this, was] { selfWriting = was; } };
        param->beginChangeGesture();
        param->setValueNotifyingHost (param->convertTo0to1 (value));
        param->endChangeGesture();
    }
}

void ReanimaProcessor::applyDetected (const SampleData& data)
{
    detectedWith ([this] (int i, float v) { setParam (i, v); }, data);
}

// A sample the user loads (Cargar, or dropped on the window) starts a session of its own: nothing of what
// shaped the sound before carries over. Every control that shapes the sound goes back to where it starts
// (engine A, Warp Re-Pitch, no reverse, no granular texture, no filter, modulation or effects, Transponer 0),
// and the sample's own envelope comes in after this (install), so the note plays the file as it is. The
// analysis of the sample and what it recognises (its note, its envelope, its instrument for Mecanismo) run as
// always; only what it would have inherited does not. What is the user's own stays: the output (Volumen,
// Pan, Mono, Graves mono), Snap a C, the way they play (Modo, Glide, Bend, aftertouch, vibrato, Vel → Amp) and
// Fijar ADSR (closed, the envelope stays too). A project or a preset never comes through here.
void ReanimaProcessor::startFresh()
{
    constexpr int keep[] = { P::Volume, P::Width, P::MonoOut, P::MonoBass, P::SnapC, P::EnvLock,
                             P::PolyMode, P::Glide, P::BendRange, P::AtAmount, P::VibDepth, P::VibRate, P::VelAmp,
                             P::SampleAuto };       // (on, it is for whatever sample comes)
    constexpr int envelope[] = { P::EnvMode, P::AmpA, P::AmpCurve, P::AmpD, P::AmpS, P::AmpFade, P::AmpR };
    const bool lockEnvelope = paramValue (P::EnvLock) > 0.5f;
    const auto kept = [&] (int i)
    {
        return std::find (std::begin (keep), std::end (keep), i) != std::end (keep)
            || (lockEnvelope && std::find (std::begin (envelope), std::end (envelope), i) != std::end (envelope));
    };
    // the limiter back on, as Directo if it was (how the player plays live; before 16-12-2026, Directo was kept and
    // Limitador went back on)
    const bool direct = limiterMode() == P::LimiterDirect;
    const auto moved = [this] (int i) { return movedMeanwhile[(size_t) i].load(); };       // while the sample was analysed
    // a Graves mono a preset had put in place of the user's: the user's again
    ParamSnapshot own;
    snapshot (own);
    giveBackOwn (own);
    if (own[P::MonoBass] != paramValue (P::MonoBass) && ! moved (P::MonoBass))
        setParam (P::MonoBass, own[P::MonoBass]);
    apvts.state.removeProperty ("ownValues", nullptr);
    for (int i = 0; i < P::FxSlotBase; ++i)
        if (! kept (i) && i != P::Reverse && ! moved (i))          // Reverse is already off (loadSample): a change would reload
            setParam (i, P::defs()[(size_t) i].def);
    if (direct && ! moved (P::MstLimiter))
        setParam (P::MstLimiter, (float) P::LimiterDirect);
    for (int slot = 0; slot < P::numFxSlots; ++slot)
    {
        bool touchedSlot = false;
        for (int i = P::fxType (slot); i < P::fxType (slot) + P::fxSlotStride; ++i)
            touchedSlot = touchedSlot || moved (i);
        if (paramValue (P::fxType (slot)) > 0.5f && ! touchedSlot)
            setFxSlotType (slot, Fx::Empty);
    }
    for (int point = 0; point < Drone::curvePoints; ++point)
        setDroneCurve (point, 0.0f);
    knownEnvMode = (int) paramValue (P::EnvMode);
    knownPlayMode = (int) paramValue (P::PlayMode);
    apvts.state.setProperty ("presetName", juce::String(), nullptr);
    apvts.state.removeProperty ("loopEnvelope", nullptr);     // a new sample: no envelope of the old one comes back
    apvts.state.removeProperty ("shotEnvelope", nullptr);
    shotEnvOf = nullptr;
}

// A loop is gated: it starts at once and stops in 30 ms (Ataque and Release are its fades in LOOP).
void ReanimaProcessor::applyLoopGate()
{
    setParam (P::AmpA, 1.0f);
    setParam (P::AmpR, 30.0f);
}

void ReanimaProcessor::setDroneCurve (int point, float db) noexcept
{
    if (point >= 0 && point < Drone::curvePoints)
        droneCurve[(size_t) point].store (juce::jlimit (Drone::curveMinDb, Drone::curveMaxDb, db));
}

void ReanimaProcessor::resetEnvelopeToDetected()
{
    // Trozo ONE SHOT: back to Tal cual, the slice's own shape (one step with the knobs)
    if (shotModeOn())
    {
        setParam (P::SliceShotHold, 0.0f);
        if (auto copy = shotSounding(); copy != nullptr && paramValue (P::EnvLock) < 0.5f)
        {
            const auto& d = copy->detected;
            const std::array<float, 5> own { d.attack * 1000.0f, d.curve, d.decay * 1000.0f, d.sustain, d.fadeDbPerSec };
            constexpr int ids[] = { P::AmpA, P::AmpCurve, P::AmpD, P::AmpS, P::AmpFade };
            for (size_t i = 0; i < own.size(); ++i)
                setParam (ids[i], own[i]);
            shotEnvOf = copy.get();
            shotEnvWritten = envelopeNow();
        }
        else
            shotEnvOf = nullptr;
        return;
    }
    if (uiSample != nullptr)
        applyDetected (*uiSample);
}

namespace
{
constexpr int shotEnvIds[] = { P::AmpA, P::AmpCurve, P::AmpD, P::AmpS, P::AmpFade };

juce::String envelopeText (const std::array<float, 5>& v)
{
    juce::StringArray parts;
    for (const float x : v)
        parts.add (juce::String (x, 6));
    return parts.joinIntoString (",");
}

bool envelopeFromText (const juce::String& text, std::array<float, 5>& v)
{
    juce::StringArray parts;
    parts.addTokens (text, ",", {});
    if (parts.size() != 5)
        return false;
    for (size_t i = 0; i < v.size(); ++i)
        v[i] = parts[(int) i].getFloatValue();
    return true;
}
}

std::array<float, 5> ReanimaProcessor::envelopeNow() const
{
    std::array<float, 5> v {};
    for (size_t i = 0; i < v.size(); ++i)
        v[i] = paramValue (shotEnvIds[i]);
    return v;
}

// Changes nobody made by hand: they move the history's starting point instead of becoming a step of their own (called
// only with no step pending, so nothing of the user's is folded in).
void ReanimaProcessor::writeQuietly (const std::array<float, 5>& values)
{
    for (size_t i = 0; i < values.size(); ++i)
        if (auto* param = apvts.getParameter (P::defs()[(size_t) shotEnvIds[i]].id))
            param->setValueNotifyingHost (param->convertTo0to1 (values[i]));
    snapshot (committed);
}

// Message thread (the timer). Tal cual plays each slice with its own shape; the knobs show that shape, so moving one is
// a reshape: Sostener comes on (the slice gets engine A's beds, 1-2 s in the background) and the knobs act as in ONE
// SHOT. The envelope the loop had is kept in the project ("loopEnvelope") and comes back when Trozo is left; a reshape
// made with Sostener ("shotEnvelope") comes back when it is entered again.
void ReanimaProcessor::serviceShotEnvelope()
{
    if (restoring || presetLoading || loading.load())
        return;
    auto& st = apvts.state;
    const bool quiet = gestures.load() == 0 && ! touched.load();
    const bool hold = paramValue (P::SliceShotHold) > 0.5f;
    const bool talCual = ! hold && (int) paramValue (P::EnvMode) != P::EnvSynth;
    if (! shotModeOn())
    {
        shotEnvOf = nullptr;
        if (gestures.load() == 0)
            envelopeByHand = false;
        std::array<float, 5> loop {};
        if (quiet && envelopeFromText (st.getProperty ("loopEnvelope").toString(), loop))
        {
            if (hold)
                st.setProperty ("shotEnvelope", envelopeText (envelopeNow()), nullptr);
            else
                st.removeProperty ("shotEnvelope", nullptr);
            st.removeProperty ("loopEnvelope", nullptr);
            writeQuietly (loop);
        }
        return;
    }
    if (! st.hasProperty ("loopEnvelope"))
    {
        if (! quiet)
            return;
        st.setProperty ("loopEnvelope", envelopeText (envelopeNow()), nullptr);
        std::array<float, 5> reshaped {};
        if (! talCual && envelopeFromText (st.getProperty ("shotEnvelope").toString(), reshaped))
            writeQuietly (reshaped);
    }
    if (! talCual)
    {
        shotEnvOf = nullptr;
        if (gestures.load() == 0)
            envelopeByHand = false;
        return;
    }
    if (shotEnvOf != nullptr)
    {
        const auto now = envelopeNow();
        bool moved = false;
        for (size_t i = 0; i < now.size(); ++i)
            moved = moved || std::abs (now[i] - shotEnvWritten[i]) > 1.0e-4f * std::max (1.0f, std::abs (shotEnvWritten[i]));
        if (moved && envelopeByHand.load())
        {
            envelopeByHand = false;
            setParam (P::SliceShotHold, 1.0f);      // in the same step as the knob that moved
            shotEnvOf = nullptr;
            return;
        }
        if (moved && gestures.load() == 0)
            shotEnvOf = nullptr;                    // the dice, Deshacer, a preset: the slice's shape is shown again
    }
    if (gestures.load() == 0)
        envelopeByHand = false;
    const auto copy = shotSounding();
    if (copy == nullptr || copy.get() == shotEnvOf || ! quiet)
        return;
    if (paramValue (P::EnvLock) < 0.5f)
    {
        const auto& d = copy->detected;
        writeQuietly ({ d.attack * 1000.0f, d.curve, d.decay * 1000.0f, d.sustain, d.fadeDbPerSec });
    }
    shotEnvOf = copy.get();
    shotEnvWritten = envelopeNow();     // as the parameters hold them (their ranges)
}

//==============================================================================
juce::AudioBuffer<float> ReanimaProcessor::shownAudio() const
{
    const int n = rawAudio->getNumSamples();
    juce::AudioBuffer<float> out (rawAudio->getNumChannels(), n);
    const bool reversed = uiSample != nullptr && uiSample->reversed;
    for (int ch = 0; ch < out.getNumChannels(); ++ch)
    {
        const float* src = rawAudio->getReadPointer (ch);
        float* dst = out.getWritePointer (ch);
        for (int i = 0; i < n; ++i)
            dst[i] = src[reversed ? n - 1 - i : i];
    }
    return out;
}

bool ReanimaProcessor::envelopeIsDetected() const
{
    if (uiSample == nullptr)
        return false;
    const auto d = uiSample->following.on ? uiSample->following.from : SynthEngine::detectedOf (*uiSample);
    const auto same = SynthEngine::sameValue;
    return same (paramValue (P::AmpA), d[0]) && same (paramValue (P::AmpD), d[2]) && same (paramValue (P::AmpS), d[3]) && same (paramValue (P::AmpR), d[5]);
}

void ReanimaProcessor::copyAudio (int from, int to)
{
    if (rawAudio == nullptr || uiSample == nullptr)
        return;
    const auto shown = shownAudio();
    from = juce::jlimit (0, shown.getNumSamples(), from);
    to = juce::jlimit (from, shown.getNumSamples(), to);
    if (to - from < 1)
        return;
    clipboard.setSize (shown.getNumChannels(), to - from);
    for (int ch = 0; ch < shown.getNumChannels(); ++ch)
        clipboard.copyFrom (ch, 0, shown, ch, from, to - from);
    clipboardRate = rawRate;
}

bool ReanimaProcessor::edit (Edit what, int from, int to, float amount)
{
    if (rawAudio == nullptr || uiSample == nullptr || loading.load())
        return false;

    auto shown = shownAudio();
    const int n = shown.getNumSamples(), channels = shown.getNumChannels();
    from = juce::jlimit (0, n, from);
    to = juce::jlimit (from, n, to);
    const int count = to - from;
    constexpr int shortest = 64;        // an edit never leaves less than this

    // A new buffer made of: the start, an insert, and the end.
    const auto join = [&] (const juce::AudioBuffer<float>* insert, int insertLength)
    {
        juce::AudioBuffer<float> out (channels, from + insertLength + (n - to));
        for (int ch = 0; ch < channels; ++ch)
        {
            out.copyFrom (ch, 0, shown, ch, 0, from);
            if (insert != nullptr && insertLength > 0)
                out.copyFrom (ch, from, *insert, std::min (ch, insert->getNumChannels() - 1), 0, insertLength);
            out.copyFrom (ch, from + insertLength, shown, ch, to, n - to);
        }
        return out;
    };

    bool structural = false;
    switch (what)
    {
        case Edit::Trim:
        {
            if (count < shortest)
                return false;
            juce::AudioBuffer<float> out (channels, count);
            for (int ch = 0; ch < channels; ++ch)
                out.copyFrom (ch, 0, shown, ch, from, count);
            shown = std::move (out);
            structural = true;
            break;
        }
        case Edit::Cut:
        case Edit::Delete:
            if (count < 1 || n - count < shortest)
                return false;
            if (what == Edit::Cut)
                copyAudio (from, to);
            shown = join (nullptr, 0);
            structural = true;
            break;

        case Edit::Paste:
        {
            if (! hasClipboard())
                return false;
            // Audio from a sample at another rate keeps its pitch.
            const double ratio = clipboardRate / rawRate;
            const int length = std::max (1, (int) std::round (clipboard.getNumSamples() / ratio));
            juce::AudioBuffer<float> clip (clipboard.getNumChannels(), length);
            for (int ch = 0; ch < clip.getNumChannels(); ++ch)
                for (int i = 0; i < length; ++i)
                {
                    const double at = i * ratio;
                    const int a = std::min ((int) at, clipboard.getNumSamples() - 1), b = std::min (a + 1, clipboard.getNumSamples() - 1);
                    const float f = (float) (at - a);
                    clip.setSample (ch, i, clipboard.getSample (ch, a) * (1.0f - f) + clipboard.getSample (ch, b) * f);
                }
            shown = join (&clip, length);
            structural = true;
            break;
        }
        case Edit::Silence:
            if (count < 1)
                return false;
            for (int ch = 0; ch < channels; ++ch)
                shown.clear (ch, from, count);
            break;

        case Edit::Reverse:
            if (count < 2)
                return false;
            for (int ch = 0; ch < channels; ++ch)
                std::reverse (shown.getWritePointer (ch) + from, shown.getWritePointer (ch) + to);
            break;

        case Edit::FadeIn:
        case Edit::FadeOut:
            if (count < 2)
                return false;
            for (int i = 0; i < count; ++i)
            {
                // A smooth curve: it leaves and arrives without a corner.
                const float x = (float) i / (float) (count - 1);
                const float rise = std::sin (x * Dsp::pi * 0.5f);
                const float g = what == Edit::FadeIn ? rise * rise : 1.0f - rise * rise;
                for (int ch = 0; ch < channels; ++ch)
                    shown.getWritePointer (ch)[from + i] *= g;
            }
            break;

        case Edit::Normalize:
        case Edit::Gain:
        {
            if (count < 1)
                return false;
            float gain = Dsp::dbToGain (amount);
            if (what == Edit::Normalize)
            {
                float peak = 0.0f;
                for (int ch = 0; ch < channels; ++ch)
                    peak = std::max (peak, shown.getMagnitude (ch, from, count));
                if (peak <= 1.0e-6f)
                    return false;
                gain = Dsp::dbToGain (-0.1f) / peak;
            }
            for (int ch = 0; ch < channels; ++ch)
                shown.applyGain (ch, from, count, gain);
            break;
        }
        case Edit::SeamlessLoop:
        {
            // The loop crossfade, written into the audio: what precedes the loop start fades in
            // under the end of the loop, so the jump back lands on the same sound.
            const int a = (int) (std::min (paramValue (P::LoopStart), paramValue (P::LoopEnd)) * n);
            const int b = (int) (std::max (paramValue (P::LoopStart), paramValue (P::LoopEnd)) * n);
            const int fade = std::min ({ (int) (paramValue (P::LoopXfade) * 0.001f * rawRate), (b - a) / 2, a });
            if (fade < 16)
                return false;
            const auto before = shownAudio();
            for (int ch = 0; ch < channels; ++ch)
            {
                float* d = shown.getWritePointer (ch);
                const float* s = before.getReadPointer (ch);
                for (int i = 0; i < fade; ++i)
                {
                    const float w = (float) i / (float) fade * Dsp::pi * 0.5f;
                    d[b - fade + i] = s[b - fade + i] * std::cos (w) + s[a - fade + i] * std::sin (w);
                }
            }
            setParam (P::LoopXfade, 0.0f);      // done in the audio now
            break;
        }
    }

    // Back to the order of the file.
    if (uiSample->reversed)
        for (int ch = 0; ch < channels; ++ch)
            std::reverse (shown.getWritePointer (ch), shown.getWritePointer (ch) + shown.getNumSamples());

    installEdit (std::make_shared<const juce::AudioBuffer<float>> (std::move (shown)), structural);
    return true;
}

void ReanimaProcessor::installEdit (Audio audio, bool structural)
{
    Load load;
    rememberCurrentSample (load);
    edited = true;
    load.audio = audio;
    load.rate = rawRate;
    load.name = uiSample != nullptr ? uiSample->name : sampleFile.getFileNameWithoutExtension();
    load.reverse = paramPtrs[P::Reverse]->load() > 0.5f;
    load.applyDetected = false;
    load.edit = true;
    load.structural = structural;
    load.followDetected = envelopeIsDetected();
    if (uiSample != nullptr)
        load.follow = uiSample->following;
    rawAudio = std::move (audio);
    startLoad (std::move (load));
}

void ReanimaProcessor::rememberCurrentSample (Load& load)
{
    load.record = true;
    load.before = rawAudio;
    load.rateBefore = rawRate;
    load.nameBefore = uiSample != nullptr ? uiSample->name : juce::String();
    load.fileBefore = sampleFile;
    load.editedBefore = edited;
    load.nameRootBefore = nameRootHint.load();
    // another one still being read over it: what is replaced is the sample that plays, not that one
    if (arriving.active && arriving.replacing)
    {
        load.fileBefore = arriving.fileBefore;
        load.editedBefore = arriving.editedBefore;
        load.nameRootBefore = arriving.nameRootBefore;
    }
    // a project's, or one Deshacer brought back, still being analysed: it is the one replaced, with its own name and rate
    // (EST-05, EST-20, 27-12-2026: it was noted with those of the sample before, or not at all)
    else if (arriving.active)
    {
        if (arriving.audio == nullptr)
        {
            auto read = std::make_shared<juce::AudioBuffer<float>>();
            double rate = 0.0;
            bool ok = false;
            try { ok = (arriving.encoded.isNotEmpty() && decodeAudio (arriving.encoded, *read, rate)) || SampleAnalysis::loadFile (arriving.file, *read, rate); }
            catch (const std::exception&) {}
            if (ok)
            {
                const juce::ScopedLock lock (savedLock);
                arriving.audio = std::move (read);
                arriving.rate = rate;
            }
        }
        if (arriving.audio != nullptr)
        {
            load.before = arriving.audio;
            load.rateBefore = arriving.rate;
            load.nameBefore = arriving.name;
        }
    }
}

//==============================================================================
void ReanimaProcessor::noteUserChange() noexcept
{
    if (restoring)
        return;
    touched = true;
    tellHost = true;
    lastGesture = juce::Time::getMillisecondCounterHiRes();
}

void ReanimaProcessor::holdStroke (bool down) noexcept
{
    gestures += down ? 1 : -1;
    if (gestures.load() < 0)
        gestures = 0;
    noteUserChange();
}

void ReanimaProcessor::endOpenGestures()
{
    for (int i = 0; i < P::Count && i < getParameters().size(); ++i)
        if (gestureOpen[(size_t) i].load())
            getParameters()[i]->endChangeGesture();
    gestures = 0;
}

ReanimaProcessor::Props ReanimaProcessor::currentProps() const
{
    const auto& st = apvts.state;
    Props p;
    p.seq = st.getProperty ("seqPattern").toString();
    p.stepFx = st.getProperty ("stepFxPattern").toString();
    p.sliceMarks = st.getProperty ("sliceMarks").toString();
    p.sliceOrder = st.getProperty ("sliceOrder").toString();
    p.hitEdits = st.getProperty ("hitEdits").toString();
    p.presetName = st.getProperty ("presetName").toString();
    p.keySync = (bool) st.getProperty ("keySync", false);
    p.snapPinned = snapPinned();
    return p;
}

// Puts the state's texts back as a step had them: the same as setting them by hand, without a new step.
void ReanimaProcessor::applyProps (const Props& p)
{
    auto& st = apvts.state;
    const auto put = [&st] (const char* id, const juce::String& text)
    {
        if (text.isEmpty())
            st.removeProperty (id, nullptr);
        else
            st.setProperty (id, text, nullptr);
    };
    put ("seqPattern", p.seq);
    put ("stepFxPattern", p.stepFx);
    put ("sliceMarks", p.sliceMarks);
    put ("sliceOrder", p.sliceOrder);
    put ("hitEdits", p.hitEdits);
    put ("presetName", p.presetName);
    if (p.keySync)
        st.setProperty ("keySync", true, nullptr);
    else
        st.removeProperty ("keySync", nullptr);
    if (p.snapPinned != snapPinned())
        st.setProperty ("snapPinned", p.snapPinned, nullptr);
    arpPatternText = p.seq;
    arpPattern.write (StepSeq::Pattern::fromString (p.seq));
    stepFxText = p.stepFx;
    stepFxShared.write (StepFx::Pattern::fromString (p.stepFx));
    updateSlices();
}

void ReanimaProcessor::parameterGestureChanged (int index, bool starting)
{
    if (index >= 0 && index < P::Count)
        gestureOpen[(size_t) index] = starting;
    if (restoring)
        return;
    if (index >= 0 && index < P::Count && ! selfWriting)
    {
        if (index == P::Reverse)
            reverseGesture = starting;
        if (starting && freshLoading())
            movedMeanwhile[(size_t) index] = true;
    }
    if (starting && ! selfWriting)
        if (auto* param = dynamic_cast<juce::RangedAudioParameter*> (getParameters()[index]))
            for (const int id : { P::AmpA, P::AmpCurve, P::AmpD, P::AmpS, P::AmpFade })
                if (param->paramID == P::defs()[(size_t) id].id)
                    envelopeByHand = true;
    gestures += starting ? 1 : -1;
    if (gestures.load() < 0)
        gestures = 0;
    touched = true;
    lastGesture = juce::Time::getMillisecondCounterHiRes();
}

ReanimaProcessor::Curve ReanimaProcessor::currentCurve() const
{
    Curve c;
    for (size_t i = 0; i < c.size(); ++i)
        c[i] = droneCurve[i].load();
    return c;
}

// Once the hands are off the controls for a moment, what changed becomes one step. Changes
// nobody made by hand (automation, a project being opened) only move the starting point.
void ReanimaProcessor::commitHistory (bool atOnce)
{
    // Normally a step waits until loads end and knobs have been still for 250 ms (a drag is one step);
    // atOnce closes it right away, between two programmatic changes (two rolls of the dice).
    if (restoring || gestures.load() > 0
        || (! atOnce && (loading.load() || juce::Time::getMillisecondCounterHiRes() - lastGesture.load() < 250.0)))
        return;

    ParamSnapshot now;
    snapshot (now);
    const auto curve = currentCurve();
    const auto props = currentProps();

    if (extendLast && historyPos == (int) history.size() && ! history.empty())
    {
        history.back().after = now;
        history.back().curveAfter = curve;
        history.back().propsAfter = props;
    }
    else if (touched.load() && (now != committed || curve != committedCurve || props != committedProps))
    {
        Step step;
        step.before = committed;
        step.after = now;
        step.curveBefore = committedCurve;
        step.curveAfter = curve;
        step.propsBefore = committedProps;
        step.propsAfter = props;
        pushStep (std::move (step));
    }

    extendLast = false;
    touched = false;
    committed = now;
    committedCurve = curve;
    committedProps = props;
}

void ReanimaProcessor::pushStep (Step step)
{
    constexpr size_t maxSteps = 100;
    queuedSteps = 0;                // a new step: what was waiting to be undone or redone no longer applies
    history.resize ((size_t) historyPos);
    history.push_back (std::move (step));
    if (history.size() > maxSteps)
        history.erase (history.begin());
    // Each edit of the audio keeps a whole copy of the sample: 100 edits of a 2-minute stereo file held over 4 GB. The
    // oldest steps go while the copies the history alone keeps pass 512 MB (the last step is always kept).
    const auto audioHeld = [this]
    {
        std::vector<const juce::AudioBuffer<float>*> seen;
        size_t bytes = 0;
        for (const auto& st : history)
            for (const auto* a : { st.audioBefore.get(), st.audioAfter.get() })
                if (a != nullptr && std::find (seen.begin(), seen.end(), a) == seen.end())
                {
                    seen.push_back (a);
                    bytes += (size_t) a->getNumChannels() * (size_t) a->getNumSamples() * sizeof (float);
                }
        return bytes;
    };
    while (history.size() > 1 && audioHeld() > (size_t) 512 * 1024 * 1024)
        history.erase (history.begin());
    historyPos = (int) history.size();
}

bool ReanimaProcessor::undo()
{
    commitHistory (true);       // what was just done is the step to undo, even within 250 ms
    if (historyPos + queuedSteps <= 0)
        return false;
    // (08-12-2026) while a sample is being analysed (Reverse, a new sample) the step waits for it, instead of being lost
    if (loading.load() && ! analysisOnlyLoad.load())
    {
        --queuedSteps;
        return true;
    }
    restore (history[(size_t) --historyPos], false);
    return true;
}

bool ReanimaProcessor::redo()
{
    commitHistory (true);       // what was just done is the step to undo, even within 250 ms
    if (historyPos + queuedSteps >= (int) history.size())
        return false;
    if (loading.load() && ! analysisOnlyLoad.load())
    {
        ++queuedSteps;
        return true;
    }
    restore (history[(size_t) historyPos++], true);
    return true;
}

void ReanimaProcessor::restore (const Step& step, bool forward)
{
    const Diagnostics::Operation operation ("Deshacer o rehacer");
    Diagnostics::note (forward ? "Rehacer" : "Deshacer");
    dropDice();
    restoring = true;
    reverseRestored = step.before[P::Reverse] != step.after[P::Reverse];
    const auto& values = forward ? step.after : step.before;
    const auto& curve = forward ? step.curveAfter : step.curveBefore;

    // Only what this step changed goes back: what moved since (automation, say) stays.
    if (step.before[P::EnvMode] != step.after[P::EnvMode])
        knownEnvMode = (int) values[P::EnvMode];    // the mode comes back with its own envelope
    if (step.before[P::PlayMode] != step.after[P::PlayMode])
        knownPlayMode = (int) values[P::PlayMode];
    for (int i = 0; i < P::Count; ++i)
        if (step.before[(size_t) i] != step.after[(size_t) i])
            setParam (i, values[(size_t) i]);
    if (step.curveBefore != step.curveAfter)
        for (int i = 0; i < Drone::curvePoints; ++i)
            setDroneCurve (i, curve[(size_t) i]);

    const auto& audio = forward ? step.audioAfter : step.audioBefore;
    if (audio != nullptr && audio != rawAudio)
    {
        Load load;
        load.audio = audio;
        load.rate = forward ? step.rateAfter : step.rateBefore;
        load.name = forward ? step.nameAfter : step.nameBefore;
        load.reverse = values[P::Reverse] > 0.5f;
        load.applyDetected = false;
        sampleFile = forward ? step.fileAfter : step.fileBefore;
        edited = forward ? step.editedAfter : step.editedBefore;
        nameRootHint = forward ? step.nameRootAfter : step.nameRootBefore;
        rawAudio = audio;
        rawRate = load.rate;            // (with it: a load right after noted this sample at the rate of the other, EST-05)
        reverseRestored = false;        // (this analysis is in its direction already)
        startLoad (std::move (load));
    }
    else if (audio == nullptr && ! forward && step.audioAfter != nullptr)
        unloadSample();         // there was none before it

    // the state's texts (patterns, slices, hits, SYNC DAW, the name), after the parameters (the slices follow them)
    if (step.propsBefore != step.propsAfter)
        applyProps (forward ? step.propsAfter : step.propsBefore);

    snapshot (committed);
    committedCurve = currentCurve();
    committedProps = currentProps();
    touched = false;
    restoring = false;
    sendChangeMessage();
}

// The edited audio travels inside the project as FLAC (24 bit, lossless at that depth), scaled
// down first if an edit took it over full scale.
namespace
{
// FNV-1a over the text.
juce::int64 checkOf (const juce::String& text) noexcept
{
    juce::uint64 h = 14695981039346656037ull;
    for (const char* c = text.toRawUTF8(); *c != 0; ++c)
        h = (h ^ (juce::uint8) *c) * 1099511628211ull;
    return (juce::int64) h;
}
}

juce::String ReanimaProcessor::encodeAudio (const juce::AudioBuffer<float>& audio, double rate, const std::atomic<bool>* giveUp)
{
    float peak = 0.0f;
    for (int ch = 0; ch < audio.getNumChannels(); ++ch)
        peak = std::max (peak, audio.getMagnitude (ch, 0, audio.getNumSamples()));
    // Scaled only when it would not fit in 24-bit FLAC (a peak over full scale), and the scale written with every
    // digit (06-12-2026). Before: scaled from 0.999 and the scale written with 6 decimals, so a sample near full scale
    // came back a hair different (a loop's hits then cut a little elsewhere: -79 dB after a preset or project round trip).
    const float scale = peak > 1.0f ? peak : 1.0f;      // (a sample at exactly full scale: 1 step of 24 bits at those samples)

    juce::AudioBuffer<float> scaled (audio);
    scaled.applyGain (1.0f / scale);

    // A rate FLAC does not take (EST-24, 27-12-2026: 705.6 kHz, 88 201 Hz... were never kept in the project, and nothing was said):
    // written as 48 000, and its own next to the scale.
    const bool plainRate = rate == std::floor (rate) && rate < 655350.0 && (rate <= 65535.0 || std::fmod (rate, 10.0) == 0.0);
    juce::MemoryBlock block;
    {
        std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::MemoryOutputStream> (block, false);
        juce::FlacAudioFormat flac;
        const auto options = juce::AudioFormatWriterOptions().withSampleRate (plainRate ? rate : 48000.0).withNumChannels (audio.getNumChannels()).withBitsPerSample (24);
        auto writer = flac.createWriterFor (stream, options);
        if (writer == nullptr)
            return {};
        // Each sample to its 24-bit step by rounding, written as the writer's integers (06-12-2026): the reader gives back
        // exactly the same floats for any 16- or 24-bit sample. Through writeFromAudioSampleBuffer the floats were
        // truncated against a scale of 2^31-1 and read back against 2^31: every positive sample came back one step low,
        // and a loop's cuts in LOOP then fell a hair elsewhere (-82 dB after a project or preset was opened again).
        const int channels = scaled.getNumChannels(), chunk = 4096;
        std::vector<std::vector<int>> ints ((size_t) channels, std::vector<int> ((size_t) chunk));
        std::vector<const int*> pointers ((size_t) channels + 1, nullptr);
        for (int start = 0; start < scaled.getNumSamples(); start += chunk)
        {
            if (giveUp != nullptr && giveUp->load (std::memory_order_relaxed))
                return {};
            const int n = std::min (chunk, scaled.getNumSamples() - start);
            for (int c = 0; c < channels; ++c)
            {
                const float* x = scaled.getReadPointer (c, start);
                for (int i = 0; i < n; ++i)
                    ints[(size_t) c][(size_t) i] = juce::jlimit (-8388607, 8388607, juce::roundToInt ((double) x[i] * 8388608.0)) * 256;
                pointers[(size_t) c] = ints[(size_t) c].data();
            }
            if (! writer->write (pointers.data(), n))
                return {};
        }
    }
    const auto packed = block.toBase64Encoding();
    // "scale[@rate]#check:audio". The versions before read the scale up to the first letter that is not of a number.
    return juce::String::formatted ("%.9g", (double) scale) + (plainRate ? juce::String() : "@" + juce::String::formatted ("%.9g", rate))
         + "#" + juce::String::toHexString (checkOf (packed)) + ":" + packed;
}

// Whether the copy of the sample is the one that was saved (EST-29, 27-12-2026): FLAC fills what it cannot read with silence, and
// says nothing. Saved before this, there is no check: as it was.
bool ReanimaProcessor::isIntact (const juce::String& text)
{
    const int colon = text.indexOfChar (':'), mark = text.indexOfChar ('#');
    return mark < 0 || mark > colon || text.substring (mark + 1, colon) == juce::String::toHexString (checkOf (text.substring (colon + 1)));
}

void ReanimaProcessor::encodeInBackground()
{
    {
        const juce::ScopedLock lock (savedLock);
        if (savedFor == rawAudio)
            return;
    }
    loader.addJob ([this, audio = rawAudio, rate = rawRate]
    {
        auto text = encodeAudio (*audio, rate, &leaving);
        if (leaving)
            return;
        const juce::ScopedLock lock (savedLock);
        savedFor = audio;
        saved = std::move (text);
    });
}

// A sample for a project: ready from the background, or made now if a save comes first.
juce::String ReanimaProcessor::savedAudio (const Audio& audio, double rate)
{
    if (audio == nullptr)
        return {};
    const juce::ScopedLock lock (savedLock);
    if (savedFor != audio)
    {
        saved = encodeAudio (*audio, rate);
        savedFor = audio;
    }
    return saved;
}

void ReanimaProcessor::keepForSaving()
{
    if (changingSample > 0)
        return;
    const juce::ScopedLock lock (savedLock);
    Kept now { sampleFile, rawAudio, rawRate, uiSample != nullptr ? uiSample->name : sampleFile.getFileNameWithoutExtension(),
               edited, nameRootHint.load(), arriving };
    // (its file, read by a save before: not again)
    if (now.arriving.active && now.arriving.id == kept.arriving.id && now.arriving.audio == nullptr && now.arriving.encoded.isEmpty())
    {
        now.arriving.audio = kept.arriving.audio;
        now.arriving.rate = kept.arriving.rate;
    }
    kept = std::move (now);
}

// The sample inside a project's state. One still being analysed is the project's sample already (22-12-2026: a project
// saved, or copied by the host, before the analysis ended kept the sample before it, or none at all).
void ReanimaProcessor::writeSample (juce::ValueTree& state)
{
    if (juce::MessageManager::existsAndIsCurrentThread())
        keepForSaving();            // (the thread that changes them: as they are now)
    const juce::ScopedLock lock (savedLock);
    auto& arriving = kept.arriving;
    auto file = kept.file;
    auto audio = kept.audio;
    auto rate = kept.rate;
    auto name = kept.name;
    bool wasEdited = kept.edited;
    int nameRoot = kept.nameRoot;
    juce::String text;
    if (arriving.active)
    {
        if (arriving.audio == nullptr && arriving.encoded.isEmpty())
        {
            // only its file so far: read here, and kept for the next save
            auto read = std::make_shared<juce::AudioBuffer<float>>();
            if (SampleAnalysis::loadFile (arriving.file, *read, arriving.rate))
                arriving.audio = std::move (read);
        }
        if (arriving.audio != nullptr || arriving.encoded.isNotEmpty())
        {
            audio = arriving.audio;
            rate = arriving.rate;
            name = arriving.name;
            text = arriving.encoded;
            if (arriving.fresh)
            {
                // what is set when its analysis ends is set when the project opens
                state.setProperty ("sampleFresh", true, nullptr);
                for (const auto* id : { "sliceMarks", "sliceOrder", "hitEdits" })
                    state.removeProperty (id, nullptr);
            }
            if (arriving.applyDetected)
                state.setProperty ("sampleDetect", true, nullptr);
        }
        else if (arriving.replacing)
        {
            // it cannot be read: the one that plays stays
            file = arriving.fileBefore;
            wasEdited = arriving.editedBefore;
            nameRoot = arriving.nameRootBefore;
        }
        else
            audio = nullptr;        // a project's sample that is not where it was: its path is kept
    }
    state.setProperty ("samplePath", file.getFullPathName(), nullptr);
    if (text.isEmpty())
        text = savedAudio (audio, rate);
    if (text.isEmpty())
        return;
    state.setProperty ("sampleAudio", text, nullptr);
    state.setProperty ("sampleName", name, nullptr);
    state.setProperty ("sampleEdited", wasEdited, nullptr);
    state.setProperty ("nameRootHint", nameRoot, nullptr);
}

bool ReanimaProcessor::decodeAudio (const juce::String& text, juce::AudioBuffer<float>& audio, double& rate)
{
    const float scale = text.upToFirstOccurrenceOf (":", false, false).getFloatValue();
    const auto packed = text.fromFirstOccurrenceOf (":", false, false);
    // It begins with its size in bytes. One the text could not hold is damage, and that memory is not even asked for (27-12-2026).
    const juce::int64 bytes = packed.upToFirstOccurrenceOf (".", false, false).getLargeIntValue();
    juce::MemoryBlock block;
    if (! std::isfinite (scale) || scale <= 0.0f || bytes <= 0 || bytes > packed.length() || ! block.fromBase64Encoding (packed))
        return false;

    juce::FlacAudioFormat flac;
    std::unique_ptr<juce::AudioFormatReader> reader (flac.createReaderFor (new juce::MemoryInputStream (block, true), true));
    if (reader == nullptr || reader->lengthInSamples <= 0 || reader->lengthInSamples > std::numeric_limits<int>::max()
        || ! SampleAnalysis::isUsableRate (reader->sampleRate))
        return false;

    const int channels = (int) std::min<unsigned> (2u, reader->numChannels);
    audio.setSize (channels, (int) reader->lengthInSamples);
    audio.clear();
    if (! reader->read (&audio, 0, audio.getNumSamples(), 0, true, channels > 1))
        return false;
    audio.applyGain (scale);
    SampleAnalysis::onlyNumbers (audio);
    const auto head = text.upToFirstOccurrenceOf (":", false, false);
    const double own = head.contains ("@") ? head.fromFirstOccurrenceOf ("@", false, false).getDoubleValue() : 0.0;
    rate = SampleAnalysis::isUsableRate (own) ? own : reader->sampleRate;
    return true;
}

void ReanimaProcessor::parameterChanged (const juce::String& id, float)
{
    if (id == P::defs()[P::Reverse].id)
        reverseBy = selfWriting || restoring ? ByItself : reverseGesture ? ByHand : ByHost;
    // may be called from the audio thread, where a message to the window's thread allocates: the timer sends it (AUD-08)
    if (juce::MessageManager::existsAndIsCurrentThread())
        triggerAsyncUpdate();
    else
        engineChoiceMoved = true;
}

void ReanimaProcessor::handleAsyncUpdate()
{
    std::unique_ptr<Load> done;
    {
        const juce::ScopedLock lock (finishedLock);
        done = std::move (finished);
    }
    if (done != nullptr)
        finishLoad (*done);
    installUpgrade();
    finishDice();
    serviceShots();         // a slice of Trozo ONE SHOT analysed: playable at once
    // Deshacer / Rehacer asked for while the analysis ran: now, one after another (each may start another analysis)
    while (queuedSteps != 0 && ! loading.load())
    {
        const bool back = queuedSteps < 0;
        queuedSteps += back ? 1 : -1;
        if (back ? historyPos > 0 : historyPos < (int) history.size())
            restore (history[(size_t) (back ? --historyPos : historyPos++)], ! back);
    }

    // Switching between one shot and loop by hand: a loop starts at once and stops quickly (Ataque and
    // Release are its fades); back to one shot, the sample's own envelope.
    const int playMode = (int) paramPtrs[P::PlayMode]->load();
    if (playMode != knownPlayMode)
    {
        knownPlayMode = playMode;
        if (paramValue (P::EnvLock) < 0.5f && ! restoring)
        {
            if (playMode == P::PlayLoop)
                applyLoopGate();
            else if (uiSample != nullptr && (int) paramValue (P::EnvMode) != P::EnvSynth)
                applyDetected (*uiSample);
        }
    }

    // Switching the ADSR mode changes only how the envelope is played (29-11-2026): every knob stays where it is, in
    // both directions, as many times as it is switched. Before, each mode moved the knobs to where it starts from
    // (Sintetizador to its ADSR, Remodelar to the detected one): the knobs jumped, and in engine E, where the mode itself
    // does nothing, that jump was all that was heard. "Detectado" still brings the detected envelope back by hand.
    knownEnvMode = (int) paramPtrs[P::EnvMode]->load();

    if (loading.load() || uiSample == nullptr || rawAudio == nullptr)
        return;

    // Reverse needs a new analysis; so does leaving engine A with a sample analysed only for it.
    const bool reverse = paramPtrs[P::Reverse]->load() > 0.5f;
    const bool reversing = wantedReverse != reverse;
    // (and so do the engines of now for a sample analysed for those of before, or the other way round)
    if (! reversing && ((uiSample->forAllEngines && uiSample->modern == wantsModern()) || ! needsAllEngines()))
        return;

    Load load;
    load.audio = rawAudio;
    load.rate = rawRate;
    load.name = uiSample->name;
    load.reverse = reverse;
    // The envelope and Inicio detected in the new direction: all of them when the user turns the sample round; after a preset
    // or the dice, those they did not set (EST-01, 27-12-2026: «Al revés» asked for a Release of 800 ms and got 20); after
    // Deshacer or Rehacer none, they bring theirs (EST-02); and the host's automation leaves every control as it is (LIVE-01).
    const int by = reverseBy.load();
    load.byHost = reversing && by == ByHost;
    load.applyDetected = reversing && ! load.byHost && ! std::exchange (reverseRestored, false);
    load.keepOwn = load.applyDetected && by == ByItself;
    load.sameSound = ! reversing;       // only the other engines' part of the analysis is new
    load.inPlace = true;
    startLoad (std::move (load));
}

bool ReanimaProcessor::needsAllEngines() const
{
    const int mode = (int) paramPtrs[P::Engine]->load();
    return mode != P::EngineRebuild && mode != P::EngineGranular;
}

//==============================================================================
void ReanimaProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    state.setProperty ("stateVersion", currentStateVersion, nullptr);
    // a value a host sent that is not a number is not written into the project (opening one already mends it, 29-12-2026)
    for (auto child : state)
        if (child.hasProperty ("value") && ! std::isfinite ((float) (double) child.getProperty ("value")))
            if (const auto* param = apvts.getParameter (child.getProperty ("id").toString()))
                child.setProperty ("value", param->convertFrom0to1 (param->getDefaultValue()), nullptr);

    // The sample travels inside the project: it opens the same on any computer.
    writeSample (state);

    // Every digit a float needs (with 2 decimals, a project opened again had its drawn curve moved by up to 0.005 dB).
    juce::StringArray curve;
    for (const auto& point : droneCurve)
        curve.add (juce::String::formatted ("%.9g", (double) point.load()));
    state.setProperty ("droneCurve", curve.joinIntoString (","), nullptr);
    if (auto xml = state.createXml())
        copyXmlToBinary (*xml, destData);
}

//==============================================================================
juce::File ReanimaProcessor::getPresetFolder() const
{
    if (presetFolder != juce::File())
        return presetFolder;
    return juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("Blackpanda/Reanima/Presets");
}

bool ReanimaProcessor::deletePreset (const juce::File& file)
{
    if (! file.existsAsFile() || ! file.hasFileExtension (presetExtension) || file.getParentDirectory() != getPresetFolder())
        return false;
    return file.moveToTrash() || file.deleteFile();
}

juce::Array<juce::File> ReanimaProcessor::getPresets() const
{
    auto files = getPresetFolder().findChildFiles (juce::File::findFiles, false, juce::String ("*") + presetExtension);
    files.sort();
    return files;
}

namespace
{
// What belongs to a sample and not to a sound: a settings-only preset leaves it as the loaded sample has it.
constexpr int sampleBoundParams[] = { P::StartPos, P::EndPos, P::LoopStart, P::LoopEnd, P::SliceStart, P::LoopBeats, P::LoopBpm };
const char* const sampleBoundProperties[] = { "hitEdits", "sliceOrder", "sliceMarks" };
const char* const sampleAttributes[] = { "sampleAudio", "sampleName", "sampleEdited", "nameRootHint", "samplePath", "samplePrint" };

ReanimaProcessor::PresetKind kindOf (const juce::XmlElement& xml)
{
    const auto kind = xml.getStringAttribute ("presetKind");
    if (kind == "ajustes")
        return ReanimaProcessor::PresetKind::Settings;
    if (kind == "sample")
        return ReanimaProcessor::PresetKind::WithSample;
    // saved before 06-12-2026: the whole state, its sample inside when one was loaded
    return xml.getStringAttribute ("sampleAudio").isNotEmpty() || xml.getStringAttribute ("samplePath").isNotEmpty()
               ? ReanimaProcessor::PresetKind::WithSample : ReanimaProcessor::PresetKind::Settings;
}
}

bool ReanimaProcessor::savePreset (const juce::String& name, bool withSample)
{
    auto clean = juce::File::createLegalFileName (name.trim());
    while (clean.contains ("  "))
        clean = clean.replace ("  ", " ");
    if (clean.isEmpty())
        return false;

    const auto folder = getPresetFolder();
    if (! folder.createDirectory())
        return false;

    const auto nameBefore = apvts.state.getProperty ("presetName");
    apvts.state.setProperty ("presetName", clean, nullptr);
    // not saved: the name it had, not that of a preset that does not exist (EST-15, 27-12-2026)
    bool saved = false;
    const juce::ScopeGuard nameBack { [&]
    {
        if (saved)
            return;
        if (nameBefore.isVoid())
            apvts.state.removeProperty ("presetName", nullptr);
        else
            apvts.state.setProperty ("presetName", nameBefore, nullptr);
    } };
    juce::MemoryBlock state;
    getStateInformation (state);
    const auto xml = getXmlFromBinary (state.getData(), (int) state.getSize());
    if (xml == nullptr)
        return false;
    xml->removeAttribute ("welcomeShown");      // of this instance, not of the preset
    xml->removeAttribute ("ownValues");         // and so is what the user had before a factory preset
    xml->removeAttribute ("sampleFresh");       // a preset's settings are the ones there are
    xml->removeAttribute ("sampleDetect");
    const bool sample = withSample && xml->getStringAttribute ("sampleAudio").isNotEmpty();
    if (sample)
    {
        // the print of the file's audio: the sample can be found again by it if the preset ever lacks its audio
        if (const auto print = sampleFile.existsAsFile() ? Catalog::printOfFile (sampleFile) : 0; print != 0)
            xml->setAttribute ("samplePrint", juce::String ((juce::int64) print));
    }
    else
    {
        for (const auto* id : sampleAttributes)
            xml->removeAttribute (id);
        for (const auto* id : sampleBoundProperties)
            xml->removeAttribute (id);
    }
    // The kind first among the attributes: the menu tells the two apart by reading only the start of the file.
    juce::XmlElement out (xml->getTagName());
    out.setAttribute ("presetKind", sample ? "sample" : "ajustes");
    for (int a = 0; a < xml->getNumAttributes(); ++a)
        out.setAttribute (xml->getAttributeName (a), xml->getAttributeValue (a));
    for (auto* child : xml->getChildIterator())
        out.addChildElement (new juce::XmlElement (*child));
    saved = wholefile::replace (folder.getChildFile (clean + presetExtension), out);
    return saved;
}

namespace
{
juce::String cleanPresetName (const juce::String& name)
{
    auto clean = juce::File::createLegalFileName (name.trim());
    while (clean.contains ("  "))
        clean = clean.replace ("  ", " ");
    return clean.trim();
}
const juce::String& settingsSuffix()   { static const auto s = P::u8 (" — Parámetros"); return s; }
const juce::String& withSampleSuffix() { static const auto s = P::u8 (" — Parámetros + Sample"); return s; }
}

juce::String ReanimaProcessor::presetBaseName (const juce::String& name)
{
    auto base = name.trim();
    for (const auto* suffix : { &withSampleSuffix(), &settingsSuffix() })
        if (base.endsWith (*suffix))
            return base.dropLastCharacters (suffix->length()).trim();
    return base;
}

juce::String ReanimaProcessor::presetVersionName (const juce::String& base, bool withSample)
{
    // (cut here, not by the file's 128 letters: that took off the end that tells the two versions apart. EST-14, 27-12-2026)
    return cleanPresetName (presetBaseName (base)).substring (0, 100).trim() + (withSample ? withSampleSuffix() : settingsSuffix());
}

juce::Array<juce::File> ReanimaProcessor::presetVersionFiles (const juce::String& base, bool settingsOnly, bool withSample) const
{
    juce::Array<juce::File> files;
    if (cleanPresetName (presetBaseName (base)).isEmpty())
        return files;
    if (settingsOnly)
        files.add (getPresetFolder().getChildFile (presetVersionName (base, false) + presetExtension));
    if (withSample)
        files.add (getPresetFolder().getChildFile (presetVersionName (base, true) + presetExtension));
    return files;
}

bool ReanimaProcessor::savePresetVersions (const juce::String& base, bool settingsOnly, bool withSample, juce::StringArray* written)
{
    if (cleanPresetName (presetBaseName (base)).isEmpty() || (! settingsOnly && ! withSample))
        return false;
    bool ok = true;
    // the settings first: the instance is left named after the last saved, the whole sound when both are
    if (settingsOnly)
    {
        const auto name = presetVersionName (base, false);
        if (savePreset (name, false))
        {
            if (written != nullptr)
                written->add (name);
        }
        else
            ok = false;
    }
    if (withSample)
    {
        const auto name = presetVersionName (base, true);
        if (hasSampleLoaded() && savePreset (name, true))
        {
            if (written != nullptr)
                written->add (name);
        }
        else
            ok = false;
    }
    return ok;
}

ReanimaProcessor::PresetKind ReanimaProcessor::presetKindOf (const juce::File& file)
{
    juce::FileInputStream in (file);
    if (! in.openedOk())
        return PresetKind::WithSample;
    juce::MemoryBlock head;
    in.readIntoMemoryBlock (head, 32768);
    const auto text = head.toString();
    if (text.contains ("presetKind=\"ajustes\""))
        return PresetKind::Settings;
    if (text.contains ("presetKind=\"sample\""))
        return PresetKind::WithSample;
    return text.contains ("sampleAudio=\"") || (text.contains ("samplePath=\"") && ! text.contains ("samplePath=\"\""))
               ? PresetKind::WithSample : PresetKind::Settings;
}

bool ReanimaProcessor::loadPreset (const juce::File& file, PresetLoad* result)
{
    // while a new sample is analysed: now, on what sounds, and again on that sample once it is in (EST-04, 27-12-2026)
    const juce::ScopeGuard again { [this, file, fresh = freshLoading(), id = latestLoad.load()]
    {
        if (fresh && freshLoading() && latestLoad.load() == id)        // (a preset with a sample of its own takes its place)
            chosenMeanwhile = [this, file] { loadPreset (file); };
    } };
    PresetLoad found;
    auto xml = juce::XmlDocument::parse (file);
    if (xml == nullptr || ! xml->hasTagName (apvts.state.getType()))
    {
        if (result != nullptr)
            *result = found;
        return false;
    }

    // A sample named by its path only (no audio inside) that is not there: its settings go on the loaded sample, which
    // stays; never another sample in its place without saying so.
    auto kind = kindOf (*xml);
    if (kind == PresetKind::WithSample && xml->getStringAttribute ("sampleAudio").isEmpty())
    {
        const juce::File path (xml->getStringAttribute ("samplePath"));
        if (! path.existsAsFile())
        {
            found.sampleMissing = true;
            found.samplePath = path;
            found.sampleName = xml->getStringAttribute ("sampleName", path.getFileNameWithoutExtension());
            found.samplePrint = (juce::uint64) xml->getStringAttribute ("samplePrint").getLargeIntValue();
            for (const auto* id : sampleAttributes)
                xml->removeAttribute (id);
            kind = PresetKind::Settings;
        }
    }

    // A settings-only preset: what belongs to the loaded sample stays.
    std::array<float, std::size (sampleBoundParams)> keptParams {};
    std::array<juce::var, std::size (sampleBoundProperties)> keptProperties;
    const bool settingsOnly = kind == PresetKind::Settings;
    if (settingsOnly)
    {
        for (size_t k = 0; k < keptParams.size(); ++k)
            keptParams[k] = paramValue (sampleBoundParams[k]);
        for (size_t k = 0; k < keptProperties.size(); ++k)
            keptProperties[k] = apvts.state.getProperty (sampleBoundProperties[k]);
        for (const auto* id : sampleBoundProperties)
            xml->removeAttribute (id);
    }

    dropDice();
    commitHistory (true);       // what was done just before is its own step, not part of the preset's
    xml->setAttribute ("presetName", file.getFileNameWithoutExtension());
    xml->removeAttribute ("presetKind");
    xml->removeAttribute ("samplePrint");
    juce::MemoryBlock state;
    copyXmlToBinary (*xml, state);
    const bool pinned = snapPinned(), welcomed = welcomeShown(), synced = keySync();
    const auto tuned = apvts.state.getProperty ("liveA4");
    presetLoading = true;           // a preset is a step of the history; a project being opened is not
    setStateInformation (state.getData(), (int) state.getSize());
    presetLoading = false;
    apvts.state.setProperty ("snapPinned", pinned, nullptr);       // the user's, not the preset's
    apvts.state.setProperty ("welcomeShown", welcomed, nullptr);   // the instance's, not the preset's
    if (tuned.isVoid())                                             // the project's, too
        apvts.state.removeProperty ("liveA4", nullptr);
    else
        apvts.state.setProperty ("liveA4", tuned, nullptr);
    if (synced)                                                     // the project's (SYNC DAW), not the preset's
        apvts.state.setProperty ("keySync", true, nullptr);
    else
        apvts.state.removeProperty ("keySync", nullptr);
    if (settingsOnly)
    {
        for (size_t k = 0; k < keptParams.size(); ++k)
            setParam (sampleBoundParams[k], keptParams[k]);
        for (size_t k = 0; k < keptProperties.size(); ++k)
            if (! keptProperties[k].isVoid())
                apvts.state.setProperty (sampleBoundProperties[k], keptProperties[k], nullptr);
    }
    if (pinned)
        setParam (P::SnapC, 1.0f);
    touched = true;
    found.ok = true;
    if (result != nullptr)
        *result = found;
    return true;
}

bool ReanimaProcessor::loadPresetWithSample (const juce::File& preset, const juce::File& sample)
{
    auto xml = juce::XmlDocument::parse (preset);
    if (xml == nullptr || ! xml->hasTagName (apvts.state.getType()) || ! sample.existsAsFile())
        return false;
    // as if it had been saved with this file: the sample loaded from it, every setting of the preset with it
    xml->removeAttribute ("sampleAudio");
    xml->removeAttribute ("sampleEdited");
    xml->setAttribute ("samplePath", sample.getFullPathName());
    // another file than the one it was made with: its own name, not the old one's (EST-16, 27-12-2026)
    if (const auto print = (juce::uint64) xml->getStringAttribute ("samplePrint").getLargeIntValue(); print == 0 || print != Catalog::printOfFile (sample))
        xml->setAttribute ("sampleName", sample.getFileNameWithoutExtension());
    xml->setAttribute ("presetKind", "sample");
    const auto temp = juce::File::createTempFile (presetExtension);
    if (! xml->writeTo (temp))
        return false;
    const auto name = preset.getFileNameWithoutExtension();
    const bool ok = loadPreset (temp);
    temp.deleteFile();
    apvts.state.setProperty ("presetName", name, nullptr);
    return ok;
}

juce::String ReanimaProcessor::shownPresetName (const juce::String& name)
{
    const auto prefix = P::u8 ("Fábrica · ");
    return name.startsWith (prefix) ? name.substring (prefix.length()) : name;
}

juce::String ReanimaProcessor::factoryPresetName (int index)
{
    return P::u8 ("Fábrica · ") + P::u8 (Factory::presets()[(size_t) index].name);
}

namespace
{
// The user's, not a preset's: Graves mono, and the key of the song (its three controls together).
constexpr int ownParams[] = { P::MonoBass, P::KeySource, P::KeyRoot, P::KeyScale };
}

// "ownValues", in the state: for each control a preset moved, what the user had and what the preset put. A control moved
// since (or brought back by Deshacer) is the user's again as it is.
void ReanimaProcessor::giveBackOwn (ParamSnapshot& p) const
{
    std::array<bool, std::size (ownParams)> held {};
    std::array<float, std::size (ownParams)> users {};
    for (const auto& entry : juce::StringArray::fromTokens (apvts.state.getProperty ("ownValues").toString(), ";", ""))
    {
        const auto part = juce::StringArray::fromTokens (entry, ":", "");
        for (size_t k = 0; k < std::size (ownParams); ++k)
            if (part.size() == 3 && part[0] == P::defs()[(size_t) ownParams[k]].id && std::isfinite (part[1].getFloatValue())
                && SynthEngine::sameValue (p[(size_t) ownParams[k]], part[2].getFloatValue()))
            {
                held[k] = true;
                users[k] = part[1].getFloatValue();
            }
    }
    if (held[0])
        p[(size_t) ownParams[0]] = users[0];
    if (held[1] && held[2] && held[3])          // one of the three moved by the user: the key is the user's as it stands
        for (size_t k = 1; k < 4; ++k)
            p[(size_t) ownParams[k]] = users[k];
}

void ReanimaProcessor::keepOwn (const ParamSnapshot& own)
{
    const auto entry = [&] (int i) { return juce::String (P::defs()[(size_t) i].id) + ":" + juce::String::formatted ("%.9g", (double) own[(size_t) i]) + ":"
                                            + juce::String::formatted ("%.9g", (double) paramValue (i)); };
    juce::StringArray text;
    if (paramValue (ownParams[0]) != own[(size_t) ownParams[0]])
        text.add (entry (ownParams[0]));
    bool key = false;
    for (size_t k = 1; k < 4; ++k)
        key = key || paramValue (ownParams[k]) != own[(size_t) ownParams[k]];
    for (size_t k = 1; k < 4 && key; ++k)
        text.add (entry (ownParams[k]));
    if (text.isEmpty())
        apvts.state.removeProperty ("ownValues", nullptr);
    else
        apvts.state.setProperty ("ownValues", text.joinIntoString (";"), nullptr);
}

// Everything goes back to its default except what belongs to the sample (its start, end, loop and
// detected envelope) and to the mix (volume, pan, mono); then the template sets its own values.
void ReanimaProcessor::applyFactoryPreset (int index)
{
    const Diagnostics::Operation operation ("Poner un preset");
    Diagnostics::note ("Preset de Reanima", index);
    const auto& preset = Factory::presets()[(size_t) juce::jlimit (0, (int) Factory::presets().size() - 1, index)];
    dropDice();
    commitHistory (true);       // what was done just before is its own step, not part of the preset's
    ParamSnapshot own;
    snapshot (own);
    giveBackOwn (own);
    for (const int i : ownParams)
        if (own[(size_t) i] != paramValue (i))
            setParam (i, own[(size_t) i]);
    applySetup (preset.values, preset.effects, preset.fx, false);
    // its ARP · SEQ and STEP FX patterns (06-12-2026). An ARP preset sets its mode, rhythm and lanes; what the preset
    // itself lists of ARP still wins. A preset that turns ARP on without naming one plays the plain pattern, as it
    // always has on a fresh instance (not whatever pattern was left from before).
    if (preset.arp != nullptr)
    {
        applyArpPreset (PatternPresets::findArp (juce::String::fromUTF8 (preset.arp)));
        for (const auto& v : preset.values)
            if (v.param >= P::ArpOn && v.param <= P::ArpDensity)
                setParam (v.param, v.value);
    }
    else if (paramValue (P::ArpOn) > 0.5f)
        setSeqPattern (StepSeq::Pattern());
    if (preset.stepFx != nullptr)
        applyStepFxPreset (PatternPresets::findStepFx (juce::String::fromUTF8 (preset.stepFx)));
    knownEnvMode = (int) paramValue (P::EnvMode);     // the template's ADSR is not replaced
    knownPlayMode = (int) paramValue (P::PlayMode);
    apvts.state.setProperty ("presetName", factoryPresetName (index), nullptr);
    keepOwn (own);
    if (freshLoading())         // and again once the sample being analysed is in (EST-04)
        chosenMeanwhile = [this, index] { applyFactoryPreset (index); };
    sendChangeMessage();
}

// A preset or the dice. Snap a C is the user's while pinned; Fijar ADSR keeps the envelope for the dice.
// get, set, setType: the live parameters (applySetup), or a roll being tried away from them (DiceJob).
namespace
{
template <class Get, class Set, class Type>
void setupWith (Get&& get, Set&& set, Type&& setType, const SampleData* sample, bool pinned,
                const std::vector<Factory::Setting>& values, const std::vector<std::pair<int, float>>& effects,
                const std::vector<Factory::FxSetting>& fx, bool keepEnvelope)
{
    constexpr int keep[] = { P::StartPos, P::EndPos, P::LoopStart, P::LoopEnd, P::Volume, P::Width, P::MonoOut, P::EnvLock,
                             P::AmpA, P::AmpCurve, P::AmpD, P::AmpS, P::AmpFade, P::AmpR, P::TransientMs, P::MonoBass,
                             P::PlayMode, P::LoopWarp, P::LoopSync, P::LoopBeats, P::LoopAlgo,
                             P::LoopKind, P::LoopBpm, P::SliceBy, P::SliceDivision, P::SliceSensitivity, P::SliceStart,
                             P::LoopPlay, P::SliceThru, P::SliceFade, P::LoopHitEnv, P::SliceShot, P::SliceShotPick, P::SliceShotHold,
                             // how the player plays (29-11-2026): the pedal's controller and the notes moved to the key
                             P::ExprCC, P::KeySnap, P::ChordSnap, P::ArpChords, P::LiveTuning, P::SampleAuto,
                             // the key of the song: a preset or the dice play in it (one that names a key still sets it)
                             P::KeySource, P::KeyRoot, P::KeyScale };
    constexpr int envelope[] = { P::EnvMode, P::AmpA, P::AmpCurve, P::AmpD, P::AmpS, P::AmpFade, P::AmpR };
    const auto kept = [&] (int i)
    {
        return std::find (std::begin (keep), std::end (keep), i) != std::end (keep)
            || (keepEnvelope && std::find (std::begin (envelope), std::end (envelope), i) != std::end (envelope));
    };

    // how the player plays live (13-12-2026): Directo stays; otherwise the limiter goes back on (16-12-2026: one
    // choice now, as the two switches did before)
    const bool direct = P::limiterModeOf (get (P::MstLimiter)) == P::LimiterDirect;
    for (int i = 0; i < P::FxSlotBase; ++i)
        if (! kept (i))
            set (i, P::defs()[(size_t) i].def);
    if (direct)
        set (P::MstLimiter, (float) P::LimiterDirect);
    if (sample != nullptr && ! keepEnvelope)
        detectedWith (set, *sample);

    for (const auto& [param, v] : values)
        if (! (keepEnvelope && kept (param)) && param != P::SnapC)
            set (param, v);
    // Snap a C: pinned by the user, always on; otherwise as the preset says.
    float snap = 0.0f;
    for (const auto& [param, v] : values)
        if (param == P::SnapC)
            snap = v;
    set (P::SnapC, pinned ? 1.0f : snap);

    for (int slot = 0; slot < P::numFxSlots; ++slot)
        if (get (P::fxType (slot)) > 0.5f)
            setType (slot, Fx::Empty);
    int slot = 0;
    for (const auto& [type, mix] : effects)
    {
        setType (slot, type);
        set (P::fxMix (slot), mix);
        ++slot;
    }
    for (const auto& e : fx)
    {
        setType (e.slot, e.type);
        set (P::fxMix (e.slot), e.mix);
        const auto& spec = Fx::spec (e.type);
        for (const auto& [k, v] : e.params)
            if (k >= 0 && k < (int) spec.params.size() && k < P::fxParamsPerSlot)
                set (P::fxParam (e.slot, k), Fx::toNorm (spec.params[(size_t) k], v));
    }
}
}

void ReanimaProcessor::applySetup (const std::vector<Factory::Setting>& values, const std::vector<std::pair<int, float>>& effects,
                                   const std::vector<Factory::FxSetting>& fx, bool keepEnvelope)
{
    setupWith ([this] (int i) { return paramValue (i); }, [this] (int i, float v) { setParam (i, v); },
               [this] (int slot, int type) { setFxSlotType (slot, type); }, uiSample.get(), snapPinned(), values, effects, fx, keepEnvelope);
}

void ReanimaProcessor::setSnapPreference (bool on)
{
    apvts.state.setProperty ("snapPinned", on, nullptr);
    setParam (P::SnapC, on ? 1.0f : 0.0f);
}

// A note of the middle of the keyboard played now on a copy of the engine, with the effects: how loud it is
// (RMS over the note) and its peak.
std::pair<float, float> ReanimaProcessor::measure (float* loudest, bool chord, float* monoLoss) const
{
    ParamSnapshot p;
    snapshot (p);
    return measureOf (uiSample, p, seqPattern(), stepFxPattern(), nullptr, loudest, chord, monoLoss);
}

// Any thread. cancel (may be null): set, it gives up at the next block and answers silence.
std::pair<float, float> ReanimaProcessor::measureOf (const std::shared_ptr<const SampleData>& s, const ParamSnapshot& settings,
                                                     const StepSeq::Pattern& pattern, const StepFx::Pattern& stepFx,
                                                     const std::atomic<bool>* cancel, float* loudest, bool chord, float* monoLoss, bool whole, double ahead) const
{
    if (s == nullptr)
        return { -200.0f, -200.0f };
    ParamSnapshot p = settings;
    settledSections (p);        // as it sounds, with the tabs switched off left out
    const double rate = 48000.0;
    constexpr int block = 512;
    const auto engineCopy = std::make_unique<SynthEngine>();    // not on the stack: it is large, and a host's is small
    auto& e = *engineCopy;
    e.withoutWorker();
    e.prepare (rate);
    e.setSample (s);
    e.prepareFx (p);
    e.stepFxPattern = stepFx;          // STEP FX as set (07-12-2026: it was left out of the measure)
    // ARP · SEQ as set, on a chord (07-12-2026: it was left out of the measure too); off, the single note as always
    const auto seq = seqSettings (p, false);
    StepSeq::Player player;
    player.prepare (rate);
    player.setSeed (1);
    juce::MidiBuffer arpOut;
    juce::AudioBuffer<float> b (2, block);
    double sum = 0.0;
    float peak = 0.0f;
    // whole: 8 s, a note a second and then a chord held: what a lane that takes several bars to rise, or an echo that builds
    // up, comes to (the STEP FX die, 29-12-2026)
    const int blocks = (int) ((whole ? 8.0 : 2.0) * rate / block), off = (int) (1.4 * rate / block);
    const auto at = [rate] (double seconds) { return (int) (seconds * rate / block); };
    std::vector<double> energy ((size_t) blocks, 0.0);
    double midSum = 0.0;
    // ahead: the steps are this far into their cycle when the first note comes (they run on their own between notes)
    for (int k = at (ahead); --k >= 0 && (cancel == nullptr || ! cancel->load (std::memory_order_relaxed));)
    {
        juce::MidiBuffer none;
        b.clear();
        e.process (b, none, p, 120.0);
    }
    for (int k = 0; k < blocks; ++k)
    {
        if (cancel != nullptr && cancel->load (std::memory_order_relaxed))
            return { -200.0f, -200.0f };
        juce::MidiBuffer midi;
        for (const int note : seq.on || chord || (whole && k >= at (4.0)) ? std::initializer_list<int> { 60, 64, 67 } : std::initializer_list<int> { 60 })
        {
            if (whole)
            {
                for (int second = 1; second <= 4; ++second)
                    if (k == at (second) && (note == 60 || seq.on || chord))
                        midi.addEvent (juce::MidiMessage::noteOff (1, note), 0);
                for (int second = 0; second <= 4; ++second)
                    if (k == at (second))
                        midi.addEvent (juce::MidiMessage::noteOn (1, note, 0.8f), 1);
                if (k == at (7.5))
                    midi.addEvent (juce::MidiMessage::noteOff (1, note), 0);
                continue;
            }
            if (k == 0)
                midi.addEvent (juce::MidiMessage::noteOn (1, note, 0.8f), 0);
            if (k == off)
                midi.addEvent (juce::MidiMessage::noteOff (1, note), 0);
        }
        if (seq.on)
        {
            arpOut.clear();
            player.process (midi, arpOut, block, seq, pattern, false, 0.0, 120.0);
            midi.swapWith (arpOut);
        }
        b.clear();
        e.process (b, midi, p, 120.0);
        double here = 0.0;
        for (int c = 0; c < 2; ++c)
        {
            const float* x = b.getReadPointer (c);
            for (int i = 0; i < block; ++i)
                here += (double) x[i] * x[i];
        }
        if (monoLoss != nullptr)
        {
            const float* l = b.getReadPointer (0);
            const float* r = b.getReadPointer (1);
            for (int i = 0; i < block; ++i)
                midSum += 0.25 * ((double) l[i] + r[i]) * ((double) l[i] + r[i]);
        }
        sum += here;
        energy[(size_t) k] = here;
        peak = std::max (peak, b.getMagnitude (0, block));
    }
    const float rms = (float) std::sqrt (sum / (2.0 * blocks * block));
    if (monoLoss != nullptr)        // what summing to mono takes away (dB; 0: nothing, as a centred sound)
        *monoLoss = sum > 0.0 ? (float) (10.0 * std::log10 (std::max (1.0e-12, midSum / (0.5 * sum)))) : 0.0f;
    if (loudest != nullptr)
    {
        // the loudest 400 ms: what the ear calls louder (an echo or a reverb filling the silences raises the average)
        const int w = std::max (1, (int) (0.4 * rate / block));
        double best = 0.0, run = 0.0;
        for (int k = 0; k < blocks; ++k)
        {
            run += energy[(size_t) k] - (k >= w ? energy[(size_t) (k - w)] : 0.0);
            best = std::max (best, run);
        }
        *loudest = juce::Decibels::gainToDecibels ((float) std::sqrt (best / (2.0 * w * block)), -200.0f);
    }
    return { juce::Decibels::gainToDecibels (rms, -200.0f), juce::Decibels::gainToDecibels (peak, -200.0f) };
}

//==============================================================================
// The dice (11-12-2026: off the message thread). A roll is tried many times over, each time played offline to hear how
// loud it is; done on the live parameters it froze the window (up to 34 s of audio rendered per roll) and told the
// host of every try. Now a roll is worked out on a copy of the settings (DiceJob), on a thread of its own, and only
// its result reaches the parameters: those it changes, at once.
void ReanimaProcessor::fillDiceJob (DiceJob& j, int kind) const
{
    j.kind = kind;
    j.risk = juce::jlimit (0, Dice::numRisks - 1, diceRisk.load());
    j.generation = diceGeneration.load();
    j.sample = uiSample;
    j.raw = rawAudio;
    j.rawRate = rawRate;
    j.reverse = wantedReverse;
    snapshot (j.base);
    j.p = j.base;
    if (kind == Dice::Global)
        giveBackOwn (j.p);          // (what a preset put in place of the user's Graves mono and key is not the user's)
    j.seq = seqPattern();
    j.step = stepFxPattern();
    j.pinned = snapPinned();
    if (shotModeOn())
        if (auto copy = shotSounding())
        {
            j.shot = std::move (copy);
            const double loopStart = uiSample != nullptr && uiSample->length > 0 ? uiSample->onset / (double) uiSample->length : 0.0;
            j.shotStart = (float) juce::jlimit (0.0, 0.99, std::max (0.0, ((double) paramValue (P::StartPos) - loopStart) / std::max (1.0e-6, 1.0 - loopStart)));
        }
}

void ReanimaProcessor::workOutDice (DiceJob& j) const
{
    if (! Dice::prepare (j.kind, j.cancel))
        return;
    // as setting the parameter and reading it back: within its range and on its steps
    const auto set = [this, &j] (int i, float v)
    {
        if (const auto* param = apvts.getParameter (P::defs()[(size_t) i].id))
            j.p[(size_t) i] = param->convertFrom0to1 (param->convertTo0to1 (v));
    };
    const auto get = [&j] (int i) { return j.p[(size_t) i]; };
    const auto setType = [&set] (int slot, int type) { fxTypeWith (set, slot, type); };
    const auto measure = [this, &j] (float* loudest = nullptr, bool chord = false, float* monoLoss = nullptr, bool whole = false, double ahead = 0.0)
    {
        if (j.shot != nullptr)
        {
            auto p = j.p;
            SynthEngine::shotParams (p, *j.shot, j.shotStart);
            return measureOf (j.shot, p, j.seq, j.step, &j.cancel, loudest, chord, monoLoss, whole, ahead);
        }
        return measureOf (j.sample, j.p, j.seq, j.step, &j.cancel, loudest, chord, monoLoss, whole, ahead);
    };
    const bool measured = j.sample != nullptr;
    // an analysis of its own, on one of the process's turns and given up with the roll (EST-07, ANA-07, 27-12-2026: the host
    // waited for it when the plugin was removed)
    const auto analysed = [&j] (const juce::AudioBuffer<float>& audio, double rate, const juce::String& name, bool reverse, bool beds, bool modern)
        -> std::shared_ptr<SampleData>
    {
        const SampleAnalysis::Turn turn (false, [&j] { return j.stopped(); });
        if (! turn.granted())
            return nullptr;
        const juce::ScopedValueSetter<const std::atomic<bool>*> stop (SampleAnalysis::cancelFlag, &j.cancel);
        return SampleAnalysis::analyse (audio, rate, name, reverse, true, beds, modern, j.sample->growing);
    };

    if (j.kind == Dice::Global)
    {
        if (! measured)
            return;
        const bool keepEnvelope = get (P::EnvLock) > 0.5f;
        const auto setup = [&] (const std::vector<Factory::Setting>& values, const std::vector<Factory::FxSetting>& fx)
        {
            setupWith (get, set, setType, j.sample.get(), j.pinned, values, {}, fx, keepEnvelope);
        };
        // The reference: the sample itself, as "Fiel al sample" plays it.
        setup (Factory::presets()[0].values, {});
        const auto [refRms, refPeak] = measure();
        // B, C, D and F need more of the analysis than engine A. Until 11-12-2026 a roll of theirs on a sample analysed
        // only for A was not measured (it could come out mute); now the analysis is made here first, once, if the roll
        // asks for it. 07-12-2026: each roll is the next of the deck (Dice: 1000, none twice in a cycle).
        for (int attempt = 0; attempt < 8 && ! j.stopped(); ++attempt)
        {
            j.drawn = Dice::draw (Dice::globalDeck (j.risk));
            juce::Random rng (j.drawn.seed);
            const auto r = Randomizer::make (rng, false, 0x3f, nullptr, j.risk);
            setup (r.values, r.fx);
            if (r.arp)    { j.seq = r.arpPattern; j.seqSet = true; }
            if (r.stepFx) { j.step = r.stepFxPattern; j.stepSet = true; }
            const int chosen = (int) get (P::Engine);
            const bool modern = get (P::NewEngines) > 0.5f;
            if (j.shot != nullptr && (! j.shot->forAllEngines || j.shot->modern != modern) && chosen != P::EngineRebuild && chosen != P::EngineGranular)
            {
                auto full = analysed (j.shot->audio, j.shot->sampleRate, j.shot->name, false, get (P::SliceShotHold) > 0.5f, modern);
                if (full == nullptr)
                    break;
                j.shot = std::move (full);
                setup (r.values, r.fx);
            }
            if (j.shot == nullptr && (! j.sample->forAllEngines || j.sample->modern != modern) && chosen != P::EngineRebuild && chosen != P::EngineGranular)
            {
                auto full = j.raw != nullptr ? analysed (*j.raw, j.rawRate, j.sample->name, j.reverse, true, modern) : nullptr;
                if (full == nullptr)
                    break;
                j.sample = std::move (full);
                setup (r.values, r.fx);
            }
            // As loud as the sample (within 18 dB), never peaking more than 3 dB over it; silence is thrown away.
            const auto [rms, peak] = measure();
            if (rms < refRms - 35.0f)
                continue;
            float gain = juce::jlimit (-18.0f, 18.0f, refRms - rms);
            gain = std::min (gain, refPeak + 3.0f - peak);
            set (P::SampleGain, juce::jlimit (-24.0f, 24.0f, gain));
            float mono = 0.0f;
            const auto [rms2, peak2] = measure (nullptr, false, &mono);
            // (07-12-2026) and it must hold up in mono: more than 3.5 dB lost summing to mono, another roll (Suave and Salvaje,
            // 13-12-2026: more than 2 and 3 dB; Salvaje moves the stereo most)
            if (rms2 > refRms - 12.0f && peak2 < std::max (refPeak + 6.0f, -1.0f) && mono > (j.risk == Dice::RiskSoft ? -2.0f : j.risk == Dice::RiskWild ? -3.0f : -3.5f))
                break;
        }
        return;
    }

    if (j.kind == Dice::ArpSeq)
    {
        // the sound played as it is set now (arpeggiated or not) is the reference: a roll that leaves it nearly mute
        // (short notes on a slow attack, rests on a sound that needs time) is put aside and another one drawn
        const float refRms = measured ? measure().first : 0.0f;
        // a slow attack (a pad's 300 ms) never opens on short notes: the notes held longer (the gate, an ARP setting)
        const float attack = get (P::AmpA);
        const float minGate = attack > 60.0f ? juce::jlimit (100.0f, 200.0f, 100.0f + attack / 4.0f) : 0.0f;
        j.seqSet = true;
        const auto put = [&] (const Dice::Draw& d)
        {
            juce::Random rng (d.seed);
            const auto r = Dice::makeArp (rng);
            for (const auto& [param, v] : r.values)
                set (param, v);
            if (get (P::ArpGate) < minGate)
                set (P::ArpGate, minGate);
            j.seq = r.pattern;
        };
        Dice::Draw best;
        float bestRms = -1000.0f;
        for (int attempt = 0; attempt < 6 && ! j.stopped(); ++attempt)
        {
            j.drawn = Dice::draw (Dice::ArpSeq);
            put (j.drawn);
            if (! measured)
                break;
            // nearly mute (short notes on a slow attack) or far louder (notes piling up on a long release): another
            // roll; none in range, the one nearest to the sound as it was
            const float rms = measure().first;
            if (rms >= refRms - 15.0f && rms <= refRms + 4.0f)
            {
                best = j.drawn;
                break;
            }
            const float miss = rms < refRms ? refRms - 15.0f - rms : rms - refRms - 4.0f;
            if (-miss > bestRms)
            {
                bestRms = -miss;
                best = j.drawn;
            }
        }
        if (measured && best.seed != j.drawn.seed)
        {
            // none was loud enough: the most audible of them stays
            put (best);
            j.drawn = best;
        }
        return;
    }

    // FX and STEP FX. The reference is the quieter of the sound as it is heard now (its own rack or lanes may keep it
    // low) and the sound without them: they may colour it, not make it louder than either. A chord too: a preset can
    // answer a chord quite unlike a single note, a mono legato bass through a compressor.
    const bool effects = j.kind == Dice::Effects;
    float nowLoud = 0.0f, nowChord = 0.0f, refLoud = 0.0f, refChord = 0.0f, refMono = 0.0f, refRms = 0.0f, refPeak = 0.0f;
    float wholeRms = 0.0f, wholeLoud = 0.0f;            // STEP FX: over 8 s
    if (measured)
    {
        const auto [nowRms, nowPeak] = measure (&nowLoud);
        measure (&nowChord, true);
        set (effects ? P::SecFx : P::StepFxOn, 0.0f);
        std::tie (refRms, refPeak) = measure (&refLoud, false, &refMono);
        measure (&refChord, true);
        if (! effects)
            wholeRms = measure (&wholeLoud, false, nullptr, true).first;
        if (nowRms > -100.0f)
        {
            wholeRms -= std::max (0.0f, refRms - nowRms);
            wholeLoud -= std::max (0.0f, refLoud - nowLoud);
            refRms = std::min (refRms, nowRms);
            refPeak = std::min (refPeak, nowPeak);
            refLoud = std::min (refLoud, nowLoud);
            refChord = std::min (refChord, nowChord);
        }
    }

    if (effects)
    {
        for (int attempt = 0; attempt < 6 && ! j.stopped(); ++attempt)
        {
            j.drawn = Dice::draw (Dice::Effects);
            juce::Random rng (j.drawn.seed);
            const auto r = Dice::makeFx (rng, Dice::AnyFlavour, nullptr, 6);
            for (int slot = 0; slot < P::numFxSlots; ++slot)
                if (get (P::fxType (slot)) > 0.5f)
                    setType (slot, Fx::Empty);
            for (int i : { P::FxMainLevel, P::FxBus1Send, P::FxBus2Send, P::FxBus1Level, P::FxBus2Level, P::FxBus1ToMain, P::FxBus2ToMain })
                set (i, P::defs()[(size_t) i].def);
            for (const auto& e : r.fx)
            {
                setType (e.slot, e.type);
                set (P::fxMix (e.slot), e.mix);
                const auto& spec = Fx::spec (e.type);
                for (const auto& [k, v] : e.params)
                    if (k >= 0 && k < (int) spec.params.size() && k < P::fxParamsPerSlot)
                        set (P::fxParam (e.slot, k), Fx::toNorm (spec.params[(size_t) k], v));
            }
            for (const auto& [param, v] : r.values)
                set (param, v);
            set (P::SecFx, 1.0f);
            if (! measured)
                break;
            // never louder than the sound without effects (1 dB of grace) nor peaking 2 dB over it: the chains' levels
            // brought down together; far quieter, another roll
            float loud = 0.0f, chordLoud = 0.0f, mono = 0.0f;
            const auto [rms, peak] = measure (&loud, false, &mono);
            measure (&chordLoud, true);
            // far quieter, or far worse in mono than the sound without effects (a widener on a wide pad): another roll
            if ((rms < refRms - 12.0f || (mono < -3.5f && mono < refMono - 1.5f)) && attempt < 5)
                continue;
            const float over = std::max ({ rms - (refRms + 1.0f), loud - (refLoud + 1.0f), chordLoud - (refChord + 1.0f), peak - (refPeak + 2.0f) });
            if (over > 0.0f)
            {
                const float gain = std::max (0.1f, juce::Decibels::decibelsToGain (-over));
                for (int i : { P::FxMainLevel, P::FxBus1Level, P::FxBus2Level })
                    set (i, get (i) * gain);
            }
            break;
        }
        return;
    }

    j.stepSet = true;
    for (int attempt = 0; attempt < 6 && ! j.stopped(); ++attempt)
    {
        j.drawn = Dice::draw (Dice::Steps);
        juce::Random rng (j.drawn.seed);
        j.step = Dice::makeStepFx (rng);
        set (P::StepFxX, 1.0f);
        set (P::StepFxY, 1.0f);
        set (P::StepFxOn, 1.0f);
        if (! measured)
            break;
        // a gate makes it quieter, as it should; louder than the dry sound (a drive, a comb) or peaking over it: the
        // lanes' depths brought down until it is not
        bool silent = false;
        for (int pass = 0; pass < 5 && ! j.stopped(); ++pass)
        {
            float loud = 0.0f, chordLoud = 0.0f;
            const auto [rms, peak] = measure (&loud);
            measure (&chordLoud, true);
            silent = rms < refRms - 30.0f;
            if (silent || (rms <= refRms + 2.0f && loud <= refLoud + 2.0f && chordLoud <= refChord + 2.0f && peak <= refPeak + 3.0f))
                break;
            for (auto& l : j.step.lane)
                l.depth *= 0.7f;
        }
        // and over 8 s: a riser that takes bars to come up, or echoes on echoes, were not there yet in 2 (up to 4.3 dB louder)
        for (int pass = 0; ! silent && pass < 6 && ! j.stopped(); ++pass)
        {
            // (from two places of its cycle: where it is when the notes come is anyone's guess)
            float loud = 0.0f, loudAhead = 0.0f;
            float rms = measure (&loud, false, nullptr, true).first;
            if (rms <= wholeRms + 1.5f && loud <= wholeLoud + 1.5f)
            {
                rms = measure (&loudAhead, false, nullptr, true, 3.5).first;
                loud = loudAhead;
            }
            if (rms <= wholeRms + 1.5f && loud <= wholeLoud + 1.5f)
                break;
            for (auto& l : j.step.lane)
                l.depth *= 0.7f;
        }
        if (! silent)
            break;
    }
}

// Message thread: the roll reaches the sound, as one step of the history.
void ReanimaProcessor::applyDice (const DiceJob& j)
{
    const Diagnostics::Operation operation ("Aplicar una tirada del dado");
    Diagnostics::note ("Tirada del dado lista", j.drawn.number);
    // What was done before is a step of its own, even while the analysis an earlier roll asked for is still
    // running (two quick rolls would otherwise be undone together).
    commitHistory (true);
    ParamSnapshot own;
    snapshot (own);
    giveBackOwn (own);
    for (int i = 0; i < P::Count; ++i)
        if (j.p[(size_t) i] != j.base[(size_t) i])
            setParam (i, j.p[(size_t) i]);
    if (j.kind == Dice::Global)
        keepOwn (own);
    if (j.seqSet)
        setSeqPattern (j.seq);
    if (j.stepSet)
        setStepFxPattern (j.step);
    if (j.kind == Dice::Global)
    {
        knownEnvMode = (int) paramValue (P::EnvMode);
        knownPlayMode = (int) paramValue (P::PlayMode);
        apvts.state.setProperty ("presetName", P::u8 ("Suerte"), nullptr);
    }
    timerCallback();        // the effects just chosen, made ready
    lastRoll = j.drawn;
    touched = true;
    sendChangeMessage();
}

// Rolled and heard before returning (the tests and the tools).
juce::String ReanimaProcessor::rollNow (int kind)
{
    if (kind == Dice::Global && uiSample == nullptr)
        return {};
    const auto job = std::make_shared<DiceJob>();
    fillDiceJob (*job, kind);
    workOutDice (*job);
    applyDice (*job);
    return juce::String (job->drawn.number) + "/" + juce::String (job->drawn.total);
}

void ReanimaProcessor::randomize() { rollNow (Dice::Global); }
juce::String ReanimaProcessor::rollFx() { return rollNow (Dice::Effects); }
juce::String ReanimaProcessor::rollArp() { return rollNow (Dice::ArpSeq); }
juce::String ReanimaProcessor::rollStepFx() { return rollNow (Dice::Steps); }

// A click on a die: rolled on the dice's thread, heard when it is ready. Of several clicks on the same die the last
// one counts: the roll under way gives up. Another die waits for its turn, so each starts from what the other left;
// the general one, which sets everything, takes the place of them all.
void ReanimaProcessor::rollInBackground (int kind)
{
    if (kind < 0 || kind >= Dice::numKinds || (kind == Dice::Global && uiSample == nullptr))
        return;
    if (kind == Dice::Global)
        diceWanted.fill (0);
    static const char* const clicked[] = { "Clic en el dado general", "Clic en el dado de FX", "Clic en el dado de ARP SEQ", "Clic en el dado de STEP FX" };
    Diagnostics::note (clicked[kind]);
    diceWanted[(size_t) kind] = ++diceClicks;
    diceWantedIn[(size_t) kind] = diceGeneration.load();
    if (diceRunning != nullptr && (diceRunning->kind == kind || kind == Dice::Global))
        diceRunning->cancel = true;
    startNextDice();
}

bool ReanimaProcessor::isRolling (int kind) const noexcept
{
    const auto generation = diceGeneration.load();
    if (diceRunning != nullptr && (kind < 0 || diceRunning->kind == kind) && diceRunning->generation == generation && ! diceRunning->stopped())
        return true;
    for (int k = 0; k < Dice::numKinds; ++k)
        if ((kind < 0 || k == kind) && diceWanted[(size_t) k] != 0 && diceWantedIn[(size_t) k] == generation)
            return true;
    return false;
}

// Whatever was being rolled no longer applies (a project, a preset, another sample, undo). Any thread.
void ReanimaProcessor::dropDice() noexcept { ++diceGeneration; }

void ReanimaProcessor::prepareDice()
{
    if (std::exchange (dicePrepared, true))
        return;
    dicePool.addJob ([this]
    {
        for (const int kind : { (int) Dice::ArpSeq, (int) Dice::Steps, (int) Dice::Effects, (int) Dice::Global, (int) Dice::DeckSoft, (int) Dice::DeckWild })
            if (! Dice::prepare (kind, diceStop))
                return;
    });
}

void ReanimaProcessor::startNextDice()
{
    if (diceRunning != nullptr || freshLoading())       // (a new sample on its way: rolled on it, once it is in: EST-04)
        return;
    int next = -1;
    for (int k = 0; k < Dice::numKinds; ++k)
    {
        auto& wanted = diceWanted[(size_t) k];
        if (wanted != 0 && diceWantedIn[(size_t) k] != diceGeneration.load())
            wanted = 0;
        if (wanted != 0 && (next < 0 || wanted < diceWanted[(size_t) next]))
            next = k;
    }
    if (next < 0)
        return;
    diceWanted[(size_t) next] = 0;
    diceRunning = std::make_shared<DiceJob>();
    fillDiceJob (*diceRunning, next);
    diceDone = false;
    dicePool.addJob ([this, job = diceRunning]
    {
        const juce::ScopeGuard done { [this] { diceDone.store (true, std::memory_order_release); triggerAsyncUpdate(); } };
        workOutDice (*job);
    });
}

void ReanimaProcessor::finishDice()
{
    if (diceRunning == nullptr)
        return;
    // dropped while it ran: told to give up (its thread is then free for the next)
    if (diceRunning->generation != diceGeneration.load())
        diceRunning->cancel = true;
    if (! diceDone.load (std::memory_order_acquire))
        return;
    const auto job = std::exchange (diceRunning, nullptr);
    if (const double s = (juce::Time::getMillisecondCounterHiRes() - job->began) / 1000.0; s > 30.0 && ! job->stopped())
        Diagnostics::incident ("DADO_LENTO", "Dados", P::u8 ("Una tirada tardó ") + juce::String (s, 1) + " s en estar lista.", Diagnostics::Severity::Info);
    if (! job->stopped() && job->drawn.seed != 0)
        applyDice (*job);
    startNextDice();
}

// Up to version 6 (16-12-2026): the output's Pan (now Stereo Width; a pan has no faithful width, so it is dropped and the
// sound comes centred at 100 %, the sound as it is), MASTER's two switches Limitador and Directo (now one choice:
// Limitador on is True Peak, both on is Directo, Directo alone or both off is Apagado: no limiter, as they played),
// and the matrix's "Pan" destination (each note's pan: those rows are emptied, the destinations after it move down one).
void ReanimaProcessor::upgradeToVersion7 (juce::ValueTree& state)
{
    const auto valueOf = [&] (const char* id, float otherwise)
    {
        const auto child = state.getChildWithProperty ("id", id);
        return child.isValid() ? (float) child.getProperty ("value") : otherwise;
    };
    const bool limiterOn = valueOf ("mstLimiterOn", 1.0f) > 0.5f, directOn = valueOf ("mstDirect", 0.0f) > 0.5f;
    const int mode = ! limiterOn ? P::LimiterOff : directOn ? P::LimiterDirect : P::LimiterTruePeak;
    for (const auto* old : { "pan", "mstLimiterOn", "mstDirect" })
        for (auto child = state.getChildWithProperty ("id", old); child.isValid(); child = state.getChildWithProperty ("id", old))
            state.removeChild (child, nullptr);
    auto limiter = state.getChildWithProperty ("id", P::defs()[P::MstLimiter].id);
    if (! limiter.isValid())
    {
        limiter = juce::ValueTree ("PARAM");
        limiter.setProperty ("id", P::defs()[P::MstLimiter].id, nullptr);
        state.appendChild (limiter, nullptr);
    }
    limiter.setProperty ("value", (float) mode, nullptr);
    // STEREO WIDTH at 100 % (the sound as it is), written: a parameter missing from a state keeps the instance's value
    auto width = state.getChildWithProperty ("id", P::defs()[P::Width].id);
    if (! width.isValid())
    {
        width = juce::ValueTree ("PARAM");
        width.setProperty ("id", P::defs()[P::Width].id, nullptr);
        state.appendChild (width, nullptr);
    }
    width.setProperty ("value", 100.0f, nullptr);
    constexpr int oldPan = 3;
    for (int row = 0; row < P::numSlots; ++row)
        if (auto dest = state.getChildWithProperty ("id", P::defs()[(size_t) (P::slotBase (row) + 1)].id); dest.isValid())
        {
            const int d = juce::roundToInt ((float) dest.getProperty ("value"));
            if (d == oldPan)
            {
                dest.setProperty ("value", (float) P::DstNone, nullptr);
                if (auto amount = state.getChildWithProperty ("id", P::defs()[(size_t) (P::slotBase (row) + 2)].id); amount.isValid())
                    amount.setProperty ("value", 0.0f, nullptr);
            }
            else if (d > oldPan)
                dest.setProperty ("value", (float) (d - 1), nullptr);
        }
}

void ReanimaProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    const Diagnostics::Operation operation ("Abrir un proyecto o preset");
    Diagnostics::note ("Abrir un proyecto o preset");
    // A project (or a preset) is being opened: it decides what the instance holds, never the demo. A demo
    // still being analysed is dropped (unless this is a preset, which keeps the sample loaded).
    if (! demoSettled || (! presetLoading && rawAudio == nullptr && loading.load()))
    {
        ++latestLoad;
        loading = false;        // a load of its own, if the state brings a sample, says otherwise
        const juce::ScopedLock lock (savedLock);
        arriving = {};
    }
    demoSettled = true;
    auto xml = getXmlFromBinary (data, sizeInBytes);
    if (xml == nullptr || ! xml->hasTagName (apvts.state.getType()))
    {
        // (EST-11, 27-12-2026: nothing was said, and saving the project then wrote over what might have been recovered)
        if (sizeInBytes > 0)
        {
            Diagnostics::incident ("ESTADO_ILEGIBLE", "Proyecto", P::u8 ("Los ajustes guardados en un proyecto no se pueden leer (") + juce::String (sizeInBytes) + " bytes).");
            loadError = P::u8 ("Los ajustes de Reanima guardados en este proyecto no se pueden leer: están dañados.\n\n"
                               "Si guardas el proyecto ahora, se perderán. Guárdalo con otro nombre y recupera una copia anterior.");
        }
        return;
    }

    dropDice();
    auto state = juce::ValueTree::fromXml (*xml);
    // A value that is not a number («nan», «inf»: a damaged file) goes back to where its control starts (27-12-2026). It reached
    // the engines, as a place in the sample to read from, and closed the host.
    for (auto child : state)
        if (child.hasProperty ("value") && ! std::isfinite ((float) (double) child.getProperty ("value")))
            if (const auto* param = apvts.getParameter (child.getProperty ("id").toString()))
                child.setProperty ("value", param->convertFrom0to1 (param->getDefaultValue()), nullptr);
    const int version = state.getProperty ("stateVersion", 1);
    if (version > currentStateVersion)
        loadError = P::u8 ("Esto se guardó con una versión de Reanima más nueva que esta: puede faltar algo o sonar distinto.");

    // The sample comes with the state; the parameters do not need to carry it.
    const auto embedded = state.getProperty ("sampleAudio").toString();
    const auto name = state.getProperty ("sampleName").toString();
    const bool wasEdited = state.getProperty ("sampleEdited", false);
    const bool wasFresh = state.getProperty ("sampleFresh", false), detect = state.getProperty ("sampleDetect", false);
    const int nameRootWas = nameRootHint.load();
    // (a settings-only preset keeps the sample that is loaded, and its mark; one with its sample brings its own: 06-12-2026)
    if (! presetLoading || embedded.isNotEmpty() || state.getProperty ("samplePath").toString().isNotEmpty())
        nameRootHint = (int) state.getProperty ("nameRootHint", 0);
    for (const auto* id : { "sampleAudio", "sampleName", "sampleEdited", "nameRootHint", "sampleFresh", "sampleDetect" })
        state.removeProperty (id, nullptr);

    // Up to version 2 the engines were, in order: Reenvolvente, Híbrido, Resíntesis, Reconstrucción, Granular.
    if (version < 3)
        if (auto choice = state.getChildWithProperty ("id", P::defs()[P::Engine].id); choice.isValid())
        {
            constexpr int renamed[] = { P::EngineReenvelope, P::EngineHybrid, P::EngineResynth, P::EngineRebuild, P::EngineGranular };
            const int old = juce::jlimit (0, 4, (int) choice.getProperty ("value"));
            choice.setProperty ("value", renamed[old], nullptr);
        }
    // Up to version 3 "Del sample" was the fifth mechanism; Soplo now comes before it.
    if (version < 4)
        if (auto choice = state.getChildWithProperty ("id", P::defs()[P::MechType].id); choice.isValid())
            if ((int) choice.getProperty ("value") == 4)
                choice.setProperty ("value", 5, nullptr);
    // Up to version 5 Densidad only said how many steps Generar drew: those projects sound as they were drawn.
    if (version < 6)
        if (auto density = state.getChildWithProperty ("id", P::defs()[P::ArpDensity].id); density.isValid())
            density.setProperty ("value", 0.0f, nullptr);
    if (version < 7)
        upgradeToVersion7 (state);
    // Saved before Auto Gain (22-12-2026): a project sounds as it did, without it; a preset leaves it as it is.
    if (! state.getChildWithProperty ("id", P::defs()[P::SampleAuto].id).isValid())
    {
        juce::ValueTree automatic ("PARAM");
        automatic.setProperty ("id", P::defs()[P::SampleAuto].id, nullptr);
        automatic.setProperty ("value", presetLoading ? paramValue (P::SampleAuto) : 0.0f, nullptr);
        state.appendChild (automatic, nullptr);
    }
    // Saved before the new engines (23-12-2026): a project or a preset of the user's own sounds as it did.
    if (! state.getChildWithProperty ("id", P::defs()[P::NewEngines].id).isValid())
    {
        juce::ValueTree engines ("PARAM");
        engines.setProperty ("id", P::defs()[P::NewEngines].id, nullptr);
        engines.setProperty ("value", 0.0f, nullptr);
        state.appendChild (engines, nullptr);
    }
    {
        const bool was = selfWriting.exchange (true);
        const juce::ScopeGuard back { [this, was] { selfWriting = was; } };
        apvts.replaceState (state);
    }
    reverseRestored = false;
    engine.centreTimbre = true;         // (27-12-2026: a single CC74 darkened every project and preset opened after it)
    if (! presetLoading)
        engine.forgetLastNote = true;
    // STEP FX's lanes for the audio thread now (an offline render may start before the timer runs), templates too
    stepFxText = apvts.state.getProperty ("stepFxPattern").toString();
    stepFxShared.write (StepFx::Pattern::fromString (stepFxText));
    knownEnvMode = (int) paramPtrs[P::EnvMode]->load();
    knownPlayMode = (int) paramPtrs[P::PlayMode]->load();

    const auto curve = juce::StringArray::fromTokens (state.getProperty ("droneCurve").toString(), ",", "");
    for (int i = 0; i < Drone::curvePoints; ++i)
    {
        const float db = i < curve.size() ? curve[i].getFloatValue() : 0.0f;
        setDroneCurve (i, std::isfinite (db) ? db : 0.0f);
    }

    // A project opened is where Deshacer starts, with or without a sample: before, one without kept the history of what
    // was there, and a knob moved just before (its step still open) took the whole project into that step (08-12-2026).
    if (! presetLoading)
    {
        history.clear();
        historyPos = 0;
        queuedSteps = 0;
        extendLast = false;
        touched = false;
        snapshot (committed);
        committedCurve = currentCurve();
        committedProps = currentProps();
    }

    // A template (a preset without a sample) keeps the sample that is loaded.
    const auto path = state.getProperty ("samplePath").toString();
    if (path.isEmpty() && embedded.isEmpty())
    {
        // (a project saved with no sample, opened by the host once the demo was already in: EST-26, 27-12-2026)
        if (const auto demo = demoAudio.lock(); ! presetLoading && demo != nullptr && demo == rawAudio)
            unloadSample();
        return;
    }

    Load load;
    if (presetLoading)
    {
        rememberCurrentSample (load);
        if (! (arriving.active && arriving.replacing))
            load.nameRootBefore = nameRootWas;
    }
    else
    {
        history.clear();
        historyPos = 0;
    }
    edited = false;
    load.file = juce::File (path);
    load.name = name.isNotEmpty() ? name : load.file.getFileNameWithoutExtension();
    load.reverse = paramPtrs[P::Reverse]->load() > 0.5f;
    load.fresh = wasFresh && ! presetLoading;           // saved before its analysis ended: what it sets is set now
    load.applyDetected = detect && ! presetLoading;
    load.encoded = embedded;
    edited = wasEdited && embedded.isNotEmpty();
    if (version < 2)
        load.oldStart = paramPtrs[P::StartPos]->load();
    load.earlierDetection = version < 5;
    startLoad (std::move (load));
}

juce::AudioProcessorEditor* ReanimaProcessor::createEditor()
{
    prepareDice();
    return new ReanimaEditor (*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new ReanimaProcessor();
}
