#pragma once

#include "PluginProcessor.h"
#include "Look.h"

// The panel of the keyboard calibration (KeyboardCalibration.h), opened by the keyboard icon beside A/B: the velocity
// curve drawn with the note just played on it, its ranges and curve, a guided calibration (the softest notes, then
// the hardest), presets of curve, the pressure (aftertouch) with its own start, full point and curve, and profiles
// by keyboard. What is set here is this computer's: saved at once, for every project.
class CalibrationPanel : public juce::Component, private juce::Timer
{
public:
    explicit CalibrationPanel (ReanimaProcessor& p);
    ~CalibrationPanel() override;
    void paint (juce::Graphics& g) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress& key) override;
    void visibilityChanged() override;
    std::function<void()> onClose;

private:
    void timerCallback() override;
    void apply (const KeyboardCalibration::Settings& s);     // to the processor, the file and the controls
    void keep();                                             // to the file
    void showControls();
    void showProfiles();
    void startWizard();
    juce::Rectangle<float> velocityGraph() const;
    juce::Rectangle<float> pressureGraph() const;

    ReanimaProcessor& proc;
    KeyboardCalibration::Settings settings;

    struct Row { juce::Label label; juce::Slider slider; };
    Row inMin, inMax, curve, outMin, outMax, atStart, atFull, atCurve;
    juce::ToggleButton active { "Calibrado activo" };
    juce::TextButton calibrate { "Calibrar velocidad..." }, calibratePressure { "Calibrar presión..." }, profiles { "Perfiles" },
                     linear { "Lineal" }, soft { "Suave" }, hard { "Dura" }, fixed { "Fija" }, reset { "Restablecer" }, close { "Cerrar" };
    juce::Label hint;

    // the guided calibration: 0 off, 1 softest notes, 2 hardest notes, 3 pressure
    int wizard = 0, wizardNotes = 0, seenNotes = 0, softest = 127, hardest = 0, pressureMax = 0;
    double wizardUntil = 0.0;
    int lastRaw = -1, lastPressure = -1;
    bool updating = false, sliding = false;
};
