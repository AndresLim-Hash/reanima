// The loop with a real cable of the extreme audit (27-12-2026): from an output of the sound card back to one of its inputs. Synthetic sounds only.
//
//   ReanimaCable lista                                 the ASIO devices
//   ReanimaCable mide <rate> <block> [part of name]    finds the cable by itself; the round trip without Reanima, and each engine's part
//   ReanimaCable toca <rate> <block> <seconds> [name]  plays, and compares what comes back with what went out: a cut cannot hide
//
// With "simulado" as the name there is no card: a pretend one that gives back the output 357 samples and a half later, half as loud, with noise, and
// (in toca) loses two blocks, 14 and 19.3 s after it starts. It is how this program is checked.
// Quiet on purpose: -20 dBFS, never over -12.

#include "Params.h"
#include "PluginProcessor.h"
#include <juce_audio_devices/juce_audio_devices.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <functional>
#include <memory>
#include <thread>
#include <vector>
#if JUCE_WINDOWS
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
#endif

namespace
{
using Audio = juce::AudioBuffer<float>; using Midi = juce::MidiMessage;
double rate = 48000.0; int block = 64;
constexpr float quiet = 0.1f, most = 0.25f;
void say (const juce::String& s) { std::printf ("%s\n", s.toRawUTF8()); std::fflush (stdout); }
juce::String ms (double samples) { return juce::String (samples / rate * 1000.0, 2) + " ms"; }

// What is being played: fills one block; the output is mono, in one channel of the card.
struct Rig : juce::AudioIODeviceCallback
{
    std::function<void (juce::int64, float*, int)> play;
    std::vector<std::vector<float>> back; std::vector<float> sent;          // what came in at each input, what went out: same clock, same index
    std::atomic<juce::int64> at { 0 }; std::atomic<int> outCh { 0 }, late { 0 }, gaps { 0 }; std::atomic<bool> on { false }; std::atomic<double> worst { 0.0 };
    double last = 0.0; int nIn = 0, nOut = 0;
    std::vector<float> mono = std::vector<float> (8192);

    void room (int inputs, double seconds) { const size_t n = (size_t) (seconds * rate); nIn = inputs; back.assign ((size_t) inputs, std::vector<float> (n, 0.0f)); sent.assign (n, 0.0f); at = 0; late = 0; gaps = 0; worst = 0.0; last = 0.0; }
    void audioDeviceIOCallbackWithContext (const float* const* in, int ins, float* const* out, int outs, int n, const juce::AudioIODeviceCallbackContext&) override
    {
        const double t0 = juce::Time::getMillisecondCounterHiRes();
        for (int c = 0; c < outs; ++c) if (out[c] != nullptr) juce::FloatVectorOperations::clear (out[c], n);
        if (! on.load() || n > (int) mono.size()) { last = 0.0; return; }
        if (last > 0.0 && t0 - last > 1.8 * n / rate * 1000.0) ++gaps;
        last = t0;
        const juce::int64 p = at.load(); const size_t size = sent.size();
        juce::FloatVectorOperations::clear (mono.data(), n); play (p, mono.data(), n);
        const int ch = outCh.load(); if (ch < outs && out[ch] != nullptr) for (int i = 0; i < n; ++i) out[ch][i] = juce::jlimit (-most, most, mono[(size_t) i]);
        for (int i = 0; i < n; ++i)
        {
            const size_t k = (size_t) ((p + i) % (juce::int64) size); sent[k] = juce::jlimit (-most, most, mono[(size_t) i]);
            for (int c = 0; c < nIn; ++c) back[(size_t) c][k] = c < ins && in[c] != nullptr ? in[c][i] : 0.0f;
        }
        at.store (p + n);
        const double took = juce::Time::getMillisecondCounterHiRes() - t0; if (took > worst.load()) worst = took; if (took > n / rate * 1000.0) ++late;
    }
    void audioDeviceAboutToStart (juce::AudioIODevice*) override {}
    void audioDeviceStopped() override {}
};

// The card, or the pretend one
struct Card
{
    std::unique_ptr<juce::AudioIODeviceType> type; std::unique_ptr<juce::AudioIODevice> dev; double before = 0.0; Rig* rig = nullptr;
    std::thread fake; std::atomic<bool> quit { false }; bool pretend = false, losses = false; int ins = 0, outs = 0;

