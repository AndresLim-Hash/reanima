#include "FxRack.h"
#include "DspUtil.h"
#include "Filters.h"
#include <cstring>

using namespace Dsp;

namespace Fx
{
namespace
{
constexpr const char* divisions = "1/32|1/16T|1/16|1/8T|1/8|1/4T|1/4|1/2|1 comp|2 comp|4 comp";

using PS = ParamSpec;

PS knob (const char* n, float mn, float mx, float df, const char* unit = "", float centre = 0, float step = 0)
{
    PS s { n };
    s.min = mn; s.max = mx; s.def = df; s.unit = unit; s.step = step;
    if (centre > mn && centre < mx) { s.curve = PS::Skew; s.centre = centre; }
    return s;
}

PS sym (const char* n, float mx, float df, const char* unit)
{
    PS s { n };
    s.min = -mx; s.max = mx; s.def = df; s.unit = unit; s.curve = PS::Symmetric;
    return s;
}

PS choice (const char* n, const char* choices, int df = 0)
{
    PS s { n };
    s.kind = PS::Choice; s.choices = choices; s.def = (float) df;
    s.numChoices = 1 + (int) std::count (choices, choices + std::strlen (choices), '|');
    return s;
}

PS toggle (const char* n, bool df)
{
    PS s { n };
    s.kind = PS::Toggle; s.def = df ? 1.0f : 0.0f;
    return s;
}

std::vector<TypeSpec> buildSpecs()
{
    std::vector<TypeSpec> t ((size_t) NumTypes);

    t[Empty] = { "—", 1.0f, {} };

    t[HyperDim] = { "Hyper/Dimension", 1.0f, {
        knob ("Velocidad", 0.05f, 10, 0.7f, "Hz", 1),
        knob ("Detune", 0, 1, 0.3f),
        knob ("Voces", 1, 7, 4, "", 0, 1),
        knob ("Mix Hyper", 0, 1, 0.5f),
        knob ("Tamaño Dim.", 0, 1, 0.5f),
        knob ("Mix Dim.", 0, 1, 0.5f) } };

    t[Distortion] = { "Distorsión", 1.0f, {
        choice ("Modo", "Tube|Soft Clip|Hard Clip|Diode 1|Diode 2|Lin. Fold|Sin Fold|Zero-Square|Downsample|Asym|Rectify|X-Shaper|X-Shaper Asym|Sine Shaper|Stomp Box|Overdrive"),
        knob ("Drive", 0, 1, 0.3f),
        knob ("Bias DC", -1, 1, 0),
        choice ("Filtro", "Off|Pre|Post"),
        choice ("Tipo filtro", "LP|BP|HP"),
        knob ("Frecuencia", 20, 20000, 2000, "Hz", 1000),
        knob ("Q", 0.3f, 10, 0.7f, "", 1) } };

    t[Flanger] = { "Flanger", 1.0f, {
        knob ("Velocidad", 0.01f, 10, 0.3f, "Hz", 0.5f),
        knob ("Profundidad", 0, 1, 0.6f),
        knob ("Feedback", -0.95f, 0.95f, 0.5f),
        knob ("Fase estéreo", 0, 180, 90, "°") } };

    t[Phaser] = { "Phaser", 1.0f, {
        knob ("Velocidad", 0.01f, 10, 0.4f, "Hz", 0.5f),
        knob ("Profundidad", 0, 1, 0.6f),
        knob ("Frecuencia", 50, 10000, 800, "Hz", 800),
        knob ("Feedback", -0.95f, 0.95f, 0.4f),
        knob ("Fase estéreo", 0, 180, 90, "°"),
        choice ("Etapas", "2|4|6|8|12", 2) } };

    t[Chorus] = { "Chorus", 0.5f, {
        knob ("Velocidad", 0.01f, 10, 0.8f, "Hz", 1),
        knob ("Delay 1", 1, 30, 7, "ms"),
        knob ("Delay 2", 1, 30, 11, "ms"),
        knob ("Profundidad", 0, 1, 0.4f),
        knob ("Feedback", 0, 0.95f, 0.1f),
        knob ("Filtro LP", 200, 20000, 8000, "Hz", 3000) } };

    t[Delay] = { "Delay", 0.3f, {
        toggle ("Sync", true),
        knob ("Tiempo L", 1, 2000, 375, "ms", 300),
        knob ("Tiempo R", 1, 2000, 375, "ms", 300),
        choice ("División L", divisions, 4),
        choice ("División R", divisions, 4),
        toggle ("Link", true),
        knob ("Feedback", 0, 0.98f, 0.4f),
        choice ("Modo", "Normal|Ping-Pong|Tap→Delay", 1),
        knob ("Filtro", 100, 15000, 2000, "Hz", 1500),
        knob ("Ancho filtro", 0.2f, 8, 6, "oct") } };

    t[Compressor] = { "Compresor", 1.0f, {
        knob ("Threshold", -60, 0, -18, "dB"),
        knob ("Ratio", 1, 20, 4, ":1", 4),
        knob ("Ataque", 0.1f, 100, 10, "ms", 10),
        knob ("Release", 5, 1000, 120, "ms", 120),
        knob ("Ganancia", 0, 30, 0, "dB"),
        toggle ("Multibanda", false),
        knob ("Upward", 0, 1, 0.5f) } };

    t[Reverb] = { "Reverb", 0.3f, {
        choice ("Tipo", "Plate|Hall|Vintage|Nitrous|Basin", 1),
        knob ("Tamaño", 0, 1, 0.6f),
        knob ("Decay", 0.1f, 20, 2.5f, "s", 2),
        knob ("Pre-delay", 0, 250, 20, "ms"),
        knob ("Amortig.", 0, 1, 0.4f),
        knob ("Low cut", 20, 1000, 120, "Hz", 120),
        knob ("High cut", 1000, 20000, 9000, "Hz", 6000),
        knob ("Ancho", 0, 1, 1) } };

    t[EQ] = { "EQ", 1.0f, {
        choice ("Banda 1", "Low Shelf|Peak|Low Cut"),
        knob ("Freq 1", 20, 20000, 150, "Hz", 1000),
        knob ("Gain 1", -24, 24, 0, "dB"),
        knob ("Q 1", 0.1f, 10, 0.7f, "", 1),
        choice ("Banda 2", "High Shelf|Peak|High Cut"),
        knob ("Freq 2", 20, 20000, 5000, "Hz", 1000),
        knob ("Gain 2", -24, 24, 0, "dB"),
        knob ("Q 2", 0.1f, 10, 0.7f, "", 1) } };

    t[Filter] = { "Filtro", 1.0f, {
        choice ("Tipo", "Lowpass|Highpass|Bandpass|Notch|Morph|DJ|Comb|Vowel"),
        choice ("Pendiente", "12 dB|24 dB", 1),
        choice ("Circuito", "Clean|OSR|MS2|SMP|PRD"),
        knob ("Frecuencia", 20, 20000, 2000, "Hz", 1000),
        knob ("Resonancia", 0, 1, 0.2f),
        knob ("Drive", 0, 24, 0, "dB"),
        knob ("Morph/DJ", 0, 1, 0.5f) } };

    t[Bode] = { "Bode", 1.0f, {
        sym ("Desplaz.", 2000, 0, "Hz"),
        knob ("Spread", 0, 1, 0),
        knob ("Feedback", 0, 0.9f, 0) } };

    t[Utility] = { "Utility", 1.0f, {
        knob ("Ganancia", -24, 24, 0, "dB"),
        knob ("Pan", -1, 1, 0),
        knob ("Ancho", 0, 2, 1),
        knob ("Graves mono", 0, 500, 0, "Hz", 120),
        toggle ("Invertir L", false),
        toggle ("Invertir R", false) } };

    t[SplitLH] = { "Splitter L/H", 1.0f, {
        knob ("Cruce", 40, 16000, 600, "Hz", 600),
        knob ("Nivel graves", -24, 12, 0, "dB"),
        knob ("Nivel agudos", -24, 12, 0, "dB"),
        toggle ("Procesar graves", true),
        toggle ("Procesar agudos", true) } };

    t[SplitLMH] = { "Splitter L/M/H", 1.0f, {
        knob ("Cruce 1", 40, 8000, 250, "Hz", 250),
        knob ("Cruce 2", 200, 16000, 3000, "Hz", 3000),
        knob ("Nivel graves", -24, 12, 0, "dB"),
        knob ("Nivel medios", -24, 12, 0, "dB"),
        knob ("Nivel agudos", -24, 12, 0, "dB"),
        toggle ("Procesar graves", true),
        toggle ("Procesar medios", true),
        toggle ("Procesar agudos", true) } };

    t[Impronta] = { "Impronta", 1.0f, {
        choice ("Respuesta", "Color|Vocoder|Invertido"),
        knob ("Profundidad", 0, 1, 0.7f),
        knob ("Sensibilidad", -24, 24, 0, "dB"),
        knob ("Ataque", 1, 300, 10, "ms", 30),
        knob ("Release", 10, 2000, 200, "ms", 250),
        choice ("Bandas", "8|12|16|24", 2),
        sym ("Inclinación", 12, 0, "dB"),
        sym ("Desplazar", 24, 0, "st"),
        knob ("Desde", 30, 500, 80, "Hz", 120),
        knob ("Hasta", 2000, 18000, 12000, "Hz", 8000) } };

    // Two ways a sound bends its own phase (06-12-2026). Auto-PM: the signal moves its own phase, so much more where it
    // is louder (Kilohearts' Phase Distortion: Tono, Normalizar, Asimetría). Retardo modulado: a short delay whose time
    // follows the signal through a resonant low-pass (Logic's Phase Distortion: Corte, Resonancia, Intensidad in ms).
    t[PhaseDist] = { "Phase Distortion", 1.0f, {
        choice ("Modo", "Auto-PM|Retardo modulado"),
        knob ("Drive", 0, 1, 0.4f),
        knob ("Tono", 100, 20000, 5000, "Hz", 2000),
        toggle ("Normalizar", true),
        sym ("Asimetría", 1, 0, ""),
        knob ("Corte", 20, 5000, 300, "Hz", 300),
        knob ("Resonancia", 0.5f, 10, 1.0f, "", 2),
        knob ("Intensidad", 0.05f, 10, 1.5f, "ms", 1.5f),
        knob ("Estéreo", 0, 1, 0) } };

    t[SplitMS] = { "Splitter M/S", 1.0f, {
        knob ("Nivel mid", -24, 12, 0, "dB"),
        knob ("Nivel side", -24, 12, 0, "dB"),
        toggle ("Procesar mid", true),
        toggle ("Procesar side", true) } };

    return t;
}
} // namespace

const TypeSpec& spec (int type)
{
    static const auto specs = buildSpecs();
    return specs[(size_t) juce::jlimit (0, NumTypes - 1, type)];
}

juce::StringArray typeNames()
{
    juce::StringArray names;
    for (int i = 0; i < NumTypes; ++i)
        names.add (juce::String::fromUTF8 (spec (i).name));
    return names;
}

juce::StringArray choicesOf (const ParamSpec& s)
{
    return juce::StringArray::fromTokens (juce::String::fromUTF8 (s.choices), "|", "");
}

int choiceIndex (const ParamSpec& s, float norm)
{
    return juce::jlimit (0, std::max (0, s.numChoices - 1), (int) (norm * (float) s.numChoices));
}

float toValue (const ParamSpec& s, float norm)
{
    norm = juce::jlimit (0.0f, 1.0f, norm);
    switch (s.kind)
    {
        case ParamSpec::Choice: return (float) choiceIndex (s, norm);
        case ParamSpec::Toggle: return norm > 0.5f ? 1.0f : 0.0f;
        case ParamSpec::Knob:   break;
    }

    float v;
    if (s.curve == ParamSpec::Symmetric)
    {
        const float x = norm * 2.0f - 1.0f;
        v = (x < 0.0f ? -1.0f : 1.0f) * x * x * s.max;
    }
    else if (s.curve == ParamSpec::Skew)
    {
        const float skew = std::log (0.5f) / std::log ((s.centre - s.min) / (s.max - s.min));
        v = s.min + (s.max - s.min) * std::pow (norm, 1.0f / skew);
    }
    else
        v = s.min + (s.max - s.min) * norm;

    if (s.step > 0.0f)
        v = s.min + std::round ((v - s.min) / s.step) * s.step;
    return v;
}

float toNorm (const ParamSpec& s, float value)
{
    switch (s.kind)
    {
        case ParamSpec::Choice: return (value + 0.5f) / (float) std::max (1, s.numChoices);
        case ParamSpec::Toggle: return value > 0.5f ? 1.0f : 0.0f;
        case ParamSpec::Knob:   break;
    }

    value = juce::jlimit (s.min, s.max, value);
    if (s.curve == ParamSpec::Symmetric)
    {
        const float x = std::sqrt (std::abs (value) / s.max);
        return 0.5f + 0.5f * (value < 0.0f ? -x : x);
    }
    if (s.curve == ParamSpec::Skew)
    {
        const float skew = std::log (0.5f) / std::log ((s.centre - s.min) / (s.max - s.min));
        return std::pow ((value - s.min) / (s.max - s.min), skew);
    }
    return (value - s.min) / (s.max - s.min);
}

juce::String format (const ParamSpec& s, float norm)
{
    if (s.kind == ParamSpec::Choice)
        return choicesOf (s)[choiceIndex (s, norm)];
    if (s.kind == ParamSpec::Toggle)
        return norm > 0.5f ? "On" : "Off";

    const float v = toValue (s, norm);
    const juce::String unit = juce::String::fromUTF8 (s.unit);

    // juce::String (double, 0) prints every decimal, so whole numbers use roundToInt.
    auto num = [] (float x) { return std::abs (x) < 10.0f ? juce::String (x, 1) : juce::String (juce::roundToInt (x)); };

    if (unit == "ms")
        return v >= 1000.0f ? juce::String (v / 1000.0f, 2) + " s" : num (v) + " ms";
    if (unit == "Hz" && std::abs (v) < 10.0f)
        return juce::String (v, 2) + " Hz";      // an LFO's speed: 0.3 Hz was shown as "0 Hz"
    if (unit == "Hz")
        return std::abs (v) >= 1000.0f ? juce::String (v / 1000.0f, 2) + " kHz" : juce::String (juce::roundToInt (v)) + " Hz";
    if (unit.isNotEmpty())
        return num (v) + " " + unit;
    if (s.step >= 1.0f)
        return juce::String (juce::roundToInt (v));
    if (s.min >= 0.0f && s.max <= 1.0f)
        return juce::String (juce::roundToInt (v * 100.0f)) + " %";
    if (s.min == -1.0f && s.max == 1.0f)
        return juce::String (juce::roundToInt (v * 100.0f)) + " %";
    return juce::String (v, 2);
}

float parse (const ParamSpec& s, const juce::String& text)
{
    float v = text.upToFirstOccurrenceOf (":", false, false).retainCharacters ("0123456789.,-").replaceCharacter (',', '.').getFloatValue();
    const juce::String unit = juce::String::fromUTF8 (s.unit);
    if (unit == "Hz" && text.containsIgnoreCase ("k"))
        v *= 1000.0f;
    else if (unit == "ms" && text.trimEnd().endsWithIgnoreCase ("s") && ! text.containsIgnoreCase ("ms"))
        v *= 1000.0f;
    else if (unit.isEmpty() && s.step < 1.0f && ((s.min >= 0.0f && s.max <= 1.0f) || (s.min == -1.0f && s.max == 1.0f)))
        v *= 0.01f;                             // shown as a percentage
    return toNorm (s, v);
}

//==============================================================================
namespace
{
// Removes DC with its corner at 5 Hz, far below anything that should be heard.
struct DcBlocker
{
    float x1[2] {}, y1[2] {}, pole = 0.999f;

