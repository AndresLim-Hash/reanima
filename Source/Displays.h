#pragma once
#include <deque>

#include <juce_dsp/juce_dsp.h>
#include "PluginProcessor.h"
#include "Filters.h"
#include "Look.h"
#include "LiveView.h"

// A view of some parameters that redraws only when one of them changes.
class ParamView : public juce::Component, public juce::SettableTooltipClient
{
public:
    ParamView (ReanimaProcessor& p, std::vector<int> watchedParams)
        : proc (p), watched (std::move (watchedParams)), last (watched.size(), -1.0e9f) {}

    void update();

protected:
    virtual void refresh() {}
    float value (int index) const { return proc.paramValue (index); }

    ReanimaProcessor& proc;

private:
    std::vector<int> watched;
    std::vector<float> last;
};

// The SALIDA meter (17-12-2026, rebuilt): what really leaves the plugin, after MASTER (valve, Output, limiter), in
// dBFS, as a mastering meter shows it:
//  - the pale bar: the TRUE PEAK (4x, ITU-R BS.1770), digital peak meter ballistics (IEC 60268-18: instant rise,
//    a fall of 20 dB in 1.7 s); the line over it holds the highest for 2 s, then falls;
//  - the solid bar: the RMS over the last 300 ms (a real window, not a filter);
//  - the light on top: an OVER, a true peak above 0 dBFS (10 s after the last one, or a click);
//  - under the bars: the highest true peak since the last click (dBTP) and the short-term loudness (LUFS, the
//    last 3 s, K-weighted as BS.1770 / EBU R128).
// The scale gives the top more room (from -12 dB up, half the height), where a master is judged.
class OutputMeter : public juce::Component, public juce::SettableTooltipClient
{
public:
    OutputMeter();

    void update (const ReanimaProcessor::MeterReading& reading);
    void paint (juce::Graphics& g) override;
    void mouseDown (const juce::MouseEvent&) override;

    float vuDb (int channel) const { return levels[(size_t) channel].vu; }          // the RMS bar (300 ms)
    float peakDb (int channel) const { return levels[(size_t) channel].peak; }      // the true peak bar
    float holdDb (int channel) const { return levels[(size_t) channel].hold; }
    bool clipLit (int channel) const { return levels[(size_t) channel].clipped; }
    float maxTruePeakDb() const { return highest; }
    float shortTermLufs() const { return shortTerm; }       // the last 3 s
    float momentaryLufs() const { return momentary; }       // the last 400 ms
    static constexpr double clipHoldMs = 10000.0;     // OVER stays lit this long after the last one (29-11-2026)

private:
    struct Level
    {
        float vu = minDb, peak = minDb, hold = minDb, holdSeconds = 0.0f;
        bool clipped = false;
        double clipAt = -1.0e12;        // when it last went over 0 dBFS (ms): the light stays lit 10 s after the last one
    };
    struct Slice { std::array<double, 2> squares {}; double kSquares = 0.0; int samples = 0; };

    static constexpr float minDb = -60.0f, maxDb = 3.0f;

    juce::Rectangle<float> barArea (int channel) const;
    float yFor (float db) const;
    double meanOver (double seconds, int channel) const;      // channel -1: the K-weighted sum of both

    std::array<Level, 2> levels;
    std::deque<Slice> recent;           // the readings of the last 3 s, newest first
    double rate = 48000.0;
    float highest = -200.0f, shortTerm = -120.0f, momentary = -120.0f;
    double lastUpdate = 0.0, lastReadingAt = 0.0;
    juce::String drawnState;
};

// MASTER (24-11-2026): the valve (drawn: its filament glows with what the valve really adds), AMOUNT, CHARACTER,
// OUTPUT, the true peak limiter and its meters (what enters, the true peak that leaves with the ceiling, the
// reduction, a clip light). The audio thread only writes the numbers; this reads them 30 times a second.
class MasterPanel : public Section, private juce::Timer
{
public:
    explicit MasterPanel (ReanimaProcessor& p);
    ~MasterPanel() override;

    class Valve;
    class Meters;

    // what is drawn now (for the tests)
    float filamentGlow() const noexcept;        // the halo: the valve's activity now (0-1)
    float filamentHeat() const noexcept;        // the filament: the intensity chosen, Amount (0-1)
    float reductionShown() const noexcept;
    float outputShown() const noexcept;

private:
    void timerCallback() override;
    static std::vector<MasterPanel*>& panels();

    ReanimaProcessor& proc;
    Valve* valve = nullptr;
    Meters* meters = nullptr;
};

