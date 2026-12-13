// The dice, checked (07-12-2026).
// Without audio: each deck has its rolls (1000 for the general die, 500 for FX, ARP · SEQ and STEP FX), every one
// unlike every other in at least three of its choices; a cycle deals them all once and the next cycle in another
// order; where a cycle is stays in its file (read again as when Reanima is opened anew); and what the rolls use (ARP ·
// SEQ, STEP FX, macros, engines, effects, recipes), so that every module has a real part.
// With a sample: every roll of each deck applied through the processor as the user does it, the same phrase
// rendered, and its level, peak, DC, the phase between its channels, its mono sum and its clicks measured against
// the sound before the roll; each tab die checked to change only its own module, to set what its roll says, and to
// be heard. RENDER=n writes n rolls of each deck as WAV (with what each one is) for listening.
//
// Usage: ReanimaDiceCheck <out folder> [sample.wav]     KINDS=0|1|2|3 (default: all)   LIMIT=n (rolls per deck)

#include "PluginProcessor.h"
#include "FactoryPresets.h"
#include "Randomizer.h"
#include "Dice.h"
#include "FxRack.h"
#include <cstdio>
#include <map>
#include <array>
#include <set>

namespace
{
int failures = 0;

void check (bool ok, const juce::String& what)
{
    if (! ok)
    {
        ++failures;
        std::printf ("FALLO: %s\n", what.toRawUTF8());
    }
}

std::vector<int> kindsAsked()
{
    std::vector<int> kinds;
    if (const char* k = std::getenv ("KINDS"))
        for (const auto& s : juce::StringArray::fromTokens (k, "|", ""))
            kinds.push_back (s.getIntValue());
    else
        kinds = { Dice::Global, Dice::Effects, Dice::ArpSeq, Dice::Steps, Dice::DeckSoft, Dice::DeckWild };
    return kinds;
}

juce::String percent (int n, int of) { return juce::String (100.0 * n / std::max (1, of), 1) + " %"; }

//==============================================================================
void catalogues (const std::vector<int>& kinds)
{
    for (int kind : kinds)
    {
        const double t0 = juce::Time::getMillisecondCounterHiRes();
        const auto& list = Dice::catalogue (kind);
        const double ms = juce::Time::getMillisecondCounterHiRes() - t0;
        const int n = (int) list.size();
        std::vector<Dice::Signature> sigs;
        for (int i : list)
            sigs.push_back (Dice::signatureOf (kind, i));
        int least = 1 << 30;
        for (size_t a = 0; a < sigs.size(); ++a)
            for (size_t b = a + 1; b < sigs.size(); ++b)
            {
                int d = 0;
                for (size_t f = 0; f < std::min (sigs[a].size(), sigs[b].size()); ++f)
                    d += sigs[a][f] != sigs[b][f] ? 1 : 0;
                d += (int) std::max (sigs[a].size(), sigs[b].size()) - (int) std::min (sigs[a].size(), sigs[b].size());
                least = std::min (least, d);
            }
        std::printf ("%s: %d tiradas (pedidas %d), la menor diferencia entre dos: %d campos de %d; catálogo en %.0f ms (semillas vistas hasta %d)\n",
                     Dice::kindName (kind), n, Dice::cycleLength (kind), least, (int) sigs.front().size(), ms, list.back() + 1);
        check (n >= Dice::cycleLength (kind), juce::String (Dice::kindName (kind)) + ": faltan tiradas");
        check (least >= Dice::minDifference (kind), juce::String (Dice::kindName (kind)) + ": dos tiradas casi iguales");
    }
}

void usage (const std::vector<int>& kinds)
{
    for (int kind : kinds)
    {
        const auto& list = Dice::catalogue (kind);
        const int n = (int) list.size();
        std::map<juce::String, int> recipes;
        for (int i : list)
            recipes[Dice::describe (kind, Dice::seedOf (kind, i)).upToFirstOccurrenceOf (juce::String::fromUTF8 (" · "), false, false)]++;
        if (Dice::isGlobalDeck (kind))
        {
            int arp = 0, steps = 0, macros = 0, filter = 0, valve = 0, routes = 0, both = 0, none = 0, xy = 0;
            std::map<int, int> engines, fxRecipes, kinds2, dests, sources;
            std::set<int> fxTypes, stepTargets;
            for (int i : list)
            {
                juce::Random rng (Dice::seedOf (kind, i));
                Dice::Signature s;
                const auto r = Randomizer::make (rng, false, 0x3f, &s, Dice::riskOf (kind));
                arp += r.arp ? 1 : 0;
                steps += r.stepFx ? 1 : 0;
                both += r.arp && r.stepFx ? 1 : 0;
                none += ! r.arp && ! r.stepFx ? 1 : 0;
                macros += s[10] > 0 ? 1 : 0;
                filter += s[5] >= 0 ? 1 : 0;
                valve += s[13];
                routes += s[7] > 0 ? 1 : 0;
                xy += s.size() > 22 && s[22] > 0 ? 1 : 0;
                for (const auto& v : r.values)
                    for (int slot = 0; slot < P::numSlots; ++slot)
                    {
                        if (v.param == P::M1Dst + slot * P::slotStride) dests[(int) v.value]++;
                        if (v.param == P::slotBase (slot)) sources[(int) v.value]++;
                    }
                engines[s[1]]++;
                kinds2[s[0]]++;
                fxRecipes[s[11]]++;
                for (const auto& e : r.fx)
                    fxTypes.insert (e.type);
                if (r.stepFx)
                    for (const auto& l : r.stepFxPattern.lane)
                        stepTargets.insert (l.target);
            }
            std::printf ("general: ARP·SEQ %s, STEP FX %s, los dos %s, ninguno %s; macros %s, matriz %s, filtro %s, válvula %s\n",
                         percent (arp, n).toRawUTF8(), percent (steps, n).toRawUTF8(), percent (both, n).toRawUTF8(), percent (none, n).toRawUTF8(),
                         percent (macros, n).toRawUTF8(), percent (routes, n).toRawUTF8(), percent (filter, n).toRawUTF8(), percent (valve, n).toRawUTF8());
            {
                juce::String d ("  matriz sobre el XY de STEP FX: " + percent (xy, n) + " (de las tiradas con STEP FX: " + percent (xy, steps) + ")\n  destinos:");
                for (auto [k, c] : dests)
                    d << " " << P::choicesOf (P::M1Dst)[k] << "=" << c;
                d << "\n  fuentes:";
                for (auto [k, c] : sources)
                    d << " " << P::choicesOf (P::M1Src)[k] << "=" << c;
                std::printf ("%s\n", d.toRawUTF8());
            }
            juce::String e ("  motores:");
            for (auto [k, c] : engines)
                e << " " << juce::String::charToString ((juce::juce_wchar) ('A' + k)) << "=" << c;
            e << "  · tipos de sonido:";
            for (auto [k, c] : kinds2)
                e << " " << k << "=" << c;
            e << "  · recetas de FX distintas: " << (int) fxRecipes.size() << "  · efectos distintos: " << (int) fxTypes.size()
              << "  · efectos de STEP FX distintos: " << (int) stepTargets.size();
            std::printf ("%s\n", e.toRawUTF8());
            // Suave plays them less (13-12-2026), still in about one roll in five
            const int least = kind == Dice::DeckSoft ? 18 : 35;
            check (arp >= n * least / 100, juce::String (Dice::kindName (kind)) + ": ARP · SEQ en menos del " + juce::String (least) + " %");
            check (steps >= n * least / 100, juce::String (Dice::kindName (kind)) + ": STEP FX en menos del " + juce::String (least) + " %");
            int chd = 0;
            for (int i : list)
                chd += Dice::signatureOf (kind, i).back() > 0 ? 1 : 0;
            std::printf ("  CHD: %s\n", percent (chd, n).toRawUTF8());
            check (chd >= n * 4 / 100, juce::String (Dice::kindName (kind)) + ": CHD casi nunca");
            for (int k = 0; k < 6; ++k)
                check (engines[k] >= n / 30, "general: el motor " + juce::String::charToString ((juce::juce_wchar) ('A' + k)) + " casi no sale");
        }
        else
        {
            std::set<int> parts;
            for (int i : list)
            {
                juce::Random rng (Dice::seedOf (kind, i));
                if (kind == Dice::Effects)
                    for (const auto& e : Dice::makeFx (rng, Dice::AnyFlavour, nullptr, 6).fx)
                        parts.insert (e.type);
                else if (kind == Dice::Steps)
                    for (const auto& l : Dice::makeStepFx (rng).lane)
                        parts.insert (l.target);
                else
                {
                    const auto r = Dice::makeArp (rng);
                    for (const auto& [k, v] : r.values)
                        if (k == P::ArpRate) parts.insert ((int) v);
                }
            }
            std::printf ("%s: %s distintos: %d\n", Dice::kindName (kind),
                         kind == Dice::Effects ? "efectos" : kind == Dice::Steps ? "efectos de carril" : "ritmos", (int) parts.size());
            if (kind == Dice::Steps)
                check ((int) parts.size() >= StepFx::numTargets - 1, "STEP FX: no usa todos sus efectos");
            // the FX die's variety (08-12-2026): how often each bus is used, how long the chains are, and how many
            // different chains (the effects in their order, per chain) the deck holds
            if (kind == Dice::Effects)
            {
                int b1 = 0, b2 = 0, both = 0, over3 = 0, toMain = 0, n = 0, longest = 0;
                std::map<int, int> totals;
                std::map<juce::String, int> shapes, mains;
                for (int i : list)
                {
                    juce::Random rng (Dice::seedOf (kind, i));
                    const auto r = Dice::makeFx (rng, Dice::AnyFlavour, nullptr, 6);
                    std::array<juce::String, 3> chain;
                    std::array<int, 3> count {};
                    for (const auto& e : r.fx)
                    {
                        const int c = e.slot < P::fxMainSlots ? 0 : e.slot < P::fxMainSlots + P::fxBusSlots ? 1 : 2;
                        chain[(size_t) c] << e.type << ".";
                        ++count[(size_t) c];
                    }
                    for (const auto& [param, v] : r.values)
                        toMain += (param == P::FxBus1ToMain || param == P::FxBus2ToMain) && v > 0.5f ? 1 : 0;
                    b1 += count[1] > 0;
                    b2 += count[2] > 0;
                    both += count[1] > 0 && count[2] > 0;
                    over3 += count[0] > 3 || count[0] + count[1] + count[2] > 4;
                    totals[count[0] + count[1] + count[2]]++;
                    longest = std::max (longest, count[0]);
                    shapes[chain[0] + "|" + chain[1] + "|" + chain[2]]++;
                    mains[chain[0]]++;
                    ++n;
                }
                int mostRepeated = 0;
                for (auto& [k, c] : shapes)
                    mostRepeated = std::max (mostRepeated, c);
                juce::String t;
                for (auto& [k, c] : totals)
                    t << k << ":" << c << " ";
                std::printf ("fx: BUS 1 %d %%, BUS 2 %d %%, los dos %d %%, Main > 3 o total > 4: %d %%, Bus -> Main %d, Main más larga %d\n"
                             "    efectos por tirada: %s\n    cadenas distintas %d de %d (Main sola: %d), la más repetida %d veces\n",
                             b1 * 100 / n, b2 * 100 / n, both * 100 / n, over3 * 100 / n, toMain, longest, t.toRawUTF8(),
                             (int) shapes.size(), n, (int) mains.size(), mostRepeated);
                check (b1 * 100 / n >= 60 && b2 * 100 / n >= 45, "fx: los buses se usan poco");
                check (over3 * 100 / n >= 30 && longest >= 6, "fx: casi nunca pasa de tres efectos");
                check ((int) shapes.size() >= n * 7 / 10 && mostRepeated <= 10, "fx: las cadenas se repiten demasiado");
            }
        }
        juce::String r ("  recetas:");
        for (auto& [name, c] : recipes)
            r << "  " << name << " " << c;
        std::printf ("%s\n", r.toRawUTF8());
        for (auto& [name, c] : recipes)
            check (c >= 3 || Dice::isGlobalDeck (kind), juce::String (Dice::kindName (kind)) + ": la receta " + name + " casi no sale");
    }
}

void deck (const juce::File& folder, const std::vector<int>& kinds)
{
    const auto store = folder.getChildFile ("prueba.dados");
    store.deleteFile();
    Dice::setStoreFile (store);
    for (int kind : kinds)
    {
        const int n = (int) Dice::catalogue (kind).size();
        std::set<juce::int64> seen;
        bool inOrder = true;
        juce::int64 last = 0;
        for (int k = 0; k < n; ++k)
        {
            const auto d = Dice::draw (kind);
            seen.insert (d.seed);
            inOrder &= d.number == k + 1 && d.total == n && d.cycle == 1;
            last = d.seed;
        }
        check ((int) seen.size() == n, juce::String (Dice::kindName (kind)) + ": se repitió una tirada dentro del ciclo");
        check (inOrder, juce::String (Dice::kindName (kind)) + ": la cuenta del ciclo no es 1.." + juce::String (n));
        const auto next = Dice::draw (kind);
        check (next.cycle == 2 && next.number == 1 && next.seed != last, juce::String (Dice::kindName (kind)) + ": el ciclo nuevo no empieza bien");
        // the second cycle in another order
        std::vector<juce::int64> second { next.seed };
        for (int k = 1; k < 20; ++k)
            second.push_back (Dice::draw (kind).seed);
        // as when Reanima is opened again: the place is read from the file
        Dice::setStoreFile (juce::File());
        Dice::setStoreFile (store);
        check (Dice::progress (kind).first == 20, juce::String (Dice::kindName (kind)) + ": no recuerda por dónde iba");
        juce::PropertiesFile::Options o;
        juce::PropertiesFile raw (store, o);
        check (raw.getIntValue (juce::String (Dice::kindName (kind)) + ".tirada") == 20, juce::String (Dice::kindName (kind)) + ": el archivo no guarda la tirada");
        std::printf ("%s: un ciclo de %d sin repetir; el siguiente empieza en otro orden; guardado en %s\n", Dice::kindName (kind), n,
                     store.getFileName().toRawUTF8());
    }
}

//==============================================================================
struct Metrics
{
    float rms = -200, loud = -200, peak = -200, dc = 0, corr = 1, mono = 0;
    int clicks = 0;
    bool finite = true;
};

std::vector<double> clicksOf (const juce::AudioBuffer<float>& a, double rate)
{
    std::vector<double> at;
    const int n = a.getNumSamples(), w = (int) (0.01 * rate);
    const float floor = 0.004f * std::max (1.0e-6f, a.getMagnitude (0, n));
    for (int c = 0; c < 2; ++c)
    {
        const float* x = a.getReadPointer (c);
        std::vector<float> d2 ((size_t) n, 0.0f);
        for (int i = 2; i < n; ++i)
            d2[(size_t) i] = x[i] - 2.0f * x[i - 1] + x[i - 2];
        std::vector<double> cum ((size_t) n + 1, 0.0);
        for (int i = 0; i < n; ++i)
            cum[(size_t) i + 1] = cum[(size_t) i] + (double) d2[(size_t) i] * d2[(size_t) i];
        for (int i = w; i < n - w; ++i)
        {
            const double around = std::sqrt ((cum[(size_t) (i + w)] - cum[(size_t) (i - w)] - (double) d2[(size_t) i] * d2[(size_t) i]) / (2.0 * w));
            float local = 0.0f;
            for (int k = i - 64; k <= i + 64; k += 4)
                local = std::max (local, std::abs (x[juce::jlimit (0, n - 1, k)]));
            if (std::abs (d2[(size_t) i]) > std::max (0.001f, floor) && std::abs (d2[(size_t) i]) > 8.0 * around + 1.0e-6
                && std::abs (d2[(size_t) i]) > 0.05f * local)
            {
                // a note's attack (the level rising after it, as a pluck's onset does) is the sound, not a click
                double pre = 0.0, post = 0.0;
                const int span = (int) (0.01 * rate);
                for (int k = 5; k < span; ++k)
                {
                    pre += (double) x[std::max (0, i - k)] * x[std::max (0, i - k)];
                    post += (double) x[std::min (n - 1, i + k)] * x[std::min (n - 1, i + k)];
                }
                const double t = i / rate;
                if (post <= pre * 2.0 && (at.empty() || t - at.back() > 0.02))
                    at.push_back (t);
            }
        }
    }
    return at;
}

Metrics measure (const juce::AudioBuffer<float>& a, double rate)
{
    Metrics m;
    const int n = a.getNumSamples();
    const float* l = a.getReadPointer (0);
    const float* r = a.getReadPointer (1);
    double ll = 0, rr = 0, lr = 0, mid = 0, sl = 0, sr = 0;
    for (int i = 0; i < n; ++i)
    {
        if (! std::isfinite (l[i]) || ! std::isfinite (r[i]))
        {
            m.finite = false;
            return m;
        }
        ll += (double) l[i] * l[i];
        rr += (double) r[i] * r[i];
        lr += (double) l[i] * r[i];
        mid += 0.25 * ((double) l[i] + r[i]) * ((double) l[i] + r[i]);
        sl += l[i];
        sr += r[i];
    }
    m.rms = juce::Decibels::gainToDecibels ((float) std::sqrt ((ll + rr) / (2.0 * n)), -200.0f);
    // what the ear calls louder: the loudest 400 ms, not the average over the silences a tail fills
    {
        const int w = std::max (1, (int) (0.4 * rate));
        double best = 0.0;
        for (int s = 0; s + w <= n; s += w / 4)
        {
            double e = 0.0;
            for (int i = s; i < s + w; ++i)
                e += (double) l[i] * l[i] + (double) r[i] * r[i];
            best = std::max (best, e / (2.0 * w));
        }
        m.loud = juce::Decibels::gainToDecibels ((float) std::sqrt (best), -200.0f);
    }
    m.peak = juce::Decibels::gainToDecibels (a.getMagnitude (0, n), -200.0f);
    m.dc = (float) std::max (std::abs (sl / n), std::abs (sr / n));
    m.corr = ll > 0 && rr > 0 ? (float) (lr / std::sqrt (ll * rr)) : 1.0f;
    m.mono = ll + rr > 0 ? (float) (10.0 * std::log10 (std::max (1.0e-12, mid / (0.5 * (ll + rr))))) : 0.0f;
    m.clicks = (int) clicksOf (a, rate).size();
    return m;
}

void settle (ReanimaProcessor& proc)
{
    for (int k = 0; k < 1500; ++k)
    {
        proc.serviceMessageThread();
        if (! proc.isLoading())
            break;
        juce::Thread::sleep (20);
    }
    proc.serviceMessageThread();
}

constexpr double rate = 48000.0;
constexpr int block = 256;

// A chord held (the arpeggiator plays it, the sequencer starts on its lowest key), a single note, the tail.
juce::AudioBuffer<float> render (ReanimaProcessor& proc)
{
    struct Ev { double t; int note; bool on; };
    std::vector<Ev> ev { { 0.02, 60, true }, { 0.02, 64, true }, { 0.02, 67, true }, { 2.0, 60, false }, { 2.0, 64, false }, { 2.0, 67, false },
                         { 2.2, 57, true }, { 3.4, 57, false } };
    const int total = (int) (4.6 * rate);
    juce::AudioBuffer<float> out (2, total), buf (2, block);
    size_t next = 0;
    for (int pos = 0; pos < total; pos += block)
    {
        const int n = std::min (block, total - pos);
        buf.setSize (2, n, false, false, true);
        juce::MidiBuffer midi;
        while (next < ev.size() && ev[next].t * rate < pos + n)
        {
            midi.addEvent (ev[next].on ? juce::MidiMessage::noteOn (1, ev[next].note, (juce::uint8) 100) : juce::MidiMessage::noteOff (1, ev[next].note),
                           juce::jlimit (0, n - 1, (int) (ev[next].t * rate) - pos));
            ++next;
        }
        buf.clear();
        proc.processBlock (buf, midi);
        for (int c = 0; c < 2; ++c)
            out.copyFrom (c, pos, buf, c, 0, n);
        if ((pos / block) % 32 == 0)
            proc.serviceMessageThread();
    }
    // the notes and tails of this render must not run into the next one
    for (int k = 0; k < (int) (1.5 * rate / block); ++k)
    {
        buf.setSize (2, block, false, false, true);
        buf.clear();
        juce::MidiBuffer midi;
        if (k == 0)
            midi.addEvent (juce::MidiMessage::allNotesOff (1), 0);
        proc.processBlock (buf, midi);
    }
    proc.serviceMessageThread();
    return out;
}

void writeWav (const juce::File& file, const juce::AudioBuffer<float>& a)
{
    file.deleteFile();
    std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream> (file);
    juce::WavAudioFormat wav;
    if (auto writer = wav.createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (rate).withNumChannels (2).withBitsPerSample (24)))
        writer->writeFromAudioSampleBuffer (a, 0, a.getNumSamples());
}