    void prepare (double sr) noexcept { pole = 1.0f - (float) (twoPi * 5.0 / sr); }

    float process (int ch, float x) noexcept
    {
        const float y = x - x1[ch] + pole * y1[ch];
        x1[ch] = x;
        y1[ch] = y;
        return y;
    }
    void reset() noexcept { x1[0] = x1[1] = y1[0] = y1[1] = 0.0f; }
};

//------------------------------------------------------------------------------
// A choice inside an effect going from one option to another with both running (SON-02, 28-12-2026: the effect used to go down and
// up in 6 ms, which could still be heard as a click). Another choice asked for meanwhile waits until this one is there.
struct Turn
{
    int now = -1, was = -1, left = 0, length = 1;
    void jump() noexcept { now = was = -1; left = 0; }
    // the option to run now; true once, when it has just changed
    bool to (int wanted, double seconds, double rate) noexcept
    {
        if (now < 0) { now = was = wanted; return false; }
        if (now == wanted || left > 0) return false;
        was = now;
        now = wanted;
        left = length = std::max (1, (int) (seconds * rate));
        return true;
    }
    // what is left of the option before, 1 to 0
    float next() noexcept
    {
        if (left <= 0) return 0.0f;
        const float x = (float) left-- / (float) length;
        return x * x * (3.0f - 2.0f * x);
    }
};

//------------------------------------------------------------------------------
class HyperDimModule final : public Module
{
public:
    void prepare (double sr, int) override
    {
        sampleRate = sr;
        for (auto& d : lines) d.prepare ((int) (sr * 0.06));
        for (auto& d : dim) d.prepare ((int) (sr * 0.05));
        juce::Random rng (11);
        for (auto& ph : phases) ph = rng.nextDouble();
        reset();
    }

    void reset() override { for (auto& d : lines) d.reset(); for (auto& d : dim) d.reset(); jump(); }
    void jump() override { depthNow.fresh = aNow.fresh = bNow.fresh = hyperNow.fresh = dimNow.fresh = true; voicesTurn.jump(); }

    void process (float* L, float* R, int n, const float* norm, double) override
    {
        const float rate = value (HyperDim, 0, norm), detune = value (HyperDim, 1, norm);
        voicesTurn.to ((int) value (HyperDim, 2, norm), 0.03, sampleRate);
        const float hyperMix = value (HyperDim, 3, norm), size = value (HyperDim, 4, norm), dimMix = value (HyperDim, 5, norm);
        const auto& sn = sine();
        const float sr = (float) sampleRate;
        const float baseDelay = 0.012f * sr, depth = (0.0005f + detune * 0.004f) * sr;
        depthNow.to (depth, n);
        aNow.to ((0.006f + size * 0.018f) * sr, n);
        bNow.to ((0.009f + size * 0.025f) * sr, n);
        hyperNow.to (hyperMix, n);
        dimNow.to (dimMix, n);

        for (int i = 0; i < n; ++i)
        {
            const float l = L[i], r = R[i], deep = depthNow.next(), hyper = hyperNow.next();
            lines[0].push (l);
            lines[1].push (r);

            const float leaving = voicesTurn.next();
            const int voices = voicesTurn.now, before = leaving > 0.0f ? voicesTurn.was : 0;
            float hl = 0.0f, hr = 0.0f, ol = 0.0f, oright = 0.0f;
            for (int v = 0; v < std::max (voices, before); ++v)
            {
                phases[(size_t) v] += rate * (1.0 + 0.13 * v) / sampleRate;
                const float mod = sn (phases[(size_t) v]);
                const float d = baseDelay + (float) v * 0.0011f * sr + mod * deep;
                const float a = lines[0].read (d), b = lines[1].read (d);
                if (v < voices)
                {
                    const float pan = voices > 1 ? (float) v / (float) (voices - 1) : 0.5f;
                    hl += a * (1.0f - pan) * 2.0f;
                    hr += b * pan * 2.0f;
                }
                if (v < before)
                {
                    const float pan = before > 1 ? (float) v / (float) (before - 1) : 0.5f;
                    ol += a * (1.0f - pan) * 2.0f;
                    oright += b * pan * 2.0f;
                }
            }
            const float norm1 = 1.0f / (float) voices;
            hl *= norm1;
            hr *= norm1;
            if (before > 0)
            {
                hl += (ol / (float) before - hl) * leaving;
                hr += (oright / (float) before - hr) * leaving;
            }
            float outL = l + (hl - l) * hyper;
            float outR = r + (hr - r) * hyper;

            // Dimension: adds decorrelated side content; mono sum unchanged.
            const float mid = 0.5f * (outL + outR);
            dim[0].push (mid);
            dim[1].push (mid);
            const float side = (dim[0].read (aNow.next()) - dim[1].read (bNow.next())) * 0.7f * dimNow.next();
            outL += side;
            outR -= side;

            L[i] = outL;
            R[i] = outR;
        }
    }

private:
    double sampleRate = 48000.0;
    std::array<DelayLine, 2> lines, dim;
    std::array<double, 7> phases {};
    Glide depthNow, aNow, bNow, hyperNow, dimNow;
    Turn voicesTurn;
};

//------------------------------------------------------------------------------
class DistortionModule final : public Module
{
public:
    void prepare (double sr, int maxBlock) override
    {
        sampleRate = sr;
        dc.prepare (sr);

        // The harmonics of a clipper go far above the audio band: 8x at 44.1 and 48 kHz, 4x above.
        using OS = juce::dsp::Oversampling<float>;
        const size_t stages = sr < 60000.0 ? 3 : 2;
        for (auto* os : { &oversampling, &dryPath[0], &dryPath[1], &dryPath[2] })
        {
            *os = std::make_unique<OS> (2, stages, OS::filterHalfBandPolyphaseIIR, true);
            (*os)->initProcessing ((size_t) std::max (1, maxBlock));
        }
        reset();
    }

    void reset() override
    {
        if (oversampling) oversampling->reset();
        for (auto& path : dryPath)
            if (path) path->reset();
        filter.reset();
        dc.reset();
        holdCount = 0.0f;
        held[0] = held[1] = 0.0f;
        jump();
    }

    void jump() override { gainNow.fresh = biasNow.fresh = compNow.fresh = restNow.fresh = true; modeTurn.jump(); }

    static float shape (int mode, float x) noexcept
    {
        switch (mode)
        {
            case 0:  return x >= 0.0f ? std::tanh (x) : std::exp (std::max (x, -20.0f)) - 1.0f;                 // Tube
            case 1:  return std::tanh (x);                                                                     // Soft Clip
            case 2:  return juce::jlimit (-1.0f, 1.0f, x);                                                      // Hard Clip
            case 3:  return x >= 0.0f ? 1.0f - std::exp (-x) : -0.3f * (1.0f - std::exp (x));                   // Diode 1
            case 4:  return x >= 0.0f ? std::tanh (x) : 0.3f * std::tanh (3.0f * x);                            // Diode 2
            case 5:  { const float t = (x + 1.0f) * 0.25f; return 4.0f * std::abs (t - Dsp::floorFast (t + 0.5f)) - 1.0f; } // Lin. Fold
            case 6:  return std::sin (x * pi * 0.5f);                                                          // Sin Fold
            case 7:  return std::tanh (x * std::abs (x));                                                      // Zero-Square
            case 9:  return std::tanh (x + 0.3f) - 0.2913f;                                                    // Asym
            case 10: return std::abs (std::tanh (x));                                                          // Rectify
            case 11: { const float c = juce::jlimit (-1.5f, 1.5f, x); return c - (4.0f / 27.0f) * c * c * c; }  // X-Shaper
            case 12: { const float c = juce::jlimit (-1.5f, 1.5f, x + 0.25f); return c - (4.0f / 27.0f) * c * c * c - 0.2477f; }
            case 13: return std::sin (x);                                                                      // Sine Shaper
            case 14: return std::tanh (3.0f * x) * 0.7f + juce::jlimit (-1.0f, 1.0f, x) * 0.3f;                 // Stomp Box
            case 15: return x >= 0.0f ? std::tanh (x * 1.2f) : std::tanh (x * 0.9f);                           // Overdrive
            default: return x;
        }
    }

    void process (float* L, float* R, int n, const float* norm, double) override
    {
        const int asked = (int) value (Distortion, 0, norm);
        const float drive = value (Distortion, 1, norm);
        const float bias = value (Distortion, 2, norm) * 0.5f;
        const int filterMode = (int) value (Distortion, 3, norm);
        const int filterType = (int) value (Distortion, 4, norm);
        const float gain = dbToGain (drive * 36.0f);
        const float comp = 1.0f / std::sqrt (gain);

        if (filterMode != 0)
        {
            const Biquad::Kind kinds[] = { Biquad::LowPass, Biquad::BandPass, Biquad::HighPass };
            filter.set (kinds[filterType], sampleRate, value (Distortion, 5, norm), value (Distortion, 6, norm));
        }

        if (filterMode == 1)
            for (int i = 0; i < n; ++i) { L[i] = filter.process (0, L[i]); R[i] = filter.process (1, R[i]); }

        if (asked == 8)   // Downsample: sample and hold, no oversampling
        {
            const float factor = std::max (1.0f, (1.0f + drive * 31.0f) * (float) (sampleRate / 44100.0));
            for (int i = 0; i < n; ++i)
            {
                if (holdCount <= 0.0f) { held[0] = L[i]; held[1] = R[i]; holdCount += factor; }
                holdCount -= 1.0f;
                L[i] = held[0];
                R[i] = held[1];
            }
        }
        else
        {
            float* channels[] = { L, R };
            juce::dsp::AudioBlock<float> block (channels, 2, (size_t) n);
            auto up = oversampling->processSamplesUp (block);
            const int m = (int) up.getNumSamples();
            // What the shape makes of silence (Bias DC) is taken away before the filters, not only by the DC filter after them,
            // which started from zero: the effect began with a thump (COMB-02, 27-12-2026).
            if (modeTurn.to (asked, 0.015, sampleRate * m / std::max (1, n)))
                restNow.fresh = true;
            const int mode = modeTurn.now;
            gainNow.to (gain, m);
            biasNow.to (bias, m);
            compNow.to (comp, m);
            restNow.to (bias != 0.0f ? shape (mode, bias) : 0.0f, m);
            float* dl = up.getChannelPointer (0);
            float* dr = up.getChannelPointer (1);
            for (int i = 0; i < m; ++i)
            {
                const float g = gainNow.next(), b = biasNow.next(), c = compNow.next(), rest = restNow.next();
                const float xl = dl[i] * g + b, xr = dr[i] * g + b;
                dl[i] = (shape (mode, xl) - rest) * c;
                dr[i] = (shape (mode, xr) - rest) * c;
                if (const float leaving = modeTurn.next(); leaving > 0.0f)
                {
                    const float restOld = shape (modeTurn.was, b);
                    dl[i] += ((shape (modeTurn.was, xl) - restOld) * c - dl[i]) * leaving;
                    dr[i] += ((shape (modeTurn.was, xr) - restOld) * c - dr[i]) * leaving;
                }
            }
            oversampling->processSamplesDown (block);
            for (int i = 0; i < n; ++i) { L[i] = dc.process (0, L[i]); R[i] = dc.process (1, R[i]); }
        }

        if (filterMode == 2)
            for (int i = 0; i < n; ++i) { L[i] = filter.process (0, L[i]); R[i] = filter.process (1, R[i]); }
    }

    // The oversampling filters shift the phase, so the dry signal goes through the same ones.
    // (not Downsample, which runs as it is: FX-09, 27-12-2026)
    bool shifts (const float* norm) const override { return (int) value (Distortion, 0, norm) != 8; }
    double settleSeconds() const override { return 0.002; }
    void clearAlign (int path) override { if (dryPath[(size_t) path]) dryPath[(size_t) path]->reset(); }
    void align (int path, float* L, float* R, int n) override
    {
        float* channels[] = { L, R };
        juce::dsp::AudioBlock<float> block (channels, 2, (size_t) n);
        dryPath[(size_t) path]->processSamplesUp (block);
        dryPath[(size_t) path]->processSamplesDown (block);
    }

private:
    double sampleRate = 48000.0;
    std::unique_ptr<juce::dsp::Oversampling<float>> oversampling;
    std::array<std::unique_ptr<juce::dsp::Oversampling<float>>, 3> dryPath;
    Glide gainNow, biasNow, compNow, restNow;
    Turn modeTurn;
    Biquad filter;
    DcBlocker dc;
    float holdCount = 0.0f, held[2] {};
};

//------------------------------------------------------------------------------
// Phase Distortion (06-12-2026): each channel read from a short delay line at a time that the signal itself moves.
// Eight times oversampled (four times above 60 kHz), the read cubic: the sidebands a fast phase makes stay in the band.
//   Auto-PM: the phase moved by the signal (through Tono, a low-pass), Drive squared: up to 1.2 ms at full scale. Normalizar divides it by its own level (a follower of 5 ms up, 80 ms down), so that
//   soft passages bend as much as loud ones. Asimetría moves the positive half more than the negative (even harmonics).
//   Retardo modulado: the delay is Intensidad x (1 + m) / 2 with m the signal through a resonant low-pass at Corte; the
//   lows mostly steer it. Drive scales m.
//   Estéreo: each side's phase driven more by the other side's signal.
class PhaseDistModule final : public Module
{
public:
    void prepare (double sr, int maxBlock) override
    {
        sampleRate = sr;
        using OS = juce::dsp::Oversampling<float>;
        const size_t stages = sr < 60000.0 ? 3 : 2;       // 8x (4x above 60 kHz): a fast phase makes wide sidebands
        factor = 1 << stages;
        osRate = sr * factor;
        for (auto* os : { &oversampling, &dryPath })
        {
            *os = std::make_unique<OS> (2, stages, OS::filterHalfBandPolyphaseIIR, true);
            (*os)->initProcessing ((size_t) std::max (1, maxBlock));
        }
        size = 1;
        while (size < (int) (osRate * 0.03) + 8)
            size <<= 1;
        for (auto& l : line)
            l.assign ((size_t) size, 0.0f);
        for (auto& l : dryLine)
            l.assign ((size_t) size, 0.0f);
        centreTrack.assign ((size_t) (std::max (1, maxBlock) * factor), 4.0f);
        reset();
    }

    void reset() override
    {
        if (oversampling) oversampling->reset();
        if (dryPath) dryPath->reset();
        // (only what can be read before it is written again: 12 ms behind the start, not the whole 30 ms)
        const int reach = std::min (size, (int) (osRate * 0.012) + 16);
        for (auto* lines : { &line, &dryLine })
            for (auto& l : *lines)
                std::fill (l.end() - reach, l.end(), 0.0f);
        write = dryWrite[0] = dryWrite[1] = 0;
        jump();
        for (int c = 0; c < 2; ++c)
        {
            tone[c] = env[c] = 0.0f;
            svfLow[c] = svfBand[c] = 0.0f;
        }
        drive = -1.0f;
    }