    bool open (const juce::String& name)
    {
        if (name == "simulado") { pretend = true; ins = 2; outs = 4; return true; }
       #if JUCE_WINDOWS
        type.reset (juce::AudioIODeviceType::createAudioIODeviceType_ASIO());
       #else
        type.reset (juce::AudioIODeviceType::createAudioIODeviceType_CoreAudio());
       #endif
        if (type == nullptr) { say ("FALLO|no hay ASIO en este programa"); return false; }
        type->scanForDevices();
        for (const auto& n : type->getDeviceNames (false)) if (dev == nullptr && n.containsIgnoreCase (name)) dev.reset (type->createDevice (n, n));
        if (dev == nullptr) { say ("FALLO|no encuentro el dispositivo " + name); return false; }
        before = dev->getCurrentSampleRate(); juce::BigInteger i, o; i.setRange (0, dev->getInputChannelNames().size(), true); o.setRange (0, dev->getOutputChannelNames().size(), true);
        const auto bad = dev->open (i, o, rate, block); if (bad.isNotEmpty()) { say ("FALLO|no se abre: " + bad); return false; }
        ins = dev->getActiveInputChannels().countNumberOfSetBits(); outs = dev->getActiveOutputChannels().countNumberOfSetBits();
        say ("TARJETA|" + dev->getName() + "|" + juce::String (dev->getCurrentSampleRate(), 0) + " Hz|bloque " + juce::String (dev->getCurrentBufferSizeSamples()) + "|entradas " + dev->getInputChannelNames().joinIntoString (", ") + "|salidas " + dev->getOutputChannelNames().joinIntoString (", ")
             + "|dice que tarda: entrada " + ms (dev->getInputLatencyInSamples()) + ", salida " + ms (dev->getOutputLatencyInSamples()));
        if ((int) dev->getCurrentSampleRate() != (int) rate || dev->getCurrentBufferSizeSamples() != block) { say ("FALLO|la tarjeta no acepta esa frecuencia o ese bloque"); return false; }
        return true;
    }
    void start (Rig& r)
    {
        rig = &r;
        if (! pretend) { dev->start (&r); return; }
        quit = false;
        fake = std::thread ([this]
        {
            std::vector<float> ring (65536, 0.0f), a ((size_t) block), b ((size_t) block); std::vector<std::vector<float>> out (4, std::vector<float> ((size_t) block)); juce::Random r2 (3); juce::int64 n = 0; const double t0 = juce::Time::getMillisecondCounterHiRes();
            while (! quit.load())
            {
                for (int i = 0; i < block; ++i) { a[(size_t) i] = 1.0e-5f * (r2.nextFloat() - 0.5f); b[(size_t) i] = 0.3f * ring[(size_t) ((n + i - 357) & 65535)] + 0.2f * ring[(size_t) ((n + i - 358) & 65535)] + 1.0e-5f * (r2.nextFloat() - 0.5f); }
                const float* in[] = { a.data(), b.data() }; float* o[] = { out[0].data(), out[1].data(), out[2].data(), out[3].data() };
                rig->audioDeviceIOCallbackWithContext (in, 2, o, 4, block, {});
                const auto lost = [&] (double s) { return losses && n / block == (juce::int64) (s * rate / block); };
                for (int i = 0; i < block; ++i) ring[(size_t) ((n + i) & 65535)] = lost (14.0) || lost (19.3) ? 0.0f : out[2][(size_t) i];
                n += block; while (juce::Time::getMillisecondCounterHiRes() - t0 < n / rate * 1000.0 - 4.0) juce::Thread::sleep (1);
            }
        });
    }
    void stop() { if (pretend) { quit = true; if (fake.joinable()) fake.join(); } else if (dev != nullptr) dev->stop(); }
    int xruns() const { return dev != nullptr ? dev->getXRunCount() : 0; }
    ~Card()
    {
        stop(); if (dev == nullptr) return;
        dev->close(); if (before > 0.0 && (int) before != (int) rate) { juce::BigInteger one; one.setBit (0); dev->open (one, one, before, dev->getDefaultBufferSize()); dev->close(); }      // the card, at the rate it had
    }
};

void run (Rig& r, double seconds) { r.on = true; while (r.at.load() < (juce::int64) (seconds * rate)) juce::Thread::sleep (5); r.on = false; juce::Thread::sleep (30); }

// How late x comes in y around `from` (n samples of x, up to `reach` later), to a fraction of a sample, and how alike they are (1: the same)
struct Match { double delay = 0.0, alike = 0.0, gain = 0.0; };
Match match (const std::vector<float>& x, const std::vector<float>& y, juce::int64 from, int n, int first, int reach)
{
    std::vector<double> c ((size_t) (reach - first)); double xx = 0.0; for (int i = 0; i < n; ++i) xx += (double) x[(size_t) (from + i)] * x[(size_t) (from + i)];
    Match m; int best = -1; double top = 0.0;
    for (int d = first; d < reach; ++d)
    {
        double xy = 0.0, yy = 0.0; for (int i = 0; i < n; ++i) { const size_t k = (size_t) (from + i + d); if (k >= y.size()) break; xy += (double) x[(size_t) (from + i)] * y[k]; yy += (double) y[k] * y[k]; }
        const double a = xx > 0.0 && yy > 0.0 ? xy / std::sqrt (xx * yy) : 0.0; c[(size_t) (d - first)] = a; if (std::abs (a) > top) { top = std::abs (a); best = d - first; m.gain = xy / xx; }
    }
    if (best < 0) return m;
    double f = 0.0; if (best > 0 && best + 1 < (int) c.size()) { const double l = std::abs (c[(size_t) best - 1]), o = top, h = std::abs (c[(size_t) best + 1]), q = l - 2.0 * o + h; if (q < 0.0) f = juce::jlimit (-0.5, 0.5, 0.5 * (l - h) / q); }
    m.delay = first + best + f; m.alike = top; return m;
}

// What the loop does to the sound (the converters' filters, a part of a sample of delay): 64 numbers, by least squares over noise. y[i + d] ~ sum h[k] x[i - k]
constexpr int taps = 64;
std::vector<double> learn (const std::vector<float>& x, const std::vector<float>& y, int d, int n)
{
    std::vector<double> a ((size_t) (taps * taps)), b ((size_t) taps), acc ((size_t) taps); const int from = taps;
    for (int j = 0; j < taps; ++j) { double q = 0.0; for (int i = from; i < from + n; ++i) q += (double) x[(size_t) i] * x[(size_t) (i - j)]; acc[(size_t) j] = q; q = 0.0; for (int i = from; i < from + n; ++i) q += (double) y[(size_t) (i + d)] * x[(size_t) (i - j)]; b[(size_t) j] = q; }
    for (int i = 0; i < taps; ++i) for (int j = 0; j < taps; ++j) a[(size_t) (i * taps + j)] = acc[(size_t) std::abs (i - j)] * (i == j ? 1.0 + 1.0e-9 : 1.0);
    for (int i = 0; i < taps; ++i) for (int k = i + 1; k < taps; ++k) { const double f = a[(size_t) (k * taps + i)] / a[(size_t) (i * taps + i)]; for (int j = i; j < taps; ++j) a[(size_t) (k * taps + j)] -= f * a[(size_t) (i * taps + j)]; b[(size_t) k] -= f * b[(size_t) i]; }
    for (int i = taps - 1; i >= 0; --i) { double q = b[(size_t) i]; for (int j = i + 1; j < taps; ++j) q -= a[(size_t) (i * taps + j)] * b[(size_t) j]; b[(size_t) i] = q / a[(size_t) (i * taps + i)]; }
    return b;
}

constexpr int burstSize = 192;
// noise without its top end, so that a part of a sample of delay does not change it
std::vector<float> burst()
{
    std::vector<float> n ((size_t) burstSize + 8), b ((size_t) burstSize); juce::Random r (11); for (auto& v : n) v = r.nextFloat() * 2.0f - 1.0f;
    const float w[] = { 0.03f, 0.11f, 0.22f, 0.28f, 0.22f, 0.11f, 0.03f }; float top = 0.0f;
    for (int i = 0; i < burstSize; ++i) { float v = 0.0f; for (int k = 0; k < 7; ++k) v += w[k] * n[(size_t) (i + k)]; b[(size_t) i] = v * (float) std::pow (std::sin (juce::MathConstants<double>::pi * i / burstSize), 2.0); top = std::max (top, std::abs (b[(size_t) i])); }
    for (auto& v : b) v *= quiet / top;
    return b;
}

// a drum-like sample that starts at once
juce::File sound()
{
    auto f = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("cable.wav"); f.deleteFile(); Audio b (2, 44100); juce::Random r (5);
    for (int i = 0; i < 44100; ++i) { const double t = i / 44100.0; const float v = (float) (0.5 * std::exp (-t * 5.0) * std::cos (juce::MathConstants<double>::twoPi * 261.63 * t) + 0.3 * std::exp (-t * 90.0) * (r.nextFloat() - 0.5f)); b.setSample (0, i, v); b.setSample (1, i, v); }
    juce::WavAudioFormat w; std::unique_ptr<juce::OutputStream> os = f.createOutputStream(); if (auto wr = w.createWriterFor (os, juce::AudioFormatWriterOptions {}.withSampleRate (44100).withNumChannels (2).withBitsPerSample (24))) wr->writeFromAudioSampleBuffer (b, 0, 44100);
    return f;
}

struct Head : juce::AudioPlayHead { std::atomic<double> ppq { 0.0 }; std::atomic<juce::int64> n { 0 }; juce::Optional<PositionInfo> getPosition() const override { PositionInfo p; p.setBpm (120.0); p.setPpqPosition (ppq.load()); p.setTimeInSamples (n.load()); p.setTimeSignature (TimeSignature { 4, 4 }); p.setIsPlaying (true); return p; } };

struct Player
{
    std::unique_ptr<ReanimaProcessor> proc = std::make_unique<ReanimaProcessor>(); Head head; Audio buf;
    void set (int id, float v) { auto* q = proc->apvts.getParameter (P::defs()[(size_t) id].id); q->setValueNotifyingHost (q->convertTo0to1 (v)); }
    void settle() { const auto t0 = juce::Time::getMillisecondCounter(); do { proc->serviceMessageThread(); juce::Thread::sleep (3); } while (proc->isLoading() && juce::Time::getMillisecondCounter() - t0 < 120000u); for (int i = 0; i < 20; ++i) { proc->serviceMessageThread(); juce::Thread::sleep (3); } }
    Player() { proc->setPlayHead (&head); proc->setRateAndBufferSizeDetails (rate, block); proc->prepareToPlay (rate, block); buf.setSize (std::max (4, proc->getTotalNumInputChannels()), 8192); proc->loadSampleNow (sound()); settle(); }
    void block_ (juce::MidiBuffer& m, float* out, int n) { Audio b (buf.getArrayOfWritePointers(), buf.getNumChannels(), n); b.clear(); proc->processBlock (b, m); for (int i = 0; i < n; ++i) out[i] = 0.4f * b.getSample (0, i); head.n += n; head.ppq = head.ppq.load() + n / rate * 2.0; }
};

struct Loop { int out = -1, in = -1; };
Loop findCable (Card& card, Rig& r)
{
    const auto b = burst(); Loop best; double top = 0.0;
    for (int o = 0; o < card.outs; ++o)
    {
        r.outCh = o; r.play = [&b] (juce::int64 p, float* out, int n) { for (int i = 0; i < n; ++i) { const auto k = p + i - 480; if (k >= 0 && k < (juce::int64) b.size()) out[i] = b[(size_t) k]; } };
        r.room (card.ins, 0.5); run (r, 0.4);
        for (int c = 0; c < card.ins; ++c) { const auto m = match (r.sent, r.back[(size_t) c], 480, burstSize, 0, (int) (0.25 * rate)); if (m.alike > 0.8 && std::abs (m.gain) > 0.003 && std::abs (m.gain) > top) { top = std::abs (m.gain); best = { o, c }; } }
    }
    if (best.out < 0) say ("FALLO|no veo el cable: ninguna salida vuelve por ninguna entrada (mira la ganancia de la entrada)");
    else { r.outCh = best.out; say ("CABLE|de la salida " + juce::String (best.out + 1) + " a la entrada " + juce::String (best.in + 1) + "|vuelve a " + juce::String (20.0 * std::log10 (top), 1) + " dB"); }
    return best;
}

int measure (Card& card)
{
    Rig r; r.play = [] (juce::int64, float*, int) {}; r.room (card.ins, 0.5); card.start (r); juce::Thread::sleep (300);
    const auto cable = findCable (card, r); if (cable.out < 0) return 2;
    // the round trip: 40 bursts at places of the block that do not repeat
    const auto b = burst(); const auto when = [] (int k) { return (juce::int64) (0.05 * rate) + k * (juce::int64) (0.2 * rate) + (k * 37) % block; };
    r.play = [&] (juce::int64 p, float* out, int n) { for (int i = 0; i < n; ++i) { const int k = juce::jlimit (0, 39, (int) ((p + i - (juce::int64) (0.05 * rate)) / (juce::int64) (0.2 * rate))); const auto q = p + i - when (k); if (q >= 0 && q < burstSize) out[i] = b[(size_t) q]; } };
    r.room (card.ins, 9.0); run (r, 8.4);
    std::vector<double> d; double alike = 1.0; for (int k = 0; k < 40; ++k) { const auto m = match (r.sent, r.back[(size_t) cable.in], when (k), burstSize, 0, (int) (0.18 * rate)); d.push_back (m.delay); alike = std::min (alike, m.alike); }
    std::sort (d.begin(), d.end()); const double trip = d[20];
    say ("IDA_Y_VUELTA|" + juce::String (trip, 2) + " muestras|" + ms (trip) + "|de " + juce::String (d.front(), 2) + " a " + juce::String (d.back(), 2) + "|parecido minimo " + juce::String (alike, 4) + "|40 golpes");
    if (card.dev != nullptr) { const int said = card.dev->getInputLatencyInSamples() + card.dev->getOutputLatencyInSamples(); say ("REPARTO|dos bloques " + ms (2.0 * block) + "|el resto (conversores y driver) " + ms (trip - 2.0 * block) + "|la tarjeta declara " + ms (said) + ", diferencia " + juce::String (trip - said, 1) + " muestras"); }
    // each engine: from the note reaching the program to its sound leaving it, and coming back by the cable
    Player pl; bool good = d.back() - d.front() < 1.0;
    for (int e = 0; e < 6; ++e)
    {
        r.play = [] (juce::int64, float*, int) {}; pl.set (P::Engine, (float) e); pl.settle(); juce::Thread::sleep (100);
        const auto note = [] (int k) { return (juce::int64) (0.1 * rate) + k * (juce::int64) (0.6 * rate) + (k * 29) % block; };
        r.play = [&] (juce::int64 p, float* out, int n) { juce::MidiBuffer m; for (int k = 0; k < 10; ++k) { const auto a = note (k) - p, z = a + (juce::int64) (0.12 * rate); if (a >= 0 && a < n) m.addEvent (Midi::noteOn (1, 60, (juce::uint8) 110), (int) a); if (z >= 0 && z < n) m.addEvent (Midi::noteOff (1, 60), (int) z); } pl.block_ (m, out, n); };
        r.room (card.ins, 7.0); run (r, 6.4); std::vector<double> own, all;
        for (int k = 0; k < 10; ++k)
        {
            const auto a = note (k); const int span = (int) (0.12 * rate); float top = 0.0f; for (int i = 0; i < span; ++i) top = std::max (top, std::abs (r.sent[(size_t) (a + i)]));
            int first = 0; while (first < span && std::abs (r.sent[(size_t) (a + first)]) < 0.1f * top) ++first;
            const auto m = match (r.sent, r.back[(size_t) cable.in], a + first, 2048, std::max (0, (int) trip - 200), (int) trip + 200); own.push_back (first); all.push_back (first + m.delay); good = good && m.alike > 0.95 && top > 0.001f;
        }
        std::sort (own.begin(), own.end()); std::sort (all.begin(), all.end());
        say ("MOTOR|" + juce::String::charToString ((juce::juce_wchar) ('A' + e)) + "|Reanima tarda " + juce::String (own[5], 0) + " muestras, " + ms (own[5]) + " (de " + juce::String (own.front(), 0) + " a " + juce::String (own.back(), 0) + ")|declara " + juce::String (pl.proc->getLatencySamples()) + "|de la nota al sonido de vuelta " + ms (all[5]) + "|tarde " + juce::String (r.late.load()));
    }
    card.stop(); say (juce::String (good ? "[PASS]" : "[FAIL]") + " cable: medido  xruns " + juce::String (card.xruns())); return good ? 0 : 1;
}

int playOn (Card& card, double seconds)
{
    Rig r; r.play = [] (juce::int64, float*, int) {}; r.room (card.ins, 0.5); card.start (r); juce::Thread::sleep (300);
    const auto cable = findCable (card, r); if (cable.out < 0) return 2;
    Player pl; juce::Random rnd (9); std::vector<int> down; juce::int64 next = 0; int engine = 0; std::atomic<bool> hush { false };
    pl.set (P::MstLimiter, (float) P::LimiterDirect);
    const auto b = burst();
    r.play = [&] (juce::int64 p, float* out, int n)
    {
        static juce::Random hiss (21);
        if (p < (juce::int64) (3.0 * rate)) { for (int i = 0; i < n; ++i) out[i] = 0.06f * (hiss.nextFloat() - 0.5f); next = (juce::int64) (3.0 * rate); return; }       // three seconds of noise, to learn the loop
        juce::MidiBuffer m; if (p >= next) { for (int k : down) m.addEvent (Midi::noteOff (1, k), 0); down.clear(); if (! hush.load()) for (int k = 0; k < 3 + rnd.nextInt (6); ++k) { const int q = 40 + rnd.nextInt (44); m.addEvent (Midi::noteOn (1, q, (juce::uint8) (50 + rnd.nextInt (70))), rnd.nextInt (n)); down.push_back (q); } next = p + (juce::int64) (rate * (0.12 + 0.6 * rnd.nextDouble())); }
        pl.block_ (m, out, n); for (int i = 0; i < n; ++i) out[i] += 0.004f * (hiss.nextFloat() - 0.5f);        // a thread of noise: a cut shows in the silences too
    };
    r.room (card.ins, 40.0); const juce::int64 ring = (juce::int64) r.sent.size(); r.on = true; const double wall = juce::Time::getMillisecondCounterHiRes();
    // half a second at a time, two seconds behind: what came back against what the loop should have given, in pieces of 64 samples
    juce::int64 done = (juce::int64) rate; int cuts = 0, shifts = 0, minutes = 0, halves = 0; int d = -1; double worstLeft = -200.0; const int piece = 64, half = (int) (0.5 * rate) / piece * piece;
    std::vector<float> x ((size_t) half + 16384), y ((size_t) half + 16384); std::vector<double> h; const int early = 24;
    while (done < (juce::int64) (seconds * rate))
    {
        pl.proc->serviceMessageThread(); juce::Thread::sleep (10);
        if (const int want = (int) (done / rate / std::max (20.0, seconds / 12.0)) % 6; want != engine) { engine = want; pl.set (P::Engine, (float) engine); }
        if (r.at.load() - done < 2 * (juce::int64) rate) continue;
        for (size_t i = 0; i < x.size(); ++i) { const size_t k = (size_t) ((done + (juce::int64) i) % ring); x[i] = r.sent[k]; y[i] = r.back[(size_t) cable.in][k]; }
        if (d < 0) { const double trip = match (x, y, 0, 8192, 0, 12000).delay; d = std::max (0, (int) trip - early); h = learn (x, y, d, 24000); say ("LAZO|" + juce::String (trip, 1) + " muestras, " + ms (trip)); }
        // pieces 64 samples long; the first, whose start lies in the half second before, waits for its own
        double worstHere = -200.0; int bad = 0;
        for (int s = 1; s < half / piece + 1; ++s)
        {
            double left = 0.0, level = 0.0; for (int i = s * piece; i < (s + 1) * piece; ++i) { double w = 0.0; for (int k = 0; k < taps; ++k) w += h[(size_t) k] * x[(size_t) (i - k)]; const double e = y[(size_t) (i + d)] - w; left += e * e; level += w * w; }
            const double q = 10.0 * std::log10 ((left + 1.0e-14) / (level + 1.0e-14)); worstHere = std::max (worstHere, q); if (q > -10.0) ++bad;
        }
        if (bad > 0)
        {
            const auto again = match (x, y, half / 2, 8192, std::max (0, d + early - 6000), d + early + 4000); const int now = (int) again.delay - early; const bool moved = again.alike > 0.9 && std::abs (now - d) > 1; ++cuts; if (moved) { ++shifts; d = std::max (0, now); }
            say ("CORTE|" + juce::String (done / rate, 1) + " s|" + juce::String (bad) + " trozos de " + juce::String (half / piece) + "|resto " + juce::String (worstHere, 1) + " dB|" + (moved ? "el lazo pasa a " + juce::String (d + early) : juce::String ("el lazo sigue igual")));
        }
        else worstLeft = std::max (worstLeft, worstHere);
        done += half; ++halves; if (done / (60 * (juce::int64) rate) > minutes) { ++minutes; say ("MINUTO|" + juce::String (minutes) + "|motor " + juce::String::charToString ((juce::juce_wchar) ('A' + engine)) + "|cortes " + juce::String (cuts) + "|tarde " + juce::String (r.late.load()) + "|huecos " + juce::String (r.gaps.load()) + "|xruns " + juce::String (card.xruns()) + "|bloque mas lento " + juce::String (r.worst.load(), 2) + " ms|resto " + juce::String (worstLeft, 1) + " dB"); }
    }
    r.on = false; card.stop(); const double real = (juce::Time::getMillisecondCounterHiRes() - wall) / 1000.0;
    say (juce::String (cuts == 0 && worstLeft < -20.0 ? "[PASS]" : "[FAIL]") + " cable: tocando " + juce::String (done / rate, 0) + " s (" + juce::String (real, 0) + " de reloj) a " + juce::String (rate, 0) + " Hz y " + juce::String (block) + "  cortes " + juce::String (cuts) + ", cambios del lazo " + juce::String (shifts) + ", bloques tarde " + juce::String (r.late.load()) + ", xruns " + juce::String (card.xruns()) + ", resto sin cortes " + juce::String (worstLeft, 1) + " dB, " + juce::String (halves) + " medias comparadas");
    return cuts == 0 && worstLeft < -20.0 ? 0 : 1;
}
}

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui; const auto arg = [&] (int i, const char* other) { return juce::String::fromUTF8 (argc > i ? argv[i] : other); }; const auto mode = arg (1, "lista");
    if (mode == "lista")
    {
       #if JUCE_WINDOWS
        std::unique_ptr<juce::AudioIODeviceType> t (juce::AudioIODeviceType::createAudioIODeviceType_ASIO()); if (t != nullptr) { t->scanForDevices(); for (const auto& n : t->getDeviceNames (false)) say ("ASIO|" + n); }
       #endif
        return 0;
    }
    rate = arg (2, "48000").getDoubleValue(); block = arg (3, "64").getIntValue(); const bool plays = mode == "toca"; const double seconds = plays ? arg (4, "60").getDoubleValue() : 0.0;
    Card card; card.losses = plays && arg (6, "") != "limpio"; if (! card.open (arg (plays ? 5 : 4, "Audient"))) return 2;
    return plays ? playOn (card, seconds) : measure (card);
}
