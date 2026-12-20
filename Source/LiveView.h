#pragma once

#include "SynthEngine.h"
#include "KeyDetect.h"
#include "StepSeq.h"
#include "Look.h"
#include <cmath>

// The live drawings (29-11-2026): like the outer rings of the knobs, they show what the DSP does now, not an animation.
// Once per screen frame (about 60 a second) the editor reads the engine's telemetry (LiveTelemetry, written once per
// audio block, without locks) and hands this frame to the drawings that are on screen.
//
// Between two audio blocks the LFO phases go on at their real rate, so the movement does not depend on the size of
// the block: what is shown follows the phase the audio thread wrote, carried forward by the time since then, and
// corrects itself gently towards it (a jump, when a note starts again, is taken at once). When no block has come for
// 200 ms (transport stopped, plug-in bypassed) nothing moves.
struct LiveFrame
{
    LiveTelemetry::Frame t;
    bool running = false;           // the audio thread wrote in the last 200 ms
    bool sounding = false;          // and a note sounds: its values
    double age = 0.0;               // seconds since it wrote (0 when not running)
    std::array<double, P::numLfos> lfoCycles {};    // each LFO's phase shown, in cycles without wrapping
    std::array<float, P::numLfos> lfoRate {};       // cycles per second
    std::array<bool, P::numLfos> lfoJumped {};      // started again in this frame: a trail starts over
    float noteSeconds = 0.0f, releaseSeconds = 0.0f;
};

class LiveClock
{
public:
    explicit LiveClock (const SynthEngine& e) : engine (e) {}

    // The frame for this moment (Time::getMillisecondCounterHiRes()).
    const LiveFrame& next (double nowMs)
    {
        LiveTelemetry::Frame read;
        if (engine.live.read (read))
            last = read;
        auto& f = frame;
        f.t = last;
        const double ageMs = nowMs - last.stampMs;
        f.running = last.stampMs > 0.0 && ageMs >= -50.0 && ageMs < 200.0;
        f.age = f.running ? std::max (0.0, ageMs) * 0.001 : 0.0;
        f.sounding = f.running && last.voice != 0;
        const double dt = previousMs > 0.0 ? std::clamp ((nowMs - previousMs) * 0.001, 0.0, 0.1) : 0.0;
        previousMs = nowMs;

        // A new note (or the last one gone): the phases start again from where the audio thread says.
        const bool restart = ! started || (last.voice != 0) != wasVoice || (last.voice != 0 && last.noteOrder != lastOrder);
        wasVoice = last.voice != 0;
        lastOrder = last.noteOrder;
        for (int l = 0; l < P::numLfos; ++l)
        {
            const float rate = f.running ? last.lfoRate[(size_t) l] : 0.0f;
            const double target = (double) last.lfoPhase[(size_t) l] + rate * f.age;
            auto& shown = f.lfoCycles[(size_t) l];
            shown += rate * dt;
            double error = target - (shown - std::floor (shown));
            error -= std::round (error);
            const bool jump = restart || std::abs (error) > 0.25;
            if (restart)
                shown = target - std::floor (target);      // a new note: from the first of the two cycles drawn
            else
                shown += jump ? error : error * 0.35;
            f.lfoJumped[(size_t) l] = jump;
            f.lfoRate[(size_t) l] = rate;
        }
        started = true;
        f.noteSeconds = last.noteSeconds + (f.sounding && last.released == 0 ? (float) f.age : 0.0f);
        f.releaseSeconds = last.releaseSeconds + (f.sounding && last.released != 0 ? (float) f.age : 0.0f);
        return f;
    }

    const LiveFrame& current() const noexcept { return frame; }

private:
    const SynthEngine& engine;
    LiveTelemetry::Frame last;
    LiveFrame frame;
    double previousMs = 0.0;
    bool started = false, wasVoice = false;
    std::uint32_t lastOrder = 0;
};