    void process (float* L, float* R, int n, const float* norm, double) override
    {
        const int mode = (int) value (PhaseDist, 0, norm);
        const float target = value (PhaseDist, 1, norm);
        const float toneHz = value (PhaseDist, 2, norm);
        const bool normalise = value (PhaseDist, 3, norm) > 0.5f;
        const float asym = value (PhaseDist, 4, norm);
        const float cutHz = value (PhaseDist, 5, norm);
        const float q = value (PhaseDist, 6, norm);
        const float depthMs = value (PhaseDist, 7, norm);
        const float cross = value (PhaseDist, 8, norm) * 0.5f;
        const float fs = (float) osRate;
        const float toneCoef = 1.0f - std::exp (-twoPi * toneHz / fs);
        const float envUp = 1.0f - std::exp (-1.0f / (0.005f * fs)), envDown = 1.0f - std::exp (-1.0f / (0.08f * fs));
        const float g = std::tan (pi * std::min (cutHz, 0.2f * fs) / fs), k = 1.0f / q;
        const float a1 = 1.0f / (1.0f + g * (g + k)), a2 = g * a1, a3 = g * a2;
        // Auto-PM: 1 at full scale and full Drive moves up to 1.2 ms (about 1.7 radians at 220 Hz); Drive squared, for a
        // fine start. The line reads behind a centre so the moves go both ways.
        // The room for the moves is what Drive and Asimetría ask for (FX-04, 28-12-2026: it was always that of the largest move there can
        // be, and everything came out 4.9 ms late). It grows with them at once and goes back slowly (half a millisecond a second), so
        // that a Drive that comes and goes does not bend the pitch with it.
        const float pmSamples = 0.0012f * fs;
        roomNow.to (2.0f * (1.0f + std::max (0.0f, -asym)), std::max (1, n * factor));
        if (drive < 0.0f)
            drive = target;
        const float delaySamples = depthMs * 0.001f * fs;
        nominal = mode == 0 ? -1.0f : 2.0f + delaySamples * 0.5f;       // (-1: the centre, sample by sample)

        float* channels[] = { L, R };
        juce::dsp::AudioBlock<float> block (channels, 2, (size_t) n);
        auto up = oversampling->processSamplesUp (block);
        float* x[] = { up.getChannelPointer (0), up.getChannelPointer (1) };
        const int m = (int) up.getNumSamples();
        const float step = (target - drive) / (float) std::max (1, m);
        delayNow.to (delaySamples, m);
        for (int i = 0; i < m; ++i)
        {
            const float delaySpan = delayNow.next();
            drive += step;
            const float reach = drive * drive * pmSamples, room = 4.0f + reach * roomNow.next();
            centre = std::max (room, centre - 0.0005f);
            centreTrack[(size_t) i] = centre;
            float mod[2];
            for (int c = 0; c < 2; ++c)
            {
                const float s = x[c][i];
                line[c][(size_t) write] = s;
                if (mode == 0)
                {
                    tone[c] += (s - tone[c]) * toneCoef;
                    const float a = std::abs (tone[c]);
                    env[c] += (a - env[c]) * (a > env[c] ? envUp : envDown);
                    float v = normalise ? tone[c] / std::max (env[c], 1.0e-3f) * 0.5f : tone[c];
                    v = juce::jlimit (-2.0f, 2.0f, v);
                    mod[c] = v + asym * std::abs (v);
                }
                else
                {
                    // TPT state-variable low-pass
                    const float v3 = s - svfLow[c];
                    const float v1 = a1 * svfBand[c] + a2 * v3;
                    const float v2 = svfLow[c] + a2 * svfBand[c] + a3 * v3;
                    svfBand[c] = 2.0f * v1 - svfBand[c];
                    svfLow[c] = 2.0f * v2 - svfLow[c];
                    mod[c] = juce::jlimit (-1.0f, 1.0f, v2);
                }
            }
            for (int c = 0; c < 2; ++c)
            {
                const float mc = (1.0f - cross) * mod[c] + cross * mod[1 - c];
                const float d = mode == 0 ? std::max (2.0f, centre + reach * mc)
                                          : 2.0f + delaySpan * 0.5f * (1.0f + juce::jlimit (-1.0f, 1.0f, drive * 2.0f * mc));
                x[c][i] = read (line[c], d) ;
            }
            write = (write + 1) & (size - 1);
        }
        oversampling->processSamplesDown (block);
        drive = target;
    }

    // The dry signal goes through the same filters and the same fixed delay as the wet one (Auto-PM's centre; the
    // modulated delay starts at 2 samples), so Mix blends them in phase.
    // (Not for the sounds in parallel with its bus: up to 5 ms on all of them is not wanted, FX-02.)
    bool shifts (const float*) const override { return true; }
    bool shiftsBus (const float*) const override { return false; }
    double settleSeconds() const override { return 0.012; }
    void jump() override { delayNow.fresh = nominalNow.fresh = roomNow.fresh = true; centre = 0.0f; }
    void align (int, float* L, float* R, int n) override
    {
        float* channels[] = { L, R };
        juce::dsp::AudioBlock<float> block (channels, 2, (size_t) n);
        auto up = dryPath->processSamplesUp (block);
        const int m = (int) up.getNumSamples();
        const bool tracks = nominal < 0.0f;
        if (! tracks)
            nominalNow.to (nominal, m);
        float* d[] = { up.getChannelPointer (0), up.getChannelPointer (1) };
        for (int i = 0; i < m; ++i)
        {
            const float delay = tracks ? centreTrack[(size_t) i] : nominalNow.next();
            for (int c = 0; c < 2; ++c)
            {
                dryLine[c][(size_t) dryWrite[c]] = d[c][i];
                d[c][i] = readLine (dryLine[c], dryWrite[c], delay);
                dryWrite[c] = (dryWrite[c] + 1) & (size - 1);
            }
        }
        dryPath->processSamplesDown (block);
    }

private:
    float read (const std::vector<float>& l, float delay) const noexcept { return readLine (l, write, delay); }

    float readLine (const std::vector<float>& l, int at, float delay) const noexcept
    {
        const float pos = (float) at - delay;
        const float fl = std::floor (pos);
        const float t = pos - fl;
        const int i1 = (int) fl & (size - 1);
        const int i0 = (i1 - 1) & (size - 1), i2 = (i1 + 1) & (size - 1), i3 = (i1 + 2) & (size - 1);
        const float y0 = l[(size_t) i0], y1 = l[(size_t) i1], y2 = l[(size_t) i2], y3 = l[(size_t) i3];
        // Hermite
        const float c1 = 0.5f * (y2 - y0), c2 = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3, c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
        return ((c3 * t + c2) * t + c1) * t + y1;
    }

    double sampleRate = 48000.0, osRate = 192000.0;
    int factor = 4, size = 1, write = 0;
    std::unique_ptr<juce::dsp::Oversampling<float>> oversampling, dryPath;
    std::array<std::vector<float>, 2> line, dryLine;
    int dryWrite[2] {};
    float nominal = 4.0f, centre = 0.0f;
    std::vector<float> centreTrack;         // the centre of the piece just made, for the dry
    Glide delayNow, nominalNow, roomNow;
    float tone[2] {}, env[2] {}, svfLow[2] {}, svfBand[2] {};
    float drive = -1.0f;
};

//------------------------------------------------------------------------------
class FlangerModule final : public Module
{
public:
    void prepare (double sr, int) override { sampleRate = sr; for (auto& d : lines) d.prepare ((int) (sr * 0.02)); reset(); }
    void reset() override { for (auto& d : lines) d.reset(); fb[0] = fb[1] = 0.0f; jump(); }
    void jump() override { depthNow.fresh = true; }

    void process (float* L, float* R, int n, const float* norm, double) override
    {
        const float rate = value (Flanger, 0, norm);
        depthNow.to (value (Flanger, 1, norm), n);
        const float feedback = value (Flanger, 2, norm), phaseOffset = value (Flanger, 3, norm) / 360.0f;
        const float sr = (float) sampleRate;
        const auto& sn = sine();
        float* io[] = { L, R };

        for (int i = 0; i < n; ++i)
        {
            phase += rate / sampleRate;
            const float depth = depthNow.next();
            for (int ch = 0; ch < 2; ++ch)
            {
                const float lfo = 0.5f + 0.5f * sn (phase + (ch == 1 ? phaseOffset : 0.0f));
                const float d = (0.0005f + depth * 0.007f * lfo) * sr;
                const float x = io[ch][i];
                lines[(size_t) ch].push (x + fb[ch] * feedback);
                const float y = lines[(size_t) ch].read (d);
                fb[ch] = y;
                io[ch][i] = 0.5f * (x + y);
            }
        }
    }

private:
    double sampleRate = 48000.0, phase = 0.0;
    std::array<DelayLine, 2> lines;
    float fb[2] {};
    Glide depthNow;
};

//------------------------------------------------------------------------------
class PhaserModule final : public Module
{
public:
    void prepare (double sr, int) override { sampleRate = sr; reset(); }
    void reset() override { for (auto& ch : state) ch.fill (0.0f); fb[0] = fb[1] = 0.0f; }

    void process (float* L, float* R, int n, const float* norm, double) override
    {
        const float rate = value (Phaser, 0, norm), depth = value (Phaser, 1, norm), freq = value (Phaser, 2, norm);
        const float feedback = value (Phaser, 3, norm), phaseOffset = value (Phaser, 4, norm) / 360.0f;
        static const int stageCounts[] = { 2, 4, 6, 8, 12 };
        const int stages = stageCounts[(int) value (Phaser, 5, norm)];
        const auto& sn = sine();
        float* io[] = { L, R };

        for (int i = 0; i < n; ++i)
        {
            phase += rate / sampleRate;
            for (int ch = 0; ch < 2; ++ch)
            {
                const float lfo = sn (phase + (ch == 1 ? phaseOffset : 0.0f));
                const float fc = juce::jlimit (20.0f, (float) sampleRate * 0.45f, freq * std::exp2 (depth * 3.0f * lfo));
                const float t = std::tan (pi * fc / (float) sampleRate);
                const float a = (t - 1.0f) / (t + 1.0f);
                const float x = io[ch][i];
                float y = x + fb[ch] * feedback;
                auto& st = state[(size_t) ch];
                for (int s = 0; s < stages; ++s)
                {
                    const float out = a * y + st[(size_t) s];
                    st[(size_t) s] = y - a * out;
                    y = out;
                }
                fb[ch] = y;
                io[ch][i] = 0.5f * (x + y);
            }
        }
    }

private:
    double sampleRate = 48000.0, phase = 0.0;
    std::array<std::array<float, 12>, 2> state {};
    float fb[2] {};
};

//------------------------------------------------------------------------------
class ChorusModule final : public Module
{
public:
    void prepare (double sr, int) override { sampleRate = sr; for (auto& d : lines) d.prepare ((int) (sr * 0.05)); reset(); }
    void reset() override { for (auto& d : lines) d.reset(); lp.reset(); fb[0] = fb[1] = 0.0f; jump(); }
    void jump() override { aNow.fresh = bNow.fresh = depthNow.fresh = true; }

    void process (float* L, float* R, int n, const float* norm, double) override
    {
        const float rate = value (Chorus, 0, norm);
        aNow.to (value (Chorus, 1, norm) * 0.001f * (float) sampleRate, n);
        bNow.to (value (Chorus, 2, norm) * 0.001f * (float) sampleRate, n);
        depthNow.to (value (Chorus, 3, norm) * 0.003f * (float) sampleRate, n);
        const float feedback = value (Chorus, 4, norm);
        lp.set (Biquad::LowPass, sampleRate, value (Chorus, 5, norm), 0.707f);
        const auto& sn = sine();
        float* io[] = { L, R };

        for (int i = 0; i < n; ++i)
        {
            phase += rate / sampleRate;
            const float d1 = aNow.next(), d2 = bNow.next(), depth = depthNow.next();
            for (int ch = 0; ch < 2; ++ch)
            {
                const float x = io[ch][i];
                lines[(size_t) ch].push (x + fb[ch] * feedback);
                const float off = ch == 0 ? 0.0f : 0.25f;
                const float a = lines[(size_t) ch].read (std::max (1.0f, d1 + depth * (1.0f + sn (phase + off))));
                const float b = lines[(size_t) ch].read (std::max (1.0f, d2 + depth * (1.0f + sn (phase + off + 0.5))));
                const float wet = lp.process (ch, 0.5f * (a + b));
                fb[ch] = wet;
                io[ch][i] = wet;
            }
        }
    }

private:
    double sampleRate = 48000.0, phase = 0.0;
    std::array<DelayLine, 2> lines;
    Biquad lp;
    float fb[2] {};
    Glide aNow, bNow, depthNow;
};

//------------------------------------------------------------------------------
class DelayModule final : public Module
{
public:
    void prepare (double sr, int) override
    {
        sampleRate = sr;
        for (auto& d : lines) d.prepare ((int) (sr * 6.0));
        tap.prepare ((int) (sr * 6.0));
        reset();
    }

    void reset() override
    {
        for (auto& d : lines) d.reset();
        tap.reset();
        hp.reset();
        lp.reset();
        jump();
    }

    void jump() override { timeL = timeR = -1.0; divL.jump(); divR.jump(); }

    void process (float* L, float* R, int n, const float* norm, double bpm) override
    {
        const bool sync = value (Delay, 0, norm) > 0.5f;
        const bool link = value (Delay, 5, norm) > 0.5f;
        // Another División: from one echo to the other, with both read for 30 ms (SON-02, 28-12-2026: the time ran from one to the other,
        // a chirp). The Tiempo knob and the song's tempo go on moving it as a tape does.
        const int linkedDiv = (int) value (Delay, link ? 3 : 4, norm);
        const double fromL = timeL, fromR = timeR;
        const bool cutL = sync && divL.to ((int) value (Delay, 3, norm), 0.03, sampleRate), cutR = sync && divR.to (linkedDiv, 0.03, sampleRate);
        if (! sync) { divL.jump(); divR.jump(); }
        auto seconds = [&] (int msIndex, int divIndex)
        {
            return sync ? beatsForDivision (divIndex == 3 ? divL.now : divR.now) * 60.0 / bpm : value (Delay, msIndex, norm) / 1000.0;
        };
        // A time longer than the memory, half of it: it keeps to the beat (FX-10, 27-12-2026: "4 comp" under 163 BPM repeated at 5.9 s)
        const double maxT = sampleRate * 5.9;
        const auto samples = [&] (int msIndex, int divIndex)
        {
            double t = seconds (msIndex, divIndex) * sampleRate;
            while (t > maxT)
                t *= 0.5;
            return (float) std::max (1.0, t);
        };
        const float targetL = samples (1, 3);
        const float targetR = link && ! sync ? targetL : samples (2, 4);
        if (timeL < 0.0) { timeL = targetL; timeR = targetR; }
        else
        {
            if (cutL) { oldL = fromL; timeL = targetL; }
            if (cutR) { oldR = fromR; timeR = targetR; }
        }

        const float feedback = value (Delay, 6, norm);
        const int mode = (int) value (Delay, 7, norm);
        const float centre = value (Delay, 8, norm), width = value (Delay, 9, norm);
        hp.set (Biquad::HighPass, sampleRate, centre / std::exp2 (width * 0.5f), 0.707f);
        lp.set (Biquad::LowPass, sampleRate, centre * std::exp2 (width * 0.5f), 0.707f);
        const double smooth = 1.0 - std::exp (-1.0 / (0.05 * sampleRate));
        // (in double, and to the very target: in float it stopped short of it, up to 3 ms at 192 kHz. FX-18, 27-12-2026)
        const auto towards = [smooth] (double& time, float target)
        {
            time += (target - time) * smooth;
            if (std::abs (target - time) < 0.01)
                time = target;
        };

        for (int i = 0; i < n; ++i)
        {
            towards (timeL, targetL);
            towards (timeR, targetR);
            const float leaveL = divL.next(), leaveR = divR.next();
            float inL = L[i], inR = R[i];

            if (mode == 2)   // Tap→Delay: the input first passes a single tap of the L time
            {
                tap.push (0.5f * (inL + inR));
                inL = inR = both (tap, timeL, oldL, leaveL);
            }

            const float dl = mode == 2 ? both (lines[0], timeR, oldR, leaveR) : both (lines[0], timeL, oldL, leaveL);
            const float dr = both (lines[1], timeR, oldR, leaveR);
            const float fl = lp.process (0, hp.process (0, dl));
            const float fr = lp.process (1, hp.process (1, dr));

            if (mode == 1)
            {
                lines[0].push ((inL + inR) * 0.5f + feedback * fr);
                lines[1].push (feedback * fl);
            }
            else
            {
                lines[0].push (inL + feedback * fl);
                lines[1].push (inR + feedback * fr);
            }

            L[i] = mode == 2 ? fl + inL : fl;
            R[i] = mode == 2 ? fr + inR : fr;
        }
    }

private:
    double sampleRate = 48000.0;
    std::array<DelayLine, 2> lines;
    DelayLine tap;
    Biquad hp, lp;
    static float both (const DelayLine& line, double time, double old, float leaving) noexcept
    {
        const float x = line.read ((float) time);
        return leaving > 0.0f ? x + (line.read ((float) old) - x) * leaving : x;
    }
    double timeL = -1.0, timeR = -1.0, oldL = 1.0, oldR = 1.0;
    Turn divL, divR;
};

//------------------------------------------------------------------------------
class CompressorModule final : public Module
{
public:
    void prepare (double sr, int) override
    {
        sampleRate = sr;
        const juce::dsp::ProcessSpec spec { sr, 1, 2 };
        for (auto& x : xover) x.prepare (spec);
        xover[0].setCutoffFrequency (88.0f);
        xover[1].setCutoffFrequency (2500.0f);
        allpass.prepare (spec);
        allpass.setType (juce::dsp::LinkwitzRileyFilterType::allpass);
        allpass.setCutoffFrequency (2500.0f);
        for (auto& path : dryPath)
            for (size_t k = 0; k < 2; ++k)
            {
                path[k].prepare (spec);
                path[k].setType (juce::dsp::LinkwitzRileyFilterType::allpass);
                path[k].setCutoffFrequency (k == 0 ? 88.0f : 2500.0f);
            }
        reset();
    }

