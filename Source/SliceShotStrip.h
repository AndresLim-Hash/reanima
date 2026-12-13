#pragma once

#include "PluginProcessor.h"
#include "Look.h"

// Trozo ONE SHOT (13-12-2026), in MOTOR when LOOP is in Slice: its switch on top, and under it two arrows, one beside
// the other, that choose the slice one at a time (round from the ends). On, the switch says which slice of how many.
// Off, the arrows are dimmed and do nothing. No knob: the arrows only (the user's design).
class SliceShotStrip : public juce::Component
{
public:
    explicit SliceShotStrip (ReanimaProcessor& p) : proc (p)
    {
        power.setClickingTogglesState (false);
        power.setComponentID ("slice-shot");
        power.onClick = [this] { proc.setShotOn (proc.paramValue (P::SliceShot) < 0.5f); update(); };
        power.setTooltip (P::u8 ("Trozo ONE SHOT: encendido, todas las teclas tocan el trozo elegido como un one shot propio, cada una a su "
                                 "altura (Do3 tal como se grabó), con todo lo de ONE SHOT: motor A–F, ADSR, filtro, matriz y efectos. "
                                 "Puedes tocar acordes. Las flechas eligen el trozo. El loop y sus cortes no se tocan."));
        addAndMakeVisible (power);
        for (int i = 0; i < 2; ++i)
        {
            auto& a = arrows[(size_t) i];
            a.left = i == 0;
            a.setComponentID (i == 0 ? "slice-shot-prev" : "slice-shot-next");
            a.setTooltip (i == 0 ? P::u8 ("Trozo anterior (desde el primero, el último).")
                                 : P::u8 ("Trozo siguiente (desde el último, el primero)."));
            a.onClick = [this, i] { proc.stepShot (i == 0 ? -1 : 1); update(); };
            addAndMakeVisible (a);
        }
        update();
    }

    // From the editor's timer: what the switch says, and the arrows' state.
    void update()
    {
        const bool on = proc.paramValue (P::SliceShot) > 0.5f;
        const int count = (int) proc.getSlices().size();
        // while the slice chosen is still analysed (the keys play the one before): "…"
        const bool waiting = on && proc.shotModeOn() && proc.shotChosen() == nullptr;
        const auto text = on ? P::u8 ("Trozo ") + juce::String (proc.shotPick()) + " / " + juce::String (count) + (waiting ? P::u8 (" …") : juce::String())
                             : P::u8 ("Trozo OFF");
        if (power.getButtonText() != text)
            power.setButtonText (text);
        power.setToggleState (on, juce::dontSendNotification);
        for (auto& a : arrows)
            if (a.isEnabled() != (on && count > 1))
                a.setEnabled (on && count > 1);
    }

    void resized() override
    {
        auto r = getLocalBounds();
        const int h = std::min (20, (r.getHeight() - 3) / 2);
        power.setBounds (r.removeFromTop (h));
        r.removeFromTop (r.getHeight() - h);
        auto left = r.removeFromLeft ((r.getWidth() - 3) / 2);
        r.removeFromLeft (3);
        arrows[0].setBounds (left);
        arrows[1].setBounds (r);
    }

private:
    // A filled isosceles triangle on its side (not a drawn arrow or a character).
    struct Arrow : juce::Button
    {
        Arrow() : juce::Button ({}) {}
        bool left = true;
        void paintButton (juce::Graphics& g, bool over, bool down) override
        {
            const auto r = getLocalBounds().toFloat().reduced (0.5f);
            const bool on = isEnabled();
            g.setColour (Theme::well.withAlpha (on ? 1.0f : 0.6f));
            g.fillRoundedRectangle (r, 4.0f);
            g.setColour ((on && (over || down) ? Theme::accent : Theme::panelEdge).withAlpha (on ? 1.0f : 0.5f));
            g.drawRoundedRectangle (r, 4.0f, 1.0f);
            const float h = std::min (r.getHeight() * 0.5f, 10.0f), w = h * 0.87f;     // equal sides, its tip to one side
            const auto c = r.getCentre();
            juce::Path t;
            if (left)
                t.addTriangle (c.x - w * 0.5f, c.y, c.x + w * 0.5f, c.y - h * 0.5f, c.x + w * 0.5f, c.y + h * 0.5f);
            else
                t.addTriangle (c.x + w * 0.5f, c.y, c.x - w * 0.5f, c.y - h * 0.5f, c.x - w * 0.5f, c.y + h * 0.5f);
            g.setColour (on ? (down ? Theme::accent.darker (0.3f) : Theme::accent) : Theme::dim.withAlpha (0.35f));
            g.fillPath (t);
        }
    };

    ReanimaProcessor& proc;
    juce::TextButton power;
    std::array<Arrow, 2> arrows;
};
