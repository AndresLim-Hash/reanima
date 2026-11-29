#pragma once

#include "SynthEngine.h"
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
    int renders = 0, blits = 0;     // how often the still part was drawn again, and put back (for the tests)

    void invalidate() noexcept { stale = true; }

    template <typename Draw>
    void paint (juce::Graphics& g, juce::Rectangle<int> bounds, Draw&& draw)
    {
        const float s = std::max (0.25f, g.getInternalContext().getPhysicalPixelScaleFactor());
        const int w = std::max (1, juce::roundToInt ((float) bounds.getWidth() * s)), h = std::max (1, juce::roundToInt ((float) bounds.getHeight() * s));
        if (stale || image.isNull() || scale != s || image.getWidth() != w || image.getHeight() != h)
        {
            image = juce::Image (juce::Image::ARGB, w, h, true);
            juce::Graphics ig (image);
            ig.addTransform (juce::AffineTransform::scale ((float) w / (float) bounds.getWidth(), (float) h / (float) bounds.getHeight()));
            draw (ig);
            scale = s;
            stale = false;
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