    // Its three bands together are the sound with its phase turned: the dry it is blended with takes the same turn (FX-01,
    // 27-12-2026: with Mix in the middle, whole bands were cancelled).
    bool shifts (const float* norm) const override { return value (Compressor, 5, norm) > 0.5f; }
    double settleSeconds() const override { return 0.02; }
    void align (int path, float* L, float* R, int n) override
    {
        for (auto& x : dryPath[(size_t) path])
            for (int i = 0; i < n; ++i)
            {
                L[i] = x.processSample (0, L[i]);
                R[i] = x.processSample (1, R[i]);
            }
    }
    void clearAlign (int path) override { for (auto& x : dryPath[(size_t) path]) x.reset(); }

    void reset() override
    {
        for (auto& x : xover) x.reset();
        for (int path = 0; path < 3; ++path) clearAlign (path);
        allpass.reset();
        env.fill (-120.0f);
        jump();
    }

    void jump() override { makeupNow.fresh = true; }

    float compute (int band, float level, float threshold, float ratio, float upward, float atk, float rel) noexcept
    {
        const float db = 20.0f * std::log10 (std::max (level, 1.0e-6f));
        auto& e = env[(size_t) band];
        e = db > e ? db + (e - db) * atk : db + (e - db) * rel;

        float target = 0.0f;
        if (e > threshold)
            target = (threshold - e) * (1.0f - 1.0f / ratio);
        else if (upward > 0.0f && e > -70.0f)
        {
            const float upThreshold = threshold - 12.0f;
            if (e < upThreshold)        // it comes in over the 10 dB above -70 (FX-16, 27-12-2026: up to 24 dB in one sample)
                target = std::min (24.0f, (upThreshold - e) * upward * 0.6f) * std::min (1.0f, (e + 70.0f) * 0.1f);
        }
        return dbToGain (target);
    }

    void process (float* L, float* R, int n, const float* norm, double) override
    {
        const float threshold = value (Compressor, 0, norm), ratio = value (Compressor, 1, norm);
        const float atk = std::exp (-1.0f / (value (Compressor, 2, norm) * 0.001f * (float) sampleRate));
        const float rel = std::exp (-1.0f / (value (Compressor, 3, norm) * 0.001f * (float) sampleRate));
        makeupNow.to (dbToGain (value (Compressor, 4, norm)), n);
        const bool multiband = value (Compressor, 5, norm) > 0.5f;
        const float upward = multiband ? value (Compressor, 6, norm) : 0.0f;

        for (int i = 0; i < n; ++i)
        {
            const float makeup = makeupNow.next();
            if (! multiband)
            {
                const float g = compute (0, std::max (std::abs (L[i]), std::abs (R[i])), threshold, ratio, 0.0f, atk, rel) * makeup;
                L[i] *= g;
                R[i] *= g;
                continue;
            }

            float bandsL[3], bandsR[3];
            for (int ch = 0; ch < 2; ++ch)
            {
                float* b = ch == 0 ? bandsL : bandsR;
                float low, rest, mid, high;
                xover[0].processSample (ch, ch == 0 ? L[i] : R[i], low, rest);
                xover[1].processSample (ch, rest, mid, high);
                b[0] = allpass.processSample (ch, low); b[1] = mid; b[2] = high;
            }

            float outL = 0.0f, outR = 0.0f;
            for (int b = 0; b < 3; ++b)
            {
                const float g = compute (b, std::max (std::abs (bandsL[b]), std::abs (bandsR[b])), threshold, ratio, upward, atk, rel);
                outL += bandsL[b] * g;
                outR += bandsR[b] * g;
            }
            L[i] = outL * makeup;
            R[i] = outR * makeup;
        }
    }

private:
    double sampleRate = 48000.0;
    std::array<juce::dsp::LinkwitzRileyFilter<float>, 2> xover;
    juce::dsp::LinkwitzRileyFilter<float> allpass;
    std::array<std::array<juce::dsp::LinkwitzRileyFilter<float>, 2>, 3> dryPath;
    std::array<float, 3> env {};
    Glide makeupNow;
};

//------------------------------------------------------------------------------
// A biquad for very low frequencies at high rates, where the arithmetic of the other one adds noise under the band (FX-28,
// 27-12-2026: up to 13 dB at 192 kHz). Anywhere else it is the other one, bit for bit.
struct FineBiquad : Biquad
{
    bool plain = false;         // always the other one's arithmetic
    void reset() noexcept { Biquad::reset(); d1[0] = d1[1] = d2[0] = d2[1] = 0.0; }

    void set (Kind kind, double sr, float freq, float q, float gainDb = 0.0f) noexcept
    {
        double c[5];
        Biquad::set (kind, sr, freq, q, gainDb, c);
        const bool wanted = ! plain && sr > 90000.0 && freq < 0.0016 * sr;
        if (wanted != fine)
            for (int ch = 0; ch < 2; ++ch)
            {
                if (wanted) { d1[ch] = z1[ch]; d2[ch] = z2[ch]; }
                else        { z1[ch] = (float) d1[ch]; z2[ch] = (float) d2[ch]; }
            }
        fine = wanted;
        std::copy (c, c + 5, k);
    }

    float process (int ch, float x) noexcept
    {
        if (! fine)
            return Biquad::process (ch, x);
        const double y = k[0] * x + d1[ch];
        d1[ch] = k[1] * x - k[3] * y + d2[ch];
        d2[ch] = k[2] * x - k[4] * y;
        return (float) y;
    }

    std::array<double, 5> coefs() const noexcept { return { k[0], k[1], k[2], k[3], k[4] }; }
    void use (const std::array<double, 5>& c) noexcept
    {
        std::copy (c.begin(), c.end(), k);
        b0 = (float) c[0]; b1 = (float) c[1]; b2 = (float) c[2]; a1 = (float) c[3]; a2 = (float) c[4];
    }

private:
    double k[5] { 1.0, 0.0, 0.0, 0.0, 0.0 }, d1[2] {}, d2[2] {};
    bool fine = false;
};

// Its knobs moving, a biquad goes from one curve to the next sample by sample (SON-02, 28-12-2026: a step every 16 samples could be
// heard as a click with a knob moved from end to end). At rest it is as it was, bit for bit.
struct BiquadGlide
{
    std::array<double, 5> from {}, to {};
    bool fresh = true, moves = false;
    float step = 0.0f, at = 0.0f;

    template <typename Set>
    void set (FineBiquad& f, int n, Set&& put) noexcept
    {
        const auto was = f.coefs();
        put();
        to = f.coefs();
        moves = ! fresh && was != to;
        fresh = false;
        from = was;
        step = 1.0f / (float) std::max (1, n);
        at = 0.0f;
    }
    void next (FineBiquad& f) noexcept
    {
        if (! moves)
            return;
        at += step;
        if (at > 0.9999f) { f.use (to); moves = false; return; }
        std::array<double, 5> c;
        for (size_t i = 0; i < 5; ++i) c[i] = from[i] + (to[i] - from[i]) * (double) at;
        f.use (c);
    }
};

//------------------------------------------------------------------------------
// 8-line feedback delay network with input diffusion. The five types change line
// lengths, diffusion, damping, modulation and colouring (own designs inspired by the
// character the names suggest, not models of Serum's algorithms).
class ReverbModule final : public Module
{
public:
    void prepare (double sr, int) override
    {
        sampleRate = sr;
        lowCut.plain = highCut.plain = true;
        for (auto& d : lines) d.prepare ((int) (sr * 0.5));
        for (auto& d : diffusers) d.prepare ((int) (sr * 0.05));
        predelay.prepare ((int) (sr * 0.3));
        reset();
    }

    void reset() override
    {
        for (auto& d : lines) d.reset();
        for (auto& d : diffusers) d.reset();
        predelay.reset();
        damp.fill (0.0f);
        lowCut.reset();
        highCut.reset();
        holdCount = 0.0f;
        held[0] = held[1] = 0.0f;
        jump();
    }

    void jump() override
    {
        for (auto& g : lengthNow) g.fresh = true;
        for (auto& g : diffNow) g.fresh = true;
        preNow.fresh = widthNow.fresh = true;
        typeTurn.jump();
        lowGlide.fresh = highGlide.fresh = true;
    }

    void process (float* L, float* R, int n, const float* norm, double) override
    {
        const bool turns = typeTurn.to ((int) value (Reverb, 0, norm), 0.03, sampleRate);
        const int type = typeTurn.now;
        const float size = value (Reverb, 1, norm), decay = value (Reverb, 2, norm);
        const float pre = value (Reverb, 3, norm) * 0.001f * (float) sampleRate;
        const float dampAmt = value (Reverb, 4, norm), width = value (Reverb, 7, norm);
        lowGlide.set (lowCut, n, [&] { lowCut.set (Biquad::HighPass, sampleRate, value (Reverb, 5, norm), 0.707f); });
        highGlide.set (highCut, n, [&] { highCut.set (Biquad::LowPass, sampleRate, value (Reverb, 6, norm), 0.707f); });

        //                                 Plate  Hall   Vintage Nitrous Basin
        static const float lengthScale[] = { 0.55f, 1.0f,  0.8f,   0.7f,   1.8f };
        static const float diffusion[]   = { 0.75f, 0.6f,  0.5f,   0.7f,   0.8f };
        static const float modDepth[]    = { 2.0f,  6.0f,  18.0f,  25.0f,  8.0f };
        static const float dampBias[]    = { 0.0f,  0.15f, 0.45f,  -0.2f,  0.5f };
        static const float baseMs[8] = { 29.7f, 37.1f, 41.1f, 43.7f, 53.3f, 59.9f, 67.7f, 73.1f };

        const float sr = (float) sampleRate;
        const float scale = (0.35f + size * 1.65f) * lengthScale[type];
        float lengths[8], gains[8];
        for (int k = 0; k < 8; ++k)
        {
            lengths[k] = std::min (baseMs[k] * scale * 0.001f * sr, sr * 0.48f);
            gains[k] = std::pow (10.0f, -3.0f * (lengths[k] / sr) / std::max (0.1f, decay));
        }

        // (the same brightness and movement at any rate, as at 48 kHz: FX-12, 27-12-2026)
        const float sizeOfRate = sampleRate == 48000.0 ? 1.0f : (float) (sampleRate / 48000.0);
        float dampCoef = juce::jlimit (0.0f, 0.95f, dampAmt * 0.8f + dampBias[type]);
        if (sizeOfRate != 1.0f)
            dampCoef = std::pow (dampCoef, 1.0f / sizeOfRate);
        const float swing = modDepth[type] * sizeOfRate;
        const float diff = diffusion[type];
        static const float diffMs[4] = { 4.7f, 3.6f, 12.7f, 9.3f };
        const auto& sn = sine();
        // Another type: its lengths are other places of the lines, and going there at once was a step that then went round and
        // round (SON-02, 27-12-2026). For 30 ms the lines are read at both.
        if (turns)
        {
            for (size_t k = 0; k < 8; ++k)
                old.lengths[k] = lengthNow[k].now;
            for (size_t a = 0; a < 4; ++a)
                old.diffusers[a] = diffNow[a].now;
            old.gains = gainsWere;
            old.type = typeTurn.was;
            for (auto& g : lengthNow) g.fresh = true;
            for (auto& g : diffNow) g.fresh = true;
        }
        std::copy (std::begin (gains), std::end (gains), gainsWere.begin());
        float dampOld = juce::jlimit (0.0f, 0.95f, dampAmt * 0.8f + dampBias[old.type]);
        if (sizeOfRate != 1.0f)
            dampOld = std::pow (dampOld, 1.0f / sizeOfRate);
        // Tamaño, Pre-delay and Ancho go to where they are set sample by sample (FX-05, SON-03): a length that jumps is a cut
        for (int k = 0; k < 8; ++k)
            lengthNow[(size_t) k].to (lengths[k], n);
        for (int a = 0; a < 4; ++a)
            diffNow[(size_t) a].to (std::max (1.0f, diffMs[a] * (0.5f + size) * 0.001f * sr * (type == 4 ? 2.0f : 1.0f)), n);
        preNow.to (pre, n);
        widthNow.to (width, n);

        for (int i = 0; i < n; ++i)
        {
            float in = 0.5f * (L[i] + R[i]);
            predelay.push (in);
            const float before = preNow.next();
            in = before > 1.0f ? predelay.read (before) : in;
            const float leaving = typeTurn.next();     // what is left of the type before

            for (int a = 0; a < 4; ++a)
            {
                float delayed = diffusers[(size_t) a].read (diffNow[(size_t) a].next());
                if (leaving > 0.0f)
                    delayed += (diffusers[(size_t) a].read (old.diffusers[(size_t) a]) - delayed) * leaving;
                const float share = leaving > 0.0f ? diff + (diffusion[old.type] - diff) * leaving : diff;
                const float v = in + share * delayed;
                diffusers[(size_t) a].push (v);
                in = delayed - share * v;
            }

            modPhase += 0.37 / sampleRate;
            float outs[8];
            for (int k = 0; k < 8; ++k)
            {
                const float mod = (k & 1) ? swing * sn (modPhase + k * 0.125) : 0.0f;
                outs[k] = lines[(size_t) k].read (std::max (1.0f, lengthNow[(size_t) k].next() + mod));
                if (leaving > 0.0f)
                {
                    const float modOld = (k & 1) ? modDepth[old.type] * sizeOfRate * sn (modPhase + k * 0.125) : 0.0f;
                    outs[k] += (lines[(size_t) k].read (std::max (1.0f, old.lengths[(size_t) k] + modOld)) - outs[k]) * leaving;
                }
            }

            // Hadamard 8x8 (fast Walsh-Hadamard), normalised.
            float h[8];
            for (int k = 0; k < 8; ++k) h[k] = outs[k];
            for (int len = 1; len < 8; len <<= 1)
                for (int s = 0; s < 8; s += len * 2)
                    for (int j = s; j < s + len; ++j)
                    {
                        const float a = h[j], b = h[j + len];
                        h[j] = a + b;
                        h[j + len] = a - b;
                    }

            for (int k = 0; k < 8; ++k)
            {
                float v = h[k] * 0.35355339f * (leaving > 0.0f ? gains[k] + (old.gains[(size_t) k] - gains[k]) * leaving : gains[k]);
                damp[(size_t) k] = v + (damp[(size_t) k] - v) * (leaving > 0.0f ? dampCoef + (dampOld - dampCoef) * leaving : dampCoef);
                v = damp[(size_t) k];
                if (type == 3 || (leaving > 0.0f && old.type == 3))   // Nitrous: gritty loop
                {
                    const float gritty = fastTanh (v * 1.3f) / 1.3f;
                    v = leaving <= 0.0f ? gritty : v + (gritty - v) * (type == 3 ? 1.0f - leaving : leaving);
                }
                lines[(size_t) k].push (v + (k < 4 ? in : -in) * 0.5f);
            }

            float wetL = (outs[0] + outs[2] + outs[4] + outs[6]) * 1.6f;
            float wetR = (outs[1] + outs[3] + outs[5] + outs[7]) * 1.6f;

            if (type == 2 || (leaving > 0.0f && old.type == 2))   // Vintage: reduced rate and resolution on the wet signal
            {
                const float share = type == 2 ? 1.0f - leaving : leaving;
                if (holdCount <= 0.0f) { held[0] = wetL; held[1] = wetR; holdCount += std::max (1.0f, sr / 22050.0f); }
                holdCount -= 1.0f;
                const float coarseL = std::round (held[0] * 2048.0f) / 2048.0f, coarseR = std::round (held[1] * 2048.0f) / 2048.0f;
                wetL = share >= 1.0f ? coarseL : wetL + (coarseL - wetL) * share;
                wetR = share >= 1.0f ? coarseR : wetR + (coarseR - wetR) * share;
            }

            lowGlide.next (lowCut);
            highGlide.next (highCut);
            wetL = highCut.process (0, lowCut.process (0, wetL));
            wetR = highCut.process (1, lowCut.process (1, wetR));

            const float mid = 0.5f * (wetL + wetR), side = 0.5f * (wetL - wetR) * widthNow.next();
            L[i] = mid + side;
            R[i] = mid - side;
        }
    }

private:
    double sampleRate = 48000.0, modPhase = 0.0;
    std::array<DelayLine, 8> lines;
    std::array<DelayLine, 4> diffusers;
    DelayLine predelay;
    std::array<float, 8> damp {};
    FineBiquad lowCut, highCut;
    BiquadGlide lowGlide, highGlide;
    float holdCount = 0.0f, held[2] {};
    std::array<Glide, 8> lengthNow;
    std::array<Glide, 4> diffNow;
    Glide preNow, widthNow;
    // the type before, on its way out
    struct { std::array<float, 8> lengths {}, gains {}; std::array<float, 4> diffusers {}; int type = 0; } old;
    std::array<float, 8> gainsWere {};
    Turn typeTurn;
};

//------------------------------------------------------------------------------
class EqModule final : public Module
{
public:
    void prepare (double sr, int) override { sampleRate = sr; reset(); }
    void reset() override { b1.reset(); b2.reset(); jump(); }
    void jump() override { g1.fresh = g2.fresh = true; }

