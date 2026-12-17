#pragma once

#include "Look.h"
#include <functional>

// Guided tours over the real window: the welcome tour, the quick guide of the whole plugin and one guide per
// page (all from the "?" menu, see TabGuides). Each step dims everything except the control it
// talks about, outlines it with a slow pulse and explains it in a bubble placed beside it. The control
// stays usable: clicks inside the outline reach it, so one learns by doing while the guide goes on. The
// guide never changes a parameter itself. Esc closes it, the arrows move through it.
class GuideOverlay : public juce::Component, private juce::Timer
{
public:
    struct Step
    {
        juce::String title, text;
        std::function<juce::Rectangle<int>()> target;     // in the overlay's coordinates; empty: the whole window
        int tab = -1;                                       // page to show first, or -1
        int level = 0;                                      // 1 fundamentos, 2 aplicación práctica, 3 avanzado; 0: none
        juce::String action;                                // "Pruébalo": what to do with the control now
        juce::String tip;                                   // "Para empezar": a good first setting
        // Within the panel lit up, the controls the step talks about, outlined one by one (optional).
        std::function<std::vector<juce::Rectangle<int>>()> focus;
        juce::String expect;                                // "Resultado": what one hears or sees after doing it (30-11-2026)
        // 08-12-2026: the line of the story (Reanima brings a sound back to life), above the text, in the tint. The
        // text under it says what the step is for, as before.
        juce::String motto;
        juce::String view;          // 16-12-2026: what to open on the page (TabGuides: "editar", "lfo2", "master"...)
    };

    // The colour of each level (0: the quick guide): Fundamentos green, Práctica blue, Avanzado orange,
    // the plugin's own three accents.
    static juce::Colour levelColour (int level) noexcept;

    // showStep: before each step, the window shows its page and view (called for every step, also with no page).
    explicit GuideOverlay (std::function<void (const Step&)> showStep);

    // Opens a tour (replacing the one shown, if any) from its first step.
    void start (std::vector<Step> steps, const juce::String& name, bool offerDontShow = false);
    // Called once when the tour started last ends (closed, finished or Esc), with whether "no volver a
    // mostrar" was ticked. Set it after start().
    std::function<void (bool dontShowAgain)> onFinished;
    juce::ToggleButton& dontShowButton() noexcept { return dontShow; }
    void stop();
    bool isRunning() const noexcept { return isVisible(); }
    const juce::String& tourName() const noexcept { return name; }

    // For the checks of the interface (tests/UiSnapshot).
    int stepCount() const noexcept { return (int) steps.size(); }
    int currentStep() const noexcept { return current; }
    int levelOf (int index) const noexcept { return index >= 0 && index < (int) steps.size() ? steps[(size_t) index].level : 0; }
    const Step& stepAt (int index) const { return steps[(size_t) juce::jlimit (0, (int) steps.size() - 1, index)]; }   // docs/manual
    void showStep (int index) { show (index); }
    juce::Rectangle<float> spotArea() const noexcept { return spot; }
    juce::Rectangle<float> bubbleArea() const noexcept { return bubble; }
    bool bubbleWhole() const noexcept { return bubble.getHeight() + 0.5f >= wantedHeight; }   // the text is not cut by the window
    juce::Rectangle<int> targetArea() const noexcept { return lastTarget; }
    const std::vector<juce::Rectangle<float>>& focusAreas() const noexcept { return focusRects; }

    void paint (juce::Graphics& g) override;
    void resized() override { layout(); }
    bool keyPressed (const juce::KeyPress& key) override;
    bool hitTest (int x, int y) override;                   // the outlined control takes its own clicks
    void mouseDown (const juce::MouseEvent&) override {}    // elsewhere the window below stays untouched

private:
    void show (int index);
    void layout();
    void timerCallback() override;
    juce::TextLayout textFor (float width) const;
    int firstOfLevel (int level) const noexcept;

    std::vector<Step> steps;
    std::function<void (const Step&)> showTab;
    juce::String name;
    int current = 0;
    float pulse = 0.0f;
    juce::Rectangle<int> lastTarget;
    juce::Rectangle<float> spot, bubble, levelRow;
    float wantedHeight = 0.0f;
    std::vector<juce::Rectangle<float>> focusRects;
    juce::Colour tint() const noexcept { return levelColour (steps.empty() ? 0 : steps[(size_t) current].level); }
    juce::TextButton back { "Anterior" }, next { "Siguiente" }, close { "Cerrar" };
    std::array<juce::TextButton, 3> levels;
    juce::ToggleButton dontShow { "No volver a mostrar este tour (en ninguna instancia)" };

    static constexpr float bubbleWidth = 392.0f;
};

