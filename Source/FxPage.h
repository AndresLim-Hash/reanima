#pragma once

#include "PluginProcessor.h"
#include "FxRack.h"
#include "Look.h"
#include "Displays.h"

// Serum 2-style FX page: three chains (Main, Bus 1, Bus 2) with their own routing, whose
// slots can be dragged to reorder or move between chains, and the editor of the selected
// slot underneath.
class FxPage : public juce::Component, private juce::Timer
{
public:
    juce::Rectangle<int> masterBounds() const { return master.getBounds(); }
    explicit FxPage (ReanimaProcessor& p);
    ~FxPage() override;

    void resized() override;
    void moved() override;

    void select (int slot);
    // The Nueva's FX page (16-12-2026): the chains side by side over the whole width, the one with the selected effect
    // wider and its editor open inside the slot, under the slot's line; MASTER is not here (it is by SALIDA).
    void setInline (bool on);
    bool isInline() const noexcept { return inlineMode; }
    // Inside the Nueva, the place it gave: the Clásica's tabs still own this page and lay it out when they resize
    void setInlineBounds (juce::Rectangle<int> area);
    int getSelected() const noexcept { return selected; }
    ReanimaProcessor& getProcessor() noexcept { return proc; }

private:
    class Strip;
    class ParamControl;

    void timerCallback() override;
    void rebuildEditor();
    void layoutInline();
    bool inlineMode = false;
    juce::Rectangle<int> inlineArea;

    ReanimaProcessor& proc;
    std::array<std::unique_ptr<Section>, 3> chains;
    Section editor;
    MasterPanel master;     // the valve and the limiter, after the chains
    std::vector<Strip*> strips;     // owned by their chain
    int selected = 0;
    int shownType = -1;
};