    void process (float* L, float* R, int n, const float* norm, double) override
    {
        static const Biquad::Kind k1[] = { Biquad::LowShelf, Biquad::Peak, Biquad::HighPass };
        static const Biquad::Kind k2[] = { Biquad::HighShelf, Biquad::Peak, Biquad::LowPass };
        g1.set (b1, n, [&] { b1.set (k1[(int) value (EQ, 0, norm)], sampleRate, value (EQ, 1, norm), value (EQ, 3, norm), value (EQ, 2, norm)); });
        g2.set (b2, n, [&] { b2.set (k2[(int) value (EQ, 4, norm)], sampleRate, value (EQ, 5, norm), value (EQ, 7, norm), value (EQ, 6, norm)); });

        for (int i = 0; i < n; ++i)
        {
            g1.next (b1);
            g2.next (b2);
            L[i] = b2.process (0, b1.process (0, L[i]));
            R[i] = b2.process (1, b1.process (1, R[i]));
        }
    }

private:
    double sampleRate = 48000.0;
    FineBiquad b1, b2;
    BiquadGlide g1, g2;
};

//------------------------------------------------------------------------------
class FilterModule final : public Module
{
public:
    void prepare (double sr, int) override
    {
        filter.prepare (sr);
        for (auto& path : dryPath)
            path.prepare (sr);
    }
    void reset() override { filter.reset(); for (auto& path : dryPath) path.reset(); }

    // A circuit that saturates runs at a higher rate, and its filters turn the phase: Mix is blended in there, where the dry has
    // the same turn (FX-09, 27-12-2026), and what sounds in parallel with its bus goes through the same filters, dry.
    bool mixesItself (const float* norm) const override { return VoiceFilter::oversamples ((int) value (Filter, 0, norm), (int) value (Filter, 2, norm)); }
    void setMix (float from, float to) override { mixFrom = from; mixTo = to; }
    bool shifts (const float*) const override { return false; }
    bool shiftsBus (const float* norm) const override { return mixesItself (norm); }
    void align (int path, float* L, float* R, int n) override
    {
        auto& f = dryPath[(size_t) (path - 1)];
        f.set (P::LP, 0, P::OSR, 20000.0f, 0.0f, 0.0f, 0.0f, 0.0f);
        for (int i = 0; i < n; ++i)
            f.process (L[i], R[i]);
    }
    void clearAlign (int path) override { dryPath[(size_t) (path - 1)].reset(); }

    void process (float* L, float* R, int n, const float* norm, double) override
    {
        filter.set ((int) value (Filter, 0, norm), (int) value (Filter, 1, norm), (int) value (Filter, 2, norm),
                    value (Filter, 3, norm), value (Filter, 4, norm), value (Filter, 5, norm), value (Filter, 6, norm), 1.0f);
        if (mixesItself (norm) && (mixFrom < 0.999f || mixTo < 0.999f))
        {
            const float step = (mixTo - mixFrom) / (float) n;
            for (int i = 0; i < n; ++i)
            {
                filter.setMixNow (mixFrom + step * (float) (i + 1));
                filter.process (L[i], R[i]);
            }
            return;
        }
        for (int i = 0; i < n; ++i)
            filter.process (L[i], R[i]);
    }

private:
    VoiceFilter filter;
    std::array<VoiceFilter, 2> dryPath;
    float mixFrom = 1.0f, mixTo = 1.0f;
};

//------------------------------------------------------------------------------
// Frequency shifter: Hilbert transform (two allpass chains, 90° apart) and
// single-sideband modulation.
class BodeModule final : public Module
{
public:
    void prepare (double sr, int) override { sampleRate = sr; reset(); }
    void reset() override { for (auto& c : chains) c = {}; fb[0] = fb[1] = 0.0f; }

    void process (float* L, float* R, int n, const float* norm, double) override
    {
        const float shift = value (Bode, 0, norm), spread = value (Bode, 1, norm), feedback = value (Bode, 2, norm);
        const float shifts[2] = { shift, shift * (1.0f - 2.0f * spread) };
        float* io[] = { L, R };
        const auto& sn = sine();

        for (int i = 0; i < n; ++i)
        {
            for (int ch = 0; ch < 2; ++ch)
            {
                auto& c = chains[(size_t) ch];
                const float x = io[ch][i] + fb[ch] * feedback;
                const float re = c.delayed;
                const float im = c.pathB.process (x);
                c.delayed = c.pathA.process (x);

                c.phase += shifts[ch] / sampleRate;
                c.phase -= Dsp::floorFast (c.phase);
                const float y = re * sn (c.phase + 0.25) + im * sn (c.phase);
                fb[ch] = y;
                io[ch][i] = y;
            }
        }
    }

private:
    struct AllpassChain
    {
        std::array<float, 4> a2 {};
        std::array<float, 4> x1 {}, x2 {}, y1 {}, y2 {};

        float process (float x) noexcept
        {
            for (size_t s = 0; s < 4; ++s)
            {
                const float y = a2[s] * (x + y2[s]) - x2[s];
                x2[s] = x1[s]; x1[s] = x;
                y2[s] = y1[s]; y1[s] = y;
                x = y;
            }
            return x;
        }
    };

    struct Channel
    {
        AllpassChain pathA, pathB;
        float delayed = 0.0f;
        double phase = 0.0;

        Channel()
        {
            static const float a[] = { 0.6923878f, 0.9360654322959f, 0.9882295226860f, 0.9987488452737f };
            static const float b[] = { 0.4021921162426f, 0.8561710882420f, 0.9722909545651f, 0.9952884791278f };
            for (size_t s = 0; s < 4; ++s) { pathA.a2[s] = a[s] * a[s]; pathB.a2[s] = b[s] * b[s]; }
        }
    };

    double sampleRate = 48000.0;
    std::array<Channel, 2> chains;
    float fb[2] {};
};

//------------------------------------------------------------------------------
class UtilityModule final : public Module
{
public:
    void prepare (double sr, int) override
    {
        const juce::dsp::ProcessSpec spec { sr, 1, 2 };
        xover.prepare (spec);
        for (auto& x : dryPath)
        {
            x.prepare (spec);
            x.setType (juce::dsp::LinkwitzRileyFilterType::allpass);
        }
        monoStep = (float) (1.0 / (0.01 * sr));
        reset();
    }

    void reset() override { xover.reset(); for (auto& x : dryPath) x.reset(); jump(); }
    void jump() override { leftNow.fresh = rightNow.fresh = widthNow.fresh = true; monoMix = -1.0f; }

    // Graves mono's crossover turns the phase: the dry takes the same turn (FX-02).
    bool shifts (const float* norm) const override { return value (Utility, 3, norm) > 1.0f; }
    double settleSeconds() const override { return 0.02; }
    void align (int path, float* L, float* R, int n) override
    {
        auto& x = dryPath[(size_t) path];
        x.setCutoffFrequency (cut);
        for (int i = 0; i < n; ++i)
        {
            L[i] = x.processSample (0, L[i]);
            R[i] = x.processSample (1, R[i]);
        }
    }
    void clearAlign (int path) override { dryPath[(size_t) path].reset(); }

    void process (float* L, float* R, int n, const float* norm, double) override
    {
        const float gain = dbToGain (value (Utility, 0, norm));
        const float pan = value (Utility, 1, norm), width = value (Utility, 2, norm);
        const float monoBelow = value (Utility, 3, norm);
        const float invL = value (Utility, 4, norm) > 0.5f ? -1.0f : 1.0f;
        const float invR = value (Utility, 5, norm) > 0.5f ? -1.0f : 1.0f;
        float gL, gR;
        panGains (pan, gL, gR);
        gL *= gain * invL;
        gR *= gain * invR;
        // Graves mono comes in and goes out over 10 ms (SON-03, 27-12-2026): its crossover turns the phase, and going through 0
        // was a step.
        const bool mono = monoBelow > 1.0f;
        if (monoMix < 0.0f)
            monoMix = mono ? 1.0f : 0.0f;
        if (mono)
        {
            if (monoMix <= 0.0f)
                xover.reset();
            xover.setCutoffFrequency (cut = monoBelow);
        }
        leftNow.to (gL, n);
        rightNow.to (gR, n);
        widthNow.to (width, n);

        for (int i = 0; i < n; ++i)
        {
            float l = L[i], r = R[i];
            if (mono || monoMix > 0.0f)
            {
                float lowL, highL, lowR, highR;
                xover.processSample (0, l, lowL, highL);
                xover.processSample (1, r, lowR, highR);
                const float both = 0.5f * (lowL + lowR);
                if (mono && monoMix >= 1.0f)
                {
                    l = both + highL;
                    r = both + highR;
                }
                else
                {
                    monoMix = juce::jlimit (0.0f, 1.0f, monoMix + (mono ? monoStep : -monoStep));
                    const float w = monoMix * monoMix * (3.0f - 2.0f * monoMix);
                    l += (both + highL - l) * w;
                    r += (both + highR - r) * w;
                }
            }
            const float mid = 0.5f * (l + r), side = 0.5f * (l - r) * widthNow.next();
            L[i] = (mid + side) * leftNow.next();
            R[i] = (mid - side) * rightNow.next();
        }
    }

private:
    juce::dsp::LinkwitzRileyFilter<float> xover;
    std::array<juce::dsp::LinkwitzRileyFilter<float>, 3> dryPath;
    float cut = 100.0f;
    Glide leftNow, rightNow, widthNow;
    float monoMix = -1.0f, monoStep = 0.002f;       // -1: where it is set, at the next block
};

//==============================================================================
// Impronta: the sidechain's spectrum laid on Reanima's sound (CP2 of docs/investigacion_colorplay_2026-11-23.md).
// The sound coming in is split into bands (from Desde to Hasta, spaced evenly in octaves) and each band's level
// is followed with Ataque and Release; a chain of bell filters on the same bands then gives Reanima's sound that
// shape. A bell at 0 dB passes the sound bit for bit, so with nothing coming in the sound is left as it was.
//   Color:     only the shape (each band against the mean of all), never the level (what the bells add or take
//              overall is given back): the timbre moves with the sidechain, the volume stays, and silence in the
//              sidechain leaves the sound untouched.
//   Vocoder:   the shape and the level: the sound follows the sidechain's loudness too (0 dB at -12 dBFS).
//   Invertido: the roles swapped: the sidechain is heard, with the shape and level of Reanima's notes.
// Profundidad scales the shape (and, in Vocoder and Invertido, the level following); Inclinación tilts it towards the
// lows or the highs; Desplazar moves it up or down against the sound it colours (formants up or down).
class ImprontaModule final : public Module
{
public:
    void setSidechain (const float* l, const float* r) override
    {
        sideL = l;
        sideR = r;
    }

    void prepare (double sr, int) override
    {
        sampleRate = sr;
        configured = { -1, 0.0f, 0.0f };
        reset();
    }

    void reset() override
    {
        for (auto& b : analysis)
            b.reset();
        for (auto& ch : bellIc1) ch.fill (0.0f);
        for (auto& ch : bellIc2) ch.fill (0.0f);
        env.fill (0.0f);
        bellDb.fill (0.0f);
        broadDb = 0.0f;
        totalEnv = 0.0f;
        powerIn = powerOut = 0.0f;
        keep = 1.0f;
    }