float difference (const juce::AudioBuffer<float>& a, const juce::AudioBuffer<float>& b)
{
    double d = 0, e = 0;
    for (int c = 0; c < 2; ++c)
        for (int i = 0; i < std::min (a.getNumSamples(), b.getNumSamples()); ++i)
        {
            const double x = a.getSample (c, i), y = b.getSample (c, i);
            d += (x - y) * (x - y);
            e += x * x;
        }
    return (float) (10.0 * std::log10 (std::max (1.0e-20, d) / std::max (1.0e-20, e)));
}

// What a tab die may change: its own module.
bool allowed (int kind, int param)
{
    switch (kind)
    {
        case Dice::Effects: return param >= P::FxSlotBase || (param >= P::FxMainLevel && param <= P::FxBus2ToMain) || param == P::SecFx;
        case Dice::ArpSeq:  return param == P::ArpOn || param == P::ArpMode || param == P::ArpStyle || param == P::SeqDir || param == P::ArpRate
                                   || param == P::ArpOctaves || param == P::ArpSwing || param == P::ArpGate;
        default:            return param == P::StepFxOn || param == P::StepFxX || param == P::StepFxY;
    }
}

struct Snapshot
{
    std::vector<float> params;
    std::map<juce::String, juce::String> props;
};

Snapshot snapshot (ReanimaProcessor& proc)
{
    Snapshot s;
    for (int k = 0; k < P::Count; ++k)
        s.params.push_back (proc.apvts.getParameter (P::defs()[(size_t) k].id)->getValue());
    for (int k = 0; k < proc.apvts.state.getNumProperties(); ++k)
    {
        const auto name = proc.apvts.state.getPropertyName (k);
        s.props[name.toString()] = proc.apvts.state.getProperty (name).toString();
    }
    return s;
}