// The real response of the filter: an impulse through the same code the voices use.
class FilterCurve : public ParamView
{
public:
    explicit FilterCurve (ReanimaProcessor& p);
    void paint (juce::Graphics& g) override;

private:
    void refresh() override { stale = true; }
    void measure();

    static constexpr int fftOrder = 13, fftSize = 1 << fftOrder, numPoints = 240;
    static constexpr double rate = 44100.0;

    VoiceFilter filter;
    juce::dsp::FFT fft { fftOrder };
    std::vector<float> work = std::vector<float> ((size_t) fftSize * 2);
    std::array<float, numPoints> response {};
    bool stale = true;      // measured when painted, so a hidden page costs nothing
};

// ENV 2: its shape as the voices make it (a straight rise, exponential fall to Sustain and release), and a dot per
// note sounding on it, at its stage and its real level; the stage of the newest note is lit (01-12-2026).
class EnvelopeShape : public ParamView, public LiveView
{
public:
    explicit EnvelopeShape (ReanimaProcessor& p);
    void paint (juce::Graphics& g) override;
    void live (const LiveFrame& f) override;

    bool dotShown() const noexcept { return dotOn; }           // the newest note's
    juce::Point<float> dotAt() const noexcept { return dot; }
    int dotsShown() const noexcept { return dotOn ? dots.count : 0; }
    int litStage() const noexcept { return lit; }
    void resized() override { still.invalidate(); }

private:
    struct Layout { juce::Rectangle<float> area; float xPeak, xSustain, xRelease, ySustain; };
    Layout layout() const;
    void refresh() override { still.invalidate(); }
    void paintStill (juce::Graphics& g);
    // A note's place on the curve, and the stage it is in (0 attack, 1 decay, 2 held, 3 release).
    juce::Point<float> placeOf (const LiveTelemetry::Frame::Note& n, float age, const Layout& l, int& stage) const;
    juce::Path segment (const Layout& l, int stage) const;
    juce::Path releaseFrom (const Layout& l, float from) const;
    static const char* stageLetter (int stage) noexcept;
    static juce::Rectangle<float> letterArea (const Layout& l, int stage);
    StillLayer still;
    // a released note's dashed release, made once (createDashedStroke each frame was costly): remade when its start,
    // the drawing's size or the still image (its parameters) change
    struct GhostPath { juce::Path path; float from = -2.0f; juce::Rectangle<float> area; int stamp = -1; };
    std::array<GhostPath, NoteDots::maxNotes> ghostCache;
    int stillStamp = 0;
    juce::Point<float> dot;
    bool dotOn = false;
    LiveTrail trail;
    std::uint32_t trailOrder = 0;
    int trailStage = -1;
    NoteDots dots;
    std::array<float, NoteDots::maxNotes> ghostFrom {};     // a released note's release, drawn from where it started (-1: on the curve)
    int lit = -1;
};

// An LFO: two cycles of its wave as the voices make it, and the LFO itself moving over it: its real phase and value
// in the newest note (dimmed with no note: the free phase a note without Retrig joins). A short trail shows its
// speed; when it turns faster than the eye can follow, the trail lights the whole wave. Deriva and S&H, random,
// draw the values they really took.
class LfoShape : public ParamView, public LiveView
{
public:
    LfoShape (ReanimaProcessor& p, int lfoIndex);
    void paint (juce::Graphics& g) override;
    void resized() override { curveStale = true; still.invalidate(); }
    void live (const LiveFrame& f) override;

    // what is drawn now (for the tests)
    bool dotShown() const noexcept { return dotOn; }
    bool dotDimmed() const noexcept { return dim; }
    double cyclesShown() const noexcept { return cycles; }
    float valueShown() const noexcept { return value01; }
    int stillRenders() const noexcept { return still.renders; }

private:
    void refresh() override { curveStale = true; still.invalidate(); }
    void buildCurve();
    juce::Rectangle<float> plot() const { return getLocalBounds().toFloat().reduced (10.0f, 12.0f); }
    float yFor (float v) const { const auto a = plot(); return a.getCentreY() - v * a.getHeight() * 0.5f; }
    float xFor (double c) const { const auto a = plot(); return a.getX() + (float) (c * 0.5 - std::floor (c * 0.5)) * a.getWidth(); }
    bool follows() const;       // the wave is a fixed shape the dot runs on (not random, no Suavidad)

    const int lfo, shape, smooth;
    juce::Path curve;
    bool curveStale = true, stillFaint = false;
    StillLayer still;
    bool dotOn = false, dim = false;
    double cycles = 0.0;
    float rate = 0.0f, value01 = 0.0f;
    juce::Point<float> dot;
    LiveTrail trail;
};