    void process (float* L, float* R, int n, const float* norm, double) override
    {
        const int mode = (int) value (Impronta, 0, norm);
        const float depth = value (Impronta, 1, norm);
        const float sens = dbToGain (value (Impronta, 2, norm));
        const float atk = 1.0f - std::exp (-1.0f / (value (Impronta, 3, norm) * 0.001f * (float) sampleRate));
        const float rel = 1.0f - std::exp (-1.0f / (value (Impronta, 4, norm) * 0.001f * (float) sampleRate));
        static constexpr int bandChoices[] = { 8, 12, 16, 24 };
        const int bands = bandChoices[juce::jlimit (0, 3, (int) value (Impronta, 5, norm))];
        const float tilt = value (Impronta, 6, norm);
        const float shiftSt = value (Impronta, 7, norm);
        const float lowHz = value (Impronta, 8, norm);
        const float highHz = std::max (lowHz * 4.0f, value (Impronta, 9, norm));
        configure (bands, lowHz, highHz);

        // Nothing connected (the standalone application, or no track chosen): the sound passes as it is.
        if (sideL == nullptr)
            return;
        const bool inverted = mode == 2;
        const float shiftBands = shiftSt / 12.0f * bandsPerOctave;

        for (int done = 0; done < n;)
        {
            const int num = std::min (block, n - done);
            float* l = L + done;
            float* r = R + done;
            const float* sl = sideL + done;
            const float* sr = (sideR != nullptr ? sideR : sideL) + done;

            // The bands of what gives the shape: the sidechain, or Reanima's sound in Invertido.
            for (int i = 0; i < num; ++i)
            {
                const float x = inverted ? 0.5f * (l[i] + r[i]) : 0.5f * (sl[i] + sr[i]) * sens;
                const float ax = std::abs (x);
                totalEnv += (ax - totalEnv) * (ax > totalEnv ? atk : rel);
                for (int b = 0; b < numBands; ++b)
                {
                    const float e = std::abs (analysis[(size_t) b].process (0, x));
                    auto& v = env[(size_t) b];
                    v += (e - v) * (e > v ? atk : rel);
                }
            }

            // The shape: each band's level against the mean of all of them, in dB.
            std::array<float, maxBands> levelDb {};
            float mean = 0.0f;
            for (int b = 0; b < numBands; ++b)
            {
                levelDb[(size_t) b] = Dsp::gainToDb (env[(size_t) b] * 1.4142f + 1.0e-9f);
                mean += levelDb[(size_t) b];
            }
            mean /= (float) numBands;
            const float totalDb = Dsp::gainToDb (totalEnv * 1.4142f + 1.0e-9f);
            // Under -70 dB there is no shape to read: it fades to flat over the 10 dB above.
            const float present = juce::jlimit (0.0f, 1.0f, (totalDb + 70.0f) / 10.0f);

            for (int b = 0; b < numBands; ++b)
            {
                // Desplazar: band b takes the shape found shiftBands lower (a shift up moves the shape up).
                const float at = juce::jlimit (0.0f, (float) (numBands - 1), (float) b - shiftBands);
                const int i0 = std::min (numBands - 2, (int) at);
                const float frac = at - (float) i0;
                const float lv = numBands > 1 ? levelDb[(size_t) i0] + frac * (levelDb[(size_t) i0 + 1] - levelDb[(size_t) i0]) : levelDb[0];
                const float pos = numBands > 1 ? (float) b / (float) (numBands - 1) * 2.0f - 1.0f : 0.0f;
                float db = juce::jlimit (-36.0f, 24.0f, lv - mean) * present * depth + tilt * pos;
                target[(size_t) b] = juce::jlimit (-40.0f, 18.0f, db * overlapScale);
            }
            // Vocoder and Invertido: the level of what gives the shape too (0 dB at -12 dBFS, at most 60 dB down).
            const float broadTarget = mode == 0 ? 0.0f : depth * juce::jlimit (-60.0f, 0.0f, totalDb + 12.0f);

            // The bells move to their new gains over the block: a gain is only a mix of the filter's band, so a
            // change never makes the filter ring or click.
            const float smooth = 1.0f - std::exp (-(float) num / (0.004f * (float) sampleRate));
            for (int b = 0; b < numBands; ++b)
            {
                bellDb[(size_t) b] += (target[(size_t) b] - bellDb[(size_t) b]) * smooth;
                setBell (b, bellDb[(size_t) b]);
            }
            const float broadFrom = dbToGain (broadDb);
            broadDb += (broadTarget - broadDb) * smooth;
            const float broadTo = dbToGain (broadDb);
            // Color keeps the level: what the bells add or take overall is given back (followed over some 300 ms,
            // at most 12 dB), so only the balance of the bands changes.
            const float keepFrom = keep;
            if (mode == 0 && powerIn > 1.0e-12f && powerOut > 1.0e-14f)
                keep = juce::jlimit (0.25f, 4.0f, std::sqrt (powerIn / powerOut));
            else if (mode != 0)
                keep = 1.0f;
            double in = 0.0, out = 0.0;

            for (int i = 0; i < num; ++i)
            {
                const float g = (broadFrom + (broadTo - broadFrom) * (float) (i + 1) / (float) num)
                              * (keepFrom + (keep - keepFrom) * (float) (i + 1) / (float) num);
                float yl = inverted ? sl[i] : l[i];
                float yr = inverted ? sr[i] : r[i];
                in += (double) yl * yl + (double) yr * yr;
                for (int b = 0; b < numBands; ++b)
                {
                    yl = bell (0, b, yl);
                    yr = bell (1, b, yr);
                }
                out += (double) yl * yl + (double) yr * yr;
                l[i] = yl * g;
                r[i] = yr * g;
            }
            const float powerCoef = 1.0f - std::exp (-(float) num / (0.3f * (float) sampleRate));
            powerIn += ((float) (in / num) - powerIn) * powerCoef;
            powerOut += ((float) (out / num) - powerOut) * powerCoef;
            done += num;
        }
    }

private:
    static constexpr int maxBands = 24, block = 16;

    struct Config { int bands; float low, high; bool operator!= (const Config& o) const { return bands != o.bands || low != o.low || high != o.high; } };

    void configure (int bands, float low, float high)
    {
        const Config c { bands, low, high };
        if (! (c != configured))
            return;
        configured = c;
        numBands = bands;
        const float octaves = std::log2 (high / low);
        bandsPerOctave = (float) (bands - 1) / octaves;
        const float bw = 1.0f / bandsPerOctave;                         // each band's width, in octaves
        q = std::sqrt (std::exp2 (bw)) / (std::exp2 (bw) - 1.0f);
        for (int b = 0; b < bands; ++b)
        {
            centre[(size_t) b] = std::min ((float) sampleRate * 0.45f, low * std::exp2 ((float) b / bandsPerOctave));
            analysis[(size_t) b].set (Dsp::Biquad::BandPass, sampleRate, centre[(size_t) b], q);
            analysis[(size_t) b].reset();
            gCoef[(size_t) b] = std::tan (Dsp::pi * centre[(size_t) b] / (float) sampleRate);
            setBell (b, bellDb[(size_t) b]);
        }

        // Neighbouring bells overlap: one dB asked of every band gives more than one. Measured on the analog
        // prototype at a middle band's centre, the shape is scaled back by that much.
        const int mid = bands / 2;
        double sum = 0.0;
        const double A = std::pow (10.0, 1.0 / 40.0);
        for (int b = 0; b < bands; ++b)
        {
            const double w = (double) centre[(size_t) mid] / (double) centre[(size_t) b];
            const double re = 1.0 - w * w;
            const double num = re * re + juce::square (w * A / q), den = re * re + juce::square (w / (A * q));
            sum += 10.0 * std::log10 (num / den);
        }
        overlapScale = (float) juce::jlimit (0.25, 1.0, 1.0 / std::max (1.0, sum));
    }

    // Andrew Simper's state-variable bell: the same response boosting or cutting, and no state change with the gain.
    void setBell (int b, float db) noexcept
    {
        const float A = std::pow (10.0f, db / 40.0f);
        const float g = gCoef[(size_t) b];
        const float k = 1.0f / (q * A);
        const float a1 = 1.0f / (1.0f + g * (g + k));
        bellA1[(size_t) b] = a1;
        bellA2[(size_t) b] = g * a1;
        bellA3[(size_t) b] = g * g * a1;
        bellM1[(size_t) b] = k * (A * A - 1.0f);
    }

    float bell (int ch, int b, float x) noexcept
    {
        auto& ic1 = bellIc1[(size_t) ch][(size_t) b];
        auto& ic2 = bellIc2[(size_t) ch][(size_t) b];
        const float v3 = x - ic2;
        const float v1 = bellA1[(size_t) b] * ic1 + bellA2[(size_t) b] * v3;
        const float v2 = ic2 + bellA2[(size_t) b] * ic1 + bellA3[(size_t) b] * v3;
        ic1 = 2.0f * v1 - ic1;
        ic2 = 2.0f * v2 - ic2;
        return x + bellM1[(size_t) b] * v1;
    }

    double sampleRate = 48000.0;
    const float* sideL = nullptr;
    const float* sideR = nullptr;
    Config configured { -1, 0.0f, 0.0f };
    int numBands = 16;
    float bandsPerOctave = 2.0f, q = 2.0f, overlapScale = 1.0f, broadDb = 0.0f, totalEnv = 0.0f;
    float powerIn = 0.0f, powerOut = 0.0f, keep = 1.0f;
    std::array<Dsp::Biquad, maxBands> analysis {};
    std::array<float, maxBands> centre {}, gCoef {}, env {}, bellDb {}, target {};
    std::array<float, maxBands> bellA1 {}, bellA2 {}, bellA3 {}, bellM1 {};
    std::array<std::array<float, maxBands>, 2> bellIc1 {}, bellIc2 {};
};
} // namespace

std::unique_ptr<Module> create (int type)
{
    switch (type)
    {
        case HyperDim:   return std::make_unique<HyperDimModule>();
        case Distortion: return std::make_unique<DistortionModule>();
        case Flanger:    return std::make_unique<FlangerModule>();
        case Phaser:     return std::make_unique<PhaserModule>();
        case Chorus:     return std::make_unique<ChorusModule>();
        case Delay:      return std::make_unique<DelayModule>();
        case Compressor: return std::make_unique<CompressorModule>();
        case Reverb:     return std::make_unique<ReverbModule>();
        case EQ:         return std::make_unique<EqModule>();
        case Filter:     return std::make_unique<FilterModule>();
        case Bode:       return std::make_unique<BodeModule>();
        case Utility:    return std::make_unique<UtilityModule>();
        case Impronta:   return std::make_unique<ImprontaModule>();
        case PhaseDist:  return std::make_unique<PhaseDistModule>();
        default:         return {};
    }
}
} // namespace Fx

//==============================================================================
FxRack::FxRack()
{
    // (never moved while the message thread adds one: FX-25)
    for (auto& slot : slots)
        slot.owned.reserve ((size_t) Fx::NumTypes);
}

FxRack::~FxRack() = default;

namespace
{
// Effects run on short blocks whatever the host uses. Their tails are given this long of silence before the rack goes to sleep.
constexpr int rackBlock = 128;
constexpr double sleepAfterSeconds = 7.0;      // longer than the longest delay (one: for each Delay in the rack, sleepSeconds)
constexpr float silence = 1.0e-6f;
// While a knob is on its way (FX-05: a parameter the host moves jumps once per block) the effect runs in pieces this short.
constexpr int movingPiece = 16;
constexpr double knobSeconds = 0.02;            // a knob is 63 % there in this time
constexpr double inSeconds = 0.005;             // an effect coming in or going out
constexpr double duckSeconds = 0.003;

// No corner at either end; 0 and 1 stay exactly 0 and 1.
float smooth (float x) noexcept { return x * x * (3.0f - 2.0f * x); }

// Choices that change the effect from one sample to the next: it goes down, changes and comes back up. The others (a delay's
// division, a splitter's switches) already glide.
bool changesAtOnce (int type, int k) noexcept
{
    switch (type)
    {
        case Fx::HyperDim:   return k == 2;
        case Fx::Distortion: return k == 0 || k == 3 || k == 4;
        case Fx::Phaser:     return k == 5;
        case Fx::Delay:      return k == 7;
        case Fx::Compressor: return k == 5;
        case Fx::Reverb:     return k == 0;
        case Fx::EQ:         return k == 0 || k == 4;
        case Fx::Filter:     return k <= 2;
        case Fx::Impronta:   return k == 0 || k == 5;
        case Fx::PhaseDist:  return k == 0;
        default:             return false;
    }
}

// ... and the choices that go from one option to the other inside the effect, both running for a moment (Turn)
bool turnsInside (int type, int k, float from, float to) noexcept
{
    if (type == Fx::Distortion && k == 0)
        return (int) from != 8 && (int) to != 8;        // (Downsample runs without the filters of the others)
    return (type == Fx::HyperDim && k == 2) || (type == Fx::Reverb && k == 0);
}

// Knobs that at full tilt still clicked with one smoothing: they start as gently as they end (SON-02, 28-12-2026)
bool startsGently (int type, int k) noexcept
{
    return (type == Fx::Phaser && k == 3) || (type == Fx::Reverb && (k == 1 || k == 6)) || (type == Fx::EQ && (k == 2 || k == 6));
}

// Effects with a memory of what came before: put while a note sounds, that sound comes into them over some milliseconds
// (FX-06, 27-12-2026: the first echo, or the first turn of the flanger, began with an edge). Those with the direct sound inside
// are not heard until that is over and their memory is full.
bool repeats (int type) noexcept
{
    return type == Fx::Delay || type == Fx::Reverb || type == Fx::Chorus || type == Fx::HyperDim || type == Fx::Flanger || type == Fx::Bode;
}
double fillSeconds (int type) noexcept { return type == Fx::HyperDim ? 0.036 : type == Fx::Flanger || type == Fx::Bode ? 0.012 : 0.0; }

// ... and with it the delay of the dry it is blended with: both go down.
bool ducksAll (int type) noexcept { return type == Fx::Distortion || type == Fx::PhaseDist || type == Fx::Filter || type == Fx::Compressor; }

void ramp (float* x, int n, float from, float to) noexcept
{
    const float step = (to - from) / (float) n;
    for (int i = 0; i < n; ++i)
    {
        from += step;
        x[i] *= from;
    }
}
}

void FxRack::prepare (double sr)
{
    sampleRate = sr;
    for (auto* b : { &dry, &bus1, &bus2, &bypass, &sectionDry })
        b->setSize (2, rackBlock);
    scratch.setSize (4, rackBlock);         // 2 and 3: the signal as it came, for an effect coming in or going out

    const juce::dsp::ProcessSpec spec { sr, (juce::uint32) rackBlock, 2 };
    for (auto& slot : slots)
    {
        for (auto& x : slot.xover)
            x.prepare (spec);
        slot.xover[2].setType (juce::dsp::LinkwitzRileyFilterType::allpass);
        for (auto& path : slot.xoverDry)
            for (auto& x : path)
            {
                x.prepare (spec);
                x.setType (juce::dsp::LinkwitzRileyFilterType::allpass);
            }
        for (auto& m : slot.owned)
            m->prepare (sr, rackBlock);
    }
    prepared = true;
}

void FxRack::reset()
{
    for (auto& slot : slots)
        for (auto& m : slot.live)           // (not owned: the message thread may be adding to it, FX-25)
            if (auto* module = m.load())
            {
                module->reset();
                module->ran = false;
            }
    for (int chain = 0; chain < 3; ++chain)
        forgetChain (chain, neverRan);
    freshRack = true;
    silentSamples = 0;
    busRest[0] = busRest[1] = busAsleep;
}

// A chain that starts afresh: its effects come in at once (neverRan), or over some milliseconds as the signal was going
// through it without them (Empty).
void FxRack::forgetChain (int chain, int as) noexcept
{
    for (int s = chainStart (chain); s < chainStart (chain) + chainSize (chain); ++s)
        slots[(size_t) s].running = as;
    if (chain > 0)
    {
        busIn[chain - 1] = 0.0f;
        busRoute[chain - 1] = -1.0f;
    }
}

void FxRack::ensureModules (const ParamSnapshot& p)
{
    for (int s = 0; s < P::numFxSlots; ++s)
    {
        const int type = juce::jlimit (0, Fx::NumTypes - 1, (int) p[(size_t) P::fxType (s)]);
        auto& slot = slots[(size_t) s];
        if (type == Fx::Empty || Fx::isSplitter (type) || slot.live[(size_t) type].load() != nullptr)
            continue;

        if (auto m = Fx::create (type))
        {
            m->prepare (sampleRate, rackBlock);
            slot.live[(size_t) type].store (m.get());
            slot.owned.push_back (std::move (m));
        }
    }
}

int FxRack::askedOf (int s, const ParamSnapshot& p) const noexcept
{
    const int type = juce::jlimit (0, Fx::NumTypes - 1, (int) p[(size_t) P::fxType (s)]);
    if (type == Fx::Empty || p[(size_t) P::fxOn (s)] <= 0.5f)
        return Fx::Empty;
    // (not made yet: the message thread makes it in a moment, and until then the slot is as it was)
    return Fx::isSplitter (type) || slots[(size_t) s].live[(size_t) type].load() != nullptr ? type : Fx::Empty;
}

