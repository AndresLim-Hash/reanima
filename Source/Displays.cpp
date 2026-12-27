#include "Displays.h"

// The colour of the module (section) a display sits in: its curve in the same colour as its knobs.
static juce::Colour moduleColour (const juce::Component& c, juce::Colour fallback)
{
    if (auto* section = c.findParentComponentOfClass<Section>())
        return section->getAccent();
    return fallback;
}
#include "Mechanism.h"

namespace
{
void drawDisplay (juce::Graphics& g, juce::Rectangle<float> r)
{
    g.setColour (Theme::well);
    g.fillRoundedRectangle (r, 5.0f);
    g.setColour (Theme::panelEdge);
    g.drawRoundedRectangle (r.reduced (0.5f), 5.0f, 1.0f);
}

void drawCurve (juce::Graphics& g, const juce::Path& line, juce::Rectangle<float> area, juce::Colour colour)
{
    juce::Path fill (line);
    fill.lineTo (line.getCurrentPosition().x, area.getBottom());
    fill.lineTo (area.getX(), area.getBottom());
    fill.closeSubPath();
    g.setGradientFill (juce::ColourGradient (colour.withAlpha (0.28f), 0.0f, area.getY(), colour.withAlpha (0.03f), 0.0f, area.getBottom(), false));
    g.fillPath (fill);
    g.setColour (colour);
    g.strokePath (line, juce::PathStrokeType (2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}
}

//==============================================================================
void ParamView::update()
{
    bool changed = false;
    for (size_t i = 0; i < watched.size(); ++i)
    {
        const float v = proc.paramValue (watched[i]);
        changed = changed || v != last[i];
        last[i] = v;
    }

    if (changed)
    {
        refresh();
        repaint();
    }
}

//==============================================================================
OutputMeter::OutputMeter()
{
    setTooltip (P::u8 ("Lo que sale de verdad de Reanima: la señal final, después de MASTER (válvula, Output y limitador), en dBFS, "
                       "la misma que recibe tu DAW. La barra clara es el pico real (true peak, entre muestras, como pide la norma "
                       "BS.1770) y la línea encima guarda el más alto 2 s. La barra sólida es el nivel RMS de los últimos 300 ms. "
                       "El piloto rojo de arriba se enciende si un pico pasa de 0 dBFS y se apaga solo 10 s después. "
                       "Abajo: el pico real más alto (dBTP) y la sonoridad de los últimos 3 s (LUFS, como EBU R128). "
                       "Clic: pone a cero el pico más alto y apaga los pilotos."));
    setOpaque (false);
}

juce::Rectangle<float> OutputMeter::barArea (int channel) const
{
    constexpr float barWidth = 15.0f, top = 13.0f, bottom = 36.0f;
    const float x = channel == 0 ? 0.0f : (float) getWidth() - barWidth;
    return { x, top, barWidth, (float) getHeight() - top - bottom };
}

// The scale: from -12 dB to +3 the upper half of the bar, -30 to -12 the next 30 %, -60 to -30 the lowest 20 %
float OutputMeter::yFor (float db) const
{
    const auto bar = barArea (0);
    db = juce::jlimit (minDb, maxDb, db);
    float f;
    if (db >= -12.0f)
        f = 0.5f + 0.5f * (db + 12.0f) / (maxDb + 12.0f);
    else if (db >= -30.0f)
        f = 0.2f + 0.3f * (db + 30.0f) / 18.0f;
    else
        f = 0.2f * (db - minDb) / (-30.0f - minDb);
    return bar.getBottom() - f * bar.getHeight();
}

double OutputMeter::meanOver (double seconds, int channel) const
{
    const double wanted = seconds * rate;
    double sum = 0.0, count = 0.0;
    for (const auto& s : recent)
    {
        if (count >= wanted)
            break;
        // the oldest slice counts only for the part that falls inside the window
        const double part = std::min ((double) s.samples, wanted - count) / std::max (1, s.samples);
        sum += part * (channel < 0 ? s.kSquares : s.squares[(size_t) channel]);
        count += part * s.samples;
    }
    return count > 0.0 ? sum / count : 0.0;
}

void OutputMeter::update (const ReanimaProcessor::MeterReading& reading)
{
    const double now = juce::Time::getMillisecondCounterHiRes();
    const float seconds = juce::jlimit (0.0f, 0.1f, (float) (now - lastUpdate) * 0.001f);
    lastUpdate = now;
    rate = reading.rate > 0.0 ? reading.rate : 48000.0;

    // the readings of the last 3 s: the windows of the RMS (300 ms) and of the loudness (400 ms, 3 s)
    if (reading.samples > 0)
    {
        Slice s;
        s.samples = reading.samples;
        for (size_t ch = 0; ch < 2; ++ch)
            s.squares[ch] = (double) reading.meanSquare[ch] * reading.samples;
        s.kSquares = ((double) reading.kMeanSquare[0] + (double) reading.kMeanSquare[1]) * reading.samples;
        recent.push_front (s);
        double kept = 0.0;
        for (size_t i = 0; i < recent.size(); ++i)
            if ((kept += recent[i].samples) >= 3.0 * rate)
            {
                recent.resize (i + 1);
                break;
            }
    }
    else if (seconds > 0.0f && ! recent.empty() && now - lastReadingAt > 250.0)
    {
        recent.clear();         // the host stopped calling the plugin: nothing leaves
    }
    if (reading.samples > 0)
        lastReadingAt = now;
    shortTerm = OutputMeasure::lufs (meanOver (3.0, -1));
    momentary = OutputMeasure::lufs (meanOver (0.4, -1));

    // IEC 60268-18: a fall of 20 dB in 1.7 s; the highest held 2 s
    constexpr float fallDbPerSecond = 20.0f / 1.7f, holdTime = 2.0f;
    juce::String state;
    for (size_t ch = 0; ch < 2; ++ch)
    {
        auto& c = levels[ch];
        const float peak = juce::Decibels::gainToDecibels (reading.peak[ch], -200.0f);

        c.vu = juce::Decibels::gainToDecibels ((float) std::sqrt (meanOver (0.3, (int) ch)), minDb);
        c.peak = std::max (std::max (peak, minDb), c.peak - fallDbPerSecond * seconds);

        if (peak >= c.hold)
        {
            c.hold = std::max (peak, minDb);
            c.holdSeconds = 0.0f;
        }
        else if ((c.holdSeconds += seconds) > holdTime)
        {
            c.hold = std::max (minDb, c.hold - fallDbPerSecond * seconds);
        }

        // OVER: a true peak at or above 0 dBFS, kept 10 s after the last one (each new one starts the 10 s again),
        // then out by itself; a click puts it out at once. Only what is drawn: the sound is not touched.
        if (reading.peak[ch] >= 1.0f)
            c.clipAt = now;
        c.clipped = now - c.clipAt < clipHoldMs;
        if (reading.samples > 0 || reading.peak[ch] > 0.0f)
            highest = std::max (highest, peak);

        state << juce::roundToInt (yFor (c.vu)) << " " << juce::roundToInt (yFor (c.peak)) << " "
              << juce::roundToInt (yFor (c.hold)) << " " << (int) c.clipped << " ";
    }

    state << juce::roundToInt (highest * 10.0f) << " " << juce::roundToInt (shortTerm * 10.0f);
    if (state != drawnState)
    {
        drawnState = state;
        repaint();
    }
}

void OutputMeter::mouseDown (const juce::MouseEvent&)
{
    highest = -200.0f;
    for (auto& c : levels)
    {
        c.clipped = false;
        c.clipAt = -1.0e12;
    }
    drawnState.clear();
    repaint();
}

void OutputMeter::paint (juce::Graphics& g)
{
    const auto top = barArea (0).getY(), bottom = barArea (0).getBottom();

    // green up to -12 dBFS, yellow to -6, amber to -1, red from 0
    juce::ColourGradient colours (Theme::good, 0.0f, bottom, Theme::danger, 0.0f, top, false);
    const auto stop = [&] (float db, juce::Colour c) { colours.addColour ((double) ((yFor (db) - bottom) / (top - bottom)), c); };
    stop (-12.0f, Theme::good);
    stop (-6.0f, Theme::warning);
    stop (-1.0f, Theme::accent2);
    stop (-0.05f, Theme::accent2);
    stop (0.0f, Theme::danger);

    // 21-12-2026, the user: two continuous bars with rounded ends (no segments), in the line of the plugin
    for (int ch = 0; ch < 2; ++ch)
    {
        const auto& c = levels[(size_t) ch];
        const auto bar = barArea (ch).reduced (1.5f, 0.0f);
        const float round = bar.getWidth() * 0.5f;

        // the track: a sunken pill
        g.setColour (Theme::well);
        g.fillRoundedRectangle (bar, round);
        g.setColour (Theme::panelEdge.withAlpha (0.8f));
        g.drawRoundedRectangle (bar.reduced (0.5f), round, 1.0f);

        {
            // the levels, rounded at both ends and kept inside the track
            const juce::Graphics::ScopedSaveState saved (g);
            juce::Path track;
            track.addRoundedRectangle (bar, round);
            g.reduceClipRegion (track);

            g.setGradientFill (colours);
            g.setOpacity (0.30f);
            g.fillRoundedRectangle (bar.withTop (yFor (c.peak)).reduced (1.0f, 0.0f), round);       // the true peak, a glow
            g.setOpacity (1.0f);
            const auto rms = bar.withTop (yFor (c.vu)).reduced (2.0f, 1.0f).withBottom (bar.getBottom() - 1.5f);
            if (rms.getHeight() > 0.5f)
                g.fillRoundedRectangle (rms, rms.getWidth() * 0.5f);
            // a soft light down its left side: a rounded body, not a flat strip
            g.setGradientFill (juce::ColourGradient (juce::Colours::white.withAlpha (Theme::isDayMode() ? 0.25f : 0.16f), rms.getX(), 0.0f,
                                                     juce::Colours::white.withAlpha (0.0f), rms.getCentreX(), 0.0f, false));
            if (rms.getHeight() > 0.5f)
                g.fillRoundedRectangle (rms, rms.getWidth() * 0.5f);
        }

        // 0 dBFS: a short tick each side of the track
        g.setColour (Theme::text.withAlpha (0.6f));
        g.fillRoundedRectangle (bar.getX() - 1.5f, yFor (0.0f) - 0.5f, 3.0f, 1.0f, 0.5f);
        g.fillRoundedRectangle (bar.getRight() - 1.5f, yFor (0.0f) - 0.5f, 3.0f, 1.0f, 0.5f);

        // the highest of the last 2 s: a rounded dash in its colour
        if (c.hold > minDb)
        {
            const float level = (bar.getBottom() - yFor (c.hold)) / std::max (1.0f, bar.getHeight());
            const auto holdColour = colours.getColourAtPosition ((double) juce::jlimit (0.0f, 1.0f, level));
            g.setColour (holdColour);
            g.fillRoundedRectangle (bar.getX() + 2.0f, yFor (c.hold) - 1.25f, bar.getWidth() - 4.0f, 2.5f, 1.25f);
        }

        // OVER: a round light above the bar
        const auto light = juce::Rectangle<float> (8.0f, 8.0f).withCentre ({ bar.getCentreX(), 5.5f });
        if (c.clipped)
        {
            g.setColour (Theme::danger.withAlpha (0.3f));
            g.fillEllipse (light.expanded (2.5f));
        }
        g.setColour (c.clipped ? Theme::danger : Theme::well);
        g.fillEllipse (light);
        g.setColour (c.clipped ? Theme::danger.brighter (0.3f) : Theme::panelEdge);
        g.drawEllipse (light.reduced (0.5f), 1.0f);
    }

    g.setFont (Theme::font (10.5f));
    const float left = barArea (0).getRight(), width = barArea (1).getX() - left;
    for (const int db : { 3, 0, -3, -6, -9, -12, -18, -24, -30, -60 })
    {
        g.setColour (db == 0 ? Theme::text : Theme::dim);
        g.drawText ((db > 0 ? "+" : "") + juce::String (db), juce::Rectangle<float> (left, yFor ((float) db) - 6.0f, width, 12.0f),
                    juce::Justification::centred);
    }

    // the highest true peak, and the loudness of the last 3 s
    auto text = getLocalBounds().removeFromBottom (34);
    g.setColour (highest > 0.0f ? Theme::danger : Theme::text);
    g.setFont (Theme::font (12.5f, true));
    g.drawText (highest <= -100.0f ? P::u8 ("-∞ dBTP") : juce::String (highest, 1) + " dBTP", text.removeFromTop (17),
                juce::Justification::centred);
    g.setColour (Theme::text);
    g.setFont (Theme::font (12.0f));
    g.drawText (shortTerm <= -70.0f ? P::u8 ("-∞ LUFS") : juce::String (shortTerm, 1) + " LUFS", text, juce::Justification::centred);
}

//==============================================================================
FilterCurve::FilterCurve (ReanimaProcessor& p)
    : ParamView (p, { P::FltOn, P::FltType, P::FltSlope, P::FltCircuit, P::FltFreq, P::FltRes, P::FltMorph, P::FltMix,
                      P::FltHarmGain, P::FltHarmRegion })
{
    setTooltip (P::u8 ("Respuesta real del filtro con los ajustes actuales, sin modulación, de 20 Hz a 20 kHz. "
                       "Armónico se dibuja sobre una nota La1 (110 Hz)."));
    filter.prepare (rate);
    filter.compensateLevel = false;
}

void FilterCurve::measure()
{
    filter.reset();
    filter.set ((int) value (P::FltType), (int) value (P::FltSlope), (int) value (P::FltCircuit), value (P::FltFreq),
                value (P::FltRes), 0.0f, value (P::FltMorph), value (P::FltMix));
    // Armónico on a note of 110 Hz: its resonances settle on their gains at once (the drawing has no time).
    for (int i = 0; i < 2; ++i)
    {
        filter.setHarmonic (110.0f, value (P::FltHarmGain), value (P::FltHarmRegion));
        for (int k = 0; k < 40; ++k)
        {
            float l = 0.0f, r = 0.0f;
            filter.process (l, r);
        }
    }

    // Small enough for the circuits to behave linearly.
    constexpr float impulse = 0.01f;
    std::fill (work.begin(), work.end(), 0.0f);
    for (int i = 0; i < fftSize; ++i)
    {
        float l = i == 0 ? impulse : 0.0f, r = l;
        filter.process (l, r);
        work[(size_t) i] = l / impulse;
    }
    fft.performFrequencyOnlyForwardTransform (work.data());

    for (int i = 0; i < numPoints; ++i)
    {
        const double hz = 20.0 * std::pow (1000.0, i / (double) (numPoints - 1));
        const double bin = hz / rate * fftSize;
        const int low = (int) bin;
        const float frac = (float) (bin - low);
        const float magnitude = work[(size_t) low] + frac * (work[(size_t) low + 1] - work[(size_t) low]);
        response[(size_t) i] = juce::Decibels::gainToDecibels (magnitude, -60.0f);
    }
}

void FilterCurve::paint (juce::Graphics& g)
{
    if (stale)
    {
        measure();
        stale = false;
    }

    constexpr float topDb = 24.0f, bottomDb = -48.0f;
    const auto bounds = getLocalBounds().toFloat();
    drawDisplay (g, bounds);
    const auto area = bounds.reduced (1.0f, 6.0f);
    const auto xFor = [&] (double hz) { return area.getX() + (float) (std::log (hz / 20.0) / std::log (1000.0)) * area.getWidth(); };
    const auto yFor = [&] (float db) { return area.getY() + (topDb - juce::jlimit (bottomDb, topDb, db)) / (topDb - bottomDb) * area.getHeight(); };

    g.setFont (Theme::font (10.5f));
    for (const double hz : { 100.0, 1000.0, 10000.0 })
    {
        g.setColour (Theme::panelEdge.withAlpha (0.7f));
        g.fillRect (xFor (hz), area.getY(), 1.0f, area.getHeight());
        g.setColour (Theme::dim);
        g.drawText (hz >= 1000.0 ? juce::String (juce::roundToInt (hz / 1000.0)) + "k" : juce::String (juce::roundToInt (hz)),
                    (int) xFor (hz) + 4, (int) area.getBottom() - 13, 30, 12, juce::Justification::centredLeft);
    }
    g.setColour (Theme::panelEdge);
    g.fillRect (area.getX(), yFor (0.0f), area.getWidth(), 1.0f);

    juce::Path line;
    for (int i = 0; i < numPoints; ++i)
    {
        const float x = area.getX() + (float) i / (float) (numPoints - 1) * area.getWidth();
        const float y = yFor (response[(size_t) i]);
        if (i == 0)
            line.startNewSubPath (x, y);
        else
            line.lineTo (x, y);
    }

    const bool on = value (P::FltOn) > 0.5f;
    drawCurve (g, line, area, on ? moduleColour (*this, Theme::accent) : Theme::dim.withAlpha (0.6f));

    if (! on)
    {
        g.setColour (Theme::dim);
        g.setFont (Theme::font (12.0f));
        g.drawText ("Filtro apagado", getLocalBounds().reduced (10, 8), juce::Justification::topRight);
    }
}

//==============================================================================
EnvelopeShape::EnvelopeShape (ReanimaProcessor& p) : ParamView (p, { P::E2A, P::E2D, P::E2S, P::E2R })
{
    setTooltip (P::u8 ("Forma de la envolvente 2, tal como la hacen las voces. La escala de tiempo es comprimida para que se vean a la vez "
                       "tiempos cortos y largos. Cada nota que suena (hasta ocho) es un punto con su nombre, sobre la curva: su etapa y su nivel de verdad. "
                       "La etapa de la más reciente se ilumina; si sueltas antes de tiempo, su release sale discontinuo desde donde estaba."));
}

// Each stage takes room by the logarithm of its time; the held part is fixed.
EnvelopeShape::Layout EnvelopeShape::layout() const
{
    Layout l;
    l.area = getLocalBounds().toFloat().reduced (10.0f, 12.0f);
    const auto room = [] (float ms) { return std::log1p (ms); };
    const float attack = room (value (P::E2A)), decay = room (value (P::E2D)), release = room (value (P::E2R));
    const float hold = (attack + decay + release) * 0.25f;
    const float scale = l.area.getWidth() / std::max (1.0e-3f, attack + decay + hold + release);
    l.xPeak = l.area.getX() + attack * scale;
    l.xSustain = l.xPeak + decay * scale;
    l.xRelease = l.xSustain + hold * scale;
    l.ySustain = l.area.getBottom() - value (P::E2S) * l.area.getHeight();
    return l;
}

void EnvelopeShape::paint (juce::Graphics& g)
{
    still.paint (g, getLocalBounds(), [this] (juce::Graphics& sg) { paintStill (sg); });
    const auto l = layout();
    const auto colour = moduleColour (*this, Theme::accent2);

    // A D S R under the curve; the newest note's stage lit, on the curve and in its letter.
    if (dotOn && lit >= 0)
    {
        g.setColour (colour.brighter (0.4f));
        g.strokePath (segment (l, lit), juce::PathStrokeType (3.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }
    // the letters are in the still image, dim; only the lit one is drawn again here (07-12-2026: text each frame was
    // the costliest part of the drawing)
    if (dotOn && lit >= 0)
    {
        g.setFont (Theme::font (11.0f, true));
        g.setColour (colour.brighter (0.4f));
        g.drawText (stageLetter (lit), letterArea (l, lit), juce::Justification::centred, false);
    }
    if (! dotOn)
        return;

    // released notes that let go away from Sustain: their own release, from where it started (the dashed line is kept
    // while the note and the drawing stay the same)
    for (int i = 0; i < dots.count; ++i)
        if (ghostFrom[(size_t) i] >= 0.0f)
        {
            auto& cached = ghostCache[(size_t) i];
            if (cached.from != ghostFrom[(size_t) i] || cached.area != l.area || cached.stamp != stillStamp)
            {
                cached.path.clear();
                const float dash[] = { 3.0f, 3.0f };
                juce::PathStrokeType (1.3f).createDashedStroke (cached.path, releaseFrom (l, ghostFrom[(size_t) i]), dash, 2);
                cached.from = ghostFrom[(size_t) i];
                cached.area = l.area;
                cached.stamp = stillStamp;
            }
            g.setColour (NoteDots::colourFor (dots.dots[(size_t) i].order).withAlpha (0.55f * dots.dots[(size_t) i].alpha));
            g.fillPath (cached.path);
        }
    trail.draw (g, NoteDots::colourFor (dots.dots[0].order).brighter (0.3f), 0.8f, l.area.getWidth() * 0.5f);
    dots.draw (g, getLocalBounds().toFloat().reduced (4.0f));
}

const char* EnvelopeShape::stageLetter (int stage) noexcept
{
    static const char* letters[] = { "A", "D", "S", "R" };
    return letters[juce::jlimit (0, 3, stage)];
}

juce::Rectangle<float> EnvelopeShape::letterArea (const Layout& l, int stage)
{
    const float xs[] = { l.area.getX(), l.xPeak, l.xSustain, l.xRelease, l.area.getRight() };
    const int s = juce::jlimit (0, 3, stage);
    return { xs[s], l.area.getBottom() + 1.0f, std::max (8.0f, xs[s + 1] - xs[s]), 11.0f };
}

juce::Path EnvelopeShape::segment (const Layout& l, int stage) const
{
    const auto& area = l.area;
    const float sustain = value (P::E2S);
    const auto yFor = [&area] (float level) { return area.getBottom() - level * area.getHeight(); };
    juce::Path p;
    if (stage == 0)
    {
        p.startNewSubPath (area.getX(), area.getBottom());
        p.lineTo (l.xPeak, area.getY());
    }
    else if (stage == 1)
    {
        p.startNewSubPath (l.xPeak, area.getY());
        for (int i = 1; i <= 40; ++i)
        {
            const float u = (float) i / 40.0f;
            p.lineTo (l.xPeak + u * (l.xSustain - l.xPeak), yFor (sustain + (1.0f - sustain) * std::exp (-5.0f * u)));
        }
    }
    else if (stage == 2)
    {
        p.startNewSubPath (l.xSustain, l.ySustain);
        p.lineTo (l.xRelease, l.ySustain);
    }
    else
        p = releaseFrom (l, sustain);
    return p;
}

juce::Path EnvelopeShape::releaseFrom (const Layout& l, float from) const
{
    const auto& area = l.area;
    juce::Path p;
    p.startNewSubPath (l.xRelease, area.getBottom() - from * area.getHeight());
    for (int i = 1; i <= 40; ++i)
    {
        const float u = (float) i / 40.0f;
        p.lineTo (l.xRelease + u * (area.getRight() - l.xRelease), area.getBottom() - from * std::exp (-6.9f * u) * area.getHeight());
    }
    return p;
}

void EnvelopeShape::paintStill (juce::Graphics& g)
{
    const auto bounds = getLocalBounds().toFloat();
    drawDisplay (g, bounds);
    const auto l = layout();
    const auto& area = l.area;
    const float sustain = value (P::E2S);
    const auto yFor = [&area] (float level) { return area.getBottom() - level * area.getHeight(); };

    // As the voices make it: a straight rise, then exp(-5 t / Decay) to Sustain, then exp(-6.9 t / Release).
    juce::Path line;
    line.startNewSubPath (area.getX(), area.getBottom());
    line.lineTo (l.xPeak, area.getY());
    for (int i = 1; i <= 40; ++i)
    {
        const float u = (float) i / 40.0f;
        line.lineTo (l.xPeak + u * (l.xSustain - l.xPeak), yFor (sustain + (1.0f - sustain) * std::exp (-5.0f * u)));
    }
    line.lineTo (l.xRelease, l.ySustain);
    for (int i = 1; i <= 40; ++i)
    {
        const float u = (float) i / 40.0f;
        line.lineTo (l.xRelease + u * (area.getRight() - l.xRelease), yFor (sustain * std::exp (-6.9f * u)));
    }
    const auto colour = moduleColour (*this, Theme::accent2);
    drawCurve (g, line, area, colour);

    g.setColour (Theme::accent2);
    for (const auto point : { juce::Point<float> (l.xPeak, area.getY()), { l.xSustain, l.ySustain }, { l.xRelease, l.ySustain } })
        g.fillEllipse (juce::Rectangle<float> (7.0f, 7.0f).withCentre (point));
    // A D S R under the curve, dim (the live frame lights the newest note's stage over its letter)
    g.setFont (Theme::font (11.0f, true));
    g.setColour (Theme::dim.withAlpha (0.8f));
    for (int s = 0; s < 4; ++s)
        g.drawText (stageLetter (s), letterArea (l, s), juce::Justification::centred, false);
    ++stillStamp;
}

// On the curve as it is drawn, always (01-12-2026). Before, the dot stopped at the corner of Sustain for as long as
// the key was held, jumped to the end of the decay with Sustain near the top, and a note let go before reaching
// Sustain fell beside the release drawn (which starts at Sustain).
juce::Point<float> EnvelopeShape::placeOf (const LiveTelemetry::Frame::Note& n, float age, const Layout& l, int& stage) const
{
    const auto& area = l.area;
    const auto yFor = [&area] (float level) { return area.getBottom() - juce::jlimit (0.0f, 1.0f, level) * area.getHeight(); };
    const float sustain = value (P::E2S);
    const float attack = std::max (1.0e-3f, value (P::E2A) * 0.001f), decay = std::max (1.0e-3f, value (P::E2D) * 0.001f);
    const float level = juce::jlimit (0.0f, 1.0f, n.e2Level);
    if (n.released != 0)
    {
        stage = 3;
        const float u = juce::jlimit (0.0f, 1.0f, (n.releaseSeconds + age) / std::max (1.0e-3f, value (P::E2R) * 0.001f));
        return { l.xRelease + u * (area.getRight() - l.xRelease), yFor (n.e2From * std::exp (-6.9f * u)) };
    }
    if (n.e2Stage == 0)
    {
        stage = 0;
        return { area.getX() + level * (l.xPeak - area.getX()), yFor (level) };     // the rise is straight in level
    }
    // Falling to Sustain: where on the fall this level is (level = S + (1 - S) exp(-5 u)); with Sustain at the top,
    // the time in it. Once there, it goes along the held part, slower and slower, without reaching the release.
    const float since = n.noteSeconds + age - attack;
    float u = since / decay;
    if (sustain < 0.995f)
    {
        const float above = (level - sustain) / (1.0f - sustain);
        u = above > 0.01f ? -std::log (above) / 5.0f : std::max (1.0f, u);
    }
    if (u < 1.0f)
    {
        stage = 1;
        u = juce::jlimit (0.0f, 1.0f, u);
        return { l.xPeak + u * (l.xSustain - l.xPeak), yFor (sustain + (1.0f - sustain) * std::exp (-5.0f * u)) };
    }
    stage = 2;
    const float held = std::max (0.0f, since - decay);
    return { l.xSustain + (1.0f - std::exp (-held / 1.5f)) * 0.92f * (l.xRelease - l.xSustain), l.ySustain };
}

void EnvelopeShape::live (const LiveFrame& f)
{
    const bool was = dotOn;
    const auto before = dots;
    const int litBefore = lit;
    dotOn = f.sounding && f.t.notes > 0;
    const float age = (float) f.age;
    if (dotOn)
    {
        const auto l = layout();
        const float sustain = value (P::E2S);
        dots.count = f.t.notes;
        for (int i = 0; i < f.t.notes; ++i)
        {
            const auto& n = f.t.note[(size_t) i];
            int stage = 0;
            auto& d = dots.dots[(size_t) i];
            d.at = placeOf (n, age, l, stage);
            d.key = n.key;
            d.order = n.order;
            d.released = n.released != 0;
            d.alpha = d.released ? juce::jlimit (0.25f, 1.0f, 0.25f + n.e2Level * 3.0f) : 1.0f;
            ghostFrom[(size_t) i] = d.released && std::abs (n.e2From - sustain) > 0.02f ? n.e2From : -1.0f;
            if (i == 0)
            {
                lit = stage;
                // a new note, or a jump to the release (a key let go during the attack): the trail starts again
                if (! was || n.order != trailOrder || (stage != trailStage && stage == 3))
                    trail.clear();
                trailOrder = n.order;
                trailStage = stage;
                dot = d.at;
            }
        }
        trail.add (dot);
    }
    else
    {
        trail.clear();
        dots.count = 0;
        lit = -1;
    }
    bool moved = dots.count != before.count || lit != litBefore;
    for (int i = 0; i < dots.count && ! moved; ++i)
        moved = dots.dots[(size_t) i].at.getDistanceFrom (before.dots[(size_t) i].at) > 0.25f || dots.dots[(size_t) i].order != before.dots[(size_t) i].order
             || std::abs (dots.dots[(size_t) i].alpha - before.dots[(size_t) i].alpha) > 0.02f;
    if (dotOn != was || moved)
        repaint();
}

//==============================================================================
DroneCurveView::DroneCurveView (ReanimaProcessor& p) : ParamView (p, { P::DroneCurveOn, P::DroneHarm })
{
    setTooltip (P::u8 ("Filtro dibujado del motor F: arrastra para dibujar cuánto suena cada frecuencia, de 20 Hz a 20 kHz "
                       "(de -48 a +12 dB). Doble clic lo deja plano. Dibujar lo enciende."));
    setMouseCursor (juce::MouseCursor::CrosshairCursor);
}

float DroneCurveView::xFor (float hz) const
{
    const auto r = plot();
    return r.getX() + std::log2 (hz / 20.0f) / std::log2 (1000.0f) * r.getWidth();
}

float DroneCurveView::yFor (float db) const
{
    const auto r = plot();
    return r.getY() + (Drone::curveMaxDb - db) / (Drone::curveMaxDb - Drone::curveMinDb) * r.getHeight();
}

void DroneCurveView::paint (juce::Graphics& g)
{
    const auto bounds = getLocalBounds().toFloat();
    drawDisplay (g, bounds);
    const auto r = plot();
    const bool on = value (P::DroneCurveOn) > 0.5f;

    g.setFont (Theme::font (10.5f));
    for (const float hz : { 100.0f, 1000.0f, 10000.0f })
    {
        g.setColour (Theme::panelEdge);
        g.drawVerticalLine ((int) xFor (hz), r.getY(), r.getBottom());
        g.setColour (Theme::dim);
        g.drawText (hz >= 1000.0f ? juce::String ((int) (hz / 1000.0f)) + "k" : juce::String ((int) hz), (int) xFor (hz) + 3, (int) r.getBottom() - 13, 30, 12,
                    juce::Justification::centredLeft);
    }
    g.setColour (Theme::lift (Theme::panelEdge, 0.2f));
    g.drawHorizontalLine ((int) yFor (0.0f), r.getX(), r.getRight());

    juce::Path line;
    for (int i = 0; i < Drone::curvePoints; ++i)
    {
        const juce::Point<float> pt (xFor (Drone::curveFrequency (i)), yFor (proc.getDroneCurve (i)));
        if (i == 0) line.startNewSubPath (pt); else line.lineTo (pt);
    }
    const auto colour = on ? moduleColour (*this, Theme::teal) : Theme::dim;
    juce::Path fill (line);
    fill.lineTo (r.getRight(), r.getBottom());
    fill.lineTo (r.getX(), r.getBottom());
    fill.closeSubPath();
    g.setColour (colour.withAlpha (on ? 0.16f : 0.06f));
    g.fillPath (fill);
    g.setColour (colour);
    g.strokePath (line, juce::PathStrokeType (on ? 2.0f : 1.2f));
    for (int i = 0; i < Drone::curvePoints; ++i)
        g.fillEllipse (juce::Rectangle<float> (5.0f, 5.0f).withCentre ({ xFor (Drone::curveFrequency (i)), yFor (proc.getDroneCurve (i)) }));

    g.setColour (Theme::dim);
    g.drawText (on ? P::u8 ("FILTRO DIBUJADO") : P::u8 ("FILTRO DIBUJADO · apagado"), r.reduced (6.0f, 2.0f).toNearestInt(), juce::Justification::topLeft);
}

// The stroke is one step of the history from the press to the release, also with the mouse still for a while (UI-10).
void DroneCurveView::hold (bool down)
{
    if (down != held)
        proc.holdStroke (down);
    held = down;
}

void DroneCurveView::mouseUp (const juce::MouseEvent&)
{
    hold (false);
}

void DroneCurveView::mouseDown (const juce::MouseEvent& e)
{
    proc.noteUserChange();
    hold (true);
    if (auto* param = proc.apvts.getParameter (P::defs()[P::DroneCurveOn].id); param != nullptr && param->getValue() < 0.5f)
        param->setValueNotifyingHost (1.0f);
    last = e.position;
    drawTo (e.position);
}

void DroneCurveView::mouseDrag (const juce::MouseEvent& e)
{
    drawTo (e.position);
}

void DroneCurveView::mouseDoubleClick (const juce::MouseEvent&)
{
    proc.noteUserChange();
    for (int i = 0; i < Drone::curvePoints; ++i)
        proc.setDroneCurve (i, 0.0f);
    repaint();
}

// Every point the mouse passed over since the last event takes the height of the stroke there.
void DroneCurveView::drawTo (juce::Point<float> p)
{
    proc.noteUserChange();
    const auto r = plot();
    const auto dbAt = [&] (float y) { return Drone::curveMaxDb - (y - r.getY()) / r.getHeight() * (Drone::curveMaxDb - Drone::curveMinDb); };
    const float x0 = std::min (last.x, p.x), x1 = std::max (last.x, p.x);

    for (int i = 0; i < Drone::curvePoints; ++i)
    {
        const float x = xFor (Drone::curveFrequency (i));
        const bool nearest = std::abs (x - p.x) <= r.getWidth() / (float) (2 * (Drone::curvePoints - 1));
        if (! nearest && (x < x0 || x > x1))
            continue;
        const float t = x1 > x0 ? (x - last.x) / (p.x - last.x) : 1.0f;
        const float y = nearest ? p.y : last.y + juce::jlimit (0.0f, 1.0f, t) * (p.y - last.y);
        proc.setDroneCurve (i, juce::jlimit (Drone::curveMinDb, Drone::curveMaxDb, dbAt (y)));
    }
    last = p;
    repaint();
}

//==============================================================================
LfoShape::LfoShape (ReanimaProcessor& p, int lfoIndex)
    : ParamView (p, { P::Lfo1Rate + lfoIndex * P::lfoStride + 3, P::Lfo1Rate + lfoIndex * P::lfoStride + 5 }),
      lfo (lfoIndex), shape (P::Lfo1Rate + lfoIndex * P::lfoStride + 3), smooth (P::Lfo1Rate + lfoIndex * P::lfoStride + 5)
{
    setTooltip (P::u8 ("Forma de onda del LFO: dos ciclos, tal como la hacen las voces. El punto es el LFO de verdad: su fase y su valor "
                       "en la última nota que suena, con una estela que muestra su velocidad. Sin notas, atenuado: la fase libre a la que "
                       "se une una nota sin Retrig. Deriva, S&H y una Suavidad por encima de 0 dibujan los valores que de verdad toma."));
}

bool LfoShape::follows() const
{
    const int type = (int) value (shape);
    return type != P::Drift && type != P::SampleHold && value (smooth) <= 0.0f;
}

void LfoShape::paint (juce::Graphics& g)
{
    const auto colour = moduleColour (*this, Theme::good);
    const bool random = ! follows();
    const bool faint = random && dotOn && ! dim;      // the real values are drawn over a fainter wave
    if (faint != stillFaint)
    {
        stillFaint = faint;
        still.invalidate();
    }
    if (curveStale)
        still.invalidate();
    still.paint (g, getLocalBounds(), [&] (juce::Graphics& sg)
    {
        drawDisplay (sg, getLocalBounds().toFloat());
        const auto area = plot();
        sg.setColour (Theme::panelEdge);
        sg.fillRect (area.getX(), area.getCentreY(), area.getWidth(), 1.0f);
        buildCurve();
        sg.setColour (faint ? colour.withAlpha (0.35f) : colour);
        sg.strokePath (curve, juce::PathStrokeType (2.0f, juce::PathStrokeType::mitered, juce::PathStrokeType::rounded));
    });

    if (! dotOn)
        return;

    if (! random)
    {
        // The trail runs on the wave over the last third of a second: its length is the speed. Past two cycles the
        // whole drawing lights up.
        const double span = juce::jlimit (0.03, 2.0, (double) rate * 0.33);
        const int type = (int) value (shape);
        constexpr int pieces = 48;
        FadingStroke stroke;
        for (int i = 1; i <= pieces; ++i)
        {
            const double c0 = cycles - span * (double) (pieces - i + 1) / pieces, c1 = cycles - span * (double) (pieces - i) / pieces;
            const float x0 = xFor (c0), x1 = xFor (c1);
            if (x1 < x0)
                continue;       // the wrap of the two-cycle window
            const float v0 = SynthEngine::lfoShapeValue (type, c0 - std::floor (c0), 0.0f);
            const float v1 = SynthEngine::lfoShapeValue (type, c1 - std::floor (c1), 0.0f);
            stroke.add ({ x0, yFor (v0) }, { x1, yFor (v1) }, (float) (i - 1) / (float) pieces);
        }
        stroke.draw (g, colour.brighter (0.4f), dim ? 0.3f : 0.85f);
    }
    else
        trail.draw (g, colour.brighter (0.4f), dim ? 0.3f : 0.9f, plot().getWidth() * 0.5f);

    drawLiveDot (g, dot, colour, dim);
}

void LfoShape::buildCurve()
{
    const auto area = plot();
    if (curveStale)
    {
        // Steps of the sample and hold drawing: any varied sequence shows what it does.
        static constexpr float steps[] = { 0.4f, -0.7f, 0.9f, -0.2f, 0.65f, -0.85f, 0.15f, -0.45f };
        constexpr int points = 256;
        const int type = (int) value (shape);
        const float soft = value (smooth);

        // Deriva: the same kind of curve the voices make (random points joined smoothly, quicker layers that Suavidad
        // takes out), from fixed points so that the drawing stands still.
        const auto catmull = [] (const float* k, float t)
        {
            const float a = -0.5f * k[0] + 1.5f * k[1] - 1.5f * k[2] + 0.5f * k[3];
            const float b = k[0] - 2.5f * k[1] + 2.0f * k[2] - 0.5f * k[3];
            const float c = 0.5f * (k[2] - k[0]);
            return ((a * t + b) * t + c) * t + k[1];
        };
        const auto layer = [&catmull] (float x, int seed)
        {
            static constexpr float knots[] = { 0.1f, 0.6f, -0.3f, 0.8f, -0.7f, 0.2f, 0.5f, -0.9f, 0.3f, -0.2f, 0.7f, -0.5f, 0.0f,
                                               0.9f, -0.4f, 0.4f, -0.8f, 0.6f, -0.1f, 0.2f, -0.6f, 0.8f, -0.3f, 0.1f };
            constexpr int n = (int) (sizeof (knots) / sizeof (knots[0]));
            const int i = (int) std::floor (x);
            float k[4];
            for (int j = 0; j < 4; ++j)
                k[j] = knots[(size_t) (((i + j - 1 + seed) % n + n) % n)];
            return catmull (k, x - (float) i);
        };

        curve.clear();
        for (int i = 0; i <= points; ++i)
        {
            const float cyc = 2.0f * (float) i / (float) points;
            const float phase = i == points ? 1.0f - 1.0e-6f : cyc - std::floor (cyc);
            float v = 0.0f;
            if (type == P::Drift)
            {
                const float rough = 1.0f - soft;
                v = layer (cyc * 2.0f, 0) + rough * (0.5f * layer (cyc * 7.4f, 7) + 0.3f * layer (cyc * 22.6f, 13));
                v = juce::jlimit (-1.0f, 1.0f, v / (1.0f + 0.4f * rough));
            }
            else if (type == P::SampleHold)
                v = steps[std::min (7, (int) (cyc * 4.0f))];
            else
                v = SynthEngine::lfoShapeValue (type, phase, 0.0f);      // the voices' own wave
            const float x = area.getX() + (float) i / (float) points * area.getWidth();
            if (i == 0)
                curve.startNewSubPath (x, yFor (v));
            else
                curve.lineTo (x, yFor (v));
        }
        curveStale = false;
    }
}

void LfoShape::live (const LiveFrame& f)
{
    const auto before = dot;
    const bool wasOn = dotOn, wasDim = dim;
    const int type = (int) value (shape);
    const bool random = ! follows();

    cycles = f.lfoCycles[(size_t) lfo];
    rate = f.lfoRate[(size_t) lfo];
    dim = ! f.sounding;
    dotOn = f.t.stampMs > 0.0;      // once the audio has run
    float v = random ? f.t.lfoValue[(size_t) lfo] : SynthEngine::lfoShapeValue (type, cycles - std::floor (cycles), 0.0f);
    // With no note, Deriva has no value to show (each note makes its own): only its phase, on the middle line.
    if (dim && type == P::Drift)
        v = 0.0f;
    value01 = v;
    dot = { xFor (cycles), yFor (v) };

    if (f.lfoJumped[(size_t) lfo] || wasDim != dim)
        trail.clear();
    if (random)
        trail.add (dot);

    if (dotOn != wasOn || dim != wasDim || dot.getDistanceFrom (before) > 0.25f)
        repaint();
}

//==============================================================================
SidechainMeter::SidechainMeter (ReanimaProcessor& p) : ParamView (p, { P::ScResponse })
{
    setTooltip (P::u8 ("Lo que da ahora la fuente Sidechain de la matriz, de 0 a 100 %."));
    startTimerHz (30);
}

void SidechainMeter::timerCallback()
{
    const float v = proc.engine.sideShown.load (std::memory_order_relaxed);
    if (std::abs (v - shown) > 0.002f)
    {
        shown = v;
        repaint();
    }
}

void SidechainMeter::paint (juce::Graphics& g)
{
    const auto bounds = getLocalBounds().toFloat();
    drawDisplay (g, bounds);
    auto area = bounds.reduced (10.0f, 10.0f);
    g.setFont (Theme::font (12.0f));
    g.setColour (Theme::dim);
    const bool input = proc.hasSidechain();
    g.drawText (input ? P::u8 ("Fuente Sidechain: ") + juce::String (juce::roundToInt (shown * 100.0f)) + " %"
                      : P::u8 ("Sin entrada lateral"),
                area.removeFromTop (16.0f), juce::Justification::centredLeft);
    area.removeFromTop (6.0f);
    const auto bar = area.withHeight (std::min (14.0f, area.getHeight()));
    g.setColour (Theme::panelEdge);
    g.fillRoundedRectangle (bar, 3.0f);
    g.setColour (moduleColour (*this, Theme::pink));
    g.fillRoundedRectangle (bar.withWidth (bar.getWidth() * juce::jlimit (0.0f, 1.0f, shown)), 3.0f);
}

//==============================================================================
MatrixRow::MatrixRow (ReanimaProcessor& p, int slotIndex)
    : ParamView (p, { P::slotBase (slotIndex), P::slotBase (slotIndex) + 1 }),
      slot (slotIndex), base (P::slotBase (slotIndex)),
      source (p.apvts, base, false), destination (p.apvts, base + 1, false),
      amount (p.apvts, base + 2, {}, juce::Slider::LinearHorizontal)
{
    setComponentID ("mrow:" + juce::String (slotIndex));     // the guides light up a whole row
    addAndMakeVisible (source);
    addAndMakeVisible (destination);
    addAndMakeVisible (amount);
}

void addModulationSlotItems (juce::PopupMenu& menu, ReanimaProcessor& proc, int slot)
{
    const int base = P::slotBase (slot);
    const float now = proc.paramValue (base + 2);
    for (const int percent : { 100, 50, 25, 10, -10, -25, -50, -100 })
        menu.addItem (P::u8 ("Cantidad ") + (percent > 0 ? "+" : "") + juce::String (percent) + " %", true,
                      std::abs (now * 100.0f - (float) percent) < 0.5f,
                      [&proc, slot, percent] { proc.setModulationAmount (slot, (float) percent / 100.0f); });
    menu.addSeparator();
    menu.addItem (P::u8 ("Quitar esta conexión"), [&proc, slot] { proc.removeModulation (slot); });
}

void MatrixRow::mouseDown (const juce::MouseEvent& e)
{
    const bool connected = value (base) > 0.5f && value (base + 1) > 0.5f;
    if (! e.mods.isPopupMenu() || ! connected)
        return;
    juce::PopupMenu menu;
    menu.addSectionHeader (P::u8 ("Fila ") + juce::String (slot + 1) + ": " + P::choicesOf (P::M1Src)[(int) value (base)] + P::u8 (" → ")
                           + P::choicesOf (P::M1Dst)[(int) value (base + 1)]);
    addModulationSlotItems (menu, proc, slot);
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this));
}

bool MatrixRow::inUse() const
{
    return value (base) > 0.5f || value (base + 1) > 0.5f;
}

void MatrixRow::resized()
{
    if (compact)
    {
        auto r = getLocalBounds().reduced (6, 3);
        auto top = r.removeFromTop (r.getHeight() / 2);
        top.removeFromLeft (24);
        const int box = (top.getWidth() - 26) / 2;
        source.setBounds (top.removeFromLeft (box));
        top.removeFromLeft (26);
        destination.setBounds (top);
        r.removeFromLeft (24);
        amount.setBounds (r);
        return;
    }
    auto r = getLocalBounds().reduced (margin, 0);
    r.removeFromLeft (numberWidth);
    source.setBounds (r.removeFromLeft (boxWidth));
    r.removeFromLeft (arrowWidth);
    destination.setBounds (r.removeFromLeft (boxWidth));
    r.removeFromLeft (24);
    amount.setBounds (r);
}

void MatrixRow::paint (juce::Graphics& g)
{
    const bool connected = value (base) > 0.5f && value (base + 1) > 0.5f;
    const auto r = getLocalBounds().toFloat();

    g.setColour (connected ? Theme::good.withAlpha (flashing ? 0.22f : 0.07f) : Theme::well.withAlpha (0.35f));
    g.fillRoundedRectangle (r, 5.0f);
    g.setColour (connected ? Theme::good.withAlpha (flashing ? 0.95f : 0.35f) : Theme::panelEdge.withAlpha (0.6f));
    g.drawRoundedRectangle (r.reduced (0.5f), 5.0f, flashing ? 2.0f : 1.0f);

    g.setColour (connected ? Theme::good : Theme::dim);
    g.setFont (Theme::font (14.0f, true));
    if (compact)
        g.drawText (juce::String (slot + 1), 2, source.getY(), 26, source.getHeight(), juce::Justification::centred);
    else
        g.drawText (juce::String (slot + 1), margin, 0, numberWidth - 8, getHeight(), juce::Justification::centred);

    const float x = compact ? (float) (source.getRight() + 13) : (float) (margin + numberWidth + boxWidth) + (float) arrowWidth * 0.5f;
    const float y = compact ? (float) source.getBounds().getCentreY() : (float) getHeight() * 0.5f;
    juce::Path arrow;
    arrow.addArrow ({ x - 11.0f, y, x + 11.0f, y }, 1.5f, 9.0f, 7.0f);
    g.fillPath (arrow);

    // What the row adds now, from 0 to where the slider would put that value.
    if (liveOn)
    {
        const auto bar = liveBar();
        auto& s = amount.slider;
        const float x0 = (float) amount.getX() + (float) s.getX() + (float) s.getPositionOfValue (0.0);
        const float x1 = (float) amount.getX() + (float) s.getX() + (float) s.getPositionOfValue ((double) liveValue);
        g.setColour (Theme::panelEdge);
        g.fillRoundedRectangle (bar, 1.5f);
        g.setColour (Theme::good.brighter (0.3f));
        g.fillRoundedRectangle (juce::Rectangle<float> (std::min (x0, x1), bar.getY(), std::max (2.0f, std::abs (x1 - x0)), bar.getHeight()), 1.5f);
        g.fillEllipse (juce::Rectangle<float> (6.0f, 6.0f).withCentre ({ x1, bar.getCentreY() }));
    }
}

juce::Rectangle<float> MatrixRow::liveBar() const
{
    // Under the slider's track, on its own scale: the value 0 and the value now are where the slider would put them.
    const auto s = amount.slider.getBounds().toFloat() + amount.getPosition().toFloat();
    return { s.getX(), s.getCentreY() + 9.0f, s.getWidth(), 3.0f };
}

void MatrixRow::live (const LiveFrame& f)
{
    const bool flashNow = flashSlot == slot && juce::Time::getMillisecondCounterHiRes() - flashAt < 2000.0;
    if (flashNow != flashing)
    {
        flashing = flashNow;
        repaint();
    }
    const bool connected = value (base) > 0.5f && value (base + 1) > 0.5f;
    const float v = connected ? juce::jlimit (-1.0f, 1.0f, f.t.slot[(size_t) slot]) : 0.0f;
    const bool on = connected && f.running && std::abs (v) > 1.0e-4f;
    if (on != liveOn || std::abs (v - liveValue) > 0.002f)
    {
        liveOn = on;
        liveValue = v;
        repaint (liveBar().expanded (2.0f, 3.0f).getSmallestIntegerContainer());
    }
}

//==============================================================================
ExpressionMeters::ExpressionMeters (ReanimaProcessor& p) : proc (p)
{
    setTooltip (P::u8 ("Lo que el teclado envía ahora y lo que hace a la nota: Bend (semitonos que la mueve), la rueda de modulación, "
                       "la presión (aftertouch, breath o la presión MPE, por el mando Aftertouch) y el vibrato: dónde está dentro de su "
                       "profundidad, en la última nota que suena."));
}

void ExpressionMeters::live (const LiveFrame& f)
{
    const float range = std::max (0.01f, proc.paramValue (P::BendRange));
    constexpr float vibratoFull = 0.5f;     // semitones: Vibrato at 100 % with the wheel or the pressure all the way
    std::array<float, 4> now {
        juce::jlimit (-1.0f, 1.0f, f.t.bend / range),
        juce::jlimit (0.0f, 1.0f, f.t.modWheel),
        juce::jlimit (0.0f, 1.0f, f.t.pressing),
        f.sounding ? juce::jlimit (-1.0f, 1.0f, f.t.vibrato / vibratoFull) : 0.0f };
    std::array<float, 4> reach { 0.0f, 0.0f, 0.0f, juce::jlimit (0.0f, 1.0f, f.t.vibratoDepth / vibratoFull) };
    bool changed = sounding != f.sounding;
    for (size_t i = 0; i < 4; ++i)
        changed = changed || std::abs (now[i] - values[i]) > 0.002f || std::abs (reach[i] - depth[i]) > 0.002f;
    if (changed)
    {
        values = now;
        depth = reach;
        sounding = f.sounding;
        repaint();
    }
}

void ExpressionMeters::paint (juce::Graphics& g)
{
    const auto bounds = getLocalBounds().toFloat();
    const auto colour = moduleColour (*this, Theme::pink);
    const juce::String labels[] = { "BEND", "RUEDA", P::u8 ("PRESIÓN"), "VIBRATO" };
    const auto column = [&bounds] (int i)
    {
        const auto area = bounds.reduced (6.0f, 4.0f);
        const float w = area.getWidth() / 4.0f;
        return juce::Rectangle<float> (area.getX() + w * (float) i, area.getY(), w, area.getHeight()).reduced (1.0f, 0.0f);
    };
    // the frame, the names and the empty tracks do not move
    still.paint (g, getLocalBounds(), [&] (juce::Graphics& sg)
    {
        drawDisplay (sg, bounds);
        for (int i = 0; i < 4; ++i)
        {
            auto col = column (i);
            sg.setColour (Theme::dim);
            sg.setFont (Theme::caps (10.5f));
            // (the name may take a little of the gap beside its lane)
            sg.drawFittedText (labels[i], col.removeFromTop (13.0f).expanded (4.0f, 0.0f).getIntersection (bounds.reduced (2.0f, 0.0f)).toNearestInt(),
                               juce::Justification::centred, 1, 0.8f);
            sg.setColour (Theme::panelEdge);
            sg.fillRoundedRectangle (col.removeFromTop (6.0f).reduced (0.0f, 0.5f), 2.0f);
        }
    });
    const float range = proc.paramValue (P::BendRange);
    const juce::String texts[] = {
        (values[0] * range >= 0.0f ? "+" : "") + juce::String (values[0] * range, 1) + " st",
        juce::String (juce::roundToInt (values[1] * 100.0f)) + " %",
        juce::String (juce::roundToInt (values[2] * 100.0f)) + " %",
        sounding ? P::u8 ("±") + juce::String (depth[3] * 0.5f, 2) + " st" : P::u8 ("—") };

    g.setFont (Theme::font (10.5f));
    for (int i = 0; i < 4; ++i)
    {
        auto col = column (i);
        col.removeFromTop (13.0f);
        const auto bar = col.removeFromTop (6.0f).reduced (0.0f, 0.5f);
        const bool bipolar = i == 0 || i == 3;
        const float zero = bipolar ? bar.getCentreX() : bar.getX();
        if (i == 3 && depth[3] > 0.0f)
        {
            // the vibrato's reach now (its depth), and where it is inside it
            const float half = bar.getWidth() * 0.5f * depth[3];
            g.setColour (colour.withAlpha (0.22f));
            g.fillRoundedRectangle ({ bar.getCentreX() - half, bar.getY(), 2.0f * half, bar.getHeight() }, 2.0f);
        }
        const float end = bipolar ? bar.getCentreX() + values[(size_t) i] * bar.getWidth() * 0.5f : bar.getX() + values[(size_t) i] * bar.getWidth();
        g.setColour (colour);
        g.fillRect (juce::Rectangle<float> (std::min (zero, end), bar.getY(), std::max (1.5f, std::abs (end - zero)), bar.getHeight()));
        if (bipolar)
        {
            g.setColour (Theme::text.withAlpha (0.5f));
            g.fillRect (bar.getCentreX() - 0.5f, bar.getY() - 1.0f, 1.0f, bar.getHeight() + 2.0f);
        }
        // a text costs more to draw than all the rest: each is kept as an image until it says something else
        if (texts[i] != textShown[(size_t) i])
        {
            textShown[(size_t) i] = texts[i];
            textLayer[(size_t) i].invalidate();
        }
        // the value may use a little of the gap beside its track (16-12-2026: «±0.00 st» whole at 80 %); its neighbours'
        // values are short
        const auto box = col.expanded (5.0f, 0.0f).getIntersection (bounds.reduced (3.0f, 0.0f)).toNearestInt();
        textLayer[(size_t) i].paint (g, box, [&] (juce::Graphics& tg)
        {
            tg.setColour (Theme::text.withAlpha (0.8f));
            tg.setFont (Theme::font (10.5f));
            tg.drawFittedText (texts[i], box.withZeroOrigin(), juce::Justification::centred, 1, 0.8f);
        });
    }
}


void MatrixTitles::paint (juce::Graphics& g)
{
    constexpr int left = MatrixRow::margin + MatrixRow::numberWidth;
    constexpr int second = left + MatrixRow::boxWidth + MatrixRow::arrowWidth;
    constexpr int third = second + MatrixRow::boxWidth + 24;

    g.setColour (Theme::dim);
    g.setFont (Theme::caps (11.0f));
    g.drawText ("FUENTE", left + 2, 0, 200, getHeight(), juce::Justification::centredLeft);
    g.drawText ("DESTINO", second + 2, 0, 200, getHeight(), juce::Justification::centredLeft);
    g.drawText ("CANTIDAD", third, 0, 200, getHeight(), juce::Justification::centredLeft);
}

//==============================================================================
MechanismAdvice::MechanismAdvice (ReanimaProcessor& p, juce::ComboBox& typeMenu) : proc (p), menu (typeMenu)
{
    onOff.setClickingTogglesState (true);
    onOff.setTooltip (Help::forParam (P::MechOn));
    onOff.setColour (juce::TextButton::buttonOnColourId, Theme::good.withAlpha (0.8f));
    onOff.setColour (juce::TextButton::textColourOnId, Theme::bg);
    onOff.setColour (juce::TextButton::textColourOffId, Theme::warning);
    onOff.onStateChange = [this] { onOff.setButtonText (onOff.getToggleState() ? "On" : "Off"); };
    attachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (proc.apvts, P::defs()[P::MechOn].id, onOff);
    onOff.setButtonText (onOff.getToggleState() ? "On" : "Off");
    addAndMakeVisible (onOff);
    setTooltip (P::u8 ("Cuánto encaja cada gesto de Mecanismo con este sample y con el ataque que le das: mira el ataque, si el sonido se sostiene, si tiene golpe propio, tono o ruido, y su registro. Es una guía: cualquier gesto se puede elegir."));
}

MechanismAdvice::~MechanismAdvice() = default;

void MechanismAdvice::resized()
{
    onOff.setBounds (getLocalBounds().removeFromRight (44).reduced (0, 1));
}

void MechanismAdvice::paint (juce::Graphics& g)
{
    g.setColour (warning ? Theme::warning : Theme::dim);
    // One line if it fits, else two (it shares its row with Oír todo and Por golpe); the whole text in the tooltip.
    const auto room = getLocalBounds().withTrimmedRight (50);
    const bool fits = juce::GlyphArrangement::getStringWidthInt (Theme::font (11.5f), text) <= room.getWidth();
    if (fits)
    {
        g.setFont (Theme::font (11.5f));
        g.drawFittedText (text, room, juce::Justification::centredLeft, 1, 0.9f);
        return;
    }
    // two lines, each at its full size (16-12-2026: JUCE's two lines shrank the letters to the height; at 80 % under
    // 9.5 px): broken at the space that leaves the longer line shortest
    const auto font = Theme::font (10.5f);
    g.setFont (font);
    int best = -1;
    float bestWidth = 1.0e9f;
    for (int i = text.indexOfChar (' '); i > 0; i = text.indexOfChar (i + 1, ' '))
    {
        const float w = std::max (juce::GlyphArrangement::getStringWidth (font, text.substring (0, i)),
                                  juce::GlyphArrangement::getStringWidth (font, text.substring (i + 1)));
        if (w < bestWidth)
            bestWidth = w, best = i;
    }
    auto top = room;
    const auto bottom = top.removeFromBottom (room.getHeight() / 2);
    if (best < 0)
        g.drawFittedText (text, room, juce::Justification::centredLeft, 1, 0.9f);
    else
    {
        g.drawText (text.substring (0, best), top, juce::Justification::bottomLeft, true);
        g.drawText (text.substring (best + 1), bottom, juce::Justification::topLeft, true);
    }
}

// The menu shows the new text of the chosen item only when the choice changes.
void MechanismAdvice::refreshMenuText()
{
    const int id = menu.getSelectedId();
    if (id == 0)
        return;
    menu.setSelectedId (0, juce::dontSendNotification);
    menu.setSelectedId (id, juce::dontSendNotification);
}

void MechanismAdvice::update()
{
    const auto sample = proc.getSample();
    const std::array<float, 6> values { proc.paramValue (P::MechType), proc.paramValue (P::RelNoise) * proc.paramValue (P::MechOn), proc.paramValue (P::AmpA),
                                        proc.paramValue (P::AmpS), proc.paramValue (P::SustainType), proc.paramValue (P::MechAdapt) };
    if (sample == lastSample && values == lastValues)
        return;
    lastSample = sample;
    lastValues = values;

    const auto names = P::choicesOf (P::MechType);
    if (sample == nullptr)
    {
        for (int i = 0; i < names.size(); ++i)
            menu.changeItemText (i + 1, names[i]);
        refreshMenuText();
        text = P::u8 ("Carga un sample para saber qué gesto le encaja");
        warning = false;
        repaint();
        return;
    }

    const auto fit = Mechanism::fit (*sample, values[2], values[3], (int) values[4] == P::SustainHold);
    const auto percent = [&fit] (int t) { return juce::String (juce::roundToInt (100.0f * fit.score[(size_t) t])) + " %"; };
    for (int i = 0; i < names.size() && i < Mechanism::NumTypes; ++i)
        menu.changeItemText (i + 1, (i == fit.best ? P::u8 ("» ") : juce::String()) + names[i] + P::u8 (" · ") + percent (i));
    refreshMenuText();

    const int chosen = juce::jlimit (0, Mechanism::NumTypes - 1, (int) values[0]);
    const auto best = names[fit.best] + " (" + (fit.byName ? P::u8 ("por el nombre: ") + sample->mechanismHintWord + ", " : juce::String())
                    + percent (fit.best) + ")";
    warning = false;
    if (values[1] <= 0.0f)
        text = P::u8 ("Recomendado: ") + best;
    else if (chosen == fit.best)
        text = names[chosen] + P::u8 (" es lo que mejor encaja (") + percent (chosen) + ")";
    else if (fit.score[(size_t) chosen] < 0.45f)
    {
        text = names[chosen] + " " + percent (chosen) + ": " + P::u8 (fit.against[(size_t) chosen]) + P::u8 (" · mejor ") + best;
        warning = true;
    }
    else
        text = names[chosen] + " " + percent (chosen) + P::u8 (" · el que mejor encaja: ") + best;
    setTooltip (text + "\n\n" + P::u8 ("Cuánto encaja cada gesto de Mecanismo con este sample y con el ataque que le das: mira el ataque, si el sonido "
                                    "se sostiene, si tiene golpe propio, tono o ruido, y su registro. Es una guía: cualquier gesto se puede elegir."));
    repaint();
}

//==============================================================================
// MASTER: the valve, its controls, the limiter and their meters.
namespace
{
float gainDb (float g, float floor = -100.0f) { return juce::Decibels::gainToDecibels (g, floor); }
}

class MasterPanel::Valve : public juce::Component, public juce::SettableTooltipClient
{
public:
    explicit Valve (ReanimaProcessor& p) : proc (p)
    {
        setComponentID ("master-valve");
        setTooltip (P::u8 ("La válvula: clic para encenderla o apagarla. El filamento muestra la intensidad elegida (Amount): "
                           "más caliente y más intensa cuanto más alta, casi blanca al 100 %. Su color dice el circuito: Suave fucsia, "
                           "Intenso ámbar, Denso verde (apagada, el color queda tenue). El halo de alrededor muestra lo que "
                           "la válvula está haciendo ahora (los armónicos que añade de verdad): sin nada que la atraviese, no hay "
                           "halo. Apagada, todo queda frío."));
        setMouseCursor (juce::MouseCursor::PointingHandCursor);
    }

    // Two things, never mixed (29-11-2026): the filament's own heat is the intensity chosen (Amount, 0-1), steady while
    // it does not change; the halo is the circuit's activity now (what it adds to the sound, 0-1).
    void setGlow (float activity, float amount, bool on)
    {
        // the circuit's colour (16-12-2026): Suave fuchsia, Intenso amber, Denso green; cold and faint when off
        const int nowCircuit = juce::jlimit (0, 2, juce::roundToInt (proc.paramValue (P::MstCircuit)));
        if (nowCircuit != circuit)
        {
            circuit = nowCircuit;
            drawn = -1;
        }
        // the halo comes up in about 60 ms and dies away in about 400 ms; the filament follows Amount in about 150 ms
        const float k = activity > glow ? 0.45f : 0.08f;
        glow += (activity - glow) * k;
        core += ((on ? amount : 0.0f) - core) * 0.2f;
        const int shown = juce::roundToInt (glow * 60.0f) + 100 * juce::roundToInt (core * 60.0f) + (on ? 100000 : 0);
        if (shown != drawn)
        {
            drawn = shown;
            lit = on;
            repaint();
        }
    }

    float glowNow() const noexcept { return lit ? glow : 0.0f; }
    float coreNow() const noexcept { return lit ? core : 0.0f; }

    void mouseDown (const juce::MouseEvent&) override
    {
        if (auto* param = proc.apvts.getParameter (P::defs()[(size_t) P::MstValveOn].id))
        {
            param->beginChangeGesture();
            param->setValueNotifyingHost (param->getValue() > 0.5f ? 0.0f : 1.0f);
            param->endChangeGesture();
        }
    }

    void paint (juce::Graphics& g) override
    {
        const auto area = getLocalBounds().toFloat().reduced (2.0f);
        const float w = std::min (area.getWidth(), area.getHeight() * 0.46f), h = area.getHeight();
        const auto tube = juce::Rectangle<float> (w, h).withCentre (area.getCentre());
        const float baseH = h * 0.16f;
        const auto glass = tube.withTrimmedBottom (baseH - 2.0f);
        const auto base = tube.withTop (tube.getBottom() - baseH).reduced (w * 0.06f, 0.0f);
        const float heat = lit ? juce::jlimit (0.0f, 1.0f, glow) : 0.0f;         // the activity: the halo
        // the circuit's colour and the two it goes to: deeper for the halo's edge and the hot wire, paler for the white heat
        const auto tone = Theme::circuitColour (circuit);
        const auto deep = tone.withMultipliedSaturation (1.15f).darker (0.25f);
        const auto pale = tone.interpolatedWith (juce::Colours::white, 0.6f);
        const float hotness = lit ? juce::jlimit (0.0f, 1.0f, core) : 0.0f;      // the intensity chosen: the filament

        // the halo behind the glass: what the circuit is doing now
        if (heat > 0.01f)
        {
            const auto c = glass.getCentre().translated (0.0f, glass.getHeight() * 0.08f);
            juce::ColourGradient halo (tone.withAlpha (0.8f * heat), c.x, c.y, tone.withAlpha (0.0f), c.x + w * 1.2f, c.y, true);
            g.setGradientFill (halo);
            g.fillEllipse (juce::Rectangle<float> (w * 2.4f, glass.getHeight() * 1.15f).withCentre (c));
        }

        // the glass: a dome on a tall body
        juce::Path envelope;
        envelope.addRoundedRectangle (glass.getX(), glass.getY(), glass.getWidth(), glass.getHeight(), w * 0.48f, w * 0.48f,
                                      true, true, false, false);
        g.setColour (juce::Colour (0xff1a1f27).withAlpha (0.9f));
        g.fillPath (envelope);
        juce::ColourGradient sheen (juce::Colours::white.withAlpha (0.10f), glass.getX(), 0.0f, juce::Colours::white.withAlpha (0.0f),
                                    glass.getX() + glass.getWidth() * 0.45f, 0.0f, false);
        g.setGradientFill (sheen);
        g.fillPath (envelope);

        // inside: the plate, the grid, the filament
        const auto inner = glass.reduced (w * 0.2f, 0.0f).withTrimmedTop (glass.getHeight() * 0.2f).withTrimmedBottom (glass.getHeight() * 0.08f);
        // the light of the filament filling the glass (11-12-2026): only with the valve on, from a warm glow at Amount 0
        // to the whole bulb alight at 100 %, rising all along the knob
        const float light = lit ? 0.12f + 0.88f * std::pow (hotness, 0.8f) : 0.0f;
        if (lit)
        {
            const juce::Graphics::ScopedSaveState saved (g);
            g.reduceClipRegion (envelope);
            const auto c = inner.getCentre();
            const auto warm = tone.interpolatedWith (pale, light * light);
            juce::ColourGradient fill (warm.withAlpha (0.92f * light), c.x, c.y, deep.withAlpha (0.16f * light), c.x, glass.getBottom(), true);
            fill.addColour (0.45, warm.withAlpha (0.55f * light));
            g.setGradientFill (fill);
            g.fillRect (glass);
        }
        g.setColour (juce::Colour (0xff4a525e));
        g.fillRoundedRectangle (inner.withWidth (inner.getWidth() * 0.18f), 1.5f);
        g.fillRoundedRectangle (inner.withLeft (inner.getRight() - inner.getWidth() * 0.18f), 1.5f);
        g.setColour (juce::Colour (0xff6b7482).withAlpha (0.8f));
        const auto grid = inner.reduced (inner.getWidth() * 0.26f, inner.getHeight() * 0.05f);
        for (int i = 0; i < 9; ++i)
        {
            const float y = grid.getY() + grid.getHeight() * (float) i / 8.0f;
            g.drawLine (grid.getX(), y, grid.getRight(), y, 0.8f);
        }
        // the filament: dull at a low Amount, the circuit's colour in the middle, deeper going white at its core at 100 %
        const float fx = inner.getCentreX();
        // cold, the wire keeps a faint trace of the circuit's colour: which one is chosen, without looking lit
        const auto cold = juce::Colour (0xff4a4f57).interpolatedWith (tone, 0.35f);
        const auto orange = deep, whiteHot = pale;
        const auto hot = hotness < 0.6f ? cold.interpolatedWith (tone, 0.3f + hotness / 0.6f * 0.7f)
                                        : tone.interpolatedWith (orange, (hotness - 0.6f) / 0.4f);
        if (lit && hotness > 0.01f)
        {
            // its own glow, around the wire: steady, as hot as Amount says
            g.setColour (orange.withAlpha (0.25f + 0.5f * hotness));
            g.drawLine (fx, inner.getY(), fx, inner.getBottom(), 3.0f + 10.0f * hotness);
            g.setColour (tone.withAlpha (0.35f + 0.45f * hotness));
            g.drawLine (fx, inner.getY(), fx, inner.getBottom(), 2.0f + 4.0f * hotness);
        }
        g.setColour (lit ? hot : cold);
        g.drawLine (fx, inner.getY(), fx, inner.getBottom(), 1.4f + 0.8f * hotness);
        if (lit && hotness > 0.75f)
        {
            g.setColour (whiteHot.withAlpha ((hotness - 0.75f) / 0.25f * 0.9f));
            g.drawLine (fx, inner.getY() + 1.0f, fx, inner.getBottom() - 1.0f, 0.9f);
        }

        // the outline of the glass and the base with its pins
        g.setColour (lit ? Theme::silver.withAlpha (0.55f) : Theme::lift (Theme::panelEdge, 0.3f));
        g.strokePath (envelope, juce::PathStrokeType (1.2f));
        g.setColour (juce::Colour (0xff262b33));
        g.fillRoundedRectangle (base, 2.5f);
        g.setColour (Theme::lift (Theme::panelEdge, 0.2f));
        g.drawRoundedRectangle (base, 2.5f, 1.0f);
        g.setColour (Theme::dim.withAlpha (0.6f));
        for (int i = 0; i < 4; ++i)
        {
            const float x = base.getX() + base.getWidth() * (0.2f + 0.2f * (float) i);
            g.drawLine (x, base.getBottom(), x, base.getBottom() + 2.0f, 1.2f);
        }
    }

private:
    ReanimaProcessor& proc;
    float glow = 0.0f, core = 0.0f;
    int drawn = -1, circuit = 0;
    bool lit = false;
};

class MasterPanel::Meters : public juce::Component, public juce::SettableTooltipClient
{
public:
    Meters()
    {
        setComponentID ("master-meters");
        setTooltip (P::u8 ("Entrada: lo que llega a la etapa MASTER (su 0 dB sale a -4 dBFS si nada actúa). El medidor de SALIDA muestra lo que sale.\n"
                           "Salida: el pico real, entre muestras incluido, que sale (dBTP), con la línea del techo.\n"
                           "Reducción: cuánto baja el limitador ahora.\n"
                           "CLIP se enciende si la salida pasa de 0 dBTP y se apaga solo 10 s después del último pico. Clic para apagarlo antes."));
    }

    void update (float inPeak, float outPeak, float reduction, float ceilingDb, bool limiterOn)
    {
        const auto fall = [] (float& shown, float now) { shown = now >= shown ? now : std::max (now, shown - 1.2f); };
        fall (inDb, gainDb (inPeak));
        fall (outDb, gainDb (outPeak));
        const float gr = -gainDb (reduction, -40.0f);
        grDb = gr >= grDb ? gr : std::max (gr, grDb - 0.8f);
        ceiling = ceilingDb;
        limiting = limiterOn;
        // CLIP: 10 s after the last true peak over 0 dBTP (each new one starts them again), then out by itself.
        const double now = juce::Time::getMillisecondCounterHiRes();
        if (outPeak > 1.0f)
            clipAt = now;
        clip = now - clipAt < OutputMeter::clipHoldMs;
        const auto state = juce::String (juce::roundToInt (inDb * 4)) + " " + juce::String (juce::roundToInt (outDb * 4)) + " "
                           + juce::String (juce::roundToInt (grDb * 4)) + " " + juce::String ((int) clip) + " " + juce::String (ceiling, 1)
                           + juce::String ((int) limiting);
        if (state != drawn)
        {
            drawn = state;
            repaint();
        }
    }

    float reductionDb() const noexcept { return grDb; }
    float outputDb() const noexcept { return outDb; }

    void mouseDown (const juce::MouseEvent&) override
    {
        clip = false;
        clipAt = -1.0e12;
        drawn.clear();
        repaint();
    }

    void paint (juce::Graphics& g) override
    {
        const float rowH = std::min (24.0f, (float) getHeight() / 3.0f);
        const float labelW = 70.0f, valueW = 64.0f;
        auto band = getLocalBounds().toFloat();
        band = band.withSizeKeepingCentre (band.getWidth(), rowH * 3.0f);
        const auto bar = [&] (int i, const juce::String& name, float value, float lo, float hi, juce::Colour c, bool fromRight, float mark,
                              const juce::String& text)
        {
            auto r = band.withY (band.getY() + rowH * (float) i).withHeight (rowH);
            g.setColour (Theme::dim);
            g.setFont (Theme::caps (10.5f));
            g.drawText (name, r.removeFromLeft (labelW), juce::Justification::centredLeft);
            g.setColour (Theme::text);
            g.setFont (Theme::font (11.0f));
            g.drawText (text, r.removeFromRight (valueW), juce::Justification::centredRight);
            const auto well = r.reduced (4.0f, rowH * 0.28f);
            g.setColour (Theme::well);
            g.fillRoundedRectangle (well, 2.0f);
            const float f = juce::jlimit (0.0f, 1.0f, (value - lo) / (hi - lo));
            if (f > 0.0f)
            {
                g.setColour (c);
                g.fillRoundedRectangle (fromRight ? well.withLeft (well.getRight() - well.getWidth() * f) : well.withWidth (well.getWidth() * f), 2.0f);
            }
            if (mark > lo && mark < hi)
            {
                const float x = well.getX() + well.getWidth() * (mark - lo) / (hi - lo);
                g.setColour (Theme::text);
                g.drawLine (x, well.getY() - 2.0f, x, well.getBottom() + 2.0f, 1.4f);
            }
        };
        const auto dbText = [] (float v, const char* unit) { return v <= -59.5f ? juce::String ("-inf") : juce::String (v, 1) + " " + unit; };
        bar (0, "ENTRADA", inDb, -48.0f, 12.0f, inDb > 0.0f ? Theme::warning : Theme::good, false, 0.0f, dbText (inDb, "dB"));
        bar (1, "SALIDA", outDb, -48.0f, 0.0f, clip ? Theme::danger : Theme::silver, false, limiting ? ceiling : -100.0f, dbText (outDb, "dBTP"));
        bar (2, P::u8 ("REDUCCIÓN"), grDb, 0.0f, 24.0f, Theme::accent2, true, -100.0f,
             ! limiting ? P::u8 ("apagado") : grDb < 0.05f ? juce::String ("0.0 dB") : "-" + juce::String (grDb, 1) + " dB");
        if (clip)
        {
            const auto led = juce::Rectangle<float> (30.0f, 13.0f).withPosition (labelW - 34.0f, band.getY() + rowH + (rowH - 13.0f) * 0.5f);
            g.setColour (Theme::danger);
            g.fillRoundedRectangle (led, 3.0f);
            g.setColour (Theme::bg);
            g.setFont (Theme::caps (8.5f));
            g.drawText ("CLIP", led, juce::Justification::centred);
        }
    }

private:
    float inDb = -100.0f, outDb = -100.0f, grDb = 0.0f, ceiling = -1.0f;
    double clipAt = -1.0e12;
    bool clip = false, limiting = true;
    juce::String drawn;
};

MasterPanel::MasterPanel (ReanimaProcessor& p) : Section ("MASTER", Theme::silver), proc (p)
{
    setComponentID ("s:MASTER");
    auto& st = proc.apvts;
    row (124);
    valve = &add (std::make_unique<Valve> (proc), 0.8f);
    add (std::make_unique<Knob> (st, P::MstAmount));
    add (std::make_unique<Knob> (st, P::MstCharacter));
    add (std::make_unique<Knob> (st, P::MstOutput));
    row (26);
    add (std::make_unique<Toggle> (st, P::MstValveOn), 0.8f);
    add (std::make_unique<Choice> (st, P::MstCircuit, false), 1.2f);     // Suave / Intenso (29-11-2026) / Denso (06-12-2026)
    add (std::make_unique<Choice> (st, P::MstColour, false), 0.8f);      // Denso's colour
    // the limiter: True Peak or Directo, one or the other or none (16-12-2026)
    add (std::make_unique<LimiterModeButton> (st, P::LimiterTruePeak, "LIMITER"), 1.0f);       // (names: 17-12-2026)
    add (std::make_unique<LimiterModeButton> (st, P::LimiterDirect, "DIRECT"), 0.8f);
    row();
    meters = &add (std::make_unique<Meters>(), 2.8f);
    add (std::make_unique<Knob> (st, P::MstCeiling), 1.0f);
    panels().push_back (this);
    startTimerHz (30);
}

MasterPanel::~MasterPanel()
{
    stopTimer();
    auto& all = panels();
    all.erase (std::remove (all.begin(), all.end(), this), all.end());
}

// 16-12-2026: the Clásica's MASTER and the Nueva's: the readings are taken by the one on screen (a reading is taken
// once). With none on screen, any of them takes them as before, so they never pile up.
std::vector<MasterPanel*>& MasterPanel::panels()
{
    static std::vector<MasterPanel*> all;
    return all;
}

float MasterPanel::filamentGlow() const noexcept { return valve->glowNow(); }
float MasterPanel::filamentHeat() const noexcept { return valve->coreNow(); }
float MasterPanel::reductionShown() const noexcept { return meters->reductionDb(); }
float MasterPanel::outputShown() const noexcept { return meters->outputDb(); }

void MasterPanel::timerCallback()
{
    if (! isShowing())
        for (auto* other : panels())
            if (other != this && &other->proc == &proc && other->isShowing())
                return;
    auto& t = proc.masterTelemetry();
    // read and start again (the audio thread only raises them)
    const float in = t.inPeak.exchange (0.0f), out = t.outPeak.exchange (0.0f), reduction = t.reduction.exchange (1.0f);
    const float residual = t.residual.exchange (0.0f);
    t.level.exchange (0.0f);
    const int samples = t.samples.exchange (0);
    const bool on = proc.paramValue (P::MstValveOn) > 0.5f;
    // the filament: what the valve adds, from -66 dB (just warm) to -18 dB (glowing) under the meter's 0 dB
    float heat = 0.0f;
    if (on && samples > 0)
    {
        const float addedDb = juce::Decibels::gainToDecibels (std::sqrt (residual / (float) samples), -120.0f);
        heat = juce::jlimit (0.0f, 1.0f, (addedDb + 66.0f) / 48.0f);
    }
    valve->setGlow (on ? heat : 0.0f, proc.paramValue (P::MstAmount) / 100.0f, on);
    meters->update (in, out, reduction, proc.paramValue (P::MstCeiling), proc.limiterMode() != P::LimiterOff);
}