// EXPRESIÓN MIDI, live: what the keyboard sends now and what it does to the note. Bend (semitones it moves), the mod
// wheel, pressing (aftertouch, breath, MPE pressure through Aftertouch) and the vibrato (where it is now inside its
// depth).
class ExpressionMeters : public juce::Component, public LiveView, public juce::SettableTooltipClient
{
public:
    explicit ExpressionMeters (ReanimaProcessor& p);
    void paint (juce::Graphics& g) override;
    void live (const LiveFrame& f) override;

    std::array<float, 4> shown() const noexcept { return values; }
    int stillRenders() const noexcept { return still.renders; }

private:
    ReanimaProcessor& proc;
    std::array<float, 4> values {}, depth {};       // bend, wheel, pressing, vibrato: -1..1 or 0..1
    bool sounding = false;
    StillLayer still;
    std::array<StillLayer, 4> textLayer;
    std::array<juce::String, 4> textShown;
public:
    void resized() override { still.invalidate(); }
};

// The matrix's Sidechain source now: a bar from 0 to 1, and whether anything comes in.
class SidechainMeter : public ParamView, private juce::Timer
{
public:
    explicit SidechainMeter (ReanimaProcessor& p);
    void paint (juce::Graphics& g) override;

private:
    void timerCallback() override;
    float shown = 0.0f;
};

// Engine F's drawn filter: a gain from 20 Hz to 20 kHz, drawn with the mouse. Double click
// makes it flat again. Drawing switches it on.
class DroneCurveView : public ParamView
{
public:
    explicit DroneCurveView (ReanimaProcessor& p);
    ~DroneCurveView() override { hold (false); }
    void paint (juce::Graphics& g) override;
    void mouseDown (const juce::MouseEvent& e) override;
    void mouseDrag (const juce::MouseEvent& e) override;
    void mouseUp (const juce::MouseEvent& e) override;
    void mouseDoubleClick (const juce::MouseEvent& e) override;

private:
    juce::Rectangle<float> plot() const { return getLocalBounds().toFloat().reduced (8.0f, 8.0f); }
    float xFor (float hz) const;
    float yFor (float db) const;
    void drawTo (juce::Point<float> p);
    void hold (bool down);

    juce::Point<float> last;
    bool held = false;
};

// The menu of one row of the matrix (its amount, or remove it), from the row itself or from a knob it moves.
void addModulationSlotItems (juce::PopupMenu& menu, ReanimaProcessor& proc, int slot);

// One line of the modulation matrix. It lights up when it connects something.
class MatrixRow : public ParamView, public LiveView
{
public:
    MatrixRow (ReanimaProcessor& p, int slot);
    // A row just connected (or found already connected) by a drop: outlined for two seconds.
    static void flash (int slot) noexcept { flashSlot = slot; flashAt = juce::Time::getMillisecondCounterHiRes(); }
    void paint (juce::Graphics& g) override;
    void mouseDown (const juce::MouseEvent& e) override;
    void resized() override;
    // Under the amount: what the row adds now (its source times its amount), on the slider's own scale.
    void live (const LiveFrame& f) override;
    float liveShown() const noexcept { return liveValue; }

    // Shared with the titles above the columns.
    static constexpr int numberWidth = 42, boxWidth = 300, arrowWidth = 40, margin = 10;
    // Two lines (the Nueva's MATRIZ, 16-12-2026): number, source → destination; under them, the amount.
    void setCompact (bool on) { compact = on; resized(); repaint(); }
    bool isCompact() const noexcept { return compact; }
    bool inUse() const;                 // a source or a destination chosen

private:
    juce::Rectangle<float> liveBar() const;

    const int slot, base;
    Choice source, destination;
    Knob amount;
    float liveValue = 0.0f;
    bool liveOn = false, flashing = false, compact = false;
    static inline int flashSlot = -1;
    static inline double flashAt = 0.0;
};

// Under TIMBRE: how well each gesture of Mecanismo suits the sample and the attack it is
// played with, written in the menu next to each one, the one that suits best, and what speaks
// against the chosen one. With the On/Off of Mecanismo, to compare.
class MechanismAdvice : public juce::Component, public juce::SettableTooltipClient
{
public:
    MechanismAdvice (ReanimaProcessor& p, juce::ComboBox& typeMenu);
    ~MechanismAdvice() override;
    void update();
    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void refreshMenuText();

    ReanimaProcessor& proc;
    juce::ComboBox& menu;
    juce::TextButton onOff { "On" };
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> attachment;
    juce::String text;
    bool warning = false;
    std::shared_ptr<const SampleData> lastSample;
    std::array<float, 6> lastValues {};
};

class MatrixTitles : public juce::Component
{
public:
    void paint (juce::Graphics& g) override;
};