bool FxRack::chainActive (int chain, const ParamSnapshot& p) const
{
    for (int s = chainStart (chain); s < chainStart (chain) + chainSize (chain); ++s)
        if (askedOf (s, p) != Fx::Empty || slots[(size_t) s].running > Fx::Empty)
            return true;
    return false;
}

// Two Delays in a row can hold an echo for twice as long as one (FX-17, 27-12-2026: the rack slept before it came).
double FxRack::sleepSeconds (const ParamSnapshot& p) const noexcept
{
    int delays = 0;
    for (int s = 0; s < P::numFxSlots; ++s)
        delays += askedOf (s, p) == Fx::Delay ? 1 : 0;
    return sleepAfterSeconds * std::max (1, delays);
}

// The effect of a slot, from clean: it does not bring back the echoes it had when it was last in use.
void FxRack::enter (Slot& slot, int s, int type, const ParamSnapshot& p, bool atOnce) noexcept
{
    const auto& spec = Fx::spec (type);
    double settle = 0.0;
    for (int k = 0; k < P::fxParamsPerSlot; ++k)
        slot.knobs[(size_t) k] = p[(size_t) P::fxParam (s, k)];
    if (Fx::isSplitter (type))
    {
        for (auto& x : slot.xover)
            x.reset();
        for (size_t k = 0; k < spec.params.size(); ++k)
            if (spec.params[k].kind == Fx::ParamSpec::Toggle)
                slot.knobs[k] = Fx::toValue (spec.params[k], slot.knobs[k]);
        slot.bands.fill (-1.0f);
        settle = type == Fx::SplitMS ? 0.0 : 0.01;
    }
    else if (auto* module = slot.live[(size_t) type].load())
    {
        module->resetIfRan();
        module->jump();
        if (module->shifts (slot.knobs.data()))
            settle = module->settleSeconds();
        settle = std::max (settle, fillSeconds (type));
    }
    slot.lead = slot.knobs;
    slot.feed = atOnce || ! repeats (type) ? 1.0f : 0.0f;
    slot.running = type;
    slot.mix = p[(size_t) P::fxMix (s)];
    slot.in = ! atOnce || (type == Fx::PhaseDist && slot.mix <= 0.0f) ? 0.0f : 1.0f;
    slot.settling = atOnce ? 0 : (int) (settle * sampleRate);
    slot.dryFed = atOnce ? 1 << 24 : 0;
    slot.duck = 1.0f;
}

// The knobs on their way to where the parameters are (FX-05, 27-12-2026), and at rest exactly there. A choice that changes the
// effect at once waits until the effect is down.
bool FxRack::moveKnobs (Slot& slot, int s, const ParamSnapshot& p, int n) noexcept
{
    const auto& spec = Fx::spec (slot.running);
    const int count = std::min ((int) spec.params.size(), P::fxParamsPerSlot);
    const float coef = (float) (1.0 - std::exp (-(double) n / (knobSeconds * sampleRate)));
    const bool splitter = Fx::isSplitter (slot.running);
    bool moving = false, choosing = false;
    for (int k = 0; k < count; ++k)
    {
        const auto& ps = spec.params[(size_t) k];
        float& now = slot.knobs[(size_t) k];
        float to = p[(size_t) P::fxParam (s, k)];
        if (splitter && ps.kind == Fx::ParamSpec::Toggle)
            to = Fx::toValue (ps, to);
        float& lead = slot.lead[(size_t) k];
        if (now == to)
        {
            lead = to;
            continue;
        }
        if (changesAtOnce (slot.running, k) && Fx::toValue (ps, now) != Fx::toValue (ps, to)
            && ! turnsInside (slot.running, k, Fx::toValue (ps, now), Fx::toValue (ps, to)))
            choosing = true;
        else if (ps.kind != Fx::ParamSpec::Knob && ! splitter)
            now = to;
        else if (startsGently (slot.running, k))
        {
            const float half = 1.0f - (1.0f - coef) * (1.0f - coef);        // twice 10 ms
            lead += (to - lead) * half;
            now += (lead - now) * half;
            if (std::abs (to - now) < 1.0e-4f && std::abs (to - lead) < 1.0e-4f)
                now = lead = to;
            moving = true;
        }
        else
        {
            now += (to - now) * coef;
            if (std::abs (to - now) < 1.0e-4f)
                now = to;
            moving = true;
        }
    }
    if (choosing && slot.duck > 0.0f)
        slot.duck = -slot.duck;         // going down (runModule moves it, and changes it at the bottom)
    return moving || choosing;
}

// One module over one piece: what it makes blended with its dry (Mix), and that with the signal as it came (in).
// frozen: with the knobs it had (the parameters are another effect's already, or it is on its way out).
void FxRack::runModule (Slot& slot, int s, float* L, float* R, int n, const ParamSnapshot& p, double bpm, bool leaving, bool frozen)
{
    const int type = slot.running;
    auto* module = slot.live[(size_t) type].load();
    if (module == nullptr)
    {
        slot.running = Fx::Empty;
        return;
    }

    const bool moving = ! frozen && moveKnobs (slot, s, p, std::min (n, movingPiece));
    const float asked = frozen ? slot.mix : p[(size_t) P::fxMix (s)];
    const float* norm = slot.knobs.data();
    bool own = module->mixesItself (norm), shifts = module->shifts (norm);
    const int settle = (int) (module->settleSeconds() * sampleRate);

    // Phase Distortion's dry is delayed to meet its wet in phase (its centre, ~5 ms); at Mix 0 the signal goes on as it came,
    // without that delay.
    const float inTo = leaving || (type == Fx::PhaseDist && asked <= 0.0f) ? 0.0f : 1.0f;
    const bool whole = slot.in >= 1.0f && inTo >= 1.0f;

    // The dry of Mix stands still while Mix is at 100 %: its filters fill before it is heard again (FX-08).
    float mixTo = asked;
    const bool mixes = asked < 0.999f || slot.mix < 0.999f;
    bool blend = mixes && ! own;
    if (blend && shifts)
    {
        if (slot.dryFed < settle && slot.mix >= 0.999f)
            mixTo = slot.mix;
        slot.dryFed = std::min (1 << 24, slot.dryFed + n);
    }
    else
        slot.dryFed = 0;

    if (mixes)
    {
        scratch.copyFrom (0, 0, L, n);
        scratch.copyFrom (1, 0, R, n);
    }
    if (! whole)
    {
        scratch.copyFrom (2, 0, L, n);
        scratch.copyFrom (3, 0, R, n);
    }

    if (slot.feed < 1.0f)
        for (int i = 0; i < n; ++i)
        {
            slot.feed = std::min (1.0f, slot.feed + (float) (1.0 / (inSeconds * sampleRate)));
            const float g = smooth (slot.feed);
            L[i] *= g;
            R[i] *= g;
        }

    module->ran = true;
    const bool side = type == Fx::Impronta && sideL != nullptr && sideStart + n <= sideLen;
    const bool all = ducksAll (type);
    float* dl = scratch.getWritePointer (0);
    float* dr = scratch.getWritePointer (1);
    const float mixStep = (mixTo - slot.mix) / (float) n;
    const float duckStep = (float) (1.0 / (duckSeconds * sampleRate));
    float m = slot.mix;
    bool glides = moving;
    for (int at = 0; at < n;)
    {
        // (at rest, the whole piece at once)
        const int num = glides || slot.duck != 1.0f ? std::min (movingPiece, n - at) : n - at;
        if (at > 0 && ! frozen)
            glides = moveKnobs (slot, s, p, num);
        float* l = L + at;
        float* r = R + at;
        if (type == Fx::Impronta)
            module->setSidechain (side ? sideL + sideStart + at : nullptr, side && sideR != nullptr ? sideR + sideStart + at : nullptr);
        if (own)
            module->setMix (slot.mix + mixStep * (float) at, at + num >= n ? mixTo : slot.mix + mixStep * (float) (at + num));
        module->process (l, r, num, norm, bpm);

        // below 0: on its way down (its size is how much is left); at 0 the choices change, and it comes back
        const bool ducks = slot.duck != 1.0f;
        const auto duck = [&]
        {
            float d = slot.duck;
            for (int i = 0; i < num; ++i)
            {
                if (d < 0.0f)
                    d = std::min (0.0f, d + duckStep);
                else if (d > 0.0f)
                    d = std::min (1.0f, d + duckStep);
                const float g = smooth (std::abs (d));
                l[i] *= g;
                r[i] *= g;
            }
            slot.duck = d;
        };
        if (ducks && ! all)
            duck();
        if (blend)
        {
            if (shifts)
                module->align (0, dl + at, dr + at, num);
            for (int i = 0; i < num; ++i)
            {
                m += mixStep;
                l[i] = dl[at + i] + (l[i] - dl[at + i]) * m;
                r[i] = dr[at + i] + (r[i] - dr[at + i]) * m;
            }
        }
        else
            m += mixStep * (float) num;
        if (ducks && all)
            duck();
        if (slot.duck == 0.0f && ! frozen)
        {
            // down: what was chosen, and every knob with it
            for (int k = 0; k < P::fxParamsPerSlot; ++k)
                slot.knobs[(size_t) k] = slot.lead[(size_t) k] = p[(size_t) P::fxParam (s, k)];
            module->jump();
            slot.duck = duckStep;
            // the dry it is blended with goes the new choice's way from here too, unheard (its turn of phase, or blended inside
            // the effect; SON-02, 27-12-2026: it changed in the next block, when the effect was already back)
            const bool turned = blend && shifts;
            own = module->mixesItself (norm);
            shifts = module->shifts (norm);
            blend = mixes && ! own;
            if (blend && shifts && ! turned)
                module->clearAlign (0);
        }
        at += num;
    }
    slot.mix = mixTo;

    if (! whole)
    {
        const float* rl = scratch.getReadPointer (2);
        const float* rr = scratch.getReadPointer (3);
        const float step = (float) (1.0 / (inSeconds * sampleRate)) * (inTo > 0.5f ? 1.0f : -1.0f);
        for (int i = 0; i < n; ++i)
        {
            if (slot.settling > 0 && inTo > 0.5f)
                --slot.settling;
            else
                slot.in = juce::jlimit (0.0f, 1.0f, slot.in + step);
            const float w = smooth (slot.in);
            L[i] = w <= 0.0f ? rl[i] : w >= 1.0f ? L[i] : rl[i] + (L[i] - rl[i]) * w;
            R[i] = w <= 0.0f ? rr[i] : w >= 1.0f ? R[i] : rr[i] + (R[i] - rr[i]) * w;
        }
        if (leaving && slot.in <= 0.0f)
            slot.running = Fx::Empty;
    }
}

// A splitter's crossover k, under Nyquist at any rate (FX-27).
float FxRack::cutOf (int type, const float* knobs, int k) const noexcept
{
    const float most = 0.45f * (float) sampleRate, first = std::min (Fx::value (type, 0, knobs), most);
    return k == 0 ? first : std::min (std::max (first * 1.2f, Fx::value (type, 1, knobs)), most);
}

// A splitter: what it leaves to be processed goes on in L and R; the rest joins the end of the chain (bypass).
void FxRack::runSplitter (Slot& slot, int s, float* L, float* R, int n, const ParamSnapshot& p, bool leaving, bool frozen)
{
    const int type = slot.running;
    const float* norm = slot.knobs.data();
    if (! frozen)
        moveKnobs (slot, s, p, n);

    const bool three = type == Fx::SplitLMH, midSide = type == Fx::SplitMS;
    const int numBands = three ? 3 : 2, levelBase = midSide ? 0 : three ? 2 : 1, procBase = levelBase + numBands;
    // Each band's level and the part of it that is processed, in a straight line from where the last piece left them
    std::array<Dsp::Glide, 6> now;
    for (int b = 0; b < numBands; ++b)
    {
        const float to[2] = { dbToGain (Fx::value (type, levelBase + b, norm)), norm[procBase + b] };
        for (int j = 0; j < 2; ++j)
        {
            auto& g = now[(size_t) (b + 3 * j)];
            float& last = slot.bands[(size_t) (b + 3 * j)];
            if (last >= 0.0f)
                g.to (last, 1);
            g.to (to[j], n);
            last = to[j];
        }
    }

    if (! midSide)
        slot.xover[0].setCutoffFrequency (cutOf (type, norm, 0));
    if (three)
    {
        slot.xover[1].setCutoffFrequency (cutOf (type, norm, 1));
        slot.xover[2].setCutoffFrequency (cutOf (type, norm, 1));
    }

    float* by[2] = { bypass.getWritePointer (0), bypass.getWritePointer (1) };
    const float step = (float) (1.0 / (inSeconds * sampleRate)) * (leaving ? -1.0f : 1.0f);
    const bool whole = slot.in >= 1.0f && ! leaving;
    for (int i = 0; i < n; ++i)
    {
        float gain[3] {}, proc[3] {};
        for (int b = 0; b < numBands; ++b)
        {
            gain[b] = now[(size_t) b].next();
            proc[b] = now[(size_t) b + 3].next();
        }
        float* io[2] = { L + i, R + i };
        float keep[2], pass[2];
        if (midSide)
        {
            const float m = 0.5f * (L[i] + R[i]) * gain[0], sd = 0.5f * (L[i] - R[i]) * gain[1];
            const float keepM = proc[0] >= 1.0f ? m : m * proc[0], keepS = proc[1] >= 1.0f ? sd : sd * proc[1];
            pass[0] = (m - keepM) + (sd - keepS);
            pass[1] = (m - keepM) - (sd - keepS);
            keep[0] = keepM + keepS;
            keep[1] = keepM - keepS;
        }
        else
            for (int ch = 0; ch < 2; ++ch)
            {
                float b[3], low, rest;
                slot.xover[0].processSample (ch, *io[ch], low, rest);
                if (three)
                {
                    b[0] = slot.xover[2].processSample (ch, low);
                    slot.xover[1].processSample (ch, rest, b[1], b[2]);
                }
                else
                {
                    b[0] = low;
                    b[1] = rest;
                }
                keep[ch] = pass[ch] = 0.0f;
                for (int k = 0; k < numBands; ++k)
                {
                    const float v = b[k] * gain[k];
                    keep[ch] += v * proc[k];
                    pass[ch] += v * (1.0f - proc[k]);
                }
            }
        if (whole)
        {
            for (int ch = 0; ch < 2; ++ch)
            {
                *io[ch] = keep[ch];
                by[ch][i] += pass[ch];
            }
            continue;
        }
        if (slot.settling > 0 && ! leaving)
            --slot.settling;
        else
            slot.in = juce::jlimit (0.0f, 1.0f, slot.in + step);
        const float w = smooth (slot.in);
        for (int ch = 0; ch < 2; ++ch)
        {
            *io[ch] += (keep[ch] - *io[ch]) * w;
            by[ch][i] += pass[ch] * w;
        }
    }
    if (leaving && slot.in <= 0.0f)
        slot.running = Fx::Empty;
}

// hold: what sounds stays as it is, whatever the slots are set to (a bus on its way out).
void FxRack::processChain (int chain, float* L, float* R, int n, const ParamSnapshot& p, double bpm, bool hold)
{
    bypass.clear (0, n);
    bool anyBypass = false;

    for (int s = chainStart (chain); s < chainStart (chain) + chainSize (chain); ++s)
    {
        auto& slot = slots[(size_t) s];
        const int asked = hold ? std::max (0, slot.running) : askedOf (s, p);
        const bool first = slot.running == neverRan;
        if (slot.running <= Fx::Empty)
        {
            slot.running = Fx::Empty;
            if (asked == Fx::Empty)
                continue;
            enter (slot, s, asked, p, first);
        }

        const bool leaving = asked != slot.running;
        if (Fx::isSplitter (slot.running))
        {
            runSplitter (slot, s, L, R, n, p, leaving, leaving || hold);
            anyBypass = true;
        }
        else
            runModule (slot, s, L, R, n, p, bpm, leaving, leaving || hold);
    }

    if (anyBypass)
    {
        juce::FloatVectorOperations::add (L, bypass.getReadPointer (0), n);
        juce::FloatVectorOperations::add (R, bypass.getReadPointer (1), n);
    }
}

