#include "ChordGen.h"
#include "StepSeq.h"
#include <algorithm>
#include <cmath>
#include <limits>

namespace Chd
{
namespace
{
int rel12 (int x) noexcept { return ((x % 12) + 12) % 12; }

// A key out of the scale: the scale of the same tonic it is borrowed from (the parallel minor or major first, then
// the modes and minors pop and film music borrow from most). -1: none has it.
int borrowedScale (int rel, int keyScale) noexcept
{
    using namespace StepSeq;
    const bool majorish = inScale (4, 0, keyScale);
    static constexpr int fromMajor[] = { ScaleMinor, ScaleMixolydian, ScaleDorian, ScalePhrygian, ScaleLydian,
                                         ScaleHarmonicMinor, ScaleMelodicMinor, ScaleLocrian };
    static constexpr int fromMinor[] = { ScaleMajor, ScaleDorian, ScaleHarmonicMinor, ScaleMelodicMinor, ScalePhrygian,
                                         ScaleMixolydian, ScaleLydian, ScaleLocrian };
    for (const int sc : majorish ? fromMajor : fromMinor)
        if (inScale (rel, 0, sc))
            return sc;
    return -1;
}
}

Notes intervalsFor (int rootNote, const Settings& s, int keyRoot, int keyScale) noexcept
{
    Notes iv;
    iv.add (0);
    const int rel = rel12 (rootNote - keyRoot);
    int scale = keyScale;
    bool fromKey = s.mode == ModeKey && s.type == TypeAuto;
    if (fromKey && ! StepSeq::inScale (rel, 0, keyScale))
    {
        scale = borrowedScale (rel, keyScale);
        fromKey = scale >= 0;
    }
    if (fromKey)
    {
        // the chord's notes from the scale itself (a third, a fifth, ... over the root, those the scale has)
        const auto has = [rel, scale] (int x) { return StepSeq::inScale (rel + x, 0, scale); };
        const auto pick = [&has] (std::initializer_list<int> options, int otherwise)
        {
            for (const int x : options)
                if (has (x))
                    return x;
            return otherwise;
        };
        iv.add (pick ({ 4, 3, 5, 2 }, 4));
        iv.add (pick ({ 7, 6, 8 }, 7));
        if (s.ext6)    iv.add (pick ({ 9, 8 }, 9));
        if (s.extMaj7) iv.add (11);
        else if (s.ext7) iv.add (pick ({ 10, 11 }, 10));
        if (s.ext9)    iv.add (pick ({ 14, 13, 15 }, 14));
        if (s.ext11)   iv.add (pick ({ 17, 18 }, 17));
        if (s.ext13)   iv.add (pick ({ 21, 20 }, 21));
    }
    else
    {
        const int type = s.type == TypeAuto ? (int) TypeMajor : s.type;
        switch (type)
        {
            case TypeMinor: iv.add (3); iv.add (7); break;
            case TypeSus2:  iv.add (2); iv.add (7); break;
            case TypeSus4:  iv.add (5); iv.add (7); break;
            case TypeDim:   iv.add (3); iv.add (6); break;
            default:        iv.add (4); iv.add (7); break;
        }
        if (s.ext6)    iv.add (9);
        if (s.extMaj7) iv.add (11);
        else if (s.ext7) iv.add (type == TypeDim ? 9 : 10);
        if (s.ext9)    iv.add (14);
        if (s.ext11)   iv.add (17);
        if (s.ext13)   iv.add (21);
    }
    iv.sort();
    return iv;
}

namespace
{
// The voicing dial: each step up, the lowest note an octave up; each step down, the highest an octave down.
Notes cascade (Notes v, int steps) noexcept
{
    v.sort();
    for (int i = 0; i < steps && v.count > 0; ++i)
    {
        v.note[0] += 12;
        v.sort();
    }
    for (int i = 0; i < -steps && v.count > 0; ++i)
    {
        v.note[(size_t) v.count - 1] -= 12;
        v.sort();
    }
    return v;
}

bool fits (const Notes& v) noexcept
{
    return v.count > 0 && v.note[0] >= 0 && v.note[(size_t) v.count - 1] <= 127;
}

// How far the voices move from the chord before (each to its nearest), in semitones.
int movement (const Notes& v, const Notes& before) noexcept
{
    int total = 0;
    for (int i = 0; i < v.count; ++i)
    {
        int best = 128;
        for (int j = 0; j < before.count; ++j)
            best = std::min (best, std::abs (v.note[(size_t) i] - before.note[(size_t) j]));
        total += best;
    }
    return total;
}
}

void build (int keyNote, const Settings& s, int keyRoot, int keyScale, const Notes& previous, Notes& voices, int& bass,
            Notes* unshifted) noexcept
{
    const auto iv = intervalsFor (keyNote, s, keyRoot, keyScale);
    Notes base;
    for (int i = 0; i < iv.count; ++i)
        base.note[(size_t) base.count++] = keyNote + iv.note[(size_t) i];         // may be out of 0..127 before the voicing
    const int dial = juce::jlimit (-12, 12, s.voicing);
    auto chosen = cascade (base, dial);
    if (s.lead && previous.count > 0)
    {
        int bestScore = std::numeric_limits<int>::max();
        for (int j = dial - base.count; j <= dial + base.count; ++j)
        {
            const auto v = cascade (base, j);
            if (! fits (v))
                continue;
            const int score = movement (v, previous) + 3 * std::abs (j - dial);         // near the dial's register
            if (score < bestScore)
            {
                bestScore = score;
                chosen = v;
            }
        }
    }
    // never out of the keyboard: the whole chord an octave in
    const auto inside = [] (Notes& v)
    {
        while (v.count > 0 && v.note[0] < 0)
            for (int i = 0; i < v.count; ++i)
                v.note[(size_t) i] += 12;
        while (v.count > 0 && v.note[(size_t) v.count - 1] > 127)
            for (int i = 0; i < v.count; ++i)
                v.note[(size_t) i] -= 12;
    };
    const auto voicesOf = [] (const Notes& v)
    {
        Notes n;
        for (int i = 0; i < v.count; ++i)
            n.add (v.note[(size_t) i]);
        n.sort();
        return n;
    };
    inside (chosen);
    if (unshifted != nullptr)
        *unshifted = voicesOf (chosen);
    // Octava: the whole chord (its bass is found under it), as far as it stays on the keyboard
    for (int i = 0; i < chosen.count; ++i)
        chosen.note[(size_t) i] += 12 * s.octave;
    inside (chosen);
    voices = voicesOf (chosen);

    bass = -1;
    if (s.bass == BassOff || voices.count == 0)
        return;
    int pc = rel12 (keyNote);
    if (s.bass == BassFifth)
    {
        int fifth = 7;
        for (int i = 0; i < iv.count; ++i)
            if (iv.note[(size_t) i] >= 6 && iv.note[(size_t) i] <= 8)
                fifth = iv.note[(size_t) i];
        pc = rel12 (keyNote + fifth);
    }
    else if (s.bass == BassInversion)
        pc = rel12 (voices.note[0]);
    int n = voices.note[0] - 1;
    while (n >= 0 && rel12 (n) != pc)
        --n;
    n -= 12 * (juce::jlimit (1, 2, s.bassOctaves) - 1);
    bass = n >= 0 ? n : -1;
}

//==============================================================================
void Player::prepare (double sampleRate)
{
    rate = sampleRate > 0.0 ? sampleRate : 48000.0;
    reset();
}

void Player::reset() noexcept
{
    heldCount = 0;
    pendingCount = 0;
    for (auto& row : rawOn)
        row.fill (false);
    onVelocity.fill (-1);
    onChannel.fill (1);
    leadFrom = {};
    lastVoices = {};
    lastBass = -1;
    wasOn = false;
    publish();
}

Notes Player::sounding() const noexcept
{
    Notes n;
    for (int i = 0; i < 128; ++i)
        if (onVelocity[(size_t) i] >= 0)
            n.add (i);
    return n;
}

void Player::publish() noexcept
{
    std::uint64_t lo = 0, hi = 0;
    for (int i = 0; i < 128; ++i)
        if (onVelocity[(size_t) i] >= 0)
            (i < 64 ? lo : hi) |= std::uint64_t (1) << (i % 64);
    shown[0].store (lo, std::memory_order_relaxed);
    shown[1].store (hi, std::memory_order_relaxed);
}

void Player::endAll (int at, juce::MidiBuffer& out) noexcept
{
    for (int n = 0; n < 128; ++n)
    {
        if (onVelocity[(size_t) n] < 0)
            continue;
        bool waiting = false;
        for (int p = 0; p < pendingCount; ++p)
            waiting = waiting || pending[(size_t) p].note == n;
        if (! waiting)
            out.addEvent (juce::MidiMessage::noteOff (onChannel[(size_t) n], n), at);
        onVelocity[(size_t) n] = -1;
    }
    pendingCount = 0;
    lastBass = -1;          // lastVoices stays: the next chord moves smoothly from the last one heard
}

void Player::apply (const Notes& voices, int bass, int at, int velocity, int channel, const Settings& s, juce::MidiBuffer& out) noexcept
{
    Notes target = voices;
    if (bass >= 0)
        target.add (bass);
    // the notes that go: a note still waiting to start never starts
    for (int n = 0; n < 128; ++n)
    {
        if (onVelocity[(size_t) n] < 0 || target.has (n))
            continue;
        bool waiting = false;
        for (int p = 0; p < pendingCount; ++p)
            if (pending[(size_t) p].note == n)
            {
                pending[(size_t) p] = pending[(size_t) --pendingCount];
                waiting = true;
                break;
            }
        if (! waiting)
            out.addEvent (juce::MidiMessage::noteOff (onChannel[(size_t) n], n), at);
        onVelocity[(size_t) n] = -1;
    }
    // the notes that come: those the chord before did not have (the shared ones keep sounding)
    Notes fresh;
    for (int i = 0; i < target.count; ++i)
        if (onVelocity[(size_t) target.note[(size_t) i]] < 0)
            fresh.add (target.note[(size_t) i]);
    fresh.sort();
    const double strum = (double) s.strumMs * 0.001 * rate;
    const float h = juce::jlimit (0.0f, 1.0f, s.humanize);
    for (int i = 0; i < fresh.count; ++i)
    {
        const int n = fresh.note[(size_t) (s.strumDown ? fresh.count - 1 - i : i)];
        const double delay = strum * i + (h > 0.0f ? (double) rng.nextFloat() * h * 0.018 * rate : 0.0);
        const int v = juce::jlimit (1, 127, juce::roundToInt ((float) velocity * (1.0f + (rng.nextFloat() * 2.0f - 1.0f) * 0.2f * h)));
        onVelocity[(size_t) n] = (std::int8_t) v;
        onChannel[(size_t) n] = (std::int8_t) juce::jlimit (1, 16, channel);
        if (delay < 1.0 || pendingCount >= (int) pending.size())
            out.addEvent (juce::MidiMessage::noteOn (juce::jlimit (1, 16, channel), n, (juce::uint8) v), at);
        else
            pending[(size_t) pendingCount++] = { now + at + (juce::int64) delay, n, v, juce::jlimit (1, 16, channel) };
    }
}

void Player::chordFor (const Key& k, const Settings& s, int at, juce::MidiBuffer& out, bool newChord) noexcept
{
    if (newChord)
        leadFrom = lastVoices;
    Notes voices;
    int bass = -1;
    Notes unshifted;
    build (k.note, s, k.keyRoot, k.keyScale, leadFrom, voices, bass, &unshifted);
    apply (voices, bass, at, k.velocity, k.channel, s, out);
    lastVoices = unshifted;
    lastBass = bass;
}

void Player::flushPending (int numSamples, juce::MidiBuffer& out) noexcept
{
    for (int p = 0; p < pendingCount;)
    {
        const auto& e = pending[(size_t) p];
        if (e.at < now + numSamples)
        {
            out.addEvent (juce::MidiMessage::noteOn (e.channel, e.note, (juce::uint8) e.velocity), (int) std::max<juce::int64> (0, e.at - now));
            pending[(size_t) p] = pending[(size_t) --pendingCount];
        }
        else
            ++p;
    }
}

void Player::heldAsEvents (juce::MidiBuffer& into) const
{
    for (int i = 0; i < heldCount; ++i)
        into.addEvent (juce::MidiMessage::noteOn (held[(size_t) i].channel, held[(size_t) i].note, (juce::uint8) held[(size_t) i].velocity), 0);
}

void Player::process (const juce::MidiBuffer& in, juce::MidiBuffer& out, int numSamples, const Settings& given,
                      int keyRoot, int keyScale, const Changes* changes) noexcept
{
    out.clear();
    auto s = given;
    const auto press = [&] (int note, int velocity, int channel, bool raw)
    {
        for (int i = 0; i < heldCount; ++i)
            if (held[(size_t) i].note == note && held[(size_t) i].channel == channel)
            {
                std::move (held.begin() + i + 1, held.begin() + heldCount, held.begin() + i);
                --heldCount;
                break;
            }
        if (heldCount == (int) held.size())
        {
            std::move (held.begin() + 1, held.end(), held.begin());
            --heldCount;
        }
        // (Live's own scale as it is now: a chord held never moves when the scale changes, SEQ-10)
        held[(size_t) heldCount++] = { note, velocity, channel, keyRoot, StepSeq::pinned (keyScale), raw };
    };
    // the index of a key held, -1: not held. An end on a channel it was not pressed on ends it too.
    const auto find = [this] (int note, int channel)
    {
        int other = -1;
        for (int i = 0; i < heldCount; ++i)
            if (held[(size_t) i].note == note)
            {
                if (held[(size_t) i].channel == channel)
                    return i;
                other = i;
            }
        return other;
    };

    if (! s.on)
    {
        if (wasOn)
        {
            endAll (0, out);
            leadFrom = {};
            wasOn = false;
        }
        for (const auto meta : in)
        {
            const auto msg = meta.getMessage();
            const size_t row = (size_t) (juce::jlimit (1, 16, msg.getChannel()) - 1);
            if (msg.isNoteOn())
            {
                press (msg.getNoteNumber(), msg.getVelocity(), msg.getChannel(), true);
                rawOn[row][(size_t) msg.getNoteNumber()] = true;
            }
            else if (msg.isNoteOff())
            {
                const size_t n = (size_t) msg.getNoteNumber();
                if (const int i = find (msg.getNoteNumber(), msg.getChannel()); i >= 0)
                {
                    std::move (held.begin() + i + 1, held.begin() + heldCount, held.begin() + i);
                    --heldCount;
                }
                // a key pressed while on: its chord already ended, the key itself never sounded
                if (rawOn[row][n])
                    rawOn[row][n] = false;
                else
                {
                    bool elsewhere = false;     // it sounds from another channel: the end as it came (MPE or not, the engine knows)
                    for (const auto& r : rawOn)
                        elsewhere = elsewhere || r[n];
                    if (! elsewhere)
                        continue;
                }
            }
            else if (msg.isAllNotesOff() || msg.isAllSoundOff())
                heldCount = 0;
            out.addEvent (msg, meta.samplePosition);
        }
        now += numSamples;
        publish();
        return;
    }

    if (! wasOn)
    {
        // switched on with keys down: they sounded as they came; they end, and the last one's chord starts
        wasOn = true;
        for (int ch = 0; ch < 16; ++ch)
            for (int n = 0; n < 128; ++n)
                if (rawOn[(size_t) ch][(size_t) n])
                {
                    out.addEvent (juce::MidiMessage::noteOff (ch + 1, n), 0);
                    rawOn[(size_t) ch][(size_t) n] = false;
                }
        leadFrom = {};
        lastVoices = {};
        if (heldCount > 0)
            chordFor (held[(size_t) heldCount - 1], s, 0, out, true);
    }
    else if (heldCount > 0)
        chordFor (held[(size_t) heldCount - 1], s, 0, out, false);        // the controls moved: the chord follows them

    // The buttons' changes, each at its sample: after what ends there, before what starts there.
    int next = 0;
    const auto changeUpTo = [&] (int at, bool starts)
    {
        for (; changes != nullptr && next < changes->count; ++next)
        {
            const auto& one = changes->list[(size_t) next];
            if (one.at > at || (one.at == at && ! starts))
                break;
            s = one.set;
            flushPending (one.at, out);
            if (heldCount > 0)
                chordFor (held[(size_t) heldCount - 1], s, one.at, out, false);
        }
    };
    for (const auto meta : in)
    {
        const auto msg = meta.getMessage();
        const int at = meta.samplePosition;
        changeUpTo (at, msg.isNoteOn());
        flushPending (at, out);             // the strum's notes due before it have started, whatever the buffer
        if (msg.isNoteOn())
        {
            press (msg.getNoteNumber(), msg.getVelocity(), msg.getChannel(), false);
            chordFor (held[(size_t) heldCount - 1], s, at, out, true);
        }
        else if (msg.isNoteOff())
        {
            const int i = find (msg.getNoteNumber(), msg.getChannel());
            if (i < 0)
                continue;
            const bool wasLast = i == heldCount - 1;
            std::move (held.begin() + i + 1, held.begin() + heldCount, held.begin() + i);
            --heldCount;
            if (! wasLast)
                continue;
            if (heldCount > 0)
                chordFor (held[(size_t) heldCount - 1], s, at, out, true);
            else
            {
                endAll (at, out);
                leadFrom = {};
            }
        }
        else if (msg.isAllNotesOff() || msg.isAllSoundOff())
        {
            heldCount = 0;
            endAll (at, out);
            out.addEvent (msg, at);
        }
        else
            out.addEvent (msg, at);
    }
    changeUpTo (numSamples, true);
    flushPending (numSamples, out);
    now += numSamples;
    publish();
}
// ---------------------------------------------------------------------------------------------------------------
// The keyboard as in CoralFlower

int degreeNote (int key, int keyRoot, int keyScale) noexcept
{
    if (key < degreesFrom || key > 127)
        return -1;
    static constexpr int whiteIndex[12] = { 0, -1, 1, -1, 2, 3, -1, 4, -1, 5, -1, 6 };
    const int d = whiteIndex[(key - degreesFrom) % 12];
    if (d < 0)
        return -1;
    const auto& scale = StepSeq::scaleOf (keyScale);
    const int n = std::max (1, scale.count);
    // each Do is the tonic (a scale of fewer than seven notes carries its last white keys to the next octave)
    const int note = degreesFrom + 12 * ((key - degreesFrom) / 12) + ((keyRoot % 12) + 12) % 12 + scale.steps[d % n] + 12 * (d / n);
    return note <= 127 ? note : -1;
}

bool& extOf (Settings& s, int ext) noexcept
{
    switch (ext)
    {
        case 0:  return s.ext6;
        case 1:  return s.ext7;
        case 2:  return s.extMaj7;
        case 3:  return s.ext9;
        case 4:  return s.ext11;
        default: return s.ext13;
    }
}

bool extOf (const Settings& s, int ext) noexcept
{
    return extOf (const_cast<Settings&> (s), ext);
}

void Keyboard::reset() noexcept
{
    for (auto& row : mapped)
        row.fill (-1);
    heldAt.fill (0);
    pendType = -1;
    pendExtMask = pendExtOn = 0;
    pendLatch = -1;
    requestLatch.store (-1);
    requestType.store (-1);
    requestExtMask.store (0);
    requestExtOn.store (0);
    shown.store (0);
}

Settings Keyboard::effective (const Settings& s) const noexcept
{
    auto e = s;
    if (pendType >= 0)
        e.type = pendType;
    for (int x = 0; x < numExtButtons; ++x)
        if ((pendExtMask >> x) & 1)
            extOf (e, x) = ((pendExtOn >> x) & 1) != 0;
    // Hold: the last type held rules; the extensions held are on
    unsigned last = 0;
    for (int t = 0; t < numTypeButtons; ++t)
        if (heldAt[(size_t) t] > last)
        {
            last = heldAt[(size_t) t];
            e.type = TypeMajor + t;
        }
    for (int x = 0; x < numExtButtons; ++x)
        if (heldAt[(size_t) (numTypeButtons + x)] > 0)
            extOf (e, x) = true;
    return e;
}

void Keyboard::press (int button, const Settings& s, bool latch) noexcept
{
    if (! latch)
    {
        heldAt[(size_t) button] = ++clock;
        return;
    }
    const auto now = effective (s);
    if (button < numTypeButtons)
        pendType = now.type == TypeMajor + button ? (int) TypeAuto : TypeMajor + button;   // again: back to Auto
    else
    {
        const int x = button - numTypeButtons;
        pendExtMask |= 1 << x;
        pendExtOn = extOf (now, x) ? pendExtOn & ~(1 << x) : pendExtOn | (1 << x);
    }
    ask();
}

void Keyboard::ask() noexcept
{
    requestType.store (pendType, std::memory_order_relaxed);
    requestExtMask.store (pendExtMask, std::memory_order_relaxed);
    requestExtOn.store (pendExtOn, std::memory_order_relaxed);
    requestLatch.store (pendLatch, std::memory_order_relaxed);
    requestSeq.store (++pendSeq, std::memory_order_release);
    ackedBlocks = 0;
}

void Keyboard::publish (const Settings& s) noexcept
{
    const auto e = effective (s);
    int bits = 0;
    if (e.type >= TypeMajor && e.type <= TypeDim)
        bits |= 1 << (e.type - TypeMajor);
    for (int x = 0; x < numExtButtons; ++x)
        if (extOf (e, x))
            bits |= 1 << (numTypeButtons + x);
    shown.store (bits, std::memory_order_relaxed);
}

void Keyboard::process (const juce::MidiBuffer& in, juce::MidiBuffer& out, const Settings& s, bool latchAsked, int keyRoot, int keyScale) noexcept
{
    out.clear();
    bool latchParam = latchAsked;
    if (pendLatch >= 0)
        latchParam = pendLatch == 1;    // Si2 switched it: acts now, before the parameter says so
    // Latch: once the message thread has written what was asked (the parameters say so), it acts from them
    if ((pendType >= 0 || pendExtMask != 0 || pendLatch >= 0) && ackSeq.load (std::memory_order_acquire) == pendSeq)
    {
        bool match = (pendType < 0 || s.type == pendType) && (pendLatch < 0 || latchAsked == (pendLatch == 1));
        for (int x = 0; x < numExtButtons; ++x)
            if ((pendExtMask >> x) & 1)
                match = match && extOf (s, x) == (((pendExtOn >> x) & 1) != 0);
        if (match || ++ackedBlocks > 2)
        {
            pendType = -1;
            pendExtMask = pendExtOn = 0;
            pendLatch = -1;
            requestLatch.store (-1, std::memory_order_relaxed);
            requestType.store (-1, std::memory_order_relaxed);
            requestExtMask.store (0, std::memory_order_relaxed);
            requestExtOn.store (0, std::memory_order_relaxed);
        }
    }
    start = effective (s);
    changes.count = 0;
    constexpr std::int16_t button = -2, ended = -3;
    for (const auto meta : in)
    {
        const auto msg = meta.getMessage();
        const int at = meta.samplePosition;
        auto& own = mapped[(size_t) (juce::jlimit (1, 16, msg.getChannel()) - 1)];
        // another key down on this channel gives the same note (a scale of five or six notes): it goes on until both are let
        // go (SEQ-14, 27-12-2026)
        const auto shared = [&own] (int key, int note)
        {
            for (int k = 0; k < 128; ++k)
                if (k != key && own[(size_t) k] == note)
                    return true;
            return false;
        };
        if (msg.isNoteOn())
        {
            const int n = msg.getNoteNumber();
            if (own[(size_t) n] >= 0)                       // the same key again without its end: the note before ends
                out.addEvent (juce::MidiMessage::noteOff (msg.getChannel(), own[(size_t) n]), at);
            else if (own[(size_t) n] == button && n != latchKey)
            {
                heldAt[(size_t) (n - buttonFirst)] = 0;
                changes.add (at, effective (s));
            }
            own[(size_t) n] = -1;
            if (! s.on)
            {
                own[(size_t) n] = (std::int16_t) n;
                out.addEvent (msg, at);
                continue;
            }
            if (n == latchKey)                              // Si2: Hold <-> Latch
            {
                own[(size_t) n] = button;
                pendLatch = latchParam ? 0 : 1;
                latchParam = ! latchParam;
                ask();
                continue;
            }
            if (n >= buttonFirst && n < buttonFirst + numButtons)
            {
                own[(size_t) n] = button;
                press (n - buttonFirst, s, latchParam);
                changes.add (at, effective (s));
                continue;
            }
            const int d = degreeNote (n, keyRoot, keyScale);
            if (d < 0)
                continue;                                   // a key that does not sound
            own[(size_t) n] = (std::int16_t) d;
            out.addEvent (juce::MidiMessage::noteOn (msg.getChannel(), d, msg.getVelocity()), at);
        }
        else if (msg.isNoteOff())
        {
            const int n = msg.getNoteNumber();
            const int m = own[(size_t) n];
            own[(size_t) n] = -1;
            if (m == button && n != latchKey)
            {
                // Hold (08-12-2026): letting go of a button ends the chords it shaped, as letting go of their keys
                // would; before, the chord still held went back to the type of the panel (Mayor, in a major key)
                const auto before = effective (s);
                heldAt[(size_t) (n - buttonFirst)] = 0;
                const auto after = effective (s);
                changes.add (at, after);
                bool changed = before.type != after.type;
                for (int x = 0; x < numExtButtons; ++x)
                    changed = changed || extOf (before, x) != extOf (after, x);
                if (changed)
                    for (int ch = 0; ch < 16; ++ch)
                        for (int k = degreesFrom; k < 128; ++k)
                            if (auto& to = mapped[(size_t) ch][(size_t) k]; to >= 0)
                            {
                                out.addEvent (juce::MidiMessage::noteOff (ch + 1, to), at);
                                to = ended;
                            }
            }
            else if (m >= 0)
            {
                if (! shared (n, m))
                    out.addEvent (juce::MidiMessage::noteOff (msg.getChannel(), m), at);
            }
            else if (m == -1)
            {
                // Not pressed on this channel: if it is down on another, the end goes on as it came (before 27-12-2026 there was
                // one entry per key, and with the same key down on two channels the second end was lost: a note that hung).
                for (auto& row : mapped)
                    if (const int to = row[(size_t) n]; to >= 0)
                    {
                        out.addEvent (juce::MidiMessage::noteOff (msg.getChannel(), to), at);
                        break;
                    }
            }
        }
        else if (msg.isAllNotesOff() || msg.isAllSoundOff())
        {
            for (auto& row : mapped)
                row.fill (-1);
            heldAt.fill (0);
            changes.add (at, effective (s));
            out.addEvent (msg, at);
        }
        else
            out.addEvent (msg, at);
    }
    publish (s);
}
}