void sound (const juce::File& folder, const juce::File& sample, const std::vector<int>& kinds)
{
    const auto store = folder.getChildFile ("sonido.dados");
    store.deleteFile();
    Dice::setStoreFile (store);
    const int limit = std::getenv ("LIMIT") != nullptr ? std::atoi (std::getenv ("LIMIT")) : 1 << 30;
    const int listen = std::getenv ("RENDER") != nullptr ? std::atoi (std::getenv ("RENDER")) : 0;
    const auto wavs = folder.getChildFile ("escucha");
    if (listen > 0)
        wavs.createDirectory();
    juce::String notes;
    // the sounds a tab die is rolled on: a few factory presets, in turn
    std::vector<int> bases;
    for (int k = 0; k < (int) Factory::presets().size() && bases.size() < 8; k += std::max (1, (int) Factory::presets().size() / 8))
        bases.push_back (k);

    for (int kind : kinds)
    {
        ReanimaProcessor proc;
        proc.setPlayConfigDetails (0, 2, rate, block);
        proc.prepareToPlay (rate, block);
        if (! proc.loadSampleNow (sample))
        {
            check (false, "no se pudo cargar el sample");
            return;
        }
        settle (proc);
        const int n = std::min (limit, (int) Dice::catalogue (kind).size());
        std::map<int, Metrics> baseMetrics;
        std::map<int, juce::AudioBuffer<float>> baseAudio;
        const auto base = [&] (int i)
        {
            const int preset = Dice::isGlobalDeck (kind) ? 0 : bases[(size_t) (i % (int) bases.size())];
            proc.applyFactoryPreset (preset);
            settle (proc);
            if (baseMetrics.count (preset) == 0)
            {
                baseAudio[preset] = render (proc);
                baseMetrics[preset] = measure (baseAudio[preset], rate);
                std::printf ("  base %d: %s (rms %.1f, fuerte %.1f, corr %.2f, mono %.1f)\n", preset, Factory::presets()[(size_t) preset].name, baseMetrics[preset].rms, baseMetrics[preset].loud, baseMetrics[preset].corr, baseMetrics[preset].mono);
            }
            return preset;
        };
        int loud = 0, quiet = 0, peaks = 0, dcs = 0, phase = 0, clicky = 0, broken = 0, outside = 0, unheard = 0, unlike = 0;
        float worstPeak = -200, worstMono = 0, worstCorr = 1, worstDc = 0, worstLoud = -200;
        const double t0 = juce::Time::getMillisecondCounterHiRes();
        juce::AudioBuffer<float> previous;
        for (int i = 0; i < n; ++i)
        {
            const int preset = base (i);
            const auto& ref = baseMetrics[preset];
            const auto before = snapshot (proc);
            float measuredBefore = 0; proc.measure (&measuredBefore);
            juce::String label;
            proc.diceRisk.store (std::max (0, Dice::riskOf (kind)));
            if (Dice::isGlobalDeck (kind))
                proc.randomize();
            else
                label = kind == Dice::Effects ? proc.rollFx() : kind == Dice::ArpSeq ? proc.rollArp() : proc.rollStepFx();
            settle (proc);
            const auto drawn = proc.lastRoll;
            const auto after = snapshot (proc);
            const auto what = Dice::describe (kind, drawn.seed);

            // what the roll says is what is set
            juce::Random rng (drawn.seed);
            bool same = true;
            if (Dice::isGlobalDeck (kind))
            {
                const auto r = Randomizer::make (rng, false, 0x3f, nullptr, Dice::riskOf (kind));
                same &= (proc.paramValue (P::ArpOn) > 0.5f) == r.arp && (proc.paramValue (P::StepFxOn) > 0.5f) == r.stepFx;
                if (r.arp) same &= proc.seqPattern() == StepSeq::Pattern::fromString (r.arpPattern.toString());
                if (r.stepFx) same &= proc.stepFxPattern() == StepFx::Pattern::fromString (r.stepFxPattern.toString());
                for (const auto& [k, v] : r.values)
                    if (k == P::Engine) same &= juce::roundToInt (proc.paramValue (P::Engine)) == juce::roundToInt (v);
                for (const auto& e : r.fx)
                    same &= juce::roundToInt (proc.paramValue (P::fxType (e.slot))) == e.type;
            }
            else if (kind == Dice::Effects)
            {
                const auto r = Dice::makeFx (rng, Dice::AnyFlavour, nullptr, 6);
                for (const auto& e : r.fx)
                {
                    same &= juce::roundToInt (proc.paramValue (P::fxType (e.slot))) == e.type;
                    same &= std::abs (proc.paramValue (P::fxMix (e.slot)) - e.mix) < 0.01f;
                }
            }
            else if (kind == Dice::ArpSeq)
            {
                const auto r = Dice::makeArp (rng);
                same &= proc.seqPattern() == StepSeq::Pattern::fromString (r.pattern.toString());
                for (const auto& [k, v] : r.values)
                    if (k != P::ArpGate)        // lengthened on a slow attack
                        same &= std::abs (proc.paramValue (k) - v) < 0.01f * std::max (1.0f, std::abs (v));
            }
            else
            {
                const auto r = StepFx::Pattern::fromString (Dice::makeStepFx (rng).toString());
                const auto got = proc.stepFxPattern();
                for (int l = 0; l < StepFx::numLanes; ++l)
                    same &= got.lane[(size_t) l].target == r.lane[(size_t) l].target && got.lane[(size_t) l].value == r.lane[(size_t) l].value
                            && got.lane[(size_t) l].length == r.lane[(size_t) l].length;
                same &= proc.paramValue (P::StepFxOn) > 0.5f;
            }
            if (! same)
            {
                ++unlike;
                std::printf ("  %s %d: lo puesto no es lo que dice la tirada (%s)\n", Dice::kindName (kind), drawn.number, what.toRawUTF8());
            }

            // a tab die: only its module
            if (! Dice::isGlobalDeck (kind))
            {
                juce::StringArray changed;
                for (int k = 0; k < P::Count; ++k)
                    if (std::abs (before.params[(size_t) k] - after.params[(size_t) k]) > 1.0e-6f && ! allowed (kind, k))
                        changed.add (P::defs()[(size_t) k].id);
                const juce::String own = kind == Dice::ArpSeq ? "seqPattern" : kind == Dice::Steps ? "stepFxPattern" : "-";
                for (const auto& [name, value] : after.props)
                    if (name != own && (before.props.count (name) == 0 || before.props.at (name) != value))
                        changed.add (name);
                for (const auto& [name, value] : before.props)
                    if (name != own && after.props.count (name) == 0)
                        changed.add (name);
                if (! changed.isEmpty())
                {
                    ++outside;
                    if (outside <= 5)
                        std::printf ("  %s %d cambió fuera de su módulo: %s\n", Dice::kindName (kind), drawn.number, changed.joinIntoString (", ").toRawUTF8());
                }
            }

            const auto audio = render (proc);
            const auto m = measure (audio, rate);
            juce::StringArray flags;
            if (! m.finite) { ++broken; flags.add ("NaN"); }
            if (m.peak > -0.5f) { ++peaks; flags.add ("pico " + juce::String (m.peak, 1)); }
            if (m.loud > std::max (ref.loud, -30.0f) + 6.0f) { ++loud; flags.add ("fuerte +" + juce::String (m.loud - ref.loud, 1)); float la = 0; proc.measure (&la); flags.add ("medida interna " + juce::String (measuredBefore, 1) + " -> " + juce::String (la, 1)); }   // from near silence, louder is not too loud
            if (m.rms < ref.rms - 30.0f) { ++quiet; flags.add ("muy bajo " + juce::String (m.rms - ref.rms, 1)); }
            if (m.dc > 0.01f) { ++dcs; flags.add ("DC " + juce::String (m.dc, 3)); }
            if (m.corr < std::min (-0.2f, ref.corr - 0.15f) || m.mono < std::min (-6.0f, ref.mono - 1.5f)) {   // worse than the sound it was rolled on
                 ++phase; flags.add ("fase corr " + juce::String (m.corr, 2) + " mono " + juce::String (m.mono, 1)); }
            if (m.clicks > ref.clicks + 3) { ++clicky; flags.add ("clics " + juce::String (m.clicks) + " (antes " + juce::String (ref.clicks) + ")"); }
            worstPeak = std::max (worstPeak, m.peak);
            worstMono = std::min (worstMono, m.mono);
            worstCorr = std::min (worstCorr, m.corr);
            worstDc = std::max (worstDc, m.dc);
            worstLoud = std::max (worstLoud, m.loud - ref.loud);
            if (! flags.isEmpty())
                std::printf ("  %s %d [%s] sobre %d: %s\n", Dice::kindName (kind), drawn.number, what.toRawUTF8(), preset, flags.joinIntoString ("; ").toRawUTF8());

            // heard: different from the sound before the roll
            if (difference (audio, Dice::isGlobalDeck (kind) ? (previous.getNumSamples() > 0 ? previous : baseAudio[preset]) : baseAudio[preset]) < -40.0f)
            {
                ++unheard;
                std::printf ("  %s %d [%s]: no se oye distinto de antes\n", Dice::kindName (kind), drawn.number, what.toRawUTF8());
            }
            previous = audio;

            if (listen > 0 && i % std::max (1, n / listen) == 0 && i / std::max (1, n / listen) < listen)
            {
                const auto name = juce::String (Dice::kindName (kind)) + "_" + juce::String (drawn.number).paddedLeft ('0', 4);
                writeWav (wavs.getChildFile (name + ".wav"), audio);
                notes << name << ".wav\t" << what << (flags.isEmpty() ? juce::String() : "\t" + flags.joinIntoString ("; ")) << "\n";
            }
            if ((i + 1) % 100 == 0)
                std::printf ("  %s: %d de %d (%.0f s)\n", Dice::kindName (kind), i + 1, n, (juce::Time::getMillisecondCounterHiRes() - t0) / 1000.0);
            std::fflush (stdout);
        }
        std::printf ("%s con audio: %d tiradas en %.0f s · pico máx %.1f dBFS · más fuerte que antes %+.1f dB · mono peor %.1f dB · correlación peor %.2f · DC máx %.4f\n",
                     Dice::kindName (kind), n, (juce::Time::getMillisecondCounterHiRes() - t0) / 1000.0, worstPeak, worstLoud, worstMono, worstCorr, worstDc);
        std::printf ("  marcadas: fuertes %d, muy bajas %d, picos %d, DC %d, fase %d, clics %d, NaN %d, fuera de su módulo %d, sin oírse %d, distinto de la tirada %d\n",
                     loud, quiet, peaks, dcs, phase, clicky, broken, outside, unheard, unlike);
        check (broken == 0, juce::String (Dice::kindName (kind)) + ": audio roto (NaN)");
        check (outside == 0, juce::String (Dice::kindName (kind)) + ": el dado cambió algo fuera de su módulo");
        check (unlike == 0, juce::String (Dice::kindName (kind)) + ": lo puesto no coincide con la tirada");
        check (peaks == 0, juce::String (Dice::kindName (kind)) + ": picos sobre -0.5 dBFS");
        check (dcs == 0, juce::String (Dice::kindName (kind)) + ": DC");
        check (phase <= n / 100, juce::String (Dice::kindName (kind)) + ": problemas de fase en más del 1 %");
        check (loud <= n / 100, juce::String (Dice::kindName (kind)) + ": más fuertes que antes en más del 1 %");
    }
    if (notes.isNotEmpty())
        wavs.getChildFile ("tiradas.txt").replaceWithText (notes, false, false, "\n");
}
} // namespace

int main (int argc, char* argv[])
{
    ReanimaProcessor::loadKeyboardCalibration = false;
    if (argc < 2)
    {
        std::printf ("usage: ReanimaDiceCheck <out folder> [sample.wav]\n");
        return 1;
    }
    juce::ScopedJuceInitialiser_GUI juce;
    ReanimaProcessor::offerDemo = false;
    const juce::File folder (juce::String::fromUTF8 (argv[1]));
    folder.createDirectory();
    const auto kinds = kindsAsked();
    catalogues (kinds);
    usage (kinds);
    deck (folder, kinds);
    if (argc > 2)
        sound (folder, juce::File (juce::String::fromUTF8 (argv[2])), kinds);
    Dice::setStoreFile (juce::File());
    std::printf (failures == 0 ? "DADOS OK\n" : "DADOS: %d fallos\n", failures);
    return failures == 0 ? 0 : 1;
}