// The FX tab's switch. On (and settled), the rack exactly as before. Switched off, the rack's output crossfades to the
// signal as it came in sectionFadeSeconds; then its effects are cleared, so no old tail comes back when it is switched
// on again (it fades in from the dry signal the same way).
void FxRack::process (juce::AudioBuffer<float>& buffer, const ParamSnapshot& p, double bpm)
{
    if (! prepared || buffer.getNumChannels() < 2)
        return;

    const bool on = p[P::SecFx] > 0.5f;
    if (on && clearPending)
        clearModules (true);
    if (on && sectionMix >= 1.0f)
    {
        processRack (buffer, p, bpm);
        return;
    }
    if (! on && sectionMix <= 0.0f)
    {
        if (clearPending)
            clearModules (false);
        return;
    }

    const float step = (float) (1.0 / (sectionFadeSeconds * sampleRate)) * (on ? 1.0f : -1.0f);
    const int total = buffer.getNumSamples();
    for (int start = 0; start < total; start += rackBlock)
    {
        const int n = std::min (rackBlock, total - start);
        float* ch[2] = { buffer.getWritePointer (0, start), buffer.getWritePointer (1, start) };
        sectionDry.copyFrom (0, 0, ch[0], n);
        sectionDry.copyFrom (1, 0, ch[1], n);
        juce::AudioBuffer<float> chunk (ch, 2, n);
        sideBase = start;       // (FX-19, 27-12-2026: Impronta heard the first 128 samples of the sidechain again and again)
        processRack (chunk, p, bpm);
        sideBase = 0;
        const float* dL = sectionDry.getReadPointer (0);
        const float* dR = sectionDry.getReadPointer (1);
        for (int i = 0; i < n; ++i)
        {
            sectionMix = juce::jlimit (0.0f, 1.0f, sectionMix + step);
            ch[0][i] = dL[i] + (ch[0][i] - dL[i]) * sectionMix;
            ch[1][i] = dR[i] + (ch[1][i] - dR[i]) * sectionMix;
        }
    }
    if (sectionMix <= 0.0f)
        silenceModules();
}

void FxRack::silenceModules() noexcept
{
    for (int chain = 0; chain < 3; ++chain)
        forgetChain (chain, neverRan);
    freshRack = true;
    silentSamples = 0;
    busRest[0] = busRest[1] = busAsleep;
    // The effects themselves: one per block from the next one on (08-12-2026). Clearing them all in this block (several
    // reverbs and delays of seconds) took longer than the block. Nothing runs them while the switch is off, and switched
    // on they are all cleared first: the sound is the same, bit for bit.
    clearPending = true;
}

void FxRack::clearModules (bool all) noexcept
{
    for (auto& slot : slots)
        for (auto& m : slot.live)
            if (auto* module = m.load(); module != nullptr && module->ran)
            {
                module->resetIfRan();
                if (! all)
                    return;
            }
    clearPending = false;
}

bool FxRack::shiftsBus (int s, int type) const noexcept
{
    if (Fx::isSplitter (type))
        return type != Fx::SplitMS;
    const auto* module = type > Fx::Empty ? slots[(size_t) s].live[(size_t) type].load() : nullptr;
    return module != nullptr && module->shiftsBus (slots[(size_t) s].knobs.data());
}

// The effects of a bus whose turn of phase is followed. When they change, the turn of the ones before goes out first.
bool FxRack::turning (int bus, const ParamSnapshot& p, bool sounding)
{
    const int first = chainStart (bus + 1), last = first + chainSize (bus + 1);
    bool same = true, any = false;
    for (const bool adopt : { false, true })
    {
        if (adopt && (same || alignIn[bus] > 0.0f))
            break;
        for (int s = first; s < last; ++s)
        {
            const int type = slots[(size_t) s].running;
            const int now = sounding && type > Fx::Empty && askedOf (s, p) == type && shiftsBus (s, type) ? type : 0;
            any = any || now != 0;
            same = same && now == aligned[(size_t) s];
            if (adopt)
                aligned[(size_t) s] = now;
        }
        if (adopt)
        {
            alignFed[bus][0] = alignFed[bus][1] = 0;
            return any;
        }
    }
    return same && any;
}

// What sounds in parallel with a bus, through the turn of phase its effects make (path 0: the dry sound, 1: the other bus):
// without it, both together were a comb filter (FX-02 and SON-05, 27-12-2026). It comes in once those filters have filled.
void FxRack::alignTo (int bus, int path, float* L, float* R, int n, bool wanted)
{
    const auto& types = aligned;
    float in = alignIn[bus];
    int& fed = alignFed[bus][path];
    if (! wanted && in <= 0.0f)
    {
        fed = 0;
        alignNext[bus] = 0.0f;
        return;
    }
    const int first = chainStart (bus + 1), last = first + chainSize (bus + 1);
    const bool warm = freshRack || in > 0.0f || fed >= (int) (0.02 * sampleRate);
    if (fed == 0)
        for (int s = first; s < last; ++s)
        {
            auto& slot = slots[(size_t) s];
            if (Fx::isSplitter (types[(size_t) s]))
                for (auto& x : slot.xoverDry[(size_t) path])
                    x.reset();
            else if (types[(size_t) s] > Fx::Empty)
                slot.live[(size_t) types[(size_t) s]].load()->clearAlign (path + 1);
        }
    fed = std::min (1 << 24, fed + n);
    float* l = scratch.getWritePointer (0);
    float* r = scratch.getWritePointer (1);
    std::copy (L, L + n, l);
    std::copy (R, R + n, r);
    for (int s = first; s < last; ++s)
    {
        const int type = types[(size_t) s];
        auto& slot = slots[(size_t) s];
        if (Fx::isSplitter (type))
            for (int k = 0; k < (type == Fx::SplitLMH ? 2 : 1); ++k)
            {
                auto& x = slot.xoverDry[(size_t) path][(size_t) k];
                x.setCutoffFrequency (cutOf (type, slot.knobs.data(), k));
                for (int i = 0; i < n; ++i)
                {
                    l[i] = x.processSample (0, l[i]);
                    r[i] = x.processSample (1, r[i]);
                }
            }
        else if (type > Fx::Empty)
            slot.live[(size_t) type].load()->align (path + 1, l, r, n);
    }
    const float step = freshRack ? 1.0f : (float) (1.0 / (inSeconds * sampleRate));
    for (int i = 0; i < n; ++i)
    {
        if (! wanted)
            in = std::max (0.0f, in - step);
        else if (warm)
            in = std::min (1.0f, in + step);
        const float w = smooth (in);
        L[i] = w <= 0.0f ? L[i] : w >= 1.0f ? l[i] : L[i] + (l[i] - L[i]) * w;
        R[i] = w <= 0.0f ? R[i] : w >= 1.0f ? r[i] : R[i] + (r[i] - R[i]) * w;
    }
    if (path == 0)
        alignNext[bus] = in;
}

// The knobs of what is in a chain, moved while nothing was sounding, at once where they are.
void FxRack::wakeChain (int chain, const ParamSnapshot& p) noexcept
{
    for (int s = chainStart (chain); s < chainStart (chain) + chainSize (chain); ++s)
    {
        auto& slot = slots[(size_t) s];
        if (slot.running <= Fx::Empty || askedOf (s, p) != slot.running)
            continue;
        const auto& spec = Fx::spec (slot.running);
        const bool splitter = Fx::isSplitter (slot.running);
        for (int k = 0; k < P::fxParamsPerSlot; ++k)
        {
            const float v = p[(size_t) P::fxParam (s, k)];
            const bool toggle = splitter && k < (int) spec.params.size() && spec.params[(size_t) k].kind == Fx::ParamSpec::Toggle;
            slot.knobs[(size_t) k] = toggle ? Fx::toValue (spec.params[(size_t) k], v) : v;
        }
        slot.bands.fill (-1.0f);
        slot.mix = p[(size_t) P::fxMix (s)];
        slot.duck = 1.0f;
        if (! splitter)
            if (auto* module = slot.live[(size_t) slot.running].load())
                module->jump();
    }
}

void FxRack::processRack (juce::AudioBuffer<float>& buffer, const ParamSnapshot& p, double bpm)
{
    const bool mainOn = chainActive (0, p);
    const int tail = (int) (sleepSeconds (p) * sampleRate);
    const bool busOn[2] = { (p[P::FxBus1Send] > 0.0f || busRest[0] < tail) && chainActive (1, p),
                            (p[P::FxBus2Send] > 0.0f || busRest[1] < tail) && chainActive (2, p) };
    const int total = buffer.getNumSamples();

    if (! mainOn && ! busOn[0] && ! busOn[1] && alignIn[0] <= 0.0f && alignIn[1] <= 0.0f && std::abs (p[P::FxMainLevel] - 1.0f) < 1.0e-6f && std::abs (mainLevel - 1.0f) < 1.0e-6f)
    {
        // The signal has gone through without effects: one put now comes in over some milliseconds (FX-06)
        forgetChain (0, Fx::Empty);
        freshRack = false;
        return;
    }

    // Nothing coming in and the tails gone: the rack sleeps until the next sound.
    if (buffer.getMagnitude (0, total) >= silence)
        silentSamples = 0;
    else if (silentSamples >= tail)
    {
        slept = true;
        return;
    }
    if (std::exchange (slept, false))
        for (int chain = 0; chain < 3; ++chain)
            wakeChain (chain, p);

    for (int start = 0; start < total; start += rackBlock)
    {
        const int n = std::min (rackBlock, total - start);
        sideStart = sideBase + start;
        processBlock (buffer.getWritePointer (0, start), buffer.getWritePointer (1, start), n, p, bpm, busOn, mainOn);
    }

    if (buffer.getMagnitude (0, total) < silence)
        silentSamples += total;
    else
        silentSamples = 0;
}

void FxRack::processBlock (float* L, float* R, int n, const ParamSnapshot& p, double bpm, const bool* busOn, bool mainOn)
{
    dry.copyFrom (0, 0, L, n);
    dry.copyFrom (1, 0, R, n);

    juce::AudioBuffer<float>* busBuffers[2] = { &bus1, &bus2 };
    const float sends[2] = { p[P::FxBus1Send], p[P::FxBus2Send] };
    const float levels[2] = { p[P::FxBus1Level], p[P::FxBus2Level] };
    const float inStep = (float) (1.0 / (inSeconds * sampleRate));
    bool sounds[2] { false, false }, stay[2] { false, false };

    for (int b = 0; b < 2; ++b)
    {
        // Without an effect a bus is nothing (not one more copy of the dry sound). When it is left with none, or its only one is
        // changed, it goes out in some milliseconds with what it had, and comes back with the new one (FX-07, 27-12-2026).
        const int chain = b + 1;
        bool any = false, stays = false, running = false;
        for (int s = chainStart (chain); s < chainStart (chain) + chainSize (chain); ++s)
        {
            const int asked = askedOf (s, p), now = slots[(size_t) s].running;
            any = any || asked != Fx::Empty;
            stays = stays || (asked != Fx::Empty && asked == now);
            running = running || now > Fx::Empty;
        }
        if (! running)
            forgetChain (chain, neverRan);
        if (! busOn[b] || (! running && ! any))
        {
            sendLevel[b] = 0.0f;
            busLevel[b] = levels[b];
            busSlept[b] = true;
            continue;
        }
        if (std::exchange (busSlept[b], false))
            wakeChain (chain, p);
        if (! running)
            busIn[b] = 1.0f;                // (its send comes in from 0)
        const bool closing = running && ! stays;
        sounds[b] = true;
        stay[b] = ! closing;

        auto& bb = *busBuffers[b];
        for (int ch = 0; ch < 2; ++ch)
        {
            bb.copyFrom (ch, 0, dry, ch, 0, n);
            ramp (bb.getWritePointer (ch), n, sendLevel[b], sends[b]);
        }
        processChain (chain, bb.getWritePointer (0), bb.getWritePointer (1), n, p, bpm, closing);
        if (sends[b] > 0.0f || sendLevel[b] > 0.0f)
            busRest[b] = 0;
        else
            busRest[b] = bb.getMagnitude (0, n) < silence && bb.getMagnitude (1, n) < silence ? std::min (busAsleep, busRest[b] + n) : 0;
        ramp (bb.getWritePointer (0), n, busLevel[b], levels[b]);
        ramp (bb.getWritePointer (1), n, busLevel[b], levels[b]);
        sendLevel[b] = sends[b];
        busLevel[b] = levels[b];
        if (closing || busIn[b] < 1.0f)
        {
            float* l = bb.getWritePointer (0);
            float* r = bb.getWritePointer (1);
            for (int i = 0; i < n; ++i)
            {
                busIn[b] = juce::jlimit (0.0f, 1.0f, busIn[b] + (closing ? -inStep : inStep));
                const float g = smooth (busIn[b]);
                l[i] *= g;
                r[i] *= g;
            }
            if (closing && busIn[b] <= 0.0f)
            {
                forgetChain (chain, neverRan);
                sendLevel[b] = 0.0f;
                busRest[b] = busAsleep;
            }
        }
    }

    // Main input: dry signal plus the buses routed into it.
    ramp (L, n, mainLevel, p[P::FxMainLevel]);
    ramp (R, n, mainLevel, p[P::FxMainLevel]);
    mainLevel = p[P::FxMainLevel];

    // ... and each bus's turn of phase for what sounds with it: the dry sound and the other bus
    for (int b = 0; b < 2; ++b)
    {
        const bool wanted = turning (b, p, sounds[b] && stay[b]);
        alignTo (b, 0, L, R, n, wanted);
        if (sounds[1 - b])
            alignTo (b, 1, busBuffers[1 - b]->getWritePointer (0), busBuffers[1 - b]->getWritePointer (1), n, wanted);
        else
            alignFed[b][1] = 0;
        alignIn[b] = alignNext[b];
    }
    freshRack = false;

    // "→ Main" switched while it sounds: from one place to the other in some milliseconds
    const float toMain[2] = { p[P::FxBus1ToMain] > 0.5f ? 1.0f : 0.0f, p[P::FxBus2ToMain] > 0.5f ? 1.0f : 0.0f };
    const auto addBus = [&] (int b, bool before)
    {
        const float* l = busBuffers[b]->getReadPointer (0);
        const float* r = busBuffers[b]->getReadPointer (1);
        float route = busRoute[b];
        if (route == toMain[b])
        {
            if ((route > 0.5f) == before)
            {
                juce::FloatVectorOperations::add (L, l, n);
                juce::FloatVectorOperations::add (R, r, n);
            }
            return;
        }
        for (int i = 0; i < n; ++i)
        {
            route = juce::jlimit (0.0f, 1.0f, route + (toMain[b] > 0.5f ? inStep : -inStep));
            const float w = before ? smooth (route) : 1.0f - smooth (route);
            L[i] += l[i] * w;
            R[i] += r[i] * w;
        }
        if (! before)
            busRoute[b] = route;
    };

    for (int b = 0; b < 2; ++b)
    {
        if (busRoute[b] < 0.0f || ! sounds[b])
            busRoute[b] = toMain[b];
        if (sounds[b])
            addBus (b, true);
    }

    if (mainOn)
        processChain (0, L, R, n, p, bpm, false);
    else
        forgetChain (0, Fx::Empty);

    for (int b = 0; b < 2; ++b)
        if (sounds[b])
            addBus (b, false);
}