// A drawing that moves with the frames (only called while it is on screen).
class LiveView
{
public:
    virtual ~LiveView() = default;
    virtual void live (const LiveFrame& f) = 0;
};

// A trail fading towards its oldest end, stroked as a few paths (one per shade) instead of a line per segment.
struct FadingStroke
{
    static constexpr int shades = 6;
    std::array<juce::Path, shades> paths;

    void clear() { for (auto& p : paths) p.clear(); }
    // age01: 0 the oldest, 1 the newest
    void add (juce::Point<float> a, juce::Point<float> b, float age01)
    {
        auto& p = paths[(size_t) juce::jlimit (0, shades - 1, (int) (age01 * shades))];
        p.startNewSubPath (a);
        p.lineTo (b);
    }
    void draw (juce::Graphics& g, juce::Colour colour, float alpha)
    {
        for (int i = 0; i < shades; ++i)
            if (! paths[(size_t) i].isEmpty())
            {
                const float a = (float) (i + 1) / (float) shades;
                g.setColour (colour.withAlpha (alpha * a));
                g.strokePath (paths[(size_t) i], juce::PathStrokeType (1.0f + 2.5f * a, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            }
    }
};

// A short trail of the last points drawn, without allocating.
struct LiveTrail
{
    static constexpr int size = 18;
    std::array<juce::Point<float>, size> points {};
    int count = 0, head = 0;

    void clear() noexcept { count = 0; head = 0; }
    void add (juce::Point<float> p) noexcept
    {
        points[(size_t) head] = p;
        head = (head + 1) % size;
        count = std::min (count + 1, size);
    }
    // i = 0 the oldest
    juce::Point<float> at (int i) const noexcept { return points[(size_t) ((head - count + i + size) % size)]; }

    // Segments fading towards the oldest; a jump wider than `gap` (a wrap) is not joined.
    void draw (juce::Graphics& g, juce::Colour colour, float alpha, float gap) const
    {
        FadingStroke stroke;
        for (int i = 1; i < count; ++i)
        {
            const auto a = at (i - 1), b = at (i);
            if (std::abs (b.x - a.x) <= gap)
                stroke.add (a, b, (float) (i - 1) / (float) std::max (1, count - 1));
        }
        stroke.draw (g, colour, alpha);
    }
};

// The dot of a live drawing: a halo and a bright centre.
inline void drawLiveDot (juce::Graphics& g, juce::Point<float> at, juce::Colour colour, bool dim)
{
    g.setColour (colour.withAlpha (dim ? 0.10f : 0.25f));
    g.fillEllipse (juce::Rectangle<float> (15.0f, 15.0f).withCentre (at));
    g.setColour (dim ? colour.withAlpha (0.45f) : colour.brighter (0.35f));
    g.fillEllipse (juce::Rectangle<float> (8.0f, 8.0f).withCentre (at));
    if (! dim)
    {
        g.setColour (juce::Colours::white.withAlpha (0.8f));
        g.fillEllipse (juce::Rectangle<float> (3.0f, 3.0f).withCentre (at));
    }
}

// The still part of a live drawing (its frame and its curve), kept as an image at the screen's own pixels: a frame
// of the live drawing only puts the image back and draws the dot and its trail over it.
struct StillLayer
{
    juce::Image image;
    float scale = 0.0f;
    bool stale = true;
    int themeGeneration = -1;       // the palette it was drawn in (day or night mode)
    int renders = 0, blits = 0;     // how often the still part was drawn again, and put back (for the tests)

    void invalidate() noexcept { stale = true; }

    template <typename Draw>
    void paint (juce::Graphics& g, juce::Rectangle<int> bounds, Draw&& draw)
    {
        const float s = std::max (0.25f, g.getInternalContext().getPhysicalPixelScaleFactor());
        const int w = std::max (1, juce::roundToInt ((float) bounds.getWidth() * s)), h = std::max (1, juce::roundToInt ((float) bounds.getHeight() * s));
        if (stale || themeGeneration != Theme::generation() || image.isNull() || scale != s || image.getWidth() != w || image.getHeight() != h)
        {
            image = juce::Image (juce::Image::ARGB, w, h, true);
            juce::Graphics ig (image);
            ig.addTransform (juce::AffineTransform::scale ((float) w / (float) bounds.getWidth(), (float) h / (float) bounds.getHeight()));
            draw (ig);
            scale = s;
            stale = false;
            themeGeneration = Theme::generation();
            ++renders;
        }
        if (w == bounds.getWidth() && h == bounds.getHeight())
            g.drawImageAt (image, bounds.getX(), bounds.getY());
        else
            g.drawImageTransformed (image, juce::AffineTransform::scale ((float) bounds.getWidth() / (float) w, (float) bounds.getHeight() / (float) h)
                                               .translated ((float) bounds.getX(), (float) bounds.getY()));
        ++blits;
    }
};


// One dot per note sounding on the drawing of an envelope (01-12-2026), each in its own colour for the whole of its
// life and named (Do3, Mi3...); a released note dims as it fades. Notes that sit together (a chord held) share one
// label. The newest note keeps the bright centre and the trail.
struct NoteDots
{
    static constexpr int maxNotes = LiveTelemetry::Frame::maxNotes;
    struct Dot
    {
        juce::Point<float> at;
        int key = 60;
        std::uint32_t order = 0;
        bool released = false;
        float alpha = 1.0f;
        float sounding = 60.0f;     // the note it sounds (MIDI, fractional), and whether the sample has a note at all
        bool sure = false;
    };
    std::array<Dot, maxNotes> dots {};     // the newest first
    int count = 0;

    // What the labels say (13-12-2026, the waveform of SAMPLE; the envelopes' drawings keep the keys): the key played
    // (MIDI), the note that sounds (Sonido: the sample's own moved by the key, Snap a C, Transponer and Fino), or its
    // degree in the key in use (Grado: 1 to 7 in the scale; a note outside it, the degree under it sharpened, or the one
    // over it flattened when there is none a semitone under). A sample with no note found: the key (moved by
    // Transponer) with "?".
    enum Show { ShowMidi, ShowSound, ShowDegree, numShows };
    int show = ShowMidi;
    int keyRoot = 0, keyScale = 0;

    static juce::String degreeOf (int midi, int root, int scale)
    {
        const auto& sc = StepSeq::scaleOf (scale);
        const int count = juce::jlimit (1, 12, sc.count);
        const int i = (((midi - root) % 12) + 12) % 12;
        int lower = 0;
        for (int j = 0; j < count; ++j)
        {
            if (sc.steps[j] == i)
                return juce::String (j + 1);
            if (sc.steps[j] < i)
                lower = j;
        }
        if (sc.steps[lower] == i - 1)
            return "#" + juce::String (lower + 1);
        if (lower + 1 < count && sc.steps[lower + 1] == i + 1)
            return "b" + juce::String (lower + 2);
        return "#" + juce::String (lower + 1);
    }
    juce::String labelOf (const Dot& d) const
    {
        if (show == ShowMidi)
            return nameOf (d.key);
        const int note = juce::roundToInt (d.sounding);
        return show == ShowSound ? nameOf (note) : degreeOf (note, keyRoot, keyScale);
    }

    static juce::Colour colourFor (std::uint32_t order) noexcept
    {
        // none orange: the curves they run on are (white first, as the single dot was since 29-11-2026)
        const juce::Colour colours[] = { Theme::isDayMode() ? Theme::text : juce::Colour (0xfff4f7fb), Theme::accent, Theme::good, juce::Colour (0xffd38bff),
                                                Theme::warning, juce::Colour (0xffff6f91), juce::Colour (0xff6fe3d2), juce::Colour (0xffb0b8ff) };
        return colours[order % std::size (colours)];
    }
    static juce::String nameOf (int key)
    {
        return P::u8 (KeyDetect::noteName (((key % 12) + 12) % 12)) + juce::String (key / 12 - 2);
    }

    // the notes / degrees / MIDI over the dots (14-12-2026: the user asked for them bigger twice; were 10, then 12.5 and 15; 20 asked)
    static constexpr float labelFont = 20.0f;

    // Where the labels go: above their dot (below it when there is no room), one per group of dots that touch.
    template <typename Visit>
    void forEachLabel (juce::Rectangle<float> area, Visit&& visit) const
    {
        std::array<bool, maxNotes> done {};
        const auto font = Theme::font (labelFont);
        for (int i = 0; i < count; ++i)
        {
            if (done[(size_t) i])
                continue;
            juce::String text;
            auto top = dots[(size_t) i].at;
            float alpha = 0.0f;
            bool unsure = false;
            for (int j = i; j < count; ++j)
                if (! done[(size_t) j] && dots[(size_t) j].at.getDistanceFrom (dots[(size_t) i].at) < 9.0f)
                {
                    done[(size_t) j] = true;
                    text << (text.isEmpty() ? "" : " ") << labelOf (dots[(size_t) j]);
                    unsure = unsure || (show != ShowMidi && ! dots[(size_t) j].sure);
                    top.y = std::min (top.y, dots[(size_t) j].at.y);
                    alpha = std::max (alpha, dots[(size_t) j].alpha);
                }
            if (unsure)
                text << " ?";       // the sample has no note found: what sounds is not known
            const float w = juce::GlyphArrangement::getStringWidth (font, text) + 6.0f;
            auto box = juce::Rectangle<float> (w, labelFont + 3.0f).withCentre ({ top.x, top.y - 21.0f });
            if (box.getY() < area.getY() - 6.0f)
                box.setCentre (top.x, dots[(size_t) i].at.y + 21.0f);
            box.setX (juce::jlimit (area.getX() - 6.0f, std::max (area.getX() - 6.0f, area.getRight() + 6.0f - w), box.getX()));
            visit (box, text, colourFor (dots[(size_t) i].order), alpha);
        }
    }

    // The part of the component they cover (dots and labels), to repaint only that.
    juce::Rectangle<float> covered (juce::Rectangle<float> area) const
    {
        juce::Rectangle<float> r;
        for (int i = 0; i < count; ++i)
            r = r.isEmpty() ? juce::Rectangle<float> (dots[(size_t) i].at, dots[(size_t) i].at) : r.getUnion (juce::Rectangle<float> (dots[(size_t) i].at, dots[(size_t) i].at));
        forEachLabel (area, [&r] (juce::Rectangle<float> box, const juce::String&, juce::Colour, float) { r = r.getUnion (box); });
        return r.expanded (10.0f);
    }

    void draw (juce::Graphics& g, juce::Rectangle<float> area) const
    {
        for (int i = count - 1; i >= 0; --i)        // the newest on top
        {
            const auto& d = dots[(size_t) i];
            const auto c = colourFor (d.order);
            if (i == 0)
                drawLiveDot (g, d.at, c, false);
            else
            {
                g.setColour (c.withAlpha (0.22f * d.alpha));
                g.fillEllipse (juce::Rectangle<float> (13.0f, 13.0f).withCentre (d.at));
                g.setColour (c.withAlpha (0.95f * d.alpha));
                g.fillEllipse (juce::Rectangle<float> (7.0f, 7.0f).withCentre (d.at));
            }
        }
        g.setFont (Theme::font (labelFont));
        forEachLabel (area, [&g] (juce::Rectangle<float> box, const juce::String& text, juce::Colour c, float alpha)
        {
            g.setColour ((Theme::isDayMode() ? Theme::panelTop : juce::Colour (0xff10141a)).withAlpha ((Theme::isDayMode() ? 0.85f : 0.7f) * alpha));
            g.fillRoundedRectangle (box, 3.0f);
            g.setColour (c.withAlpha (std::max (0.5f, alpha)));
            g.drawText (text, box, juce::Justification::centred, false);
        });
    }
};
